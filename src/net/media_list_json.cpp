// net/media_list_json.cpp [P8a]: див. media_list_json.h. Без Arduino — збирається на ПК.

#include "net/media_list_json.h"

#include <string.h>

#include "config/media_list_config.h"

namespace media_list_json {

namespace cfg = media_list_cfg;
using media_list::MediaListCache;

namespace {

struct Writer {
    char* b;
    size_t cap;
    size_t n;
    bool ok;
};

void putCh(Writer& w, char c) {
    if (!w.ok) return;
    if (w.n + 1 >= w.cap) {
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

size_t utf8SeqLen(const unsigned char* s, size_t avail) {
    const unsigned char c = s[0];
    size_t need;
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) need = 2;
    else if (c >= 0xE0 && c <= 0xEF) need = 3;
    else if (c >= 0xF0 && c <= 0xF4) need = 4;
    else return 0;
    if (avail < need) return 0;
    for (size_t i = 1; i < need; ++i)
        if ((s[i] & 0xC0) != 0x80) return 0;
    if (c == 0xE0 && s[1] < 0xA0) return 0;
    if (c == 0xED && s[1] > 0x9F) return 0;
    if (c == 0xF0 && s[1] < 0x90) return 0;
    if (c == 0xF4 && s[1] > 0x8F) return 0;
    return need;
}

size_t escapeAscii(unsigned char c, char* esc) {
    switch (c) {
        case '"': esc[0] = '\\'; esc[1] = '"'; return 2;
        case '\\': esc[0] = '\\'; esc[1] = '\\'; return 2;
        case '\b': esc[0] = '\\'; esc[1] = 'b'; return 2;
        case '\f': esc[0] = '\\'; esc[1] = 'f'; return 2;
        case '\n': esc[0] = '\\'; esc[1] = 'n'; return 2;
        case '\r': esc[0] = '\\'; esc[1] = 'r'; return 2;
        case '\t': esc[0] = '\\'; esc[1] = 't'; return 2;
        default: break;
    }
    if (c < 0x20 || c == 0x7F) {
        static const char kHex[] = "0123456789abcdef";
        esc[0] = '\\'; esc[1] = 'u'; esc[2] = '0'; esc[3] = '0';
        esc[4] = kHex[c >> 4];
        esc[5] = kHex[c & 0x0F];
        return 6;
    }
    esc[0] = static_cast<char>(c);
    return 1;
}

// "<екрановане значення>" (з лапками). Некоректний UTF-8 -> '?'. Переповнення буфера -> w.ok = false.
void putStr(Writer& w, const char* s) {
    putCh(w, '"');
    const size_t len = strlen(s);
    const unsigned char* u = reinterpret_cast<const unsigned char*>(s);
    size_t i = 0;
    while (i < len && w.ok) {
        const size_t seq = utf8SeqLen(u + i, len - i);
        if (seq == 0) {
            putCh(w, '?');
            i += 1;
        } else if (seq == 1) {
            char esc[6];
            const size_t k = escapeAscii(u[i], esc);
            for (size_t j = 0; j < k; ++j) putCh(w, esc[j]);
            i += 1;
        } else {
            for (size_t j = 0; j < seq; ++j) putCh(w, s[i + j]);
            i += seq;
        }
    }
    putCh(w, '"');
}

void head(Writer& w, const MediaListCache& c, bool withTruncated) {
    putRaw(w, "{\"id\":");
    putUint(w, c.id());
    putRaw(w, ",\"ready\":");
    putRaw(w, c.ready() ? "true" : "false");
    if (withTruncated) {
        putRaw(w, ",\"truncated\":");
        putRaw(w, (c.ready() && c.truncated()) ? "true" : "false");
    }
}

}  // namespace

size_t buildList(char* out, size_t cap, const MediaListCache& c, uint32_t offset, uint32_t limit) {
    if (out == nullptr || cap < 128) return 0;
    Writer w = {out, cap, 0, true};
    const uint32_t total = c.ready() ? c.trackCount() : 0;
    head(w, c, true);
    putRaw(w, ",\"total\":");
    putUint(w, total);
    putRaw(w, ",\"offset\":");
    putUint(w, offset);
    putRaw(w, ",\"items\":[");
    if (!w.ok) return 0;
    const size_t tail = 3;  // "]}" + '\0' зарезервовано нижче через перевірку cap
    uint32_t put = 0;
    for (uint32_t i = offset; i < total && put < limit; ++i) {
        const size_t mark = w.n;
        if (put > 0) putCh(w, ',');
        putRaw(w, "{\"i\":");
        putUint(w, i);
        putRaw(w, ",\"n\":");
        putStr(w, c.trackName(static_cast<uint16_t>(i)));
        const uint16_t f = c.folderOfTrack(static_cast<uint16_t>(i));
        if (f != MediaListCache::kNoFolder) {
            putRaw(w, ",\"f\":");
            putUint(w, f);
        }
        putCh(w, '}');
        if (!w.ok || w.n + tail > cap) {  // запис не вміщається: відкотити й завершити сторінку
            w.n = mark;
            w.ok = true;
            break;
        }
        ++put;
    }
    putRaw(w, "]}");
    if (!w.ok) return 0;
    w.b[w.n] = '\0';
    return w.n;
}

size_t buildFolders(char* out, size_t cap, const MediaListCache& c, uint32_t offset, uint32_t limit) {
    if (out == nullptr || cap < 128) return 0;
    Writer w = {out, cap, 0, true};
    const uint32_t total = c.ready() ? c.folderCount() : 0;
    head(w, c, false);
    putRaw(w, ",\"total\":");
    putUint(w, total);
    putRaw(w, ",\"offset\":");
    putUint(w, offset);
    putRaw(w, ",\"folders\":[");
    if (!w.ok) return 0;
    const size_t tail = 3;
    uint32_t put = 0;
    for (uint32_t k = offset; k < total && put < limit; ++k) {
        const size_t mark = w.n;
        uint16_t first = 0;
        uint16_t count = 0;
        const char* name = "";
        if (!c.folder(static_cast<uint16_t>(k), first, count, name)) break;
        if (put > 0) putCh(w, ',');
        putRaw(w, "{\"i\":");
        putUint(w, k);
        putRaw(w, ",\"n\":");
        putStr(w, name);
        putRaw(w, ",\"from\":");
        putUint(w, first);
        putRaw(w, ",\"count\":");
        putUint(w, count);
        putRaw(w, ",\"d\":");  // [P8f-b] глибина (0 = корінь)
        putUint(w, c.folderDepth(static_cast<uint16_t>(k)));
        putCh(w, '}');
        if (!w.ok || w.n + tail > cap) {
            w.n = mark;
            w.ok = true;
            break;
        }
        ++put;
    }
    putRaw(w, "]}");
    if (!w.ok) return 0;
    w.b[w.n] = '\0';
    return w.n;
}

size_t appendCur(char* buf, size_t cap, size_t n, int32_t cur) {
    if (buf == nullptr || n == 0 || buf[n - 1] != '}') return 0;
    char num[16];
    size_t k = 0;
    uint32_t v = cur < 0 ? static_cast<uint32_t>(-static_cast<int64_t>(cur)) : static_cast<uint32_t>(cur);
    char t[11];
    size_t d = 0;
    do {
        t[d++] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v != 0);
    if (cur < 0) num[k++] = '-';
    while (d > 0) num[k++] = t[--d];
    static const char kKey[] = ",\"cur\":";
    const size_t add = (sizeof(kKey) - 1) + k + 1;  // ключ + число + '}'
    if (n - 1 + add + 1 > cap) return 0;            // + '\0'
    size_t p = n - 1;
    memcpy(buf + p, kKey, sizeof(kKey) - 1);
    p += sizeof(kKey) - 1;
    memcpy(buf + p, num, k);
    p += k;
    buf[p++] = '}';
    buf[p] = '\0';
    return p;
}

// ---------------------------------------------------------------------------------------------
// query
// ---------------------------------------------------------------------------------------------
namespace {
bool parseDec(const char* s, uint64_t maxVal, uint64_t& out) {
    if (s == nullptr || *s == '\0') return false;
    uint64_t v = 0;
    for (const char* p = s; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        v = v * 10 + static_cast<uint64_t>(*p - '0');
        if (v > maxVal) return false;
    }
    out = v;
    return true;
}
}  // namespace

QueryErr parseQuery(const char* offsetStr, const char* limitStr, uint32_t& offset, uint32_t& limit) {
    offset = 0;
    limit = cfg::kWebDefaultLimit;
    uint64_t v = 0;
    if (offsetStr != nullptr) {
        if (!parseDec(offsetStr, 0xFFFFFFFFull, v)) return QueryErr::OffsetInvalid;
        offset = static_cast<uint32_t>(v);
    }
    if (limitStr != nullptr) {
        if (!parseDec(limitStr, cfg::kWebMaxLimit, v) || v < 1) return QueryErr::LimitInvalid;
        limit = static_cast<uint32_t>(v);
    }
    return QueryErr::Ok;
}

// ---------------------------------------------------------------------------------------------
// Тіло play
// ---------------------------------------------------------------------------------------------
const char* errorCode(ParseErr e) {
    switch (e) {
        case ParseErr::Ok: return nullptr;
        case ParseErr::NoBody: return "no_body";
        case ParseErr::InvalidJson: return "invalid_json";
        case ParseErr::UnknownField: return "unknown_field";
        case ParseErr::MissingField: return "missing_field";
        case ParseErr::InvalidValue: return "invalid_value";
        case ParseErr::OutOfRange: return "out_of_range";
    }
    return "invalid_json";
}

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
                case '"': dec = '"'; break;
                case '\\': dec = '\\'; break;
                case '/': dec = '/'; break;
                case 'b': dec = '\b'; break;
                case 'f': dec = '\f'; break;
                case 'n': dec = '\n'; break;
                case 'r': dec = '\r'; break;
                case 't': dec = '\t'; break;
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
        if (out != nullptr && n + 1 < cap) out[n++] = dec;
        else over = true;
    }
    return false;
}

bool isDigit(char ch) { return ch >= '0' && ch <= '9'; }

// Число JSON; plain = true, якщо це ціле без знака, дробу й експоненти; val — значення (насичується на 1e9).
bool scanNumber(Cur& c, bool& plain, uint64_t& val) {
    plain = true;
    val = 0;
    if (c.p < c.e && *c.p == '-') {
        plain = false;
        ++c.p;
    }
    if (c.p >= c.e || !isDigit(*c.p)) return false;
    if (*c.p == '0') {
        ++c.p;
    } else {
        while (c.p < c.e && isDigit(*c.p)) {
            if (val < 1000000000ull) val = val * 10 + static_cast<uint64_t>(*c.p - '0');
            ++c.p;
        }
    }
    if (c.p < c.e && *c.p == '.') {
        plain = false;
        ++c.p;
        if (c.p >= c.e || !isDigit(*c.p)) return false;
        while (c.p < c.e && isDigit(*c.p)) ++c.p;
    }
    if (c.p < c.e && (*c.p == 'e' || *c.p == 'E')) {
        plain = false;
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
    if (ch == '-' || isDigit(ch)) {
        bool p;
        uint64_t v;
        return scanNumber(c, p, v);
    }
    if (ch == '{' || ch == '[') {
        if (depth >= cfg::kWebMaxNestDepth) return false;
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

struct Member {
    bool has;
    bool isNum;
    bool plain;
    uint64_t val;
};

}  // namespace

PlayParse parsePlay(const char* body, size_t len, uint16_t& index, uint16_t& id, bool& hasId) {
    hasId = false;
    index = 0;
    id = 0;
    if (body == nullptr || len == 0) return {ParseErr::NoBody, nullptr};
    Member mi = {false, false, false, 0};
    Member md = {false, false, false, 0};
    bool unknown = false;
    Cur c = {body, body + len};
    skipWs(c);
    if (c.p >= c.e || *c.p != '{') return {ParseErr::InvalidJson, nullptr};
    ++c.p;
    skipWs(c);
    if (c.p < c.e && *c.p == '}') {
        ++c.p;
    } else {
        for (;;) {
            skipWs(c);
            char key[cfg::kWebKeyBytes];
            bool keyOver = false;
            if (!parseString(c, key, sizeof(key), &keyOver)) return {ParseErr::InvalidJson, nullptr};
            skipWs(c);
            if (c.p >= c.e || *c.p != ':') return {ParseErr::InvalidJson, nullptr};
            ++c.p;
            skipWs(c);
            Member* m = nullptr;
            if (!keyOver && strcmp(key, "index") == 0) m = &mi;
            else if (!keyOver && strcmp(key, "id") == 0) m = &md;
            if (m != nullptr) {
                if (m->has) return {ParseErr::InvalidJson, nullptr};  // дублікат ключа
                m->has = true;
                if (c.p < c.e && (*c.p == '-' || isDigit(*c.p))) {
                    m->isNum = true;
                    if (!scanNumber(c, m->plain, m->val)) return {ParseErr::InvalidJson, nullptr};
                } else if (!skipValue(c, 0)) {
                    return {ParseErr::InvalidJson, nullptr};
                }
            } else {
                unknown = true;
                if (!skipValue(c, 0)) return {ParseErr::InvalidJson, nullptr};
            }
            skipWs(c);
            if (c.p >= c.e) return {ParseErr::InvalidJson, nullptr};
            if (*c.p == ',') {
                ++c.p;
                continue;
            }
            if (*c.p == '}') {
                ++c.p;
                break;
            }
            return {ParseErr::InvalidJson, nullptr};
        }
    }
    skipWs(c);
    if (c.p != c.e) return {ParseErr::InvalidJson, nullptr};
    if (unknown) return {ParseErr::UnknownField, "unknown"};
    if (!mi.has) return {ParseErr::MissingField, "index"};
    if (!mi.isNum || !mi.plain) return {ParseErr::InvalidValue, "index"};
    if (md.has && (!md.isNum || !md.plain || md.val < 1 || md.val > 65535)) return {ParseErr::InvalidValue, "id"};
    if (mi.val > 65534) return {ParseErr::OutOfRange, "index"};
    index = static_cast<uint16_t>(mi.val);
    if (md.has) {
        id = static_cast<uint16_t>(md.val);
        hasId = true;
    }
    return {ParseErr::Ok, nullptr};
}

}  // namespace media_list_json

