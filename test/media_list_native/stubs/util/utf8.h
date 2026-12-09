#pragma once
// Заглушка util/utf8.h media_esp32: Utf8::copySafe — копіювання з обрізанням по межі UTF-8-символу.
#include <stddef.h>
#include <string.h>
namespace Utf8 {
inline void copySafe(char* dst, size_t cap, const char* src) {
  if (cap == 0) return;
  size_t n = strlen(src);
  if (n > cap - 1) {
    n = cap - 1;
    while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) --n;  // не різати посеред символу
  }
  memcpy(dst, src, n);
  dst[n] = 0;
}
}  // namespace Utf8
