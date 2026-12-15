// [P15a] Діагностика внутрішньої купи: див. core/heap_diag.h. При RADIO_HEAP_DIAG == 0 файл порожній.

#include "core/heap_diag.h"

#if RADIO_HEAP_DIAG

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "config/defaults.h"
#include "config/settings_config.h"
#include "core/settings.h"
#include "core/tls_psram.h"  // [P15b]

namespace {

// Слово для esp_reset_reason(); невідомі коди друкуються лише числом (див. `(код)` у рядку).
const char* resetReasonName(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_UNKNOWN:   return "UNKNOWN";
        case ESP_RST_POWERON:   return "POWERON";
        case ESP_RST_EXT:       return "EXT";
        case ESP_RST_SW:        return "SW";
        case ESP_RST_PANIC:     return "PANIC";
        case ESP_RST_INT_WDT:   return "INT_WDT";
        case ESP_RST_TASK_WDT:  return "TASK_WDT";
        case ESP_RST_WDT:       return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT:  return "BROWNOUT";
        case ESP_RST_SDIO:      return "SDIO";
        case ESP_RST_USB:       return "USB";
        default:                return "OTHER";
    }
}

// Один рядок -> один Serial.print (без heap: буфер на стеку, ~200 Б).
void emitLine(const char* tag) {
    char line[heap_diag_cfg::kLineBytes];
    snprintf(line, sizeof(line), "[HEAP] %s int_free=%u int_largest=%u int_minfree=%u psram_free=%u ms=%lu\n", tag,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             static_cast<unsigned long>(millis()));
    Serial.print(line);
}

// [P15a2] Той самий знімок, що emitLine, + free_blocks / allocated_blocks із уже зібраного info.
void emitLineBlocks(const char* tag, const multi_heap_info_t& info) {
    char line[heap_diag_cfg::kLineBytes];
    snprintf(line, sizeof(line),
             "[HEAP] %s int_free=%u int_largest=%u int_minfree=%u psram_free=%u free_blocks=%u allocated_blocks=%u ms=%lu\n", tag,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), static_cast<unsigned>(info.free_blocks),
             static_cast<unsigned>(info.allocated_blocks), static_cast<unsigned long>(millis()));
    Serial.print(line);
}

// Дописує printf-фрагмент у буфер без виходу за межі (pos лишається < cap).
void appendf(char* buf, size_t cap, size_t& pos, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
void appendf(char* buf, size_t cap, size_t& pos, const char* fmt, ...) {
    if (pos + 1 >= cap) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf + pos, cap - pos, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    pos += static_cast<size_t>(n);
    if (pos >= cap) {
        pos = cap - 1;
    }
}

// [P15b] Разом із знімками `connected` і `tls_fail` друкуємо лічильники хука TLS у PSRAM (core/tls_psram.*).
// При TLS_PSRAM == 0 tlsPsramLogStats() — порожня заглушка.
void maybeTlsStats(const char* tag) {
    if (tag == nullptr) {
        return;
    }
    if (strncmp(tag, "connected", 9) == 0 || strncmp(tag, "tls_fail", 8) == 0) {
        tlsPsramLogStats();
    }
}

uint8_t s_failInfoCount = 0;  // пише лише задача плеєра (heapDiagFailInfo викликається з connectNow)

}  // namespace

void heapDiagLog(const char* tag) {
    emitLine((tag != nullptr) ? tag : "?");
    maybeTlsStats(tag);  // [P15b]
}

void heapDiagLogf(const char* fmt, ...) {
    char tag[heap_diag_cfg::kTagBytes];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tag, sizeof(tag), (fmt != nullptr) ? fmt : "?", ap);
    va_end(ap);
    emitLine(tag);
    maybeTlsStats(tag);  // [P15b]
}

void heapDiagLogBlocksf(const char* fmt, ...) {
    char tag[heap_diag_cfg::kTagBytes];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tag, sizeof(tag), (fmt != nullptr) ? fmt : "?", ap);
    va_end(ap);
    multi_heap_info_t info;
    memset(&info, 0, sizeof(info));
    heap_caps_get_info(&info, MALLOC_CAP_INTERNAL);  // обхід купи: кілька мс, лише для діагностики
    emitLineBlocks(tag, info);
}

void heapDiagTrialAlloc(const char* tag) {
    void* ptr[heap_diag_cfg::kTrialCount];
    bool ok[heap_diag_cfg::kTrialCount];
    size_t largestAfter[heap_diag_cfg::kTrialCount];
    // Фаза 1: лише виділення й виміри (жодного друку між ними, щоб не чіпати купу).
    for (size_t i = 0; i < heap_diag_cfg::kTrialCount; ++i) {
        ptr[i] = heap_caps_malloc(heap_diag_cfg::kTrialSizes[i], MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        ok[i] = (ptr[i] != nullptr);
        largestAfter[i] = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    }
    // Фаза 2: звільнення у зворотному порядку.
    for (size_t i = heap_diag_cfg::kTrialCount; i > 0; --i) {
        heap_caps_free(ptr[i - 1]);  // nullptr допустимий
    }
    const size_t largestFinal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    // Фаза 3: один рядок.
    char line[heap_diag_cfg::kLineBytes];
    size_t pos = 0;
    appendf(line, sizeof(line), pos, "[HEAP] trial %s", (tag != nullptr) ? tag : "?");
    for (size_t i = 0; i < heap_diag_cfg::kTrialCount; ++i) {
        appendf(line, sizeof(line), pos, " %u=%s(%u)", static_cast<unsigned>(heap_diag_cfg::kTrialSizes[i]),
                ok[i] ? "ok" : "FAIL", static_cast<unsigned>(largestAfter[i]));
    }
    appendf(line, sizeof(line), pos, " largest_after=%u ms=%lu\n", static_cast<unsigned>(largestFinal),
            static_cast<unsigned long>(millis()));
    Serial.print(line);
}

void heapDiagFailInfo(const char* tag) {
    if (s_failInfoCount >= heap_diag_cfg::kFailInfoMax) {
        return;
    }
    s_failInfoCount = static_cast<uint8_t>(s_failInfoCount + 1);
    multi_heap_info_t info;
    memset(&info, 0, sizeof(info));
    heap_caps_get_info(&info, MALLOC_CAP_INTERNAL);  // обхід купи: кілька мс, лише для діагностики
    char line[heap_diag_cfg::kLineBytes];
    snprintf(line, sizeof(line),
             "[HEAP] %s info free_blocks=%u allocated_blocks=%u largest_free_block=%u total_free_bytes=%u ms=%lu\n",
             (tag != nullptr) ? tag : "?", static_cast<unsigned>(info.free_blocks),
             static_cast<unsigned>(info.allocated_blocks), static_cast<unsigned>(info.largest_free_block),
             static_cast<unsigned>(info.total_free_bytes), static_cast<unsigned long>(millis()));
    Serial.print(line);
}

void heapDiagBoot() {
    const esp_reset_reason_t reason = esp_reset_reason();
    // Той самий вибір, що й AppController (lastInput, вимкнений маскою -> радіо), без звернення до його внутрішнього стану.
    const Settings st = SettingsStore::snapshot();
    const uint32_t mask = settings_cfg::normalizeInputMask(st.inputEnabledMask);
    uint8_t input = (st.lastInput < defaults::kInputCount) ? static_cast<uint8_t>(st.lastInput) : 0;
    if (((mask >> input) & 1u) == 0) {
        input = 0;
    }
    char line[heap_diag_cfg::kLineBytes];
    snprintf(line, sizeof(line), "[BOOT] reset_reason=%s(%d) input=%u name=%s\n", resetReasonName(reason),
             static_cast<int>(reason), static_cast<unsigned>(input), defaults::kInputNames[input]);
    Serial.print(line);
}

#endif  // RADIO_HEAP_DIAG
