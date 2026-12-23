// Copied from the Bills Board display.cpp (including its panel self-heal, Bills commit 092ef8e). Settings mirror
// Waveshare's demo (see include/pins.h).
//
// UNVERIFIED FOR THE P3 PANEL (check at first light, firmware/README.md):
//   - driver chip: FM6126A init is what the Waveshare demo and the Bills P4 panel use. If the P3 stays dark or shows
//     garbage, try HUB75_I2S_CFG::SHIFTREG (plain shift register) or ICN2038S.
//   - color order: the test pattern's first three bars must read RED, GREEN, BLUE.
//   - row addressing: 1/16 scan (A-D lines; E unused). Doubled or interleaved rows = wrong scan/driver.
#include "display.h"

#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_struct.h>
#include <soc/io_mux_reg.h>
#include <soc/lcd_cam_struct.h>
#include <soc/soc_caps.h>
#include <soc/system_reg.h>
#include <stdio.h>
#include <string.h>

#include <new>

#include "config.h"
#include "memory.h"
#include "pins.h"

// ---------------------------------------------------------------- panel subclass (library 3.1.3, platformio.ini)
// Adds what the library does not expose: an allocation-free in-place restart (fallback when memory is low), a
// register health check, and dev-only fault injection. The normal self-heal is a full teardown + rebuild.
// Uses the protected members of MatrixPanel_I2S_DMA 3.1.3: dma_bus (Bus_Parallel16), resetbuffers(), getCfg().
class Panel : public MatrixPanel_I2S_DMA {
 public:
  explicit Panel(const HUB75_I2S_CFG &cfg) : MatrixPanel_I2S_DMA(cfg) {}

  // In place, no allocation: stop GDMA/LCD_CAM, re-send the FM6126A registers on the pins as GPIOs, route the pins
  // back to the exact LCD_CAM signals the library used, rebuild every control bit (address, LAT, OE/brightness) in
  // both buffers (pixels are cleared: the caller redraws), flush the LCD FIFO, restart DMA. `outputOn` false writes
  // REG2 with the output-enable bit cleared (fault injection only).
  void restartInPlace(bool outputOn = true) {
    const HUB75_I2S_CFG &c = getCfg();
    dma_bus.dma_transfer_stop();   // library stop path: lcd_reset, gdma_stop + gdma_reset; descriptors kept
    if (c.driver == HUB75_I2S_CFG::FM6126A || c.driver == HUB75_I2S_CFG::FM6124) sendFm6126aInit(outputOn);
    routePinsToLcd();
    resetbuffers();                         // protected: clearFrameBuffer + setBrightnessOE for both buffers
    LCD_CAM.lcd_misc.lcd_afifo_reset = 1;   // as Bus_Parallel16::dma_recover() does before a restart
    dma_bus.dma_transfer_start();
  }

  bool healthy(char *why, size_t n) const {
    // Clock gate and reset first: LCD_CAM registers are read only once the peripheral is known to be clocked.
    if (!(REG_READ(SYSTEM_PERIP_CLK_EN1_REG) & SYSTEM_LCD_CAM_CLK_EN)) return fail(why, n, "LCD_CAM clock gated");
    if (REG_READ(SYSTEM_PERIP_RST_EN1_REG) & SYSTEM_LCD_CAM_RST) return fail(why, n, "LCD_CAM held in reset");
    if (LCD_CAM.lcd_clock.lcd_clk_sel == 0) return fail(why, n, "LCD_CAM clock source off");
    if (!LCD_CAM.lcd_user.lcd_dout) return fail(why, n, "LCD_CAM data out disabled");
    if (!LCD_CAM.lcd_user.lcd_start) return fail(why, n, "LCD_CAM transfer stopped (lcd_start=0)");
    const Bus_Parallel16::config_t &bus = dma_bus.config();
    for (int i = 0; i < 16; i++) {
      if (bus.pin_data[i] >= 0 && !pinRouted(bus.pin_data[i], LCD_DATA_OUT0_IDX + i, why, n)) return false;
    }
    return pinRouted(bus.pin_wr, LCD_PCLK_IDX, why, n);
  }

#ifdef SB_DEV_TOOLS
  // Fault 1: OE to a plain GPIO held high = panel dark while GDMA/LCD_CAM keep running.
  void stealOePin() { takeGpio(getCfg().gpio.oe, 1); }
#endif

 private:
  static bool fail(char *why, size_t n, const char *msg) {
    if (why && n) snprintf(why, n, "%s", msg);
    return false;
  }

  static bool pinRouted(int pin, int signal, char *why, size_t n) {
    if (pin < 0 || pin >= SOC_GPIO_PIN_COUNT) {
      if (why && n) snprintf(why, n, "pin %d out of range", pin);
      return false;
    }
    const int sig = (int)GPIO.func_out_sel_cfg[pin].func_sel;
    const int func = (int)((REG_READ(IO_MUX_GPIO0_REG + pin * 4) & MCU_SEL_M) >> MCU_SEL_S);
    if (sig == signal && func == PIN_FUNC_GPIO) return true;
    if (why && n)
      snprintf(why, n, "GPIO%d routed to signal %d / IO_MUX func %d (want %d / %d)", pin, sig, func, signal,
               PIN_FUNC_GPIO);
    return false;
  }

  // GPIO output level first, then the matrix switch, so the pin never passes through an undefined level.
  static void takeGpio(int pin, uint32_t level) {
    if (pin < 0) return;
    gpio_set_level((gpio_num_t)pin, level);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
  }

  // Same calls as Bus_Parallel16::init() (gdma_lcd_parallel16.cpp, the pin loop and the PCLK line), from the bus
  // config the library stored, so the bit order cannot drift from it.
  void routePinsToLcd() {
    const Bus_Parallel16::config_t &bus = dma_bus.config();
    for (int i = 0; i < 16; i++) {
      if (bus.pin_data[i] < 0) continue;
      esp_rom_gpio_connect_out_signal(bus.pin_data[i], LCD_DATA_OUT0_IDX + i, false, false);
      gpio_set_drive_capability((gpio_num_t)bus.pin_data[i], GPIO_DRIVE_CAP_3);
    }
    esp_rom_gpio_connect_out_signal(bus.pin_wr, LCD_PCLK_IDX, bus.invert_pclk, false);
    gpio_set_drive_capability((gpio_num_t)bus.pin_wr, GPIO_DRIVE_CAP_3);
  }

  static inline void pulseClock(gpio_num_t clk) {
    gpio_set_level(clk, 1);
    esp_rom_delay_us(2);
    gpio_set_level(clk, 0);
    esp_rom_delay_us(2);
  }

  // A copy of the library's private fm6124init() (ESP32-HUB75-MatrixPanel-leddrivers.cpp): same bits, latch timing
  // and clock count. Only the pin setup differs: gpio_reset_pin() would briefly float pins that are live.
  void sendFm6126aInit(bool outputOn) {
    const HUB75_I2S_CFG &c = getCfg();
    const int pixelsPerRow = c.mx_width * c.chain_length;
    const gpio_num_t clk = (gpio_num_t)c.gpio.clk, lat = (gpio_num_t)c.gpio.lat, oe = (gpio_num_t)c.gpio.oe;
    const gpio_num_t data[6] = {(gpio_num_t)c.gpio.r1, (gpio_num_t)c.gpio.r2, (gpio_num_t)c.gpio.g1,
                                (gpio_num_t)c.gpio.g2, (gpio_num_t)c.gpio.b1, (gpio_num_t)c.gpio.b2};
    takeGpio(oe, 1);   // panel output off first
    takeGpio(lat, 0);
    takeGpio(clk, 0);
    for (gpio_num_t p : data) takeGpio(p, 0);

    static const bool REG1[16] = {0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};   // global brightness / power
    bool reg2[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};                // matrix output enable
    if (!outputOn) reg2[9] = 0;

    for (int l = 0; l < pixelsPerRow; l++) {   // REG1: latch held for the last 11 clocks
      for (gpio_num_t p : data) gpio_set_level(p, REG1[l % 16]);
      if (l > pixelsPerRow - 12) gpio_set_level(lat, 1);
      pulseClock(clk);
    }
    gpio_set_level(lat, 0);
    for (int l = 0; l < pixelsPerRow; l++) {   // REG2: latch held for the last 12 clocks
      for (gpio_num_t p : data) gpio_set_level(p, reg2[l % 16]);
      if (l > pixelsPerRow - 13) gpio_set_level(lat, 1);
      pulseClock(clk);
    }
    gpio_set_level(lat, 0);
    for (gpio_num_t p : data) gpio_set_level(p, 0);   // blank the data registers
    for (int l = 0; l < pixelsPerRow; ++l) pulseClock(clk);
    gpio_set_level(lat, 1);
    pulseClock(clk);
    gpio_set_level(lat, 0);
    gpio_set_level(oe, 0);
    pulseClock(clk);
  }
};

// ---------------------------------------------------------------- state
static Panel *panel = nullptr;
static uint8_t brightness = 0;
// What was last presented, redrawn after a restart: 6144 bytes, allocated once in PSRAM (psramAlloc falls back to
// internal RAM) and never freed. nullptr if both heaps were full at boot: then a restart shows a blank frame until
// the loop's next change.
static Frame *lastFrame = nullptr;
static bool haveLastFrame = false;
static PanelRestartStats stats;

static HUB75_I2S_CFG makeCfg() {
  HUB75_I2S_CFG::i2s_pins pins = {PIN_HUB75_R1, PIN_HUB75_G1, PIN_HUB75_B1, PIN_HUB75_R2, PIN_HUB75_G2,
                                  PIN_HUB75_B2, PIN_HUB75_A,  PIN_HUB75_B,  PIN_HUB75_C,  PIN_HUB75_D,
                                  PIN_HUB75_E,  PIN_HUB75_LAT, PIN_HUB75_OE, PIN_HUB75_CLK};
  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, 1, pins);
  cfg.clkphase = false;
  cfg.driver = HUB75_I2S_CFG::FM6126A;
  cfg.double_buff = true;   // draw into the back buffer, flipDMABuffer() to show it
  return cfg;
}

// begin(): FM6126A init (shiftDriver), frame buffers, Bus_Parallel16::init (periph_module_enable(LCD_CAM), GDMA
// channel), descriptors, cleared buffers, DMA start. A failed begin() is deleted again (its RAII members free what it
// got). Its LCD_CAM enable count is not balanced, which is harmless: the next enable just stays on.
static Panel *buildPanel() {
  Panel *p = new (std::nothrow) Panel(makeCfg());
  if (!p) return nullptr;
  if (!p->begin()) {
    delete p;
    return nullptr;
  }
  return p;
}

// ~MatrixPanel_I2S_DMA() runs dma_bus.release() (stop DMA, free both descriptor arrays); then the members are
// destroyed: frame_buffer[2] frees every row through HeapCapsDeleter, ~Bus_Parallel16() deletes the GDMA channel
// (and its interrupt) and the two semaphores. periph_module_disable balances begin()'s periph_module_enable, so the
// LCD_CAM reference count stays at 1 and the peripheral is genuinely clock-gated + reset before the rebuild.
static void destroyPanel() {
  if (!panel) return;
  Panel *p = panel;
  panel = nullptr;   // never a dangling pointer, even for a moment
  delete p;
  periph_module_disable(PERIPH_LCD_CAM_MODULE);
}

static void drawFrame(const Frame &f) {
  if (!panel) return;
  const uint8_t *p = f.rgb;
  for (int y = 0; y < PANEL_H; y++) {
    for (int x = 0; x < PANEL_W; x++, p += 3) {
      const int px = ROTATE_180 ? PANEL_W - 1 - x : x;
      const int py = ROTATE_180 ? PANEL_H - 1 - y : y;
      panel->drawPixelRGB888(px, py, p[0], p[1], p[2]);
    }
  }
  panel->flipDMABuffer();
}

bool displayBegin() {
  static_assert(sizeof(Frame) == PANEL_W * PANEL_H * 3, "the kept frame is one 64x32 RGB888 frame");
  if (!lastFrame) {
    void *m = psramAlloc(sizeof(Frame));
    if (m) lastFrame = new (m) Frame();
  }
  panel = buildPanel();
  if (!panel) return false;
  setBrightnessCapped(BRIGHTNESS_CAP);
  panel->clearScreen();
  panel->flipDMABuffer();
  panel->clearScreen();
  return true;
}

bool displayReady() { return panel != nullptr; }

void setBrightnessRaw(uint8_t b) {
  brightness = b;
  if (panel) panel->setBrightness8(b);
}

void setBrightnessCapped(uint8_t b) { setBrightnessRaw(b > BRIGHTNESS_CAP ? BRIGHTNESS_CAP : b); }

uint8_t currentBrightness() { return brightness; }

void displayPresent(const Frame &f) {
  if (lastFrame) {
    if (&f != lastFrame) memcpy(lastFrame->rgb, f.rgb, sizeof lastFrame->rgb);
    haveLastFrame = true;
  }
  drawFrame(f);
}

const char *panelResultName(const PanelRestartResult &r) {
  return !r.ok ? "failed" : r.rebuilt ? "rebuilt" : "in place";
}

PanelRestartResult displayRestart(PanelRestartKind kind) {
  PanelRestartResult r;
  const uint32_t freeDma = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  const int64_t t0 = esp_timer_get_time();
  if (panel && (freeDma < PANEL_REBUILD_MIN_FREE || largest < PANEL_REBUILD_MIN_BLOCK)) {
    panel->restartInPlace();   // keeps the panel object: nothing is freed, nothing allocated
    stats.inPlace++;
  } else {
    destroyPanel();
    panel = buildPanel();
    if (!panel) panel = buildPanel();   // one retry
    r.rebuilt = panel != nullptr;
  }
  if (panel) panel->setBrightness8(brightness);
  const int64_t t1 = esp_timer_get_time();
  if (panel && haveLastFrame && lastFrame) drawFrame(*lastFrame);
  r.ok = panel != nullptr;
  r.darkUs = (uint32_t)(t1 - t0);
  r.totalUs = (uint32_t)(esp_timer_get_time() - t0);
  stats.restarts++;
  if (kind == PanelRestartKind::Timer) stats.timer++;
  else if (kind == PanelRestartKind::Health) stats.health++;
  else stats.manual++;
  if (!r.ok) stats.failures++;
  stats.lastDarkUs = r.darkUs;
  if (r.darkUs > stats.maxDarkUs) stats.maxDarkUs = r.darkUs;
  if (!r.ok)
    Serial.printf("panel: REBUILD FAILED (DMA heap %u, largest block %u); the next restart tries again\n",
                  (unsigned)freeDma, (unsigned)largest);
  return r;
}

bool displayHealthy(char *why, size_t n) {
  if (!panel) {
    if (why && n) snprintf(why, n, "no panel (build failed)");
    return false;
  }
  return panel->healthy(why, n);
}

PanelRestartStats displayRestartStats() { return stats; }

void displayInjectFault(int kind) {
#ifdef SB_DEV_TOOLS
  if (!panel) return;
  if (kind == 1) {
    panel->stealOePin();
  } else if (kind == 2) {
    panel->restartInPlace(false);
    if (haveLastFrame && lastFrame) drawFrame(*lastFrame);
  }
#else
  (void)kind;
#endif
}
