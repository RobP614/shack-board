#pragma once
// Internal RAM vs PSRAM (16 MB on the N32R16). The internal heap is small (~300 KB, shared with WiFi, lwIP, task
// stacks and static data) and is what TLS ran out of on the bench: after ~3 h every relay poll failed with
// MBEDTLS_ERR_SSL_ALLOC_FAILED (-0x7F00) while ~61 KB was still free, i.e. no single block big enough for mbedTLS's
// 16 KB record buffers. The precompiled IDF sets CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC, so this module:
//   - points mbedTLS's allocator at PSRAM at boot (mbedtls_platform_set_calloc_free: the precompiled libmbedcrypto has
//     MBEDTLS_PLATFORM_MEMORY without fixed calloc macros), falling back to internal RAM only if PSRAM is full. This
//     is what CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC does when the IDF is rebuilt; mbedTLS buffers need no DMA (the AES /
//     SHA drivers handle PSRAM buffers themselves) and TLS never runs from an ISR or with the flash cache disabled.
//   - gives ArduinoJson (core/json_alloc.h) a PSRAM allocator,
//   - places big long-lived objects (the App, the shown frame) in PSRAM (psramNew),
//   - reports internal free / largest block / low-water mark and PSRAM free for /api/status, serial and the logs.
// Never put anything here that DMA or an IRAM ISR touches (HUB75 / I2S buffers keep their own MALLOC_CAP_DMA).
#include <stddef.h>
#include <stdint.h>

#include <new>

struct MemStats {
  uint32_t internalFree = 0;      // heap_caps_get_free_size(INTERNAL | 8BIT)
  uint32_t internalLargest = 0;   // largest single free internal block (what a 16 KB TLS buffer needs)
  uint32_t internalMin = 0;       // lowest internalFree since boot
  uint32_t psramFree = 0;
  uint32_t psramLargest = 0;
};
MemStats memStats();

// Call before WiFi, any TLS and any JsonDocument: mbedTLS + ArduinoJson -> PSRAM. Silent and idempotent: main.cpp
// calls it during static initialisation, right before it constructs the App (Serial is not up yet).
void memBegin();
// setup(): logs where TLS allocations go (a one-allocation self-test through mbedtls_calloc) and the heap figures.
void memLogBoot();
bool memTlsInPsram();   // the self-test put an mbedTLS allocation in PSRAM

// One line: "mem: internal free 182340 largest 110580 min 151204, psram free 16612345 largest 16252928, tls
// psram allocs 123 internal fallbacks 0 failed 0".
void memDescribe(char *out, size_t n);

// Raw PSRAM allocation with an internal-RAM fallback (nullptr only if both are full).
void *psramAlloc(size_t size);

// `new T()` in PSRAM (internal RAM if PSRAM is unavailable). For objects that live for the whole run.
template <class T>
T *psramNew() {
  void *p = psramAlloc(sizeof(T));
  return p ? new (p) T() : nullptr;
}
