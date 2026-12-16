#pragma once

// [P16c] Формат мапи IR-кодів у NVS (blob).
// ir_config.h не змінюється: його kMapFormatVersion (1, лише RC5) більше не використовується.
// Namespace, ключ і місткість мапи — як і раніше з config/ir_config.h.

#include <stddef.h>
#include <stdint.h>

#include "config/ir_config.h"

namespace ir_map_cfg {

// Версія формату (перший байт blob). Blob іншої версії вважається відсутнім, міграції немає.
constexpr uint8_t kFormatVersion = 2;

// Байтів коду в записі (Panasonic: 48 біт; RC5: addr, cmd і нулі).
constexpr size_t kCodeBytes   = 6;
// action, protocol, code[kCodeBytes]
constexpr size_t kEntryBytes  = 2 + kCodeBytes;
constexpr size_t kHeaderBytes = 2;  // version, count
constexpr size_t kCrcBytes    = 4;
constexpr size_t kBlobMaxBytes = kHeaderBytes + ir_cfg::kMaxMapEntries * kEntryBytes + kCrcBytes;

// Найдовший запис у JSON-експорті (з комою) — для перевірки ліміту тіла імпорту.
// {"action":"BALANCE_DOWN","proto":"panasonic","code":"0x0123456789AB"},
constexpr size_t kJsonEntryMaxBytes  = 72;
constexpr size_t kJsonExportMaxBytes = 2 + ir_cfg::kMaxMapEntries * kJsonEntryMaxBytes;

// Ліміт одного blob у NVS значно більший; межа 1984 Б — консервативний запас (одна сторінка NVS).
static_assert(kBlobMaxBytes <= 1984, "IR map blob too large for NVS");

}  // namespace ir_map_cfg
