#include "core/ir_raw_guess.h"

#include <stdio.h>

#include "config/ir_raw_dump_config.h"

namespace ir_raw {

namespace {

namespace cfg = ir_raw_dump_cfg;

// v у межах номіналу ± kTolerancePercent.
bool within(uint32_t v, uint32_t nominal) {
    const uint64_t lo = static_cast<uint64_t>(nominal) * (100 - cfg::kTolerancePercent) / 100;
    const uint64_t hi = static_cast<uint64_t>(nominal) * (100 + cfg::kTolerancePercent) / 100;
    return v >= lo && v <= hi;
}

struct Mean {
    uint64_t sum = 0;
    uint32_t cnt = 0;
    void add(uint32_t v) {
        sum += v;
        ++cnt;
    }
    uint32_t get() const { return cnt ? static_cast<uint32_t>((sum + cnt / 2) / cnt) : 0; }
};

// ---------------------------------------------------------------------------
// Pulse-distance: NEC, Samsung, Panasonic
// ---------------------------------------------------------------------------
struct PdSpec {
    uint32_t leaderMark;
    uint32_t leaderSpace;
    uint32_t bitMark;
    uint32_t space0;
    uint32_t space1;
    uint16_t bits;
};

// Кадр: лідер (2) + bits × (mark, space) + завершальний mark => n = 2 + 2*bits + 1.
bool matchPulseDistance(const uint32_t* d, size_t n, const PdSpec& s, Guess& g) {
    if (n != 2u + 2u * s.bits + 1u) return false;
    if (!within(d[0], s.leaderMark) || !within(d[1], s.leaderSpace)) return false;

    Mean m, sp0, sp1;
    uint64_t value = 0;
    for (uint16_t i = 0; i < s.bits; ++i) {
        const uint32_t mark = d[2u + 2u * i];
        const uint32_t space = d[3u + 2u * i];
        if (!within(mark, s.bitMark)) return false;
        m.add(mark);
        if (within(space, s.space0)) {
            sp0.add(space);
        } else if (within(space, s.space1)) {
            sp1.add(space);
            value |= (1ull << i);
        } else {
            return false;
        }
    }
    if (!within(d[n - 1], s.bitMark)) return false;  // завершальний mark

    g.leaderMarkUs = d[0];
    g.leaderSpaceUs = d[1];
    g.bits = s.bits;
    g.bit0Us = sp0.get();
    g.bit1Us = sp1.get();
    g.bitConstUs = m.get();
    g.hasData = true;
    g.data = value;
    return true;
}

bool matchNecFamily(const uint32_t* d, size_t n, Guess& g) {
    const PdSpec nec = {cfg::kNecLeaderMarkUs, cfg::kNecLeaderSpaceUs, cfg::kNecBitMarkUs,
                        cfg::kNecSpace0Us,     cfg::kNecSpace1Us,      cfg::kNecBits};
    if (matchPulseDistance(d, n, nec, g)) {
        const uint8_t b0 = static_cast<uint8_t>(g.data & 0xFF);
        const uint8_t b1 = static_cast<uint8_t>((g.data >> 8) & 0xFF);
        const uint8_t b2 = static_cast<uint8_t>((g.data >> 16) & 0xFF);
        const uint8_t b3 = static_cast<uint8_t>((g.data >> 24) & 0xFF);
        const bool addrOk = (b1 == static_cast<uint8_t>(~b0));
        const bool cmdOk = (b3 == static_cast<uint8_t>(~b2));
        g.proto = (addrOk && cmdOk) ? Proto::Nec : Proto::NecExt;
        return true;
    }
    return false;
}

bool matchSamsung(const uint32_t* d, size_t n, Guess& g) {
    const PdSpec sam = {cfg::kSamsungLeaderMarkUs, cfg::kSamsungLeaderSpaceUs, cfg::kNecBitMarkUs,
                        cfg::kNecSpace0Us,         cfg::kNecSpace1Us,          cfg::kSamsungBits};
    if (!matchPulseDistance(d, n, sam, g)) return false;
    g.proto = Proto::Samsung;
    return true;
}

bool matchPanasonic(const uint32_t* d, size_t n, Guess& g) {
    const PdSpec pan = {cfg::kPanasonicLeaderMarkUs, cfg::kPanasonicLeaderSpaceUs, cfg::kPanasonicBitMarkUs,
                        cfg::kPanasonicSpace0Us,     cfg::kPanasonicSpace1Us,      cfg::kPanasonicBits};
    if (!matchPulseDistance(d, n, pan, g)) return false;
    g.proto = Proto::Panasonic;
    return true;
}

bool matchNecRepeat(const uint32_t* d, size_t n, Guess& g) {
    if (n != 3) return false;
    if (!within(d[0], cfg::kNecLeaderMarkUs) || !within(d[1], cfg::kNecRepeatSpaceUs) ||
        !within(d[2], cfg::kNecBitMarkUs)) {
        return false;
    }
    g.proto = Proto::NecRepeat;
    g.leaderMarkUs = d[0];
    g.leaderSpaceUs = d[1];
    return true;
}

// ---------------------------------------------------------------------------
// Sony SIRC: широтно-імпульсне кодування, n = 2*bits + 1 (остання пауза невидима)
// ---------------------------------------------------------------------------
bool matchSirc(const uint32_t* d, size_t n, Guess& g) {
    if (n < 3 || (n % 2) == 0) return false;
    const size_t bits = (n - 1) / 2;
    Proto p;
    if (bits == cfg::kSircBits12) {
        p = Proto::Sirc12;
    } else if (bits == cfg::kSircBits15) {
        p = Proto::Sirc15;
    } else if (bits == cfg::kSircBits20) {
        p = Proto::Sirc20;
    } else {
        return false;
    }
    if (!within(d[0], cfg::kSircLeaderMarkUs) || !within(d[1], cfg::kSircLeaderSpaceUs)) return false;

    Mean m0, m1, sp;
    uint64_t value = 0;
    for (size_t i = 0; i < bits; ++i) {
        const uint32_t mark = d[2 + 2 * i];
        if (within(mark, cfg::kSircMark0Us)) {
            m0.add(mark);
        } else if (within(mark, cfg::kSircMark1Us)) {
            m1.add(mark);
            value |= (1ull << i);
        } else {
            return false;
        }
        if (i + 1 < bits) {
            const uint32_t space = d[3 + 2 * i];
            if (!within(space, cfg::kSircSpaceUs)) return false;
            sp.add(space);
        }
    }
    g.proto = p;
    g.leaderMarkUs = d[0];
    g.leaderSpaceUs = d[1];
    g.bits = static_cast<uint16_t>(bits);
    g.bit0Us = m0.get();
    g.bit1Us = m1.get();
    g.bitConstUs = sp.get();
    g.hasData = true;
    g.data = value;
    return true;
}

// ---------------------------------------------------------------------------
// RC5 (Manchester без лідера)
// ---------------------------------------------------------------------------
bool matchRc5(const uint32_t* d, size_t n, Guess& g) {
    if (n < 8) return false;
    Mean shortM, longM;
    uint32_t halves = 0;
    for (size_t i = 0; i < n; ++i) {
        if (within(d[i], cfg::kRc5HalfBitUs)) {
            shortM.add(d[i]);
            halves += 1;
        } else if (within(d[i], 2 * cfg::kRc5HalfBitUs)) {
            longM.add(d[i]);
            halves += 2;
        } else {
            return false;
        }
    }
    if (halves < cfg::kRc5MinHalves || halves > cfg::kRc5MaxHalves) return false;
    g.proto = Proto::Rc5;
    g.bits = cfg::kRc5Bits;
    g.bit0Us = shortM.get();
    g.bit1Us = longM.get();
    return true;
}

// ---------------------------------------------------------------------------
// RC6 (лідер + Manchester з одиницею 444 мкс). ЕВРИСТИКА: у реальному залізі не перевірено.
// ---------------------------------------------------------------------------
bool matchRc6(const uint32_t* d, size_t n, Guess& g) {
    if (n < 10) return false;
    if (!within(d[0], cfg::kRc6LeaderMarkUs) || !within(d[1], cfg::kRc6LeaderSpaceUs)) return false;

    const uint32_t unit = cfg::kRc6UnitUs;
    uint32_t units = 0;
    Mean shortM, longM;
    for (size_t i = 2; i < n; ++i) {
        const uint32_t k = (d[i] + unit / 2) / unit;
        if (k == 0 || k > cfg::kRc6MaxMultiple) return false;
        const uint32_t nominal = k * unit;
        const uint32_t err = d[i] > nominal ? d[i] - nominal : nominal - d[i];
        if (static_cast<uint64_t>(err) * 100 > static_cast<uint64_t>(unit) * cfg::kTolerancePercent) return false;
        units += k;
        if (k == 1) shortM.add(d[i]);
        if (k == 2) longM.add(d[i]);
    }
    if (units < cfg::kRc6MinUnits || units > cfg::kRc6MaxUnits) return false;
    g.proto = Proto::Rc6;
    g.leaderMarkUs = d[0];
    g.leaderSpaceUs = d[1];
    g.bits = static_cast<uint16_t>(units / 2);
    g.bit0Us = shortM.get();
    g.bit1Us = longM.get();
    return true;
}

// ---------------------------------------------------------------------------
// Невідомий протокол: лише вимірювання (щоб власник бачив, що саме прийшло)
// ---------------------------------------------------------------------------
void measureGeneric(const uint32_t* d, size_t n, Guess& g) {
    if (n >= 3 && d[0] >= cfg::kGenericLeaderMinUs) {
        g.leaderMarkUs = d[0];
        g.leaderSpaceUs = d[1];
        const size_t pairs = (n - 2) / 2;  // повні пари (mark, space) після лідера; зайвий mark = стоп
        g.bits = static_cast<uint16_t>(pairs);
        if (pairs == 0) return;
        uint32_t minSp = 0xFFFFFFFFu, maxSp = 0;
        Mean marks;
        for (size_t i = 0; i < pairs; ++i) {
            marks.add(d[2 + 2 * i]);
            const uint32_t sp = d[3 + 2 * i];
            if (sp < minSp) minSp = sp;
            if (sp > maxSp) maxSp = sp;
        }
        g.bitConstUs = marks.get();
        // Якщо розкид пауз малий — біти однакові (один кластер), інакше min / max.
        g.bit0Us = minSp;
        g.bit1Us = (static_cast<uint64_t>(maxSp) * 10 > static_cast<uint64_t>(minSp) * 14) ? maxSp : minSp;
        return;
    }
    // Лідера немає: лише діапазон інтервалів.
    uint32_t mn = 0xFFFFFFFFu, mx = 0;
    for (size_t i = 0; i < n; ++i) {
        if (d[i] < mn) mn = d[i];
        if (d[i] > mx) mx = d[i];
    }
    if (n > 0) {
        g.bit0Us = mn;
        g.bit1Us = mx;
    }
}

}  // namespace

Guess guess(const uint32_t* d, size_t n) {
    Guess g;
    if (d == nullptr || n == 0) return g;
    if (matchNecRepeat(d, n, g)) return g;
    if (matchNecFamily(d, n, g)) return g;
    if (matchSamsung(d, n, g)) return g;
    if (matchPanasonic(d, n, g)) return g;
    if (matchSirc(d, n, g)) return g;
    if (matchRc6(d, n, g)) return g;
    if (matchRc5(d, n, g)) return g;
    g = Guess();
    measureGeneric(d, n, g);
    return g;
}

const char* protoName(Proto p) {
    switch (p) {
        case Proto::Nec: return "NEC";
        case Proto::NecExt: return "NEC-ext";
        case Proto::NecRepeat: return "NEC-repeat";
        case Proto::Samsung: return "Samsung";
        case Proto::Sirc12: return "SIRC12";
        case Proto::Sirc15: return "SIRC15";
        case Proto::Sirc20: return "SIRC20";
        case Proto::Rc5: return "RC5";
        case Proto::Rc6: return "RC6";
        case Proto::Panasonic: return "Panasonic";
        default: return "unknown";
    }
}

size_t formatGuess(char* buf, size_t cap, const Guess& g) {
    if (buf == nullptr || cap == 0) return 0;
    int w = snprintf(buf, cap, "[IRRAW] guess=%s leader=%lu/%lu bits=%u bit0=%lu bit1=%lu bitC=%lu", protoName(g.proto),
                     static_cast<unsigned long>(g.leaderMarkUs), static_cast<unsigned long>(g.leaderSpaceUs),
                     static_cast<unsigned>(g.bits), static_cast<unsigned long>(g.bit0Us),
                     static_cast<unsigned long>(g.bit1Us), static_cast<unsigned long>(g.bitConstUs));
    size_t pos = (w < 0) ? 0 : (static_cast<size_t>(w) >= cap ? cap - 1 : static_cast<size_t>(w));
    if (g.hasData && pos + 1 < cap) {
        const uint32_t lo = static_cast<uint32_t>(g.data & 0xFFFFFFFFu);
        const uint32_t hi = static_cast<uint32_t>(g.data >> 32);
        if (hi != 0) {
            w = snprintf(buf + pos, cap - pos, " data=0x%lX%08lX", static_cast<unsigned long>(hi),
                         static_cast<unsigned long>(lo));
        } else {
            w = snprintf(buf + pos, cap - pos, " data=0x%lX", static_cast<unsigned long>(lo));
        }
        if (w > 0) pos = (static_cast<size_t>(w) >= cap - pos) ? cap - 1 : pos + static_cast<size_t>(w);
    }
    buf[pos] = '\0';
    return pos;
}

size_t formatFrame(char* buf, size_t cap, const uint32_t* d, size_t n, int64_t idleUs, bool truncated) {
    if (buf == nullptr || cap == 0) return 0;
    buf[0] = '\0';

    int w;
    if (idleUs >= 0) {
        const uint64_t idle = static_cast<uint64_t>(idleUs) > 0xFFFFFFFFull ? 0xFFFFFFFFull
                                                                              : static_cast<uint64_t>(idleUs);
        w = snprintf(buf, cap, "[IRRAW] n=%u idle=%lu ", static_cast<unsigned>(n), static_cast<unsigned long>(idle));
    } else {
        w = snprintf(buf, cap, "[IRRAW] n=%u idle=na ", static_cast<unsigned>(n));
    }
    size_t pos = (w < 0) ? 0 : (static_cast<size_t>(w) >= cap ? cap - 1 : static_cast<size_t>(w));

    bool overflow = false;
    for (size_t i = 0; i < n; ++i) {
        const int k = snprintf(buf + pos, cap - pos, "%c%lu%s", (i % 2 == 0) ? 'M' : 'S',
                               static_cast<unsigned long>(d[i]), (i + 1 < n) ? "," : "");
        if (k < 0 || static_cast<size_t>(k) >= cap - pos) {
            overflow = true;
            break;
        }
        pos += static_cast<size_t>(k);
    }
    buf[pos] = '\0';

    if (overflow) {
        // Лишаємо місце під "..." (3 символи + NUL).
        if (cap >= 4) {
            if (pos > cap - 4) pos = cap - 4;
            buf[pos++] = '.';
            buf[pos++] = '.';
            buf[pos++] = '.';
            buf[pos] = '\0';
        }
    } else if (truncated) {
        const int k = snprintf(buf + pos, cap - pos, " TRUNC");
        if (k > 0) pos = (static_cast<size_t>(k) >= cap - pos) ? cap - 1 : pos + static_cast<size_t>(k);
        buf[pos] = '\0';
    }
    return pos;
}

bool similarFrames(const uint32_t* a, size_t na, const uint32_t* b, size_t nb) {
    if (a == nullptr || b == nullptr || na == 0 || na != nb) return false;
    for (size_t i = 0; i < na; ++i) {
        if (!within(b[i], a[i])) return false;
    }
    return true;
}

}  // namespace ir_raw
