// ui/player_view.cpp ([P3]): чиста логіка екрана Player. Див. player_view.h.

#include "ui/player_view.h"

#include <stdio.h>
#include <string.h>

#include "config/ua_text_config.h"

namespace player_view {

namespace {

// ---------------------------------------------------------------------------
// Піктограми (див. player_view.h). Усі рядки рівно kGlyphW символів — перевіряє тест.
// ---------------------------------------------------------------------------
const char* const kShuffle[kGlyphH] = {
    "................",
    "............X...",
    "............XX..",
    "XXXX.....XXXXXX.",
    "....X...X...XX..",
    ".....X.X....X...",
    "......X.........",
    "......X.........",
    ".....X.X....X...",
    "....X...X...XX..",
    "XXXX.....XXXXXX.",
    "............XX..",
    "............X...",
    "................",
};

const char* const kRepeat[kGlyphH] = {
    "................",
    "...........X....",
    "...........XX...",
    "..XXXXXXXXXXXX..",
    ".X.........XX...",
    ".X.........X..X.",
    ".X............X.",
    ".X............X.",
    ".X..X.........X.",
    "...XX.........X.",
    "..XXXXXXXXXXXX..",
    "...XX...........",
    "....X...........",
    "................",
};

const char* const kRepeatOne[kGlyphH] = {
    "................",
    "...........X....",
    "...........XX...",
    "..XXXXXXXXXXXX..",
    ".X.........XX...",
    ".X.....X...X..X.",
    ".X....XX......X.",
    ".X.....X......X.",
    ".X..X..X......X.",
    "...XX.XXX.....X.",
    "..XXXXXXXXXXXX..",
    "...XX...........",
    "....X...........",
    "................",
};

// [P17b] «Файли»: список (маркери й рядки). «Папки»: тека. Обидві — для шапки екрана списку файлів.
const char* const kFiles[kGlyphH] = {
    "................",
    ".XX..XXXXXXXXX..",
    ".XX..XXXXXXXXX..",
    "................",
    ".XX..XXXXXXXXX..",
    ".XX..XXXXXXXXX..",
    "................",
    ".XX..XXXXXXXXX..",
    ".XX..XXXXXXXXX..",
    "................",
    ".XX..XXXXXXXXX..",
    ".XX..XXXXXXXXX..",
    "................",
    "................",
};

const char* const kFolder[kGlyphH] = {
    "................",
    "................",
    ".XXXXX..........",
    ".X...X..........",
    ".X...XXXXXXXXX..",
    ".X...........X..",
    ".X...........X..",
    ".X...........X..",
    ".X...........X..",
    ".X...........X..",
    ".X...........X..",
    ".XXXXXXXXXXXXXX.",
    "................",
    "................",
};

const char* const kPlay[kGlyphH] = {
    "................",
    "...XX...........",
    "...XXXX.........",
    "...XXXXXX.......",
    "...XXXXXXXX.....",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXXXX.",
    "...XXXXXXXXXXXX.",
    "...XXXXXXXXXX...",
    "...XXXXXXXX.....",
    "...XXXXXX.......",
    "...XXXX.........",
    "...XX...........",
    "................",
};

const char* const kPause[kGlyphH] = {
    "................",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "...XXXX..XXXX...",
    "................",
};

const char* const kStop[kGlyphH] = {
    "................",
    "................",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "...XXXXXXXXXX...",
    "................",
    "................",
};

const char* const kScan[kGlyphH] = {
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
    "..XX...XX...XX..",
    "..XX...XX...XX..",
    "................",
    "................",
    "................",
    "................",
    "................",
    "................",
};

// ---------------------------------------------------------------------------
// Покриття гліфів шрифтів проєкту (ui/fonts.h: ASCII, Latin-1, Latin Extended-A, кирилиця U+0400..U+045F, Ґ ґ).
// U+00A0 і U+00AD обробляються окремо ДО цієї таблиці. Типографських символів у шрифтах немає.
// ---------------------------------------------------------------------------
struct Range {
    uint32_t lo;
    uint32_t hi;
};
constexpr Range kGlyphRanges[] = {
    {0x0020, 0x007E},  // ASCII
    {0x00A1, 0x00FF},  // Latin-1 (без NBSP / SHY)
    {0x0100, 0x017F},  // Latin Extended-A
    {0x0400, 0x045F},  // кирилиця
    {0x0490, 0x0491},  // Ґ ґ
};

bool hasGlyph(uint32_t cp) {
    for (const Range& r : kGlyphRanges) {
        if (cp >= r.lo && cp <= r.hi) return true;
    }
    return false;
}

// Декодує одну послідовність UTF-8 з p (p[0] != 0). Повертає довжину 1..4 або 0, якщо некоректна
// (обірвана, зайві / відсутні продовжні байти, overlong, сурогат, > U+10FFFF).
int decodeUtf8(const uint8_t* p, uint32_t& cp) {
    const uint8_t b0 = p[0];
    if (b0 < 0x80) {
        cp = b0;
        return 1;
    }
    int n;
    uint32_t v;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        n = 2;
        v = b0 & 0x1Fu;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        n = 3;
        v = b0 & 0x0Fu;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        n = 4;
        v = b0 & 0x07u;
    } else {
        return 0;
    }
    for (int i = 1; i < n; ++i) {
        if ((p[i] & 0xC0u) != 0x80u) return 0;   // включно з '\0' (обірваний рядок)
        v = (v << 6) | (p[i] & 0x3Fu);
    }
    if (n == 3 && (v < 0x0800u || (v >= 0xD800u && v <= 0xDFFFu))) return 0;
    if (n == 4 && (v < 0x10000u || v > 0x10FFFFu)) return 0;
    cp = v;
    return n;
}

// Писар вихідного буфера: не пише частину символу, завжди лишає місце під '\0'.
struct Out {
    char* buf;
    size_t cap;
    size_t len;
    bool full;

    bool put(const char* s, size_t n) {
        if (full) return false;
        if (len + n + 1 > cap) {
            full = true;
            return false;
        }
        memcpy(buf + len, s, n);
        len += n;
        return true;
    }
    void space() {
        if (len == 0 || buf[len - 1] == ' ') return;   // без пробілу на початку й подвійних
        put(" ", 1);
    }
};

}  // namespace

const char* const* glyphRows(Glyph g) {
    switch (g) {
        case Glyph::Shuffle:   return kShuffle;
        case Glyph::Repeat:    return kRepeat;
        case Glyph::RepeatOne: return kRepeatOne;
        case Glyph::Play:      return kPlay;
        case Glyph::Pause:     return kPause;
        case Glyph::Stop:      return kStop;
        case Glyph::Scan:      return kScan;
        case Glyph::Files:     return kFiles;    // [P17b]
        case Glyph::Folder:    return kFolder;   // [P17b]
    }
    return kStop;
}

const char* srcName(Src s) {
    switch (s) {
        case Src::Sd:  return "sd";
        case Src::Usb: return "usb";
        case Src::Bt:  return "bt";
        case Src::None:
        default:       return "none";
    }
}

const char* phaseName(Phase p) {
    switch (p) {
        case Phase::Scan:  return "scan";
        case Phase::Play:  return "play";
        case Phase::Pause: return "pause";
        case Phase::Stop:  return "stop";
        case Phase::Idle:
        default:           return "idle";
    }
}

// ---------------------------------------------------------------------------
// Текст
// ---------------------------------------------------------------------------
size_t sanitizeText(const char* in, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    memset(out, 0, cap);
    if (in == nullptr) return 0;

    Out o = {out, cap, 0, false};
    const uint8_t* p = reinterpret_cast<const uint8_t*>(in);
    while (*p != 0 && !o.full) {
        uint32_t cp = 0;
        const int n = decodeUtf8(p, cp);
        if (n == 0) {   // некоректний байт: один '?' і далі з наступного байта
            o.put("?", 1);
            ++p;
            continue;
        }
        p += n;

        if (cp < 0x20u || cp == 0x7Fu || (cp >= 0x80u && cp <= 0x9Fu) || cp == 0x00A0u) {
            o.space();
        } else if (cp == 0x00ADu) {
            // м'який перенос — пропускаємо
        } else if ((cp >= 0x2010u && cp <= 0x2015u) || cp == 0x2212u) {
            o.put("-", 1);
        } else if ((cp >= 0x2018u && cp <= 0x201Bu) || cp == 0x2032u) {
            o.put("'", 1);
        } else if ((cp >= 0x201Cu && cp <= 0x201Fu) || cp == 0x2033u) {
            o.put("\"", 1);
        } else if (cp == 0x2026u) {
            o.put("...", 3);
        } else if (hasGlyph(cp)) {
            o.put(reinterpret_cast<const char*>(p - n), static_cast<size_t>(n));
        } else {
            o.put("?", 1);
        }
    }
    // Пробіли в кінці прибираємо (керівні символи в кінці тегів — звичайна річ).
    while (o.len > 0 && out[o.len - 1] == ' ') {
        out[--o.len] = '\0';
    }
    out[o.len] = '\0';
    return o.len;
}

size_t formatTime(uint32_t sec, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    constexpr uint32_t kCapSec = 99999u * 60u + 59u;
    if (sec > kCapSec) sec = kCapSec;
    const int n = snprintf(out, cap, "%02lu:%02lu", static_cast<unsigned long>(sec / 60u),
                           static_cast<unsigned long>(sec % 60u));
    if (n < 0) {
        out[0] = '\0';
        return 0;
    }
    return (static_cast<size_t>(n) < cap) ? static_cast<size_t>(n) : cap - 1;
}

size_t formatTag(Src src, bool btConnected, const char* btName, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    const char* base = ua_text::kPlayerTagNone;
    switch (src) {
        case Src::Sd:  base = ua_text::kPlayerTagSd;  break;
        case Src::Usb: base = ua_text::kPlayerTagUsb; break;
        case Src::Bt:  base = ua_text::kPlayerTagBt;  break;
        case Src::None:
        default:       break;
    }
    char name[48];
    size_t nameLen = 0;
    if (src == Src::Bt && btConnected) nameLen = sanitizeText(btName, name, sizeof(name));

    const int n = (nameLen > 0) ? snprintf(out, cap, "%s %s", base, name) : snprintf(out, cap, "%s", base);
    if (n < 0) {
        out[0] = '\0';
        return 0;
    }
    if (static_cast<size_t>(n) >= cap) {   // не влізло: обрізати по межі UTF-8-символу
        size_t len = cap - 1;
        while (len > 0 && (static_cast<uint8_t>(out[len]) & 0xC0u) == 0x80u) --len;
        out[len] = '\0';
        return len;
    }
    return static_cast<size_t>(n);
}

size_t formatTrackCount(uint16_t no, uint16_t total, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    out[0] = '\0';
    if (no == 0 || total == 0) return 0;
    const int n = snprintf(out, cap, "%u / %u", static_cast<unsigned>(no), static_cast<unsigned>(total));
    if (n < 0) {
        out[0] = '\0';
        return 0;
    }
    return (static_cast<size_t>(n) < cap) ? static_cast<size_t>(n) : cap - 1;
}

// ---------------------------------------------------------------------------
// Позиція й прогрес
// ---------------------------------------------------------------------------
uint32_t elapsedMs(uint32_t nowMs, uint32_t rxMs) {
    const int32_t d = static_cast<int32_t>(nowMs - rxMs);   // знакова різниця за модулем 2^32
    return (d < 0) ? 0u : static_cast<uint32_t>(d);
}

uint32_t extrapolatePos(uint32_t posSec, uint32_t durSec, uint32_t rxMs, uint32_t nowMs, bool playing,
                        uint32_t maxExtrapolateMs) {
    uint32_t p = posSec;
    if (playing) {
        uint32_t e = elapsedMs(nowMs, rxMs);
        if (e > maxExtrapolateMs) e = maxExtrapolateMs;
        const uint32_t add = e / 1000u;
        p = (p > UINT32_MAX - add) ? UINT32_MAX : p + add;
    }
    if (durSec > 0 && p > durSec) p = durSec;
    return p;
}

int progressPermille(uint32_t posSec, uint32_t durSec) {
    if (durSec == 0) return -1;
    if (posSec >= durSec) return 1000;
    return static_cast<int>((static_cast<uint64_t>(posSec) * 1000u) / durSec);
}

int32_t progressFillPx(int permille, int32_t widthPx) {
    if (permille <= 0 || widthPx <= 0) return 0;
    if (permille >= 1000) return widthPx;
    return static_cast<int32_t>((static_cast<int64_t>(permille) * widthPx) / 1000);
}

uint32_t trackKey(uint16_t trackNo, Src src, const char* title) {
    uint32_t h = 2166136261u;   // FNV-1a
    auto mix = [&h](uint8_t b) {
        h ^= b;
        h *= 16777619u;
    };
    mix(static_cast<uint8_t>(trackNo & 0xFFu));
    mix(static_cast<uint8_t>(trackNo >> 8));
    mix(static_cast<uint8_t>(src));
    if (title != nullptr) {
        for (const char* c = title; *c != '\0'; ++c) mix(static_cast<uint8_t>(*c));
    }
    return h;
}

uint32_t filterPos(PosFilter& f, uint32_t pos, uint32_t key, uint32_t backJitterSec) {
    if (!f.have || f.key != key) {
        f.have = true;
        f.key = key;
        f.last = pos;
        return pos;
    }
    if (pos < f.last && f.last - pos <= backJitterSec) return f.last;   // дрижання: лишаємо більше
    f.last = pos;
    return pos;
}

void filterReset(PosFilter& f) {
    f.last = 0;
    f.key = 0;
    f.have = false;
    f.phase = 0;
    f.playSince = 0;
}

ProgressView makeProgress(Phase ph, uint32_t posSec, uint32_t durSec, uint32_t rxMs, uint32_t nowMs,
                          PosFilter& filter, uint32_t key, const ProgressParams& prm) {
    ProgressView v = {};
    v.permille = -1;
    switch (ph) {
        case Phase::Scan:
            v.scanning = true;
            filterReset(filter);
            return v;
        case Phase::Play:
        case Phase::Pause: {
            const bool playing = (ph == Phase::Play);
            if (rxMs == 0) return v;   // TIME ще не приходив
            uint32_t effRx = rxMs;
            if (playing) {
                // Після паузи в дзеркалі лишається TIME із моменту паузи: відновлення відраховуємо від себе (інакше
                // «TIME застарів» ховав смугу до наступного TIME, а екстраполяція стрибала на стелю).
                if (filter.phase != 1) {
                    filter.playSince = (filter.phase == 2) ? nowMs : rxMs;
                    filter.phase = 1;
                }
                if (static_cast<int32_t>(rxMs - filter.playSince) < 0) effRx = filter.playSince;
                if (elapsedMs(nowMs, effRx) > prm.timeStaleMs) return v;   // потік TIME пропав
            } else {
                filter.phase = 2;
            }
            uint32_t pos = extrapolatePos(posSec, durSec, effRx, nowMs, playing, prm.maxExtrapolateMs);
            pos = filterPos(filter, pos, key, prm.backJitterSec);
            if (durSec > 0 && pos > durSec) pos = durSec;
            v.hasTimes = true;
            v.posSec = pos;
            v.durSec = durSec;
            v.hasBar = (durSec > 0);
            v.permille = progressPermille(pos, durSec);
            v.dim = !playing;
            return v;
        }
        case Phase::Idle:
        case Phase::Stop:
        default:
            filterReset(filter);
            return v;
    }
}

bool sameProgress(const ProgressView& a, const ProgressView& b) {
    return a.hasTimes == b.hasTimes && a.hasBar == b.hasBar && a.dim == b.dim && a.scanning == b.scanning &&
           a.posSec == b.posSec && a.durSec == b.durSec && a.permille == b.permille;
}

// ---------------------------------------------------------------------------
// Помилка модуля
// ---------------------------------------------------------------------------
void errReset(ErrTracker& t) {
    t.last = 0;
    t.showUntilMs = 0;
    t.known = false;
    t.showing = false;
}

bool errUpdate(ErrTracker& t, uint32_t errCount, uint32_t nowMs, uint32_t showMs) {
    if (!t.known) {
        t.known = true;
        t.last = errCount;
        t.showing = false;
        return false;
    }
    if (errCount != t.last) {
        t.last = errCount;
        if (errCount != 0) {   // 0 = модуль перезапущено / лічильник скинуто: нова базова лінія без показу
            t.showing = true;
            t.showUntilMs = nowMs + showMs;
        } else {
            t.showing = false;
        }
    }
    if (t.showing && static_cast<int32_t>(nowMs - t.showUntilMs) >= 0) t.showing = false;
    return t.showing;
}

const char* errText(const char* code) {
    if (code != nullptr && code[0] != '\0') {
        for (size_t i = 0; i < ua_text::kPlayerErrCount; ++i) {
            if (strcmp(code, ua_text::kPlayerErr[i].code) == 0) return ua_text::kPlayerErr[i].text;
        }
    }
    return ua_text::kPlayerErrGeneric;
}

}  // namespace player_view
