// ПК-тест [P16a]. Із кореня проєкту:
//   g++ -std=c++17 -Wall -Wextra -I src test/ir_raw_guess_test.cpp src/core/ir_raw_guess.cpp -o ir_raw_guess_test
// Синтетичні кадри за відомими специфікаціями (NEC, Samsung, Panasonic, Sony SIRC, RC5, RC6).
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <utility>
#include <vector>

#include "core/ir_raw_guess.h"

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

using ir_raw::Guess;
using ir_raw::Proto;
using Frame = std::vector<uint32_t>;

// Масштаб у відсотках (100 = без змін) для імітації «плаваючих» тривалостей VS1838B.
static Frame scaled(const Frame& f, int pct) {
    Frame r;
    for (uint32_t v : f) r.push_back(static_cast<uint32_t>(static_cast<uint64_t>(v) * pct / 100));
    return r;
}

// Pulse-distance: лідер + bits × (mark, space) + стоп-mark. Біти LSB першим.
static Frame pulseDistance(uint32_t lm, uint32_t ls, uint32_t bm, uint32_t s0, uint32_t s1, uint64_t value, int bits) {
    Frame f = {lm, ls};
    for (int i = 0; i < bits; ++i) {
        f.push_back(bm);
        f.push_back(((value >> i) & 1u) ? s1 : s0);
    }
    f.push_back(bm);
    return f;
}

static Frame nec(uint8_t addr, uint8_t cmd) {
    const uint64_t v = static_cast<uint64_t>(addr) | (static_cast<uint64_t>(static_cast<uint8_t>(~addr)) << 8) |
                       (static_cast<uint64_t>(cmd) << 16) | (static_cast<uint64_t>(static_cast<uint8_t>(~cmd)) << 24);
    return pulseDistance(9000, 4500, 560, 560, 1690, v, 32);
}

// Sony SIRC: старт 2400/600, біт: mark 600 / 1200, space 600; остання пауза відсутня.
static Frame sirc(uint32_t value, int bits) {
    Frame f = {2400, 600};
    for (int i = 0; i < bits; ++i) {
        f.push_back(((value >> i) & 1u) ? 1200 : 600);
        if (i + 1 < bits) f.push_back(600);
    }
    return f;
}

// Склеює півбіти (рівень, кількість одиниць) у інтервали; зайву паузу в кінці прибирає.
static Frame fromUnits(const std::vector<std::pair<bool, int>>& units, uint32_t unitUs) {
    std::vector<std::pair<bool, int>> runs;
    for (const auto& u : units) {
        if (!runs.empty() && runs.back().first == u.first) {
            runs.back().second += u.second;
        } else {
            runs.push_back(u);
        }
    }
    if (!runs.empty() && !runs.front().first) runs.erase(runs.begin());  // перший space = спокій
    if (!runs.empty() && !runs.back().first) runs.pop_back();           // останній space = спокій
    Frame f;
    for (const auto& r : runs) f.push_back(static_cast<uint32_t>(r.second) * unitUs);
    return f;
}

// RC5: 14 біт (S1 S2 T A4..A0 C5..C0), 1 = space,mark; 0 = mark,space.
static Frame rc5(uint16_t bits14) {
    std::vector<std::pair<bool, int>> u;
    for (int i = 13; i >= 0; --i) {
        const bool one = (bits14 >> i) & 1u;
        u.push_back({!one, 1});
        u.push_back({one, 1});
    }
    return fromUnits(u, 889);
}

// RC6 режим 0: лідер (mark 6, space 2 одиниці) + старт 1 + режим 000 + T (подвійний) + 16 біт; 1 = mark,space.
static Frame rc6(uint16_t payload16, bool toggle) {
    std::vector<std::pair<bool, int>> u;
    u.push_back({true, 6});
    u.push_back({false, 2});
    auto bit = [&](bool one, int w) {
        u.push_back({one, w});
        u.push_back({!one, w});
    };
    bit(true, 1);
    bit(false, 1);
    bit(false, 1);
    bit(false, 1);
    bit(toggle, 2);
    for (int i = 15; i >= 0; --i) bit((payload16 >> i) & 1u, 1);
    return fromUnits(u, 444);
}

static Guess g(const Frame& f) { return ir_raw::guess(f.data(), f.size()); }

int main() {
    // --- NEC: канонічний кадр ---
    {
        const Frame f = nec(0x00, 0x45);
        CHECK(f.size() == 67);
        const Guess r = g(f);
        CHECK(r.proto == Proto::Nec);
        CHECK(r.leaderMarkUs == 9000 && r.leaderSpaceUs == 4500);
        CHECK(r.bits == 32);
        CHECK(r.bit0Us == 560 && r.bit1Us == 1690 && r.bitConstUs == 560);
        CHECK(r.hasData && r.data == 0xBA45FF00ull);

        char line[160];
        ir_raw::formatGuess(line, sizeof(line), r);
        CHECK(strcmp(line, "[IRRAW] guess=NEC leader=9000/4500 bits=32 bit0=560 bit1=1690 bitC=560 data=0xBA45FF00") == 0);
    }
    // Усі 256 команд з різними адресами — завжди NEC, дані збігаються.
    for (int a = 0; a < 256; a += 17) {
        for (int c = 0; c < 256; c += 5) {
            const Guess r = g(nec(static_cast<uint8_t>(a), static_cast<uint8_t>(c)));
            CHECK(r.proto == Proto::Nec);
            CHECK((r.data & 0xFF) == static_cast<uint64_t>(a));
            CHECK(((r.data >> 16) & 0xFF) == static_cast<uint64_t>(c));
        }
    }
    // Розкид тривалостей: ±20 % — ще NEC; ×1.4 / ×0.6 — не NEC.
    CHECK(g(scaled(nec(0x12, 0x34), 120)).proto == Proto::Nec);
    CHECK(g(scaled(nec(0x12, 0x34), 80)).proto == Proto::Nec);
    CHECK(g(scaled(nec(0x12, 0x34), 140)).proto == Proto::Unknown);
    CHECK(g(scaled(nec(0x12, 0x34), 60)).proto == Proto::Unknown);

    // --- NEC-ext: 16-бітна адреса (друга половина не доповнює першу), команда з доповненням ---
    {
        const uint64_t v = 0x1234ull | (0x45ull << 16) | (static_cast<uint64_t>(static_cast<uint8_t>(~0x45)) << 24);
        const Guess r = g(pulseDistance(9000, 4500, 560, 560, 1690, v, 32));
        CHECK(r.proto == Proto::NecExt);
        CHECK(r.data == v);
    }
    // NEC-ext: команда без доповнення.
    {
        const Guess r = g(pulseDistance(9000, 4500, 560, 560, 1690, 0x11223344ull, 32));
        CHECK(r.proto == Proto::NecExt);
    }
    // 31 і 33 біти — не NEC.
    CHECK(g(pulseDistance(9000, 4500, 560, 560, 1690, 0x1ull, 31)).proto == Proto::Unknown);
    CHECK(g(pulseDistance(9000, 4500, 560, 560, 1690, 0x1ull, 33)).proto == Proto::Unknown);

    // --- NEC repeat: 9000 / 2250 / 560 ---
    {
        const Frame f = {9000, 2250, 560};
        const Guess r = g(f);
        CHECK(r.proto == Proto::NecRepeat);
        CHECK(r.leaderMarkUs == 9000 && r.leaderSpaceUs == 2250);
        CHECK(g(scaled(f, 115)).proto == Proto::NecRepeat);
    }

    // --- Samsung: лідер 4500 / 4500 ---
    {
        const uint64_t v = 0x07ull | (0x07ull << 8) | (0x02ull << 16) | (static_cast<uint64_t>(static_cast<uint8_t>(~0x02)) << 24);
        const Guess r = g(pulseDistance(4500, 4500, 560, 560, 1690, v, 32));
        CHECK(r.proto == Proto::Samsung);
        CHECK(r.bits == 32 && r.data == v);
        CHECK(r.leaderMarkUs == 4500 && r.leaderSpaceUs == 4500);
    }

    // --- Panasonic (Kaseikyo): 3456 / 1728, одиниця 432, 48 біт ---
    {
        const uint64_t v = 0x002020E0A0B1ull;
        const Frame f = pulseDistance(3456, 1728, 432, 432, 1296, v, 48);
        CHECK(f.size() == 99);
        const Guess r = g(f);
        CHECK(r.proto == Proto::Panasonic);
        CHECK(r.bits == 48);
        CHECK(r.bit0Us == 432 && r.bit1Us == 1296 && r.bitConstUs == 432);
        CHECK(r.data == v);
        char line[160];
        ir_raw::formatGuess(line, sizeof(line), r);
        CHECK(strstr(line, "data=0x2020E0A0B1") != nullptr);  // hi = 0x20 -> "0x20" + "20E0A0B1"
    }

    // --- Sony SIRC 12 / 15 / 20 ---
    {
        const Frame f12 = sirc(0x815, 12);
        CHECK(f12.size() == 25);
        const Guess r12 = g(f12);
        CHECK(r12.proto == Proto::Sirc12 && r12.bits == 12 && r12.data == 0x815);
        CHECK(r12.bit0Us == 600 && r12.bit1Us == 1200 && r12.bitConstUs == 600);

        const Guess r15 = g(sirc(0x1ABC, 15));
        CHECK(r15.proto == Proto::Sirc15 && r15.bits == 15 && r15.data == 0x1ABC);

        const Guess r20 = g(sirc(0x5A5A5, 20));
        CHECK(r20.proto == Proto::Sirc20 && r20.bits == 20 && r20.data == 0x5A5A5);

        // Усі біти = 1 (найдовший кадр) і всі = 0.
        CHECK(g(sirc(0xFFF, 12)).proto == Proto::Sirc12);
        CHECK(g(sirc(0x000, 12)).proto == Proto::Sirc12);
        // Розкид ±20 %.
        CHECK(g(scaled(f12, 120)).proto == Proto::Sirc12);
        CHECK(g(scaled(f12, 80)).proto == Proto::Sirc12);
        // 13 біт — не SIRC.
        CHECK(g(sirc(0x1, 13)).proto == Proto::Unknown);
    }

    // --- RC5 (регресія): різні коди, toggle 0 / 1 ---
    {
        // S1=1 S2=1 T=0 A=0b00101 C=0b010110   ->   11 0 00101 010110
        const uint16_t a = (1u << 13) | (1u << 12) | (0u << 11) | (0x05u << 6) | 0x16u;
        const uint16_t b = (1u << 13) | (1u << 12) | (1u << 11) | (0x1Fu << 6) | 0x3Fu;  // кінець бітом 1
        const uint16_t c = (1u << 13) | (1u << 12) | (0u << 11) | (0x00u << 6) | 0x00u;  // кінець бітом 0
        for (uint16_t code : {a, b, c}) {
            const Frame f = rc5(code);
            const Guess r = g(f);
            CHECK(r.proto == Proto::Rc5);
            CHECK(r.bits == 14);
            CHECK(r.leaderMarkUs == 0 && r.leaderSpaceUs == 0);
            // Кадр з самих «1» не має довгих інтервалів: тоді середнє = 0.
            CHECK(r.bit0Us == 0 || (r.bit0Us >= 880 && r.bit0Us <= 900));
            CHECK(r.bit1Us == 0 || (r.bit1Us >= 1770 && r.bit1Us <= 1790));
            CHECK(r.bit0Us != 0 || r.bit1Us != 0);
            CHECK(g(scaled(f, 115)).proto == Proto::Rc5);
        }
        // Усі коди з 6-бітною командою.
        for (int cmd = 0; cmd < 64; ++cmd) {
            const uint16_t code = static_cast<uint16_t>((1u << 13) | (1u << 12) | ((cmd & 1) << 11) | (0x05u << 6) | cmd);
            CHECK(g(rc5(code)).proto == Proto::Rc5);
        }
    }

    // --- RC6 режим 0 ---
    {
        const Frame f = rc6(0x1234, false);
        const Guess r = g(f);
        CHECK(r.proto == Proto::Rc6);
        CHECK(r.leaderMarkUs >= 2600 && r.leaderMarkUs <= 2700);
        CHECK(r.leaderSpaceUs >= 850 && r.leaderSpaceUs <= 920);
        CHECK(r.bits >= 20 && r.bits <= 22);
        CHECK(g(rc6(0xFFFF, true)).proto == Proto::Rc6);
        CHECK(g(rc6(0x0000, false)).proto == Proto::Rc6);
        CHECK(g(scaled(f, 110)).proto == Proto::Rc6);
    }

    // --- Невідомий протокол: лише вимірювання (JVC-подібний: 8400 / 4200, 16 біт, 525 / 525|1575) ---
    {
        const Frame f = pulseDistance(8400, 4200, 525, 525, 1575, 0xA5C3, 16);
        const Guess r = g(f);
        CHECK(r.proto == Proto::Unknown);
        CHECK(r.leaderMarkUs == 8400 && r.leaderSpaceUs == 4200);
        CHECK(r.bits == 16);
        CHECK(r.bit0Us == 525 && r.bit1Us == 1575 && r.bitConstUs == 525);
        CHECK(!r.hasData);
        char line[160];
        ir_raw::formatGuess(line, sizeof(line), r);
        CHECK(strcmp(line, "[IRRAW] guess=unknown leader=8400/4200 bits=16 bit0=525 bit1=1575 bitC=525") == 0);
    }
    // Без лідера: лише діапазон інтервалів.
    {
        const Frame f = {300, 300, 900, 300, 300, 900, 300};
        const Guess r = g(f);
        CHECK(r.proto == Proto::Unknown);
        CHECK(r.leaderMarkUs == 0 && r.bit0Us == 300 && r.bit1Us == 900);
    }

    // --- Крайні випадки: порожньо, 1 / 2 інтервали, нульові тривалості, nullptr ---
    {
        CHECK(ir_raw::guess(nullptr, 0).proto == Proto::Unknown);
        CHECK(ir_raw::guess(nullptr, 5).proto == Proto::Unknown);
        const Frame one = {9000};
        CHECK(g(one).proto == Proto::Unknown);
        const Frame two = {9000, 4500};
        CHECK(g(two).proto == Proto::Unknown);
        const Frame zeros(67, 0);
        CHECK(g(zeros).proto == Proto::Unknown);
        const Frame huge(100, 4000000000u);
        CHECK(g(huge).proto == Proto::Unknown);
        // Обірваний NEC (40 інтервалів).
        Frame cut = nec(1, 2);
        cut.resize(40);
        CHECK(g(cut).proto == Proto::Unknown);
    }

    // --- formatFrame ---
    {
        char line[128];
        const Frame f = {9000, 2250, 560};
        size_t n = ir_raw::formatFrame(line, sizeof(line), f.data(), f.size(), 39500, false);
        CHECK(strcmp(line, "[IRRAW] n=3 idle=39500 M9000,S2250,M560") == 0);
        CHECK(n == strlen(line));

        ir_raw::formatFrame(line, sizeof(line), f.data(), f.size(), -1, false);
        CHECK(strcmp(line, "[IRRAW] n=3 idle=na M9000,S2250,M560") == 0);

        ir_raw::formatFrame(line, sizeof(line), f.data(), f.size(), 100, true);
        CHECK(strcmp(line, "[IRRAW] n=3 idle=100 M9000,S2250,M560 TRUNC") == 0);

        // Малий буфер: не виходить за межі, завершено нулем, закінчується "...".
        char small[24];
        memset(small, 'X', sizeof(small));
        n = ir_raw::formatFrame(small, sizeof(small), f.data(), f.size(), 39500, false);
        CHECK(n < sizeof(small));
        CHECK(small[n] == '\0');
        CHECK(n >= 3 && strcmp(small + n - 3, "...") == 0);

        // Буфер на 1 байт і 0 байтів.
        char one[1] = {'X'};
        CHECK(ir_raw::formatFrame(one, 1, f.data(), f.size(), 1, false) == 0 && one[0] == '\0');
        CHECK(ir_raw::formatFrame(one, 0, f.data(), f.size(), 1, false) == 0);

        // Повний кадр на 128 пар вміщується в буфер із конфігу.
        Frame big;
        for (int i = 0; i < 256; ++i) big.push_back(12000 - 1);
        static char bigLine[2048];
        n = ir_raw::formatFrame(bigLine, sizeof(bigLine), big.data(), big.size(), 4000000000LL, true);
        CHECK(n < sizeof(bigLine) && bigLine[n] == '\0');
        CHECK(strstr(bigLine, " TRUNC") != nullptr);
        CHECK(strstr(bigLine, "idle=4000000000 ") != nullptr);
        CHECK(strstr(bigLine, "...") == nullptr);
    }

    // --- formatGuess: малий буфер ---
    {
        char small[16];
        const Guess r = g(nec(0x00, 0x45));
        const size_t n = ir_raw::formatGuess(small, sizeof(small), r);
        CHECK(n < sizeof(small) && small[n] == '\0');
        CHECK(ir_raw::formatGuess(small, 0, r) == 0);
    }

    // --- similarFrames ---
    {
        const Frame a = nec(0x00, 0x45);
        CHECK(ir_raw::similarFrames(a.data(), a.size(), a.data(), a.size()));
        const Frame b = scaled(a, 115);
        CHECK(ir_raw::similarFrames(a.data(), a.size(), b.data(), b.size()));
        const Frame c = nec(0x00, 0x46);  // інша команда: інші пари space
        CHECK(!ir_raw::similarFrames(a.data(), a.size(), c.data(), c.size()));
        const Frame d = {9000, 2250, 560};
        CHECK(!ir_raw::similarFrames(a.data(), a.size(), d.data(), d.size()));
        CHECK(ir_raw::similarFrames(d.data(), d.size(), d.data(), d.size()));
        CHECK(!ir_raw::similarFrames(nullptr, 0, nullptr, 0));
        const Frame r1 = rc5((1u << 13) | (1u << 12) | (0x05u << 6) | 0x16u);
        const Frame r2 = rc5((1u << 13) | (1u << 12) | (1u << 11) | (0x05u << 6) | 0x16u);  // toggle змінився
        CHECK(ir_raw::similarFrames(r1.data(), r1.size(), r1.data(), r1.size()));
        CHECK(!ir_raw::similarFrames(r1.data(), r1.size(), r2.data(), r2.size()));
    }

    // --- protoName ---
    CHECK(strcmp(ir_raw::protoName(Proto::Nec), "NEC") == 0);
    CHECK(strcmp(ir_raw::protoName(Proto::NecExt), "NEC-ext") == 0);
    CHECK(strcmp(ir_raw::protoName(Proto::Unknown), "unknown") == 0);

    printf("OK: %d checks\n", g_checks);
    return 0;
}
