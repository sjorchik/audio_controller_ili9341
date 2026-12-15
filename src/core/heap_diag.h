#pragma once
// [P15a] Діагностика внутрішньої купи (лише вимірювання, поведінка пристрою не змінюється).
// Макроси HEAP_DIAG* при RADIO_HEAP_DIAG == 0 розкриваються в порожній оператор: аргументи НЕ обчислюються,
// код і дані не потрапляють у збірку (heap_diag.cpp теж порожній).
//
// Формат рядка (один виклик = один рядок, друкується одним Serial.print, тож рядки різних задач не змішуються):
//   [HEAP] <tag> int_free=<B> int_largest=<B> int_minfree=<B> psram_free=<B> ms=<millis>
// Без `String`, без malloc, без блокувань і delay().

#include "config/heap_diag_config.h"

#if RADIO_HEAP_DIAG

// Один рядок знімка купи з готовим тегом.
void heapDiagLog(const char* tag);

// Те саме, але тег формується за printf-форматом (імʼя входу, лічильники). Тег обрізається до heap_diag_cfg::kTagBytes.
void heapDiagLogf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// [P15a2] Те саме, що heapDiagLogf, але рядок має ще free_blocks / allocated_blocks (heap_caps_get_info: обхід купи,
// кілька мс). Для before_connect на КОЖНІЙ спробі.
void heapDiagLogBlocksf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// [P15a2] Пробні виділення розмірів heap_diag_cfg::kTrialSizes (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) і негайне
// звільнення всіх у зворотному порядку. Один рядок:
//   [HEAP] trial <tag> <N>=ok|FAIL(<int_largest після цього виділення>) ... largest_after=<після звільнення> ms=<millis>
void heapDiagTrialAlloc(const char* tag);

// Докладний знімок внутрішньої купи (heap_caps_get_info: free_blocks, allocated_blocks, largest_free_block,
// total_free_bytes) одним рядком. Лише перші heap_diag_cfg::kFailInfoMax викликів за запуск.
void heapDiagFailInfo(const char* tag);

// `[BOOT] reset_reason=<слово>(<код>) input=<n> name=<імʼя>`: причина скидання й вхід, який буде відновлено
// (за збереженим lastInput і маскою входів; після холодного старту пристрій спершу стоїть у standby).
void heapDiagBoot();

#define HEAP_DIAG(tag) heapDiagLog(tag)
#define HEAP_DIAGF(...) heapDiagLogf(__VA_ARGS__)
#define HEAP_DIAGF_BLOCKS(...) heapDiagLogBlocksf(__VA_ARGS__)
#define HEAP_DIAG_TRIAL(tag) heapDiagTrialAlloc(tag)
#define HEAP_DIAG_FAIL_INFO(tag) heapDiagFailInfo(tag)
#define HEAP_DIAG_BOOT() heapDiagBoot()

#else

#define HEAP_DIAG(tag) \
    do {               \
    } while (0)
#define HEAP_DIAGF(...) \
    do {                \
    } while (0)
#define HEAP_DIAGF_BLOCKS(...) \
    do {                       \
    } while (0)
#define HEAP_DIAG_TRIAL(tag) \
    do {                     \
    } while (0)
#define HEAP_DIAG_FAIL_INFO(tag) \
    do {                         \
    } while (0)
#define HEAP_DIAG_BOOT() \
    do {                 \
    } while (0)

#endif  // RADIO_HEAP_DIAG
