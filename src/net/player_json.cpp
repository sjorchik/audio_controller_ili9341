// net/player_json.cpp [P4a]: див. player_json.h. Без Arduino — збирається на ПК.

#include "net/player_json.h"

#include <string.h>

#include "config/web_media_config.h"

namespace player_json {

// ---------------------------------------------------------------------------------------------
// Імена
// ---------------------------------------------------------------------------------------------
const char* jsonLink(LinkState s) {
    switch (s) {
        case LinkState::Offline:      return "offline";
        case LinkState::Handshake:    return "handshake";
        case LinkState::Online:       return "online";
        case LinkState::Incompatible: return "incompatible";
    }
    return "offline";
}

const char* jsonSource(media_proto::Source s) {
    switch (s) {
        case media_proto::Source::Off: return "none";
        case media_proto::Source::Bt:  return "bt";
        case media_proto::Source::Sd:  return "sd";
        case media_proto::Source::Usb: return "usb";
    }
    return "none";
}

const char* jsonState(media_proto::PlayState s) {
    switch (s) {
        case media_proto::PlayState::Idle:  return "idle";
        case media_proto::PlayState::Scan:  return "scan";
        case media_proto::PlayState::Play:  return "play";
        case media_proto::PlayState::Pause: return "pause";
        case media_proto::PlayState::Stop:  return "stop";
    }
    return "idle";
}

const char* jsonBt(media_proto::BtStatus s) {
    switch (s) {
        case media_proto::BtStatus::Disconnected: return "disconnected";
        case media_proto::BtStatus::Connected:    return "connected";
        case media_proto::BtStatus::Pairing:      return "pairing";
    }
    return "disconnected";
}

const char* jsonRepeat(uint8_t r) {
    switch (r) {
        case 1:  return "one";
        case 2:  return "all";
        default: return "off";
    }
}

// ---------------------------------------------------------------------------------------------
// Збірка JSON
// ---------------------------------------------------------------------------------------------
namespace {

struct Writer {
    char* b;
    size_t cap;
    size_t n;
    bool ok;
};

void putCh(Writer& w, char c) {
    if (!w.ok) return;
    if (w.n + 1 >= w.cap) {  // лишаємо місце під '\0'
        w.ok = false;
        return;
    }
    w.b[w.n++] = c;
}

void putRaw(Writer& w, const char* s) {
    while (*s != '\0') putCh(w, *s++);
}

void putUint(Writer& w, uint64_t v) {
    char t[21];
    int k = 0;
    do {
        t[k++] = static_cast<char>('0' + static_cast<int>(v % 10));
        v /= 10;
    } while (v != 0);
    while (k > 0) putCh(w, t[--k]);
}

// ,"key":
void putKey(Writer& w, const char* key) {
    putCh(w, ',');
    putCh(w, '"');
    putRaw(w, key);
    putCh(w, '"');
    putCh(w, ':');
}

void kvBool(Writer& w, const char* key, bool v) {
    putKey(w, key);
    putRaw(w, v ? "true" : "false");
}

void kvUint(Writer& w, const char* key, uint64_t v) {
    putKey(w, key);
    putUint(w, v);
}

// Імена enum лише з літералів без символів, що потребують екранування.
void kvName(Writer& w, const char* key, const char* name) {
    putKey(w, key);
    putCh(w, '"');
    putRaw(w, name);
    putCh(w, '"');
}

// Довжина коректної UTF-8-послідовності (1..4) на початку s (avail байтів) або 0, якщо некоректна / обірвана.
size_t utf8SeqLen(const unsigned char* s, size_t avail) {
    const unsigned char c = s[0];
    size_t need;
    if (c < 0x80) {
        return 1;
    } else if (c >= 0xC2 && c <= 0xDF) {
        need = 2;
    } else if (c >= 0xE0 && c <= 0xEF) {
        need = 3;
    } else if (c >= 0xF0 && c <= 0xF4) {
        need = 4;
    } else {
        return 0;
    }
    if (avail < need) return 0;
    for (size_t i = 1; i < need; ++i) {
        if ((s[i] & 0xC0) != 0x80) return 0;
    }
    if (c == 0xE0 && s[1] < 0xA0) return 0;  // overlong
    if (c == 0xED && s[1] > 0x9F) return 0;  // сурогати
    if (c == 0xF0 && s[1] < 0x90) return 0;  // overlong
    if (c == 0xF4 && s[1] > 0x8F) return 0;  // > U+10FFFF
    return need;
}

// Екранований вигляд одного ASCII-символу в буфер esc (до 6 байт); повертає довжину.
size_t escapeAscii(unsigned char c, char* esc) {
    switch (c) {
        case '"':  esc[0] = '\\'; esc[1] = '"';  return 2;
        case '\\': esc[0] = '\\'; esc[1] = '\\'; return 2;
        case '\b': esc[0] = '\\'; esc[1] = 'b';  return 2;
        case '\f': esc[0] = '\\'; esc[1] = 'f';  return 2;
        case '\n': esc[0] = '\\'; esc[1] = 'n';  return 2;
        case '\r': esc[0] = '\\'; esc[1] = 'r';  return 2;
        case '\t': esc[0] = '\\'; esc[1] = 't';  return 2;
        default: break;
    }
    if (c < 0x20) {
        static const char kHex[] = "0123456789abcdef";
        esc[0] = '\\'; esc[1] = 'u'; esc[2] = '0'; esc[3] = '0';
        esc[4] = kHex[c >> 4];
        esc[5] = kHex[c & 0x0F];
        return 6;
    }
    esc[0] = static_cast<char>(c);
    return 1;
}

// ,"key":"<екрановане значення>" — значення обрізається по межі символу так, щоб після нього лишилось
// `reserve` байтів (на наступні поля й '}') і '\0'. arrCap — розмір масиву s (не вимагає '\0' в кінці).
void kvStr(Writer& w, const char* key, const char* s, size_t arrCap, size_t reserve) {
    putKey(w, key);
    putCh(w, '"');
    if (!w.ok) return;
    const size_t len = strnlen(s, arrCap);
    const unsigned char* u = reinterpret_cast<const unsigned char*>(s);
    size_t i = 0;
    while (i < len) {
        char esc[6];
        size_t outLen;
        size_t adv;
        const size_t seq = utf8SeqLen(u + i, len - i);
        if (seq == 0) {  // некоректний байт -> '?'
            esc[0] = '?';
            outLen = 1;
            adv = 1;
        } else if (seq == 1) {
            outLen = escapeAscii(u[i], esc);
            adv = 1;
        } else {
            outLen = seq;
            adv = seq;
        }
        // закриваюча лапка (1) + reserve + '\0' (1)
        if (w.n + outLen + 1 + reserve + 1 > w.cap) break;
        if (seq > 1) {
            for (size_t k = 0; k < seq; ++k) w.b[w.n++] = s[i + k];
        } else {
            for (size_t k = 0; k < outLen; ++k) w.b[w.n++] = esc[k];
        }
        i += adv;
    }
    putCh(w, '"');
}

}  // namespace

size_t build(char* out, size_t cap, const PlayerInfo& p, bool active, uint32_t nowMs) {
    if (out == nullptr || cap < 2) return 0;
    Writer w = {out, cap, 0, true};
    const bool full = active && p.link == LinkState::Online;

    putRaw(w, "{\"active\":");
    putRaw(w, active ? "true" : "false");
    kvName(w, "link", jsonLink(p.link));
    kvName(w, "source", full ? jsonSource(p.source) : "none");
    kvName(w, "state", full ? jsonState(p.play) : "idle");
    kvBool(w, "shuffle", full && p.shuffle);
    kvName(w, "repeat", full ? jsonRepeat(p.repeat) : "off");
    // [P4c-a] scope: "all" | "folder"; null - невідомо (модуль ще не звітував) або немає даних (не Player / не Online)
    if (full && p.scopeKnown) {
        kvName(w, "scope", p.scopeFolder ? "folder" : "all");
    } else {
        putRaw(w, ",\"scope\":null");
    }
    kvBool(w, "sd", full && p.sdMounted);
    kvBool(w, "usb", full && p.usbPresent);
    const bool btConnected = full && p.bt == media_proto::BtStatus::Connected;
    kvName(w, "bt", full ? jsonBt(p.bt) : "disconnected");
    kvUint(w, "track", full ? p.trackNo : 0);
    kvUint(w, "total", full ? p.trackTotal : 0);
    kvUint(w, "posMs", full ? static_cast<uint64_t>(p.posSec) * 1000u : 0);
    kvUint(w, "durMs", full ? static_cast<uint64_t>(p.durSec) * 1000u : 0);
    const uint32_t age = (full && p.timeRxMs != 0) ? static_cast<uint32_t>(nowMs - p.timeRxMs) : 0u;
    kvUint(w, "ageMs", age);
    kvUint(w, "errCount", full ? p.errCount : 0);

    // Рядкові поля — наприкінці: перед кожним лишаємо місце на наступні (",\"key\":\"\"" = strlen(key) + 6) і '}'.
    struct Str {
        const char* key;
        const char* val;
        size_t arrCap;
    };
    static const char kEmpty[] = "";
    const Str f[] = {
        {"btName", btConnected ? p.btName : kEmpty, sizeof(p.btName)},
        {"artist", full ? p.artist : kEmpty, sizeof(p.artist)},
        {"title", full ? p.title : kEmpty, sizeof(p.title)},
        {"album", full ? p.album : kEmpty, sizeof(p.album)},
        {"errCode", full ? p.errCode : kEmpty, sizeof(p.errCode)},
        {"fw", full ? p.fwVersion : kEmpty, sizeof(p.fwVersion)},
    };
    constexpr size_t kCount = sizeof(f) / sizeof(f[0]);
    for (size_t i = 0; i < kCount; ++i) {
        size_t reserve = 1;  // '}'
        for (size_t j = i + 1; j < kCount; ++j) reserve += strlen(f[j].key) + 6;
        kvStr(w, f[i].key, f[i].val, f[i].arrCap, reserve);
    }
    putCh(w, '}');
    if (!w.ok) return 0;
    w.b[w.n] = '\0';
    return w.n;
}

// ---------------------------------------------------------------------------------------------
// Суворий розбір тіл
// ---------------------------------------------------------------------------------------------
namespace {

struct Cur {
    const char* p;
    const char* e;
};

void skipWs(Cur& c) {
    while (c.p < c.e && (*c.p == ' ' || *c.p == '\t' || *c.p == '\n' || *c.p == '\r')) ++c.p;
}

bool matchLit(Cur& c, const char* word) {
    const size_t n = strlen(word);
    if (static_cast<size_t>(c.e - c.p) < n || memcmp(c.p, word, n) != 0) return false;
    c.p += n;
    return true;
}

int hexVal(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

// Рядок JSON з c.p на відкриваючій лапці. out == nullptr — лише перевірка синтаксису. Керувальні символи
// всередині й невідомі escape — помилка. \uXXXX < 0x80 (крім 0) -> символ, решта -> '?' (слова-ключі — ASCII).
// Переповнення cap не помилка: *overflow = true, зайве відкидається.
bool parseString(Cur& c, char* out, size_t cap, bool* overflow) {
    if (c.p >= c.e || *c.p != '"') return false;
    ++c.p;
    size_t n = 0;
    bool over = false;
    while (c.p < c.e) {
        const unsigned char ch = static_cast<unsigned char>(*c.p++);
        if (ch == '"') {
            if (out != nullptr) out[n] = '\0';
            if (overflow != nullptr) *overflow = over;
            return true;
        }
        if (ch < 0x20) return false;
        char dec = static_cast<char>(ch);
        if (ch == '\\') {
            if (c.p >= c.e) return false;
            const char x = *c.p++;
            switch (x) {
                case '"':  dec = '"';  break;
                case '\\': dec = '\\'; break;
                case '/':  dec = '/';  break;
                case 'b':  dec = '\b'; break;
                case 'f':  dec = '\f'; break;
                case 'n':  dec = '\n'; break;
                case 'r':  dec = '\r'; break;
                case 't':  dec = '\t'; break;
                case 'u': {
                    if (c.e - c.p < 4) return false;
                    int v = 0;
                    for (int i = 0; i < 4; ++i) {
                        const int h = hexVal(c.p[i]);
                        if (h < 0) return false;
                        v = v * 16 + h;
                    }
                    c.p += 4;
                    dec = (v > 0 && v < 0x80) ? static_cast<char>(v) : '?';
                    break;
                }
                default: return false;
            }
        }
        if (out != nullptr && n + 1 < cap) {
            out[n++] = dec;
        } else {
            over = true;
        }
    }
    return false;  // немає закриваючої лапки
}

bool isDigit(char ch) { return ch >= '0' && ch <= '9'; }

// -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?
bool skipNumber(Cur& c) {
    if (c.p < c.e && *c.p == '-') ++c.p;
    if (c.p >= c.e || !isDigit(*c.p)) return false;
    if (*c.p == '0') {
        ++c.p;
    } else {
        while (c.p < c.e && isDigit(*c.p)) ++c.p;
    }
    if (c.p < c.e && *c.p == '.') {
        ++c.p;
        if (c.p >= c.e || !isDigit(*c.p)) return false;
        while (c.p < c.e && isDigit(*c.p)) ++c.p;
    }
    if (c.p < c.e && (*c.p == 'e' || *c.p == 'E')) {
        ++c.p;
        if (c.p < c.e && (*c.p == '+' || *c.p == '-')) ++c.p;
        if (c.p >= c.e || !isDigit(*c.p)) return false;
        while (c.p < c.e && isDigit(*c.p)) ++c.p;
    }
    return true;
}

bool skipValue(Cur& c, uint8_t depth) {
    skipWs(c);
    if (c.p >= c.e) return false;
    const char ch = *c.p;
    if (ch == '"') return parseString(c, nullptr, 0, nullptr);
    if (ch == 't') return matchLit(c, "true");
    if (ch == 'f') return matchLit(c, "false");
    if (ch == 'n') return matchLit(c, "null");
    if (ch == '-' || isDigit(ch)) return skipNumber(c);
    if (ch == '{' || ch == '[') {
        if (depth >= web_media_cfg::kMaxNestDepth) return false;
        const bool isObj = (ch == '{');
        const char close = isObj ? '}' : ']';
        ++c.p;
        skipWs(c);
        if (c.p < c.e && *c.p == close) {
            ++c.p;
            return true;
        }
        for (;;) {
            skipWs(c);
            if (isObj) {
                if (!parseString(c, nullptr, 0, nullptr)) return false;
                skipWs(c);
                if (c.p >= c.e || *c.p != ':') return false;
                ++c.p;
            }
            if (!skipValue(c, static_cast<uint8_t>(depth + 1))) return false;
            skipWs(c);
            if (c.p >= c.e) return false;
            if (*c.p == ',') {
                ++c.p;
                continue;
            }
            if (*c.p == close) {
                ++c.p;
                return true;
            }
            return false;
        }
    }
    return false;
}

enum class Kind : uint8_t { None, Str, Bool, Other };

struct Member {
    bool has;       // дозволений ключ зустрівся
    bool unknown;   // зустрівся ключ, якого немає в списку дозволених
    Kind kind;
    bool b;
    bool sOver;     // рядкове значення довше за буфер
    char s[web_media_cfg::kValueBytes];
};

// Об'єкт із рівно одним дозволеним ключем. false — синтаксична помилка АБО дублікат дозволеного ключа.
bool parseObject(const char* body, size_t len, const char* allowed, Member& m) {
    Cur c = {body, body + len};
    skipWs(c);
    if (c.p >= c.e || *c.p != '{') return false;
    ++c.p;
    skipWs(c);
    if (c.p < c.e && *c.p == '}') {
        ++c.p;
        skipWs(c);
        return c.p == c.e;
    }
    for (;;) {
        skipWs(c);
        char key[web_media_cfg::kKeyBytes];
        bool keyOver = false;
        if (!parseString(c, key, sizeof(key), &keyOver)) return false;
        skipWs(c);
        if (c.p >= c.e || *c.p != ':') return false;
        ++c.p;
        skipWs(c);
        if (!keyOver && strcmp(key, allowed) == 0) {
            if (m.has) return false;  // дублікат ключа
            m.has = true;
            if (c.p < c.e && *c.p == '"') {
                m.kind = Kind::Str;
                if (!parseString(c, m.s, sizeof(m.s), &m.sOver)) return false;
            } else if (matchLit(c, "true")) {
                m.kind = Kind::Bool;
                m.b = true;
            } else if (matchLit(c, "false")) {
                m.kind = Kind::Bool;
                m.b = false;
            } else {
                m.kind = Kind::Other;
                if (!skipValue(c, 0)) return false;
            }
        } else {
            m.unknown = true;
            if (!skipValue(c, 0)) return false;
        }
        skipWs(c);
        if (c.p >= c.e) return false;
        if (*c.p == ',') {
            ++c.p;
            continue;
        }
        if (*c.p == '}') {
            ++c.p;
            break;
        }
        return false;
    }
    skipWs(c);
    return c.p == c.e;
}

// Спільна частина: NoBody / InvalidJson / UnknownField / MissingField. Ok — m.has && !m.unknown.
ParseResult parseKey(const char* body, size_t len, const char* key, Member& m) {
    memset(&m, 0, sizeof(m));
    if (body == nullptr || len == 0) return {ParseErr::NoBody, nullptr};
    if (!parseObject(body, len, key, m)) return {ParseErr::InvalidJson, nullptr};
    if (m.unknown) return {ParseErr::UnknownField, "unknown"};
    if (!m.has) return {ParseErr::MissingField, key};
    return {ParseErr::Ok, nullptr};
}

ParseResult invalid(const char* key) { return {ParseErr::InvalidValue, key}; }

}  // namespace

const char* errorCode(ParseErr e) {
    switch (e) {
        case ParseErr::Ok:           return nullptr;
        case ParseErr::NoBody:       return "no_body";
        case ParseErr::InvalidJson:  return "invalid_json";
        case ParseErr::UnknownField: return "unknown_field";
        case ParseErr::MissingField: return "missing_field";
        case ParseErr::InvalidValue: return "invalid_value";
    }
    return "invalid_json";
}

ParseResult parseCmd(const char* body, size_t len, player_logic::Cmd& out) {
    Member m;
    const ParseResult r = parseKey(body, len, "cmd", m);
    if (r.err != ParseErr::Ok) return r;
    if (m.kind != Kind::Str || m.sOver) return invalid("cmd");
    if (strcmp(m.s, "prev") == 0) {
        out = player_logic::Cmd::Prev;
    } else if (strcmp(m.s, "next") == 0) {
        out = player_logic::Cmd::Next;
    } else if (strcmp(m.s, "toggle") == 0) {
        out = player_logic::Cmd::TogglePlayPause;
    } else {
        return invalid("cmd");
    }
    return r;
}

ParseResult parseSource(const char* body, size_t len, media_proto::Source& out) {
    Member m;
    const ParseResult r = parseKey(body, len, "source", m);
    if (r.err != ParseErr::Ok) return r;
    if (m.kind != Kind::Str || m.sOver) return invalid("source");
    if (strcmp(m.s, "sd") == 0) {
        out = media_proto::Source::Sd;
    } else if (strcmp(m.s, "usb") == 0) {
        out = media_proto::Source::Usb;
    } else if (strcmp(m.s, "bt") == 0) {
        out = media_proto::Source::Bt;
    } else {
        return invalid("source");
    }
    return r;
}

ParseResult parseShuffle(const char* body, size_t len, bool& out) {
    Member m;
    const ParseResult r = parseKey(body, len, "value", m);
    if (r.err != ParseErr::Ok) return r;
    if (m.kind != Kind::Bool) return invalid("value");
    out = m.b;
    return r;
}

ParseResult parseRepeat(const char* body, size_t len, uint8_t& out) {
    Member m;
    const ParseResult r = parseKey(body, len, "value", m);
    if (r.err != ParseErr::Ok) return r;
    if (m.kind != Kind::Str || m.sOver) return invalid("value");
    if (strcmp(m.s, "off") == 0) {
        out = 0;
    } else if (strcmp(m.s, "one") == 0) {
        out = 1;
    } else if (strcmp(m.s, "all") == 0) {
        out = web_media_cfg::kRepeatMax;
    } else {
        return invalid("value");
    }
    return r;
}

// [P4c-a] {"value":"all"|"folder"}
ParseResult parseScope(const char* body, size_t len, bool& folderOut) {
    Member m;
    const ParseResult r = parseKey(body, len, "value", m);
    if (r.err != ParseErr::Ok) return r;
    if (m.kind != Kind::Str || m.sOver) return invalid("value");
    if (strcmp(m.s, "all") == 0) {
        folderOut = false;
    } else if (strcmp(m.s, "folder") == 0) {
        folderOut = true;
    } else {
        return invalid("value");
    }
    return r;
}

}  // namespace player_json
