#pragma once
// [P15b] Хук mbedtls: великі виділення TLS — у PSRAM (див. config/tls_psram_config.h).
//
// tlsPsramInstall() — ОДИН виклик на початку setup() ДО першого мережевого коду (Wi-Fi, погода, плеєр).
// Механізм: mbedtls_platform_set_calloc_free(). Хук глобальний: діє на всі виділення через mbedtls_calloc /
// mbedtls_free (TLS радіо, HTTPS погоди, крипто Wi-Fi), які йдуть через платформний шар mbedtls.
// Без `String`, без delay(), без блокувань; лічильники — приблизні (без атомарності, лише для логу).
//
// При TLS_PSRAM == 0 функції — порожні заглушки (код і дані у збірку не потрапляють).

#include <stddef.h>
#include <stdint.h>

#include "config/tls_psram_config.h"

#if TLS_PSRAM

// Ставить хук. true — встановлено (або вже було встановлено). Друкує `[TLS] psram hook installed (min=N)`.
bool tlsPsramInstall();

// Лічильники (приблизні): усього викликів calloc, з них — у PSRAM, та фолбеків (основна пам'ять не дала блок).
uint32_t tlsPsramCalls();
uint32_t tlsPsramFallbacks();

// Один рядок `[TLS] psram calls=<n> psram=<n> fallback=<n> ms=<millis>`. Викликається з heap_diag (під RADIO_HEAP_DIAG).
void tlsPsramLogStats();

#else

inline bool tlsPsramInstall() { return true; }
inline uint32_t tlsPsramCalls() { return 0; }
inline uint32_t tlsPsramFallbacks() { return 0; }
inline void tlsPsramLogStats() {}

#endif  // TLS_PSRAM
