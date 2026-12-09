#pragma once
// Заглушка proto/frame.h media_esp32: XOR-сума BODY (розд. 2 контракту).
#include <stddef.h>
#include <stdint.h>
namespace proto {
inline uint8_t xorSum(const char* d, size_t n) {
  uint8_t x = 0;
  for (size_t i = 0; i < n; ++i) x ^= (uint8_t)d[i];
  return x;
}
}  // namespace proto
