#pragma once

// [P16c] Чисте ядро мапи IR-кодів: код із протоколом, пошук, blob для NVS.
// Без Arduino / FreeRTOS / NVS — компілюється на ПК (test/ir_map_codec_test.cpp).

#include <stddef.h>
#include <stdint.h>

#include "config/ir_map_config.h"

namespace ir_map {

// Значення зберігаються в NVS: не перенумеровувати.
enum class Protocol : uint8_t {
    Rc5 = 0,        // RC5 / RC5X
    Panasonic = 1,  // Kaseikyo 48 біт
};

// Код кнопки. Лише uint8_t — без вирівнювання (sizeof == 7).
struct Code {
    Protocol proto;
    uint8_t data[ir_map_cfg::kCodeBytes];  // RC5: addr, cmd, 0…; Panasonic: байти code48 (LSB першим)

    static Code rc5(uint8_t addr, uint8_t cmd);
    static Code panasonic(uint64_t code48);

    uint8_t addr() const { return data[0]; }  // лише RC5
    uint8_t cmd() const { return data[1]; }   // лише RC5
    uint64_t code48() const;                  // лише Panasonic

    bool operator==(const Code& other) const;  // протокол і всі байти
};

struct Entry {
    uint8_t action;
    Code code;
};
static_assert(sizeof(Entry) == ir_map_cfg::kEntryBytes, "Entry must stay packed");

// Індекс запису з таким кодом або -1.
int findCode(const Entry* entries, size_t count, const Code& code);

// Допустимі значення коду (діапазони RC5; контрольна сума Kaseikyo).
bool isValid(const Code& code);

// blob = [version][count][count × (action, proto, code[6])][crc32 LE].
// Повертає довжину; 0 — забагато записів або замалий буфер.
size_t encode(const Entry* entries, size_t count, uint8_t* buf, size_t capacity);

// Повертає nullptr при успіху, інакше причину; out і count тоді не змінюються.
// out має вміщати ir_cfg::kMaxMapEntries записів.
const char* decode(const uint8_t* buf, size_t len, uint8_t actionCount, Entry* out, uint8_t& count);

// --- Текст ---

constexpr size_t kPanasonicTextSize = 2 + 2 * ir_map_cfg::kCodeBytes + 1;  // "0xBD3D00802002"

struct Text {
    char s[24];
};

// "0x" + 12 hex-цифр, старший байт (контрольна сума) першим.
Text formatPanasonic(const Code& code);

// Приймає рівно "0x" + 12 hex-цифр (регістр довільний) із правильною сумою.
bool parsePanasonic(const char* text, Code& out);

// Для Serial-логу: "addr=0 cmd=16" або "pan=0xBD3D00802002".
Text describe(const Code& code);

}  // namespace ir_map
