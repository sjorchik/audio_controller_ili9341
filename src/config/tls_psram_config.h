#pragma once
// [P15b] Великі виділення mbedtls у PSRAM (виправлення `-32512 SSL - Memory allocation failed` на радіо).
// TLS_PSRAM = 1: core/tls_psram.* ставить глобальний хук calloc/free для mbedtls; виділення від kPsramMinBytes
// йдуть у PSRAM, дрібні лишаються у внутрішній RAM. 0 — увесь код компілюється геть, поведінка як до P15b.
// Прапорець вмикається вручну в цьому файлі (features.h і platformio.ini не чіпаємо).

#include <stddef.h>
#include <stdint.h>

#define TLS_PSRAM 1

namespace tls_psram_cfg {
// Виділення розміром (n * size) >= цього порога йдуть у PSRAM (TLS-буфери запису/читання ≈ 16717 Б кожен).
// Менші — у внутрішню RAM (контексти шифрів, дрібні структури), щоб не втрачати швидкість і DMA-сумісність.
constexpr size_t kPsramMinBytes = 4096;
}  // namespace tls_psram_cfg
