// ПК-тест [P16b]. Із кореня проєкту (команда одним рядком):
//   g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I src test/ir_panasonic_test.cpp
//       src/core/ir_panasonic.cpp src/core/ir_repeat_tracker.cpp -o ir_panasonic_test
// Синтетичні кадри з виміряних у P16a таймінгів.
#include <stdint.h>
#include <stdio.h>

#include <vector>

#include "core/ir_panasonic.h"
#include "core/ir_repeat_tracker.h"

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

using ir_panasonic::Frame;
using ir_panasonic::Status;
using ir_repeat::Event;
using Raw = std::vector<uint16_t>;

static uint32_t g_seed = 0x1234ABCDu;
static uint32_t rnd() {  // xorshift32, фіксоване зерно
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed;
}

static uint64_t code(uint8_t cmd) {
    return 0x02ull | (0x20ull << 8) | (0x80ull << 16) | (static_cast<uint64_t>(cmd) << 32) |
           (static_cast<uint64_t>(static_cast<uint8_t>(0x80 ^ cmd)) << 40);
}

static Raw build(uint64_t value, int bits = 48) {
    Raw r = {3500, 1735};
    for (int i = 0; i < bits; ++i) {
        r.push_back(460);
        r.push_back(((value >> i) & 1u) ? 1257 : 420);
    }
    r.push_back(460);
    return r;
}

static Status run(const Raw& r, Frame& f) {
    return ir_panasonic::decode(r.data(), r.size(), f);
}

int main() {
    std::vector<uint8_t> cmds = {0x3D, 0x49, 0x34, 0x35, 0x21, 0x20, 0x52, 0x05, 0x70, 0x71, 0x72, 0x73};
    for (int c = 0x10; c <= 0x19; ++c) cmds.push_back(static_cast<uint8_t>(c));

    Frame f = {};
    for (uint8_t cmd : cmds) {
        CHECK(run(build(code(cmd)), f) == Status::Ok);
        CHECK(f.code48 == code(cmd));
        CHECK(f.cmd == cmd);
        CHECK(f.bytes[0] == 0x02 && f.bytes[1] == 0x20 && f.bytes[2] == 0x80 && f.bytes[3] == 0x00);
        CHECK(f.bytes[5] == (0x80 ^ cmd));
        for (int round = 0; round < 200; ++round) {  // джитер ±15 %
            Raw r = build(code(cmd));
            for (uint16_t& v : r) v = static_cast<uint16_t>(v * (85 + rnd() % 31) / 100);
            CHECK(run(r, f) == Status::Ok);
            CHECK(f.code48 == code(cmd));
        }
    }
    CHECK(code(0x3D) == 0xBD3D00802002ull);

    // Від'ємні
    const Raw good = build(code(0x3D));
    CHECK(good.size() == 99);
    CHECK(run(build(code(0x3D) ^ (1ull << 40)), f) == Status::BadChecksum);
    CHECK(run(build(code(0x3D), 47), f) == Status::BadLength);
    CHECK(run(build(code(0x3D), 49), f) == Status::BadLength);
    CHECK(ir_panasonic::decode(good.data(), 98, f) == Status::BadLength);
    Raw r = good; r[0] = 9000; r[1] = 4500;
    CHECK(run(r, f) == Status::BadLeader);
    r = good; r[1] = 3000;
    CHECK(run(r, f) == Status::BadLeader);
    r = good; r[10] = 900;
    CHECK(run(r, f) == Status::BadMark);
    r = good; r[98] = 100;
    CHECK(run(r, f) == Status::BadMark);
    r = good; r[11] = 3000;
    CHECK(run(r, f) == Status::BadBit);

    Raw nec = {9000, 4500};
    for (int i = 0; i < 32; ++i) { nec.push_back(560); nec.push_back(560); }
    nec.push_back(560);
    CHECK(run(nec, f) == Status::BadLength);
    const Raw rc5 = {889, 889, 1778, 889, 889, 889, 889, 1778, 889, 889, 889};
    CHECK(run(rc5, f) == Status::BadLength);
    CHECK(run({230, 747, 290}, f) == Status::BadLength);
    CHECK(run({}, f) == Status::BadLength);
    CHECK(ir_panasonic::decode(nullptr, 99, f) == Status::BadLength);

    // Невдалий розбір не чіпає out
    f = {}; f.cmd = 0xAA;
    CHECK(run(build(code(0x3D) ^ (1ull << 40)), f) == Status::BadChecksum);
    CHECK(f.cmd == 0xAA);

    // Трекер
    const uint64_t a = code(0x20), b = code(0x21);
    {
        ir_repeat::Tracker t;
        CHECK(t.feed(a, 1000) == Event::Press);
        CHECK(t.feed(a, 1133) == Event::Ignore);
        CHECK(t.feed(b, 1266) == Event::Press);   // інший код
        CHECK(t.feed(b, 1567) == Event::Press);   // пауза 301 мс
        CHECK(t.feed(b, 1867) == Event::Ignore);  // пауза рівно 300 мс
    }
    {
        ir_repeat::Tracker t;
        CHECK(t.feed(a, 1000) == Event::Press);
        CHECK(t.feed(a, 1266) == Event::Ignore);  // один втрачений кадр
        CHECK(t.feed(a, 1586) == Event::Press);   // пауза 320 мс
    }
    for (uint32_t start : {0u, 5000u, 0xFFFFFFFFu - 250u}) {  // останнє — переповнення
        ir_repeat::Tracker t;
        CHECK(t.feed(a, start) == Event::Press);
        for (uint32_t dt = 133; dt <= 2000; dt += 133) {
            CHECK(t.feed(a, start + dt) == (dt < 400 ? Event::Ignore : Event::Repeat));
        }
    }

    // Випадкові масиви
    for (int i = 0; i < 100000; ++i) {
        Raw n(rnd() % 130);
        for (uint16_t& v : n) v = static_cast<uint16_t>(rnd() % ((i & 1) ? 65536 : 2000));
        if ((i % 3) == 0 && n.size() >= 2) { n[0] = 3456; n[1] = 1728; }
        run(n, f);
    }

    printf("OK %d checks\n", g_checks);
    return 0;
}
