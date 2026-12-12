// core/media_protocol.cpp [P1]: протокол S3 <-> media-модуль (proto_ver 6 з P8f-b; 5 з P8a). Чистий код без Arduino.

#include "core/media_protocol.h"

#include <stdio.h>
#include <string.h>

#include "config/media_list_config.h"

namespace media_proto {

namespace cfg = media_link_cfg;

// ---------------------------------------------------------------------------------------------
// Імена
// ---------------------------------------------------------------------------------------------
const char* sourceName(Source s) {
    switch (s) {
        case Source::Off: return "off";
        case Source::Bt: return "bt";
        case Source::Sd: return "sd";
        case Source::Usb: return "usb";
    }
    return "off";
}

const char* playStateName(PlayState s) {
    switch (s) {
        case PlayState::Idle: return "idle";
        case PlayState::Scan: return "scan";
        case PlayState::Play: return "play";
        case PlayState::Pause: return "pause";
        case PlayState::Stop: return "stop";
    }
    return "idle";
}

const char* btStatusName(BtStatus s) {
    switch (s) {
        case BtStatus::Disconnected: return "disconnected";
        case BtStatus::Connected: return "connected";
        case BtStatus::Pairing: return "pairing";
    }
    return "disconnected";
}

const char* lvlSlotName(LvlSlot s) {
    switch (s) {
        case LvlSlot::Bt: return "bt";
        case LvlSlot::Sd: return "sd";
        case LvlSlot::Usb: return "usb";
    }
    return "bt";
}

bool sourceFromName(const char* s, Source& out) {
    for (uint8_t i = 0; i <= static_cast<uint8_t>(Source::Usb); ++i) {
        if (strcmp(s, sourceName(static_cast<Source>(i))) == 0) {
            out = static_cast<Source>(i);
            return true;
        }
    }
    return false;
}

bool lvlSlotFromName(const char* s, LvlSlot& out) {
    for (uint8_t i = 0; i <= static_cast<uint8_t>(LvlSlot::Usb); ++i) {
        if (strcmp(s, lvlSlotName(static_cast<LvlSlot>(i))) == 0) {
            out = static_cast<LvlSlot>(i);
            return true;
        }
    }
    return false;
}

static bool playStateFromName(const char* s, PlayState& out) {
    for (uint8_t i = 0; i <= static_cast<uint8_t>(PlayState::Stop); ++i) {
        if (strcmp(s, playStateName(static_cast<PlayState>(i))) == 0) {
            out = static_cast<PlayState>(i);
            return true;
        }
    }
    return false;
}

static bool btStatusFromName(const char* s, BtStatus& out) {
    for (uint8_t i = 0; i <= static_cast<uint8_t>(BtStatus::Pairing); ++i) {
        if (strcmp(s, btStatusName(static_cast<BtStatus>(i))) == 0) {
            out = static_cast<BtStatus>(i);
            return true;
        }
    }
    return false;
}

uint8_t xorChecksum(const char* data, size_t len) {
    uint8_t x = 0;
    for (size_t i = 0; i < len; ++i) x ^= static_cast<uint8_t>(data[i]);
    return x;
}

// ---------------------------------------------------------------------------------------------
// Приймач кадрів
// ---------------------------------------------------------------------------------------------
namespace {

// Лише великі hex-цифри (розд. 2: «2 великі hex-цифри»).
int hexUpper(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Для %XX у текстових полях допускаємо обидва регістри.
int hexAny(uint8_t c) {
    const int u = hexUpper(c);
    if (u >= 0) return u;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

}  // namespace

void FrameParser::reset() {
    st_ = St::Idle;
    len_ = 0;
    xor_ = 0;
    hi_ = 0;
    csOk_ = false;
    memset(&c_, 0, sizeof(c_));
    body_[0] = '\0';
}

bool FrameParser::feed(uint8_t b, Frame& out) {
    // '$' у будь-якому місці перезапускає розбір (розд. 2).
    if (b == '$') {
        if (st_ == St::Body || st_ == St::Cs1 || st_ == St::Cs2 || st_ == St::Lf) {
            ++c_.malformed;
            ++c_.resync;
        } else if (st_ == St::Discard) {
            ++c_.resync;
        }
        st_ = St::Body;
        len_ = 0;
        xor_ = 0;
        return false;
    }

    switch (st_) {
        case St::Idle:
            if (b != '\r' && b != '\n') ++c_.noise;
            return false;

        case St::Discard:
            if (b == '\n') st_ = St::Idle;
            return false;

        case St::Body:
            if (b == '\r') return false;  // CR ігнорується
            if (b == '\n') {              // LF посеред тіла: кадр обірваний
                ++c_.malformed;
                st_ = St::Idle;
                return false;
            }
            if (b == '*') {
                st_ = St::Cs1;
                return false;
            }
            if (len_ >= cfg::kMaxBodyBytes) {  // 251-й байт тіла: кадр > 255 байтів
                ++c_.overflow;
                st_ = St::Discard;
                return false;
            }
            body_[len_++] = static_cast<char>(b);
            xor_ ^= b;
            return false;

        case St::Cs1: {
            const int h = hexUpper(b);
            if (h < 0) {
                ++c_.malformed;
                st_ = (b == '\n') ? St::Idle : St::Discard;
                return false;
            }
            hi_ = static_cast<uint8_t>(h);
            st_ = St::Cs2;
            return false;
        }

        case St::Cs2: {
            const int l = hexUpper(b);
            if (l < 0) {
                ++c_.malformed;
                st_ = (b == '\n') ? St::Idle : St::Discard;
                return false;
            }
            csOk_ = (static_cast<uint8_t>((hi_ << 4) | static_cast<uint8_t>(l)) == xor_);
            st_ = St::Lf;
            return false;
        }

        case St::Lf:
            if (b == '\r') return false;
            if (b == '\n') {
                st_ = St::Idle;
                if (!csOk_) {
                    ++c_.badChecksum;
                    return false;
                }
                memcpy(out.body, body_, len_);
                out.body[len_] = '\0';
                out.len = len_;
                ++c_.frames;
                return true;
            }
            ++c_.malformed;  // після суми має йти LF
            st_ = St::Discard;
            return false;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Розбір BODY
// ---------------------------------------------------------------------------------------------
bool splitFrame(const Frame& f, Message& m) {
    m.argc = 0;
    m.nameTooLong = false;
    m.name[0] = '\0';

    size_t i = 0;
    size_t n = 0;
    while (i < f.len && f.body[i] != ',') {
        if (n < cfg::kMaxNameBytes) {
            m.name[n] = f.body[i];
        } else {
            m.nameTooLong = true;
        }
        ++n;
        ++i;
    }
    if (n == 0) return false;
    m.name[n < cfg::kMaxNameBytes ? n : cfg::kMaxNameBytes] = '\0';

    size_t d = 0;
    while (i < f.len) {  // f.body[i] == ','
        ++i;
        if (m.argc >= cfg::kMaxArgs) return false;
        const size_t start = d;
        m.off[m.argc] = static_cast<uint16_t>(d);
        while (i < f.len && f.body[i] != ',') {
            const uint8_t c = static_cast<uint8_t>(f.body[i]);
            if (c == '%' && i + 2 < f.len) {
                const int h = hexAny(static_cast<uint8_t>(f.body[i + 1]));
                const int l = hexAny(static_cast<uint8_t>(f.body[i + 2]));
                if (h >= 0 && l >= 0) {
                    m.data[d++] = static_cast<char>((h << 4) | l);
                    i += 3;
                    continue;
                }
            }
            m.data[d++] = static_cast<char>(c);
            ++i;
        }
        m.len[m.argc] = static_cast<uint16_t>(d - start);
        m.data[d++] = '\0';
        ++m.argc;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Події
// ---------------------------------------------------------------------------------------------
bool parseUnsigned(const char* s, uint32_t maxVal, uint32_t& out) {
    if (s == nullptr || *s == '\0') return false;
    uint64_t v = 0;
    for (const char* p = s; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        v = v * 10 + static_cast<uint64_t>(*p - '0');
        if (v > maxVal) return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
}

size_t copyUtf8Sanitized(char* dst, size_t cap, const char* src, size_t srcLen) {
    if (cap == 0) return 0;
    size_t w = 0;
    size_t i = 0;
    const size_t room = cap - 1;  // місце під '\0'
    while (i < srcLen) {
        const uint8_t b = static_cast<uint8_t>(src[i]);
        if (b < 0x20 || b == 0x7F) {  // керувальний -> пробіл
            if (w + 1 > room) break;
            dst[w++] = ' ';
            ++i;
            continue;
        }
        if (b < 0x80) {
            if (w + 1 > room) break;
            dst[w++] = static_cast<char>(b);
            ++i;
            continue;
        }
        // Багатобайтова послідовність: перевірка довжини, продовжень, надмірних кодувань, сурогатів.
        size_t n = 0;
        if (b >= 0xC2 && b <= 0xDF) n = 2;
        else if (b >= 0xE0 && b <= 0xEF) n = 3;
        else if (b >= 0xF0 && b <= 0xF4) n = 4;
        bool ok = (n != 0) && (i + n <= srcLen);
        if (ok) {
            for (size_t k = 1; k < n; ++k) {
                const uint8_t c = static_cast<uint8_t>(src[i + k]);
                if (c < 0x80 || c > 0xBF) {
                    ok = false;
                    break;
                }
            }
        }
        if (ok) {
            const uint8_t c1 = static_cast<uint8_t>(src[i + 1]);
            if (b == 0xE0 && c1 < 0xA0) ok = false;
            if (b == 0xED && c1 > 0x9F) ok = false;
            if (b == 0xF0 && c1 < 0x90) ok = false;
            if (b == 0xF4 && c1 > 0x8F) ok = false;
        }
        if (!ok) {  // некоректний байт -> '?', рухаємось на 1 байт
            if (w + 1 > room) break;
            dst[w++] = '?';
            ++i;
            continue;
        }
        if (w + n > room) break;  // не влазить: обрізаємо по межі символу
        memcpy(dst + w, src + i, n);
        w += n;
        i += n;
    }
    dst[w] = '\0';
    return w;
}

namespace {

bool nameIs(const Message& m, const char* name) {
    return !m.nameTooLong && strcmp(m.name, name) == 0;
}

bool parseFlag(const char* s, bool& out) {
    uint32_t v = 0;
    if (!parseUnsigned(s, 1, v)) return false;
    out = (v != 0);
    return true;
}

void putText(char* dst, const Message& m, uint8_t idx) {
    copyUtf8Sanitized(dst, cfg::kEventTextMax, m.arg(idx), m.len[idx]);
}

}  // namespace

ParseStatus parseEvent(const Message& m, Event& e) {
    memset(&e, 0, sizeof(e));
    e.type = EventType::Unknown;

    if (nameIs(m, "HB")) {
        uint32_t v = 0;
        if (m.argc != 1 || !parseUnsigned(m.arg(0), 65535, v)) return ParseStatus::BadArgs;
        e.type = EventType::Hb;
        e.hbSeq = static_cast<uint16_t>(v);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "READY")) {
        uint32_t v = 0;
        if (m.argc != 2 || !parseUnsigned(m.arg(1), 65535, v)) return ParseStatus::BadArgs;
        e.type = EventType::Ready;
        e.proto = static_cast<uint16_t>(v);
        putText(e.s0, m, 0);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "STATE")) {
        Source src;
        PlayState ps;
        bool shuf = false;
        uint32_t rep = 0;
        if (m.argc != 4 || !sourceFromName(m.arg(0), src) || !playStateFromName(m.arg(1), ps) ||
            !parseFlag(m.arg(2), shuf) || !parseUnsigned(m.arg(3), cfg::kRepeatMax, rep)) {
            return ParseStatus::BadArgs;
        }
        e.type = EventType::State;
        e.src = src;
        e.play = ps;
        e.shuffle = shuf;
        e.repeat = static_cast<uint8_t>(rep);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "MEDIA")) {
        bool sd = false;
        bool usb = false;
        if (m.argc != 2 || !parseFlag(m.arg(0), sd) || !parseFlag(m.arg(1), usb)) return ParseStatus::BadArgs;
        e.type = EventType::Media;
        e.sd = sd;
        e.usb = usb;
        return ParseStatus::Ok;
    }
    if (nameIs(m, "BT")) {
        BtStatus bs;
        if (m.argc != 2 || !btStatusFromName(m.arg(0), bs)) return ParseStatus::BadArgs;
        e.type = EventType::Bt;
        e.bt = bs;
        putText(e.s0, m, 1);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "META")) {
        if (m.argc != 3) return ParseStatus::BadArgs;
        e.type = EventType::Meta;
        putText(e.s0, m, 0);
        putText(e.s1, m, 1);
        putText(e.s2, m, 2);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "SCOPE") || nameIs(m, "AUTOSTART")) {
        bool f = false;
        if (m.argc != 1 || !parseFlag(m.arg(0), f)) return ParseStatus::BadArgs;
        e.type = nameIs(m, "SCOPE") ? EventType::Scope : EventType::Autostart;
        e.flag = f;
        return ParseStatus::Ok;
    }
    if (nameIs(m, "TRACK")) {
        uint32_t n = 0;
        uint32_t t = 0;
        if (m.argc != 2 || !parseUnsigned(m.arg(0), 65535, n) || !parseUnsigned(m.arg(1), 65535, t)) {
            return ParseStatus::BadArgs;
        }
        e.type = EventType::Track;
        e.track = static_cast<uint16_t>(n);
        e.total = static_cast<uint16_t>(t);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "FOLDER")) {
        uint32_t t = 0;
        if (m.argc != 2 || !parseUnsigned(m.arg(1), 65535, t)) return ParseStatus::BadArgs;
        e.type = EventType::Folder;
        e.total = static_cast<uint16_t>(t);
        putText(e.s0, m, 0);
        return ParseStatus::Ok;
    }
    if (nameIs(m, "TIME")) {
        uint32_t p = 0;
        uint32_t d = 0;
        if (m.argc != 2 || !parseUnsigned(m.arg(0), 0xFFFFFFFFu, p) || !parseUnsigned(m.arg(1), 0xFFFFFFFFu, d)) {
            return ParseStatus::BadArgs;
        }
        e.type = EventType::Time;
        e.posSec = p;
        e.durSec = d;
        return ParseStatus::Ok;
    }
    if (nameIs(m, "LISTID")) {  // [P8a] розд. 5: LISTID,<id>,<треків>,<папок>,<обрізано>
        uint32_t id = 0;
        uint32_t tr = 0;
        uint32_t fo = 0;
        bool trunc = false;
        if (m.argc != 4 || !parseUnsigned(m.arg(0), 65535, id) || !parseUnsigned(m.arg(1), 65535, tr) ||
            !parseUnsigned(m.arg(2), 65535, fo) || !parseFlag(m.arg(3), trunc)) {
            return ParseStatus::BadArgs;
        }
        e.type = EventType::ListId;
        e.listId = static_cast<uint16_t>(id);
        // id = 0 -> «списку немає», решта полів 0 (розд. 5); чужі значення в цьому випадку ігноруємо.
        e.listTracks = (id == 0) ? 0 : static_cast<uint16_t>(tr);
        e.listFolders = (id == 0) ? 0 : static_cast<uint16_t>(fo);
        e.listTrunc = (id == 0) ? false : trunc;
        return ParseStatus::Ok;
    }
    if (nameIs(m, "ERR")) {
        if (m.argc < 1 || m.argc > 2) return ParseStatus::BadArgs;
        e.type = EventType::Err;
        putText(e.s0, m, 0);
        if (m.argc == 2) putText(e.s1, m, 1);
        return ParseStatus::Ok;
    }
    return ParseStatus::Unknown;
}

// ---------------------------------------------------------------------------------------------
// Команди
// ---------------------------------------------------------------------------------------------
Command cmd(CmdType t) {
    Command c;
    c.type = t;
    c.a = 0;
    c.b = 0;
    return c;
}

Command cmdArg(CmdType t, int a) {
    Command c = cmd(t);
    c.a = a;
    return c;
}

Command cmdSrc(Source s) {
    return cmdArg(CmdType::Src, static_cast<int>(s));
}

Command cmdLvl(LvlSlot slot, int db) {
    Command c = cmdArg(CmdType::Lvl, db);
    c.b = static_cast<int32_t>(slot);
    return c;
}

Command cmdList(uint16_t first, uint16_t count) {
    Command c = cmdArg(CmdType::List, first);
    c.b = count;
    return c;
}

Command cmdFList(uint16_t first, uint16_t count) {
    Command c = cmdArg(CmdType::FList, first);
    c.b = count;
    return c;
}

Command cmdPlayFile(uint16_t n, int listId) {
    Command c = cmdArg(CmdType::PlayFile, n);
    c.b = listId < 0 ? -1 : listId;
    return c;
}

bool validateCommand(const Command& c) {
    switch (c.type) {
        case CmdType::Hello: return c.a >= 0 && c.a <= 255;
        case CmdType::Hb: return c.a >= 0 && c.a <= 65535;
        case CmdType::Src: return c.a >= 0 && c.a <= static_cast<int>(Source::Usb);
        case CmdType::Shuf:
        case CmdType::Scope:
        case CmdType::Autostart: return c.a == 0 || c.a == 1;
        case CmdType::Rep: return c.a >= 0 && c.a <= cfg::kRepeatMax;
        case CmdType::Lvl:
            return c.a >= cfg::kLvlMinDb && c.a <= cfg::kLvlMaxDb && c.b >= 0 &&
                   c.b <= static_cast<int>(LvlSlot::Usb);
        case CmdType::List:
        case CmdType::FList:
            return c.a >= 1 && c.a <= 65535 && c.b >= 1 && c.b <= static_cast<int32_t>(media_list_cfg::kMaxCount);
        case CmdType::PlayFile: return c.a >= 1 && c.a <= 65535 && c.b >= -1 && c.b <= 65535;
        default: return true;  // команди без аргументів
    }
}

size_t encodeFrame(const char* body, size_t bodyLen, char* out, size_t cap) {
    const size_t need = bodyLen + cfg::kFrameOverheadBytes;
    if (need > cfg::kMaxFrameBytes || need > cap) return 0;
    static const char kHex[] = "0123456789ABCDEF";
    const uint8_t x = xorChecksum(body, bodyLen);
    size_t p = 0;
    out[p++] = '$';
    memcpy(out + p, body, bodyLen);
    p += bodyLen;
    out[p++] = '*';
    out[p++] = kHex[x >> 4];
    out[p++] = kHex[x & 0x0F];
    out[p++] = '\n';
    if (p < cap) out[p] = '\0';
    return p;
}

size_t encodeCommand(const Command& c, char* out, size_t cap) {
    if (!validateCommand(c)) return 0;
    char body[48];
    int n = 0;
    switch (c.type) {
        case CmdType::Hello: n = snprintf(body, sizeof(body), "HELLO,%d", c.a); break;
        case CmdType::Hb: n = snprintf(body, sizeof(body), "HB,%u", static_cast<unsigned>(c.a)); break;
        case CmdType::Get: n = snprintf(body, sizeof(body), "GET"); break;
        case CmdType::Src: n = snprintf(body, sizeof(body), "SRC,%s", sourceName(static_cast<Source>(c.a))); break;
        case CmdType::Play: n = snprintf(body, sizeof(body), "PLAY"); break;
        case CmdType::Pause: n = snprintf(body, sizeof(body), "PAUSE"); break;
        case CmdType::Toggle: n = snprintf(body, sizeof(body), "TOGGLE"); break;
        case CmdType::Stop: n = snprintf(body, sizeof(body), "STOP"); break;
        case CmdType::Next: n = snprintf(body, sizeof(body), "NEXT"); break;
        case CmdType::Prev: n = snprintf(body, sizeof(body), "PREV"); break;
        case CmdType::FNext: n = snprintf(body, sizeof(body), "FNEXT"); break;
        case CmdType::FPrev: n = snprintf(body, sizeof(body), "FPREV"); break;
        case CmdType::Shuf: n = snprintf(body, sizeof(body), "SHUF,%d", c.a); break;
        case CmdType::Rep: n = snprintf(body, sizeof(body), "REP,%d", c.a); break;
        case CmdType::Scope: n = snprintf(body, sizeof(body), "SCOPE,%d", c.a); break;
        case CmdType::Autostart: n = snprintf(body, sizeof(body), "AUTOSTART,%d", c.a); break;
        case CmdType::Lvl:
            n = snprintf(body, sizeof(body), "LVL,%s,%d", lvlSlotName(static_cast<LvlSlot>(c.b)), c.a);
            break;
        case CmdType::BtPair: n = snprintf(body, sizeof(body), "BTPAIR"); break;
        case CmdType::BtForget: n = snprintf(body, sizeof(body), "BTFORGET"); break;
        case CmdType::List: n = snprintf(body, sizeof(body), "LIST,%d,%d", c.a, c.b); break;
        case CmdType::FList: n = snprintf(body, sizeof(body), "FLIST,%d,%d", c.a, c.b); break;
        case CmdType::PlayFile:
            if (c.b < 0) n = snprintf(body, sizeof(body), "PLAYFILE,%d", c.a);
            else n = snprintf(body, sizeof(body), "PLAYFILE,%d,%d", c.a, c.b);
            break;
    }
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(body)) return 0;
    return encodeFrame(body, static_cast<size_t>(n), out, cap);
}

}  // namespace media_proto


