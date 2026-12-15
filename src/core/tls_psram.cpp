// [P15b] Хук mbedtls calloc/free: великі виділення -> PSRAM. Див. core/tls_psram.h.
// Проєкт Arduino / pioarduino (IDF 5.5.x), а не «голий» ESP-IDF: перевизначається лише платформний шар mbedtls
// через mbedtls_platform_set_calloc_free(); конфіг збірки й бібліотеки не чіпаються.

#include "core/tls_psram.h"

#if TLS_PSRAM

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <stdint.h>
#include <stdio.h>

namespace {

// Лічильники. `volatile` без ++ / += (C++20 deprecated; і так лише для логу — гонки між задачами допустимі).
volatile uint32_t s_calls = 0;       // усі виклики calloc
volatile uint32_t s_psramCalls = 0;  // виділення, що пішли в PSRAM (первинний вибір або фолбек)
volatile uint32_t s_fallbacks = 0;   // основна пам'ять не дала блок -> спробували іншу
volatile bool s_installed = false;

constexpr uint32_t kCaps8Bit = MALLOC_CAP_8BIT;

void* callocFn(size_t n, size_t size) {
    s_calls = s_calls + 1;
    // Захист від переповнення n * size (calloc має повернути nullptr, а не обернутий розмір).
    if (n != 0 && size > (SIZE_MAX / n)) {
        return nullptr;
    }
    const size_t total = n * size;
    void* p = nullptr;
    if (total >= tls_psram_cfg::kPsramMinBytes) {
        p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | kCaps8Bit);
        if (p != nullptr) {
            s_psramCalls = s_psramCalls + 1;
            return p;
        }
        s_fallbacks = s_fallbacks + 1;
        return heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | kCaps8Bit);
    }
    p = heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | kCaps8Bit);
    if (p != nullptr) {
        return p;
    }
    s_fallbacks = s_fallbacks + 1;
    p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | kCaps8Bit);
    if (p != nullptr) {
        s_psramCalls = s_psramCalls + 1;
    }
    return p;
}

// heap_caps_free звільняє блок з будь-якої купи (internal / PSRAM) і приймає nullptr.
void freeFn(void* ptr) {
    heap_caps_free(ptr);
}

}  // namespace

bool tlsPsramInstall() {
    if (s_installed) {
        return true;
    }
    const int rc = mbedtls_platform_set_calloc_free(callocFn, freeFn);
    if (rc != 0) {
        Serial.printf("[TLS] psram hook install failed rc=%d\n", rc);
        return false;
    }
    s_installed = true;
    Serial.printf("[TLS] psram hook installed (min=%u)\n", static_cast<unsigned>(tls_psram_cfg::kPsramMinBytes));
    return true;
}

uint32_t tlsPsramCalls() {
    return s_calls;
}

uint32_t tlsPsramFallbacks() {
    return s_fallbacks;
}

void tlsPsramLogStats() {
    char line[96];
    snprintf(line, sizeof(line), "[TLS] psram calls=%u psram=%u fallback=%u ms=%lu\n", static_cast<unsigned>(s_calls),
             static_cast<unsigned>(s_psramCalls), static_cast<unsigned>(s_fallbacks),
             static_cast<unsigned long>(millis()));
    Serial.print(line);
}

#endif  // TLS_PSRAM
