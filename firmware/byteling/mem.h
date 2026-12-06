// Big buffers: PSRAM on boards that have it (the S3), internal RAM otherwise (the C6).
#pragma once
#include <esp_heap_caps.h>
#include <stddef.h>

inline void* bigAlloc(size_t n) {
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
  return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}
