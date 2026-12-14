#include "memory.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <mbedtls/platform.h>
#include <stdio.h>
#include <stdlib.h>

#include <atomic>

#include "core/json_alloc.h"

static constexpr uint32_t CAP_INTERNAL = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
static constexpr uint32_t CAP_PSRAM = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

static bool installed = false;
static bool tlsPsram = false;
static std::atomic<uint32_t> tlsPsramAllocs{0}, tlsInternalAllocs{0}, tlsFailedAllocs{0};

// ---------------------------------------------------------------- mbedTLS
// Same as the IDF's esp_mbedtls_mem_calloc with CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC, plus an internal-RAM fallback and
// counters. Every allocation goes to PSRAM (also the small bignum ones), so a handshake no longer churns or
// fragments the internal heap at all. Runs on the fetch / OTA / WiFi tasks only (never an ISR).
static void *tlsCalloc(size_t n, size_t size) {
  void *p = heap_caps_calloc(n, size, CAP_PSRAM);
  if (p) {
    tlsPsramAllocs++;
    return p;
  }
  p = heap_caps_calloc(n, size, CAP_INTERNAL);
  if (p) tlsInternalAllocs++;
  else tlsFailedAllocs++;
  return p;
}

// heap_caps_free takes any heap's pointer (also blocks mbedTLS got before the hook, from the IDF's allocator).
static void tlsFree(void *p) { heap_caps_free(p); }

// ---------------------------------------------------------------- ArduinoJson
namespace {
class PsramJsonAllocator : public ArduinoJson::Allocator {
 public:
  void *allocate(size_t size) override {
    void *p = heap_caps_malloc(size, CAP_PSRAM);
    return p ? p : malloc(size);
  }
  void deallocate(void *p) override { heap_caps_free(p); }
  void *reallocate(void *p, size_t size) override {
    void *q = heap_caps_realloc(p, size, CAP_PSRAM);   // moves an internal fallback block to PSRAM if it can
    return q ? q : realloc(p, size);
  }
};
}   // namespace

// ---------------------------------------------------------------- public
void *psramAlloc(size_t size) {
  void *p = heap_caps_calloc(1, size, CAP_PSRAM);   // zeroed, like the static storage it replaces
  return p ? p : calloc(1, size);
}

void memBegin() {
  if (installed) return;
  installed = true;
  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0) return;   // no PSRAM: keep the IDF defaults
  mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
  static PsramJsonAllocator json;
  setJsonAllocator(&json);
}

bool memTlsInPsram() { return tlsPsram; }

void memLogBoot() {
  memBegin();
  void *p = mbedtls_calloc(1, 64);   // through mbedTLS's own entry point: proves the hook is what it calls
  tlsPsram = p && esp_ptr_external_ram(p);
  mbedtls_free(p);
  if (tlsPsram) Serial.println("memory: mbedTLS and JSON allocations go to PSRAM (internal RAM kept for WiFi / lwIP)");
  else Serial.println("memory: WARNING mbedTLS allocations are NOT in PSRAM (no PSRAM?); TLS uses internal RAM");
  char buf[200];
  memDescribe(buf, sizeof buf);
  Serial.println(buf);
}

MemStats memStats() {
  MemStats m;
  m.internalFree = heap_caps_get_free_size(CAP_INTERNAL);
  m.internalLargest = heap_caps_get_largest_free_block(CAP_INTERNAL);
  m.internalMin = heap_caps_get_minimum_free_size(CAP_INTERNAL);
  m.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  m.psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  return m;
}

void memDescribe(char *out, size_t n) {
  const MemStats m = memStats();
  snprintf(out, n,
           "mem: internal free %u largest %u min %u, psram free %u largest %u, tls allocs psram %u internal %u failed %u",
           (unsigned)m.internalFree, (unsigned)m.internalLargest, (unsigned)m.internalMin, (unsigned)m.psramFree,
           (unsigned)m.psramLargest, (unsigned)tlsPsramAllocs.load(), (unsigned)tlsInternalAllocs.load(),
           (unsigned)tlsFailedAllocs.load());
}
