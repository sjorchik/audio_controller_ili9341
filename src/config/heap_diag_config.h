#pragma once
// [P15a] Діагностика внутрішньої купи для помилки `SSL - Memory allocation failed` на радіо після ХОЛОДНОГО старту.
// РЕЛІЗ = 0: увесь діагностичний код (core/heap_diag.*, усі виклики HEAP_DIAG*) компілюється геть, жодного впливу
// на RAM / Flash / поведінку. 1 — лише тимчасово на час вимірів (hwcheck_P15a.md).
// Прапорець вмикається вручну в цьому файлі (platformio.ini не чіпаємо).

#include <stddef.h>
#include <stdint.h>

#define RADIO_HEAP_DIAG 0

namespace heap_diag_cfg {
// Один рядок логу формується в буфері на стеку (без heap і без String), тому розмір фіксований.
constexpr size_t kLineBytes = 256;  // [P15a2] було 192: рядки з free_blocks і trial довші
// Тег (разом з параметрами, напр. імʼям входу) обрізається до цього розміру.
constexpr size_t kTagBytes = 64;
// Скільки разів за запуск друкувати докладний знімок `heap_caps_get_info` при невдачі connecttohost
// (обхід купи займає кілька мс; невдач за сеанс буває багато — backoff 1, 2, 4, 8 … с).
constexpr uint8_t kFailInfoMax = 8;

// [P15a2] Пробні виділення розміру TLS-буферів у внутрішній RAM (див. heapDiagTrialAlloc). Розмір 16717 — цифра з памʼяті
// планувальника (два буфери mbedTLS), НЕ виміряна; послідовність виділяється по порядку й звільняється у зворотному.
constexpr size_t kTrialSizes[] = {16717, 16717, 4096, 1024};
constexpr size_t kTrialCount = sizeof(kTrialSizes) / sizeof(kTrialSizes[0]);
}  // namespace heap_diag_cfg
