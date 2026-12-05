// core/player_settings_logic.cpp [P5a]: див. player_settings_logic.h. Без Arduino — збирається на ПК.

#include "core/player_settings_logic.h"

#include <stdio.h>
#include <string.h>

namespace player_settings {

namespace cfg = player_settings_cfg;

// ---------------------------------------------------------------------------------------------
// Імена, мапінг
// ---------------------------------------------------------------------------------------------
const char* slotName(Slot s) {
    switch (s) {
        case kSd:  return "sd";
        case kUsb: return "usb";
        case kBt:  return "bt";
        default:   return "sd";
    }
}

media_proto::LvlSlot slotToProto(Slot s) {
    switch (s) {
        case kSd:  return media_proto::LvlSlot::Sd;
        case kUsb: return media_proto::LvlSlot::Usb;
        case kBt:  return media_proto::LvlSlot::Bt;
        default:   return media_proto::LvlSlot::Sd;
    }
}

// ---------------------------------------------------------------------------------------------
// Модель
// ---------------------------------------------------------------------------------------------
Values makeUnset() {
    Values v;
    v.autostart = kAutoUnset;
    for (int i = 0; i < kSlotCount; ++i) v.lvl[i] = cfg::kUnsetLvl;
    return v;
}

bool isValidLvl(int v) {
    return v >= cfg::kLvlMinDb && v <= cfg::kLvlMaxDb;
}

bool isValid(const Values& v) {
    if (v.autostart != kAutoUnset && v.autostart != 0 && v.autostart != 1) return false;
    for (int i = 0; i < kSlotCount; ++i) {
        if (v.lvl[i] != cfg::kUnsetLvl && !isValidLvl(v.lvl[i])) return false;
    }
    return true;
}

Partial makePartial() {
    Partial p;
    p.hasAutostart = false;
    p.autostart = kAutoUnset;
    for (int i = 0; i < kSlotCount; ++i) {
        p.hasLvl[i] = false;
        p.lvl[i] = cfg::kUnsetLvl;
    }
    return p;
}

bool partialIsEmpty(const Partial& p) {
    if (p.hasAutostart) return false;
    for (int i = 0; i < kSlotCount; ++i) {
        if (p.hasLvl[i]) return false;
    }
    return true;
}

bool equal(const Values& a, const Values& b) {
    if (a.autostart != b.autostart) return false;
    for (int i = 0; i < kSlotCount; ++i) {
        if (a.lvl[i] != b.lvl[i]) return false;
    }
    return true;
}

bool merge(Values& v, const Partial& p) {
    const Values before = v;
    if (p.hasAutostart) v.autostart = p.autostart;
    for (int i = 0; i < kSlotCount; ++i) {
        if (p.hasLvl[i]) v.lvl[i] = p.lvl[i];
    }
    return !equal(before, v);
}

// ---------------------------------------------------------------------------------------------
// Blob NVS
// ---------------------------------------------------------------------------------------------
uint8_t crc8(const uint8_t* data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x07) : static_cast<uint8_t>(crc << 1);
    }
    return crc;
}

void encodeBlob(const Values& v, uint8_t out[cfg::kBlobBytes]) {
    out[0] = cfg::kBlobVersion;
    out[1] = (v.autostart == 1) ? cfg::kBlobAutoTrue : (v.autostart == 0 ? cfg::kBlobAutoFalse : cfg::kBlobAutoUnset);
    for (int i = 0; i < kSlotCount; ++i) out[2 + i] = static_cast<uint8_t>(v.lvl[i]);
    out[cfg::kBlobBytes - 1] = crc8(out, cfg::kBlobBytes - 1);
}

bool decodeBlob(const uint8_t* data, size_t len, Values& out) {
    out = makeUnset();
    if (data == nullptr || len != cfg::kBlobBytes) return false;
    if (data[0] != cfg::kBlobVersion) return false;
    if (data[cfg::kBlobBytes - 1] != crc8(data, cfg::kBlobBytes - 1)) return false;
    Values v = makeUnset();
    switch (data[1]) {
        case cfg::kBlobAutoUnset: v.autostart = kAutoUnset; break;
        case cfg::kBlobAutoFalse: v.autostart = 0; break;
        case cfg::kBlobAutoTrue:  v.autostart = 1; break;
        default: return false;
    }
    for (int i = 0; i < kSlotCount; ++i) {
        v.lvl[i] = static_cast<int8_t>(data[2 + i]);
        if (v.lvl[i] != cfg::kUnsetLvl && !isValidLvl(v.lvl[i])) return false;
    }
    out = v;
    return true;
}

// Пакування: біти 0..1 autostart (0 unset, 1 false, 2 true); далі по 7 біт на слот: 0 = unset, інакше db - kLvlMinDb + 1.
uint32_t pack(const Values& v) {
    uint32_t w = (v.autostart == 1) ? 2u : (v.autostart == 0 ? 1u : 0u);
    for (int i = 0; i < kSlotCount; ++i) {
        uint32_t f = 0;
        if (v.lvl[i] != cfg::kUnsetLvl && isValidLvl(v.lvl[i])) f = static_cast<uint32_t>(v.lvl[i] - cfg::kLvlMinDb + 1);
        w |= f << (2 + 7 * i);
    }
    return w;
}

Values unpack(uint32_t w) {
    Values v = makeUnset();
    const uint32_t a = w & 3u;
    v.autostart = (a == 2u) ? 1 : (a == 1u ? 0 : kAutoUnset);
    for (int i = 0; i < kSlotCount; ++i) {
        const uint32_t f = (w >> (2 + 7 * i)) & 0x7Fu;
        if (f != 0) {
            const int db = static_cast<int>(f) - 1 + cfg::kLvlMinDb;
            if (isValidLvl(db)) v.lvl[i] = static_cast<int8_t>(db);
        }
    }
    return v;
}

// ---------------------------------------------------------------------------------------------
// План відправки
// ---------------------------------------------------------------------------------------------
InitialPlan planInitial(const Values& v) {
    InitialPlan p;
    memset(&p, 0, sizeof(p));
    if (v.autostart == 0 || v.autostart == 1) {
        p.sendAutostart = true;
        p.autostart = (v.autostart == 1);
        p.any = true;
    }
    for (int i = 0; i < kSlotCount; ++i) {
        if (v.lvl[i] != cfg::kUnsetLvl && isValidLvl(v.lvl[i])) {
            p.sendLvl[i] = true;
            p.lvl[i] = v.lvl[i];
            p.any = true;
        }
    }
    return p;
}

// ---------------------------------------------------------------------------------------------
// Строгий розбір JSON
// ---------------------------------------------------------------------------------------------
const char* errorCode(ParseErr e) {
    switch (e) {
        case ParseErr::Ok:           return nullptr;
        case ParseErr::NoBody:       return "no_body";
        case ParseErr::InvalidJson:  return "invalid_json";
        case ParseErr::UnknownField: return "unknown_field";
        case ParseErr::MissingField: return "missing_field";
        case ParseErr::InvalidValue: return "invalid_value";
        case ParseErr::OutOfRange:   return "out_of_range";
    }
    return "invalid_json";
}

namespace {

struct Lex {
    const char* p;
    const char* e;
    bool atEnd() const { return p >= e; }
    void ws() {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    }
};

ParseResult res(ParseErr e, const char* f = nullptr) {
    ParseResult r;
    r.err = e;
    r.field = f;
    return r;
}

// Ключ або рядкове значення без escape-послідовностей. esc = true, якщо був '\\' (такий ключ не збігається з відомими).
// false — синтаксична помилка (не закрито / керувальний символ).
bool readString(Lex& lx, char* buf, size_t cap, size_t& n, bool& esc) {
    n = 0;
    esc = false;
    if (lx.atEnd() || *lx.p != '"') return false;
    ++lx.p;
    while (lx.p < lx.e) {
        const unsigned char c = static_cast<unsigned char>(*lx.p);
        if (c == '"') {
            ++lx.p;
            if (n < cap) buf[n] = '\0';
            return true;
        }
        if (c < 0x20) return false;
        if (c == '\\') {
            esc = true;
            ++lx.p;
            if (lx.atEnd()) return false;
            ++lx.p;
            continue;
        }
        if (n + 1 < cap) buf[n] = static_cast<char>(c);
        ++n;
        ++lx.p;
    }
    return false;
}

bool keyIs(const char* buf, size_t n, bool esc, const char* name) {
    return !esc && n == strlen(name) && memcmp(buf, name, n) == 0;
}

// Після значення: ws, далі ',' або '}' (не споживає). false — синтаксична помилка.
bool afterValueOk(Lex& lx) {
    lx.ws();
    return !lx.atEnd() && (*lx.p == ',' || *lx.p == '}');
}

bool matchLiteral(Lex& lx, const char* lit) {
    const size_t n = strlen(lit);
    if (static_cast<size_t>(lx.e - lx.p) < n || memcmp(lx.p, lit, n) != 0) return false;
    lx.p += n;
    return true;
}

enum class Tok : uint8_t { Null, True, False, Int, BadType, BadJson, TooBig };
struct TokVal {
    Tok t;
    int v;
};

// Значення: null / true / false / ціле. Рядок, обʼєкт, масив, дріб, експонента -> BadType. Сміття -> BadJson.
TokVal readScalar(Lex& lx) {
    TokVal r{Tok::BadJson, 0};
    lx.ws();
    if (lx.atEnd()) return r;
    const char c = *lx.p;
    if (c == 'n') { if (matchLiteral(lx, "null")) r.t = Tok::Null; return r; }
    if (c == 't') { if (matchLiteral(lx, "true")) r.t = Tok::True; return r; }
    if (c == 'f') { if (matchLiteral(lx, "false")) r.t = Tok::False; return r; }
    if (c == '"' || c == '{' || c == '[') { r.t = Tok::BadType; return r; }
    if (c == '-' || (c >= '0' && c <= '9')) {
        bool neg = false;
        if (c == '-') { neg = true; ++lx.p; }
        if (lx.atEnd() || *lx.p < '0' || *lx.p > '9') return r;  // "-" без цифр
        const bool lead0 = (*lx.p == '0');
        int digits = 0;
        long val = 0;
        while (!lx.atEnd() && *lx.p >= '0' && *lx.p <= '9') {
            if (digits < 9) val = val * 10 + (*lx.p - '0');
            ++digits;
            ++lx.p;
        }
        if (lead0 && digits > 1) { r.t = Tok::BadJson; return r; }  // "01" — не JSON
        if (!lx.atEnd() && (*lx.p == '.' || *lx.p == 'e' || *lx.p == 'E')) { r.t = Tok::BadType; return r; }
        if (digits > 6) { r.t = Tok::TooBig; return r; }
        r.t = Tok::Int;
        r.v = static_cast<int>(neg ? -val : val);
        return r;
    }
    return r;
}

// Тіло вкладеного обʼєкта "lvl": {"sd":N|null, ...}. Виклик після споживання '{'.
ParseResult parseLvlObject(Lex& lx, Partial& out) {
    lx.ws();
    if (!lx.atEnd() && *lx.p == '}') return res(ParseErr::MissingField, "lvl");
    bool seen[kSlotCount] = {false, false, false};
    static const char* const kFieldNames[kSlotCount] = {"lvl.sd", "lvl.usb", "lvl.bt"};
    for (;;) {
        lx.ws();
        char key[8];
        size_t kn = 0;
        bool esc = false;
        if (!readString(lx, key, sizeof(key), kn, esc)) return res(ParseErr::InvalidJson);
        lx.ws();
        if (lx.atEnd() || *lx.p != ':') return res(ParseErr::InvalidJson);
        ++lx.p;
        int slot = -1;
        for (int i = 0; i < kSlotCount; ++i) {
            if (keyIs(key, kn, esc, slotName(static_cast<Slot>(i)))) slot = i;
        }
        if (slot < 0) return res(ParseErr::UnknownField, "unknown");
        if (seen[slot]) return res(ParseErr::InvalidJson);
        seen[slot] = true;
        const TokVal t = readScalar(lx);
        if (t.t == Tok::BadJson) return res(ParseErr::InvalidJson);
        if (t.t == Tok::Null) {
            out.hasLvl[slot] = true;
            out.lvl[slot] = cfg::kUnsetLvl;
        } else if (t.t == Tok::Int) {
            if (!isValidLvl(t.v)) return res(ParseErr::OutOfRange, kFieldNames[slot]);
            out.hasLvl[slot] = true;
            out.lvl[slot] = static_cast<int8_t>(t.v);
        } else if (t.t == Tok::TooBig) {
            return res(ParseErr::OutOfRange, kFieldNames[slot]);
        } else {
            return res(ParseErr::InvalidValue, kFieldNames[slot]);
        }
        if (!afterValueOk(lx)) return res(ParseErr::InvalidJson);
        if (*lx.p == ',') { ++lx.p; continue; }
        ++lx.p;  // '}'
        return res(ParseErr::Ok);
    }
}

// Після '}' кореневого обʼєкта лише пробіли.
bool onlyWsLeft(Lex& lx) {
    lx.ws();
    return lx.atEnd();
}

}  // namespace

ParseResult parseSettings(const char* body, size_t len, Partial& out) {
    out = makePartial();
    if (body == nullptr || len == 0) return res(ParseErr::NoBody);
    Lex lx{body, body + len};
    lx.ws();
    if (lx.atEnd()) return res(ParseErr::NoBody);
    if (*lx.p != '{') return res(ParseErr::InvalidJson);
    ++lx.p;
    lx.ws();
    if (!lx.atEnd() && *lx.p == '}') return res(ParseErr::MissingField, "settings");
    bool seenAuto = false;
    bool seenLvl = false;
    for (;;) {
        lx.ws();
        char key[12];
        size_t kn = 0;
        bool esc = false;
        if (!readString(lx, key, sizeof(key), kn, esc)) return res(ParseErr::InvalidJson);
        lx.ws();
        if (lx.atEnd() || *lx.p != ':') return res(ParseErr::InvalidJson);
        ++lx.p;
        if (keyIs(key, kn, esc, "autostart")) {
            if (seenAuto) return res(ParseErr::InvalidJson);
            seenAuto = true;
            const TokVal t = readScalar(lx);
            if (t.t == Tok::BadJson) return res(ParseErr::InvalidJson);
            if (t.t == Tok::True) { out.hasAutostart = true; out.autostart = 1; }
            else if (t.t == Tok::False) { out.hasAutostart = true; out.autostart = 0; }
            else if (t.t == Tok::Null) { out.hasAutostart = true; out.autostart = kAutoUnset; }
            else return res(ParseErr::InvalidValue, "autostart");
        } else if (keyIs(key, kn, esc, "lvl")) {
            if (seenLvl) return res(ParseErr::InvalidJson);
            seenLvl = true;
            lx.ws();
            if (lx.atEnd() || *lx.p != '{') {
                if (lx.atEnd()) return res(ParseErr::InvalidJson);
                return res(ParseErr::InvalidValue, "lvl");
            }
            ++lx.p;
            const ParseResult r = parseLvlObject(lx, out);
            if (r.err != ParseErr::Ok) return r;
        } else {
            return res(ParseErr::UnknownField, "unknown");
        }
        if (!afterValueOk(lx)) return res(ParseErr::InvalidJson);
        if (*lx.p == ',') { ++lx.p; continue; }
        ++lx.p;  // '}'
        break;
    }
    if (!onlyWsLeft(lx)) return res(ParseErr::InvalidJson);
    return res(ParseErr::Ok);
}

ParseResult parseBt(const char* body, size_t len, BtAction& out) {
    out = BtAction::Pair;
    if (body == nullptr || len == 0) return res(ParseErr::NoBody);
    Lex lx{body, body + len};
    lx.ws();
    if (lx.atEnd()) return res(ParseErr::NoBody);
    if (*lx.p != '{') return res(ParseErr::InvalidJson);
    ++lx.p;
    lx.ws();
    if (!lx.atEnd() && *lx.p == '}') return res(ParseErr::MissingField, "action");
    bool seen = false;
    bool have = false;
    for (;;) {
        lx.ws();
        char key[12];
        size_t kn = 0;
        bool esc = false;
        if (!readString(lx, key, sizeof(key), kn, esc)) return res(ParseErr::InvalidJson);
        lx.ws();
        if (lx.atEnd() || *lx.p != ':') return res(ParseErr::InvalidJson);
        ++lx.p;
        if (!keyIs(key, kn, esc, "action")) return res(ParseErr::UnknownField, "unknown");
        if (seen) return res(ParseErr::InvalidJson);
        seen = true;
        lx.ws();
        if (lx.atEnd()) return res(ParseErr::InvalidJson);
        if (*lx.p != '"') {
            const TokVal t = readScalar(lx);
            if (t.t == Tok::BadJson) return res(ParseErr::InvalidJson);
            return res(ParseErr::InvalidValue, "action");
        }
        char val[10];
        size_t vn = 0;
        bool vesc = false;
        if (!readString(lx, val, sizeof(val), vn, vesc)) return res(ParseErr::InvalidJson);
        if (!vesc && vn == 4 && memcmp(val, "pair", 4) == 0) { out = BtAction::Pair; have = true; }
        else if (!vesc && vn == 6 && memcmp(val, "forget", 6) == 0) { out = BtAction::Forget; have = true; }
        else return res(ParseErr::InvalidValue, "action");
        if (!afterValueOk(lx)) return res(ParseErr::InvalidJson);
        if (*lx.p == ',') { ++lx.p; continue; }
        ++lx.p;
        break;
    }
    if (!onlyWsLeft(lx)) return res(ParseErr::InvalidJson);
    return have ? res(ParseErr::Ok) : res(ParseErr::MissingField, "action");
}

// ---------------------------------------------------------------------------------------------
// JSON GET
// ---------------------------------------------------------------------------------------------
size_t buildSettingsJson(char* out, size_t cap, const Values& v) {
    if (out == nullptr || cap == 0) return 0;
    char a[8];
    if (v.autostart == 1) snprintf(a, sizeof(a), "true");
    else if (v.autostart == 0) snprintf(a, sizeof(a), "false");
    else snprintf(a, sizeof(a), "null");
    char l[kSlotCount][8];
    for (int i = 0; i < kSlotCount; ++i) {
        if (v.lvl[i] != cfg::kUnsetLvl && isValidLvl(v.lvl[i])) snprintf(l[i], sizeof(l[i]), "%d", static_cast<int>(v.lvl[i]));
        else snprintf(l[i], sizeof(l[i]), "null");
    }
    const int n = snprintf(out, cap, "{\"autostart\":%s,\"lvl\":{\"sd\":%s,\"usb\":%s,\"bt\":%s},\"lvlMin\":%d,\"lvlMax\":%d}", a,
                           l[kSd], l[kUsb], l[kBt], cfg::kLvlMinDb, cfg::kLvlMaxDb);
    if (n <= 0 || static_cast<size_t>(n) >= cap) {
        out[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(n);
}

// ---------------------------------------------------------------------------------------------
// BT
// ---------------------------------------------------------------------------------------------
BtVerdict checkBtAction(BtAction a, bool linkOnline, media_proto::Source src, media_proto::BtStatus bt) {
    if (!linkOnline) return BtVerdict::LinkNotOnline;
    if (a == BtAction::Forget) return BtVerdict::Ok;  // BTFORGET діє в будь-якому стані
    if (src != media_proto::Source::Bt) return BtVerdict::NotBtSource;
    if (bt == media_proto::BtStatus::Connected) return BtVerdict::BtBusy;
    return BtVerdict::Ok;
}

const char* btVerdictCode(BtVerdict v) {
    switch (v) {
        case BtVerdict::Ok:            return nullptr;
        case BtVerdict::LinkNotOnline: return "link_not_online";
        case BtVerdict::NotBtSource:   return "not_bt_source";
        case BtVerdict::BtBusy:        return "bt_busy";
    }
    return "link_not_online";
}

// ---------------------------------------------------------------------------------------------
// Пауза після лінку
// ---------------------------------------------------------------------------------------------
void gateInit(PauseGate& g, uint32_t currentEpoch) {
    g.seenEpoch = currentEpoch;
    g.pending = false;
    g.startMs = 0;
}

bool gateWantsState(const PauseGate& g, uint32_t epoch, bool online) {
    return online && (epoch != g.seenEpoch || g.pending);
}

bool gateStep(PauseGate& g, uint32_t nowMs, uint32_t epoch, bool online, bool onPlayerActive,
              media_proto::PlayState play, uint32_t windowMs) {
    if (epoch != g.seenEpoch) {
        g.seenEpoch = epoch;
        g.pending = true;
        g.startMs = nowMs;
    }
    if (!g.pending) return false;
    if (!online || onPlayerActive) {
        g.pending = false;
        return false;
    }
    if (static_cast<uint32_t>(nowMs - g.startMs) > windowMs) {
        g.pending = false;
        return false;
    }
    if (play == media_proto::PlayState::Play || play == media_proto::PlayState::Scan) {
        g.pending = false;
        return true;
    }
    // Pause / Stop — стан модуля уже відомий і він не грає: рішення прийнято (PAUSE дав би ERR bad_state).
    // Idle — може бути «STATE ще не прийшов» (після READY модуль шле повний стан): чекаємо до кінця вікна.
    if (play != media_proto::PlayState::Idle) g.pending = false;
    return false;
}

}  // namespace player_settings
