// ПК-тест [P16c]. Із кореня проєкту (команда одним рядком):
//   g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I src test/ir_map_codec_test.cpp
//       src/core/ir_map_codec.cpp -o ir_map_codec_test
#include <stdio.h>
#include <string.h>

#include "core/ir_map_codec.h"

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

using ir_map::Code;
using ir_map::Entry;
using ir_map::Protocol;

constexpr uint8_t kActions = 37;
constexpr size_t kMax = ir_cfg::kMaxMapEntries;

static uint64_t pan(uint8_t cmd) {
    return 0x02ull | (0x20ull << 8) | (0x80ull << 16) | (static_cast<uint64_t>(cmd) << 32) |
           (static_cast<uint64_t>(static_cast<uint8_t>(0x80 ^ cmd)) << 40);
}

int main() {
    uint8_t buf[ir_map_cfg::kBlobMaxBytes + 8];
    Entry out[kMax];
    uint8_t n = 0;

    // Round-trip обох протоколів
    const Entry two[] = {{0, Code::panasonic(0xBD3D00802002ull)}, {9, Code::rc5(5, 100)}};
    size_t len = ir_map::encode(two, 2, buf, sizeof(buf));
    CHECK(len == 2 + 2 * 8 + 4);
    CHECK(ir_map::decode(buf, len, kActions, out, n) == nullptr && n == 2);
    CHECK(out[0].action == 0 && out[0].code.proto == Protocol::Panasonic);
    CHECK(out[0].code.code48() == 0xBD3D00802002ull);
    CHECK(out[1].action == 9 && out[1].code == Code::rc5(5, 100));

    // Порожня мапа
    CHECK(ir_map::encode(two, 0, buf, sizeof(buf)) == 6);
    CHECK(ir_map::decode(buf, 6, kActions, out, n) == nullptr && n == 0);

    // Повна мапа
    Entry full[kMax];
    for (size_t i = 0; i < kMax; ++i) {
        full[i] = {static_cast<uint8_t>(i % kActions), (i & 1) ? Code::rc5(1, static_cast<uint8_t>(i))
                                                              : Code::panasonic(pan(static_cast<uint8_t>(i)))};
    }
    len = ir_map::encode(full, kMax, buf, sizeof(buf));
    CHECK(len == ir_map_cfg::kBlobMaxBytes);
    CHECK(ir_map::decode(buf, len, kActions, out, n) == nullptr && n == kMax);
    for (size_t i = 0; i < kMax; ++i) CHECK(out[i].action == full[i].action && out[i].code == full[i].code);
    CHECK(ir_map::encode(full, kMax + 1, buf, sizeof(buf)) == 0);
    CHECK(ir_map::encode(full, kMax, buf, len - 1) == 0);

    // Обрізаний і пошкоджений blob: помилка, out не змінюється
    len = ir_map::encode(two, 2, buf, sizeof(buf));
    n = 77;
    for (size_t cut = 0; cut < len; ++cut) CHECK(ir_map::decode(buf, cut, kActions, out, n) != nullptr);
    for (size_t i = 0; i < len; ++i) {
        buf[i] ^= 0x10;
        CHECK(ir_map::decode(buf, len, kActions, out, n) != nullptr);
        buf[i] ^= 0x10;
    }
    CHECK(n == 77);

    // Blob старої версії (1: записи action, addr, cmd) -> відхиляється
    const uint8_t v1[] = {1, 1, 0, 5, 16, 0x11, 0x22, 0x33, 0x44};
    CHECK(strcmp(ir_map::decode(v1, sizeof(v1), kActions, out, n), "format version mismatch") == 0);

    // Недопустимі записи з правильною CRC
    const Entry dup[] = {{0, Code::rc5(1, 2)}, {1, Code::rc5(1, 2)}};
    len = ir_map::encode(dup, 2, buf, sizeof(buf));
    CHECK(strcmp(ir_map::decode(buf, len, kActions, out, n), "duplicate code") == 0);
    const Entry badAction[] = {{kActions, Code::rc5(1, 2)}};
    len = ir_map::encode(badAction, 1, buf, sizeof(buf));
    CHECK(ir_map::decode(buf, len, kActions, out, n) != nullptr);
    const Entry badSum[] = {{0, Code::panasonic(0xBE3D00802002ull)}};
    len = ir_map::encode(badSum, 1, buf, sizeof(buf));
    CHECK(ir_map::decode(buf, len, kActions, out, n) != nullptr);

    // Однакові байти, різні протоколи — не конфлікт
    Code p = Code::rc5(2, 32);
    p.proto = Protocol::Panasonic;
    const Entry one[] = {{0, Code::rc5(2, 32)}};
    CHECK(ir_map::findCode(one, 1, p) == -1);
    CHECK(ir_map::findCode(one, 1, Code::rc5(2, 32)) == 0);

    // Текст
    CHECK(strcmp(ir_map::formatPanasonic(Code::panasonic(0xBD3D00802002ull)).s, "0xBD3D00802002") == 0);
    Code c = {};
    CHECK(ir_map::parsePanasonic("0xbd3d00802002", c) && c.code48() == 0xBD3D00802002ull);
    CHECK(!ir_map::parsePanasonic("0xBE3D00802002", c));
    CHECK(!ir_map::parsePanasonic("BD3D00802002", c));
    CHECK(!ir_map::parsePanasonic("0xBD3D0080200", c));
    CHECK(!ir_map::parsePanasonic("0xBD3D0080200G", c));
    CHECK(!ir_map::parsePanasonic(nullptr, c));
    CHECK(strcmp(ir_map::describe(Code::rc5(0, 16)).s, "addr=0 cmd=16") == 0);
    CHECK(strcmp(ir_map::describe(Code::panasonic(0xBD3D00802002ull)).s, "pan=0xBD3D00802002") == 0);

    printf("OK %d checks\n", g_checks);
    return 0;
}
