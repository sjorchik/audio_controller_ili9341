// test/player_json_test.cpp [P4a]: net/player_json.* на ПК.
//   g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -Isrc -Itest/stubs test/player_json_test.cpp src/net/player_json.cpp -o /tmp/player_json_test
//   /tmp/player_json_test
// Додатково (звірка імен із media_proto::*Name; потрібен src/core/media_protocol.cpp):
//   ... -DPLAYER_JSON_CROSSCHECK src/core/media_protocol.cpp ...

#include <stdio.h>
#include <string.h>

#include <map>
#include <string>

#include "config/web_media_config.h"
#include "net/player_json.h"

namespace {

int g_fail = 0;
int g_checks = 0;

#define CHECK(c)                                                          \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(c)) {                                                       \
            ++g_fail;                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);           \
        }                                                                 \
    } while (0)

// --- Мінімальний незалежний JSON-розбирач плоского об'єкта: значення -> рядок (рядки декодуються в UTF-8) ---
struct Flat {
    bool valid = false;
    std::map<std::string, std::string> v;
};

struct P {
    const char* p;
    const char* e;
};

void ws(P& s) { while (s.p < s.e && (*s.p == ' ' || *s.p == '\n' || *s.p == '\t' || *s.p == '\r')) ++s.p; }

void appendUtf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += static_cast<char>(cp);
    else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    else { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
}

bool str(P& s, std::string& out) {
    out.clear();
    if (s.p >= s.e || *s.p != '"') return false;
    ++s.p;
    while (s.p < s.e) {
        unsigned char c = static_cast<unsigned char>(*s.p++);
        if (c == '"') return true;
        if (c < 0x20) return false;  // сирий керувальний символ у рядку = невалідний JSON
        if (c != '\\') { out += static_cast<char>(c); continue; }
        if (s.p >= s.e) return false;
        char x = *s.p++;
        switch (x) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (s.e - s.p < 4) return false;
                unsigned cp = 0;
                for (int i = 0; i < 4; ++i) {
                    char h = s.p[i];
                    unsigned d = (h >= '0' && h <= '9') ? h - '0' : (h >= 'a' && h <= 'f') ? h - 'a' + 10 : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : 99;
                    if (d == 99) return false;
                    cp = cp * 16 + d;
                }
                s.p += 4;
                appendUtf8(out, cp);
                break;
            }
            default: return false;
        }
    }
    return false;
}

// Перевірка, що рядок — коректний UTF-8 (без сурогатів / overlong).
bool utf8Ok(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        if (n == 0 || i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k) if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

Flat parseFlat(const char* json) {
    Flat f;
    P s = {json, json + strlen(json)};
    ws(s);
    if (s.p >= s.e || *s.p != '{') return f;
    ++s.p;
    for (;;) {
        ws(s);
        std::string k;
        if (!str(s, k)) return f;
        ws(s);
        if (s.p >= s.e || *s.p != ':') return f;
        ++s.p;
        ws(s);
        std::string val;
        if (s.p < s.e && *s.p == '"') {
            if (!str(s, val)) return f;
            val = "s:" + val;
        } else {
            const char* b = s.p;
            while (s.p < s.e && *s.p != ',' && *s.p != '}') ++s.p;
            val = std::string("r:") + std::string(b, s.p);
        }
        if (f.v.count(k)) return f;  // дублікат ключа у вихідному JSON — помилка
        f.v[k] = val;
        ws(s);
        if (s.p >= s.e) return f;
        if (*s.p == ',') { ++s.p; continue; }
        if (*s.p == '}') { ++s.p; break; }
        return f;
    }
    ws(s);
    f.valid = (s.p == s.e);
    return f;
}

std::string S(const Flat& f, const char* k) { auto it = f.v.find(k); return it == f.v.end() ? "<none>" : it->second; }

PlayerInfo base() {
    PlayerInfo p;
    memset(&p, 0, sizeof(p));
    p.link = LinkState::Online;
    p.source = media_proto::Source::Sd;
    p.play = media_proto::PlayState::Play;
    p.shuffle = true;
    p.repeat = 2;
    p.scopeKnown = true;   // [P4c-a] base(): scope = all
    p.scopeFolder = false;
    p.sdMounted = true;
    p.usbPresent = false;
    p.bt = media_proto::BtStatus::Disconnected;
    p.trackNo = 3;
    p.trackTotal = 12;
    p.posSec = 61;
    p.durSec = 200;
    p.timeRxMs = 1000;
    p.errCount = 2;
    strcpy(p.errCode, "no_media");
    strcpy(p.artist, "Artist");
    strcpy(p.title, "Title");
    strcpy(p.album, "Album");
    strcpy(p.fwVersion, "1.2.3");
    return p;
}

Flat built(const PlayerInfo& p, bool active, uint32_t now, size_t* lenOut = nullptr, size_t cap = web_media_cfg::kJsonBufBytes) {
    static char buf[4096];
    memset(buf, 0x55, sizeof(buf));
    const size_t n = player_json::build(buf, cap, p, active, now);
    if (lenOut) *lenOut = n;
    if (n == 0) return Flat();
    CHECK(strlen(buf) == n);
    CHECK(n < cap);
    return parseFlat(buf);
}

// ----------------------------------------------------------------------------------------------
void testNames() {
    using namespace player_json;
    CHECK(!strcmp(jsonLink(LinkState::Offline), "offline"));
    CHECK(!strcmp(jsonLink(LinkState::Handshake), "handshake"));
    CHECK(!strcmp(jsonLink(LinkState::Online), "online"));
    CHECK(!strcmp(jsonLink(LinkState::Incompatible), "incompatible"));
    CHECK(!strcmp(jsonLink(static_cast<LinkState>(99)), "offline"));
    CHECK(!strcmp(jsonSource(media_proto::Source::Off), "none"));
    CHECK(!strcmp(jsonSource(media_proto::Source::Bt), "bt"));
    CHECK(!strcmp(jsonSource(media_proto::Source::Sd), "sd"));
    CHECK(!strcmp(jsonSource(media_proto::Source::Usb), "usb"));
    CHECK(!strcmp(jsonSource(static_cast<media_proto::Source>(77)), "none"));
    CHECK(!strcmp(jsonState(media_proto::PlayState::Idle), "idle"));
    CHECK(!strcmp(jsonState(media_proto::PlayState::Scan), "scan"));
    CHECK(!strcmp(jsonState(media_proto::PlayState::Play), "play"));
    CHECK(!strcmp(jsonState(media_proto::PlayState::Pause), "pause"));
    CHECK(!strcmp(jsonState(media_proto::PlayState::Stop), "stop"));
    CHECK(!strcmp(jsonState(static_cast<media_proto::PlayState>(55)), "idle"));
    CHECK(!strcmp(jsonBt(media_proto::BtStatus::Disconnected), "disconnected"));
    CHECK(!strcmp(jsonBt(media_proto::BtStatus::Connected), "connected"));
    CHECK(!strcmp(jsonBt(media_proto::BtStatus::Pairing), "pairing"));
    CHECK(!strcmp(jsonBt(static_cast<media_proto::BtStatus>(9)), "disconnected"));
    CHECK(!strcmp(jsonRepeat(0), "off"));
    CHECK(!strcmp(jsonRepeat(1), "one"));
    CHECK(!strcmp(jsonRepeat(2), "all"));
    CHECK(!strcmp(jsonRepeat(3), "off"));
    CHECK(!strcmp(jsonRepeat(255), "off"));
#ifdef PLAYER_JSON_CROSSCHECK
    // Імена станів / BT збігаються з media_proto (джерело — лише "off" -> "none").
    for (int i = 0; i <= 4; ++i) CHECK(!strcmp(jsonState(static_cast<media_proto::PlayState>(i)), media_proto::playStateName(static_cast<media_proto::PlayState>(i))));
    for (int i = 0; i <= 2; ++i) CHECK(!strcmp(jsonBt(static_cast<media_proto::BtStatus>(i)), media_proto::btStatusName(static_cast<media_proto::BtStatus>(i))));
    for (int i = 1; i <= 3; ++i) CHECK(!strcmp(jsonSource(static_cast<media_proto::Source>(i)), media_proto::sourceName(static_cast<media_proto::Source>(i))));
    for (int i = 0; i <= 3; ++i) CHECK(!strcmp(jsonLink(static_cast<LinkState>(i)), linkStateName(static_cast<LinkState>(i))));
#endif
}

void testBasic() {
    PlayerInfo p = base();
    Flat f = built(p, true, 3500);
    CHECK(f.valid);
    CHECK(S(f, "active") == "r:true");
    CHECK(S(f, "link") == "s:online");
    CHECK(S(f, "source") == "s:sd");
    CHECK(S(f, "state") == "s:play");
    CHECK(S(f, "shuffle") == "r:true");
    CHECK(S(f, "repeat") == "s:all");
    CHECK(S(f, "sd") == "r:true");
    CHECK(S(f, "usb") == "r:false");
    CHECK(S(f, "bt") == "s:disconnected");
    CHECK(S(f, "track") == "r:3");
    CHECK(S(f, "total") == "r:12");
    CHECK(S(f, "posMs") == "r:61000");
    CHECK(S(f, "durMs") == "r:200000");
    CHECK(S(f, "ageMs") == "r:2500");
    CHECK(S(f, "errCount") == "r:2");
    CHECK(S(f, "errCode") == "s:no_media");
    CHECK(S(f, "artist") == "s:Artist");
    CHECK(S(f, "title") == "s:Title");
    CHECK(S(f, "album") == "s:Album");
    CHECK(S(f, "btName") == "s:");
    CHECK(S(f, "fw") == "s:1.2.3");
    CHECK(S(f, "scope") == "s:all");  // [P4c-a]
    CHECK(f.v.size() == 22);          // [P4c-a] було 21 (+ scope)
}

void testInactive() {
    PlayerInfo p = base();
    // Не активний (інший вхід / standby): лише link; решта нулі.
    Flat f = built(p, false, 5000);
    CHECK(f.valid);
    CHECK(S(f, "active") == "r:false");
    CHECK(S(f, "link") == "s:online");
    CHECK(S(f, "source") == "s:none");
    CHECK(S(f, "state") == "s:idle");
    CHECK(S(f, "shuffle") == "r:false");
    CHECK(S(f, "repeat") == "s:off");
    CHECK(S(f, "sd") == "r:false");
    CHECK(S(f, "track") == "r:0");
    CHECK(S(f, "posMs") == "r:0");
    CHECK(S(f, "ageMs") == "r:0");
    CHECK(S(f, "errCount") == "r:0");
    CHECK(S(f, "artist") == "s:");
    CHECK(S(f, "title") == "s:");
    CHECK(S(f, "fw") == "s:");
    // Активний, але не Online: усе нулі, link справжній.
    const LinkState links[] = {LinkState::Offline, LinkState::Handshake, LinkState::Incompatible};
    const char* names[] = {"s:offline", "s:handshake", "s:incompatible"};
    for (int i = 0; i < 3; ++i) {
        p.link = links[i];
        Flat g = built(p, true, 5000);
        CHECK(g.valid);
        CHECK(S(g, "active") == "r:true");
        CHECK(S(g, "link") == names[i]);
        CHECK(S(g, "source") == "s:none");
        CHECK(S(g, "title") == "s:");
        CHECK(S(g, "durMs") == "r:0");
    }
}

void testBtName() {
    PlayerInfo p = base();
    p.source = media_proto::Source::Bt;
    p.bt = media_proto::BtStatus::Pairing;
    strcpy(p.btName, "Phone");  // не connected -> порожній
    Flat f = built(p, true, 2000);
    CHECK(S(f, "bt") == "s:pairing");
    CHECK(S(f, "btName") == "s:");
    p.bt = media_proto::BtStatus::Connected;
    f = built(p, true, 2000);
    CHECK(S(f, "bt") == "s:connected");
    CHECK(S(f, "btName") == "s:Phone");
    p.bt = media_proto::BtStatus::Disconnected;
    f = built(p, true, 2000);
    CHECK(S(f, "btName") == "s:");
}

void testEscaping() {
    PlayerInfo p = base();
    strcpy(p.title, "q\"uote\\back\nnl\ttab\rcr");
    p.artist[0] = 0x01; p.artist[1] = 'x'; p.artist[2] = 0x1F; p.artist[3] = 0x08; p.artist[4] = 0x0C; p.artist[5] = 0;
    strcpy(p.album, "DEL\x7f ok");
    Flat f = built(p, true, 1500);
    CHECK(f.valid);
    CHECK(S(f, "title") == std::string("s:q\"uote\\back\nnl\ttab\rcr"));
    CHECK(S(f, "artist") == std::string("s:\x01") + "x" + "\x1f\x08\x0c");
    CHECK(S(f, "album") == std::string("s:DEL\x7f ok"));
    // Кирилиця й емодзі проходять як є.
    strcpy(p.title, "Привіт, світе \xF0\x9F\x8E\xB5");
    f = built(p, true, 1500);
    CHECK(f.valid);
    CHECK(S(f, "title") == "s:Привіт, світе \xF0\x9F\x8E\xB5");
    // Некоректний UTF-8 -> '?', JSON валідний.
    memset(p.title, 0, sizeof(p.title));
    p.title[0] = 'a'; p.title[1] = static_cast<char>(0xFF); p.title[2] = 'b'; p.title[3] = static_cast<char>(0xC3); p.title[4] = 0;
    f = built(p, true, 1500);
    CHECK(f.valid);
    CHECK(S(f, "title") == "s:a?b?");
    // overlong / сурогат
    memset(p.title, 0, sizeof(p.title));
    memcpy(p.title, "\xC0\x80\xED\xA0\x80", 5);
    f = built(p, true, 1500);
    CHECK(f.valid);
    CHECK(S(f, "title") == "s:?????");  // кожен некоректний байт -> '?' (C0 80 overlong, ED A0 80 сурогат)
    memset(p.title, 0, sizeof(p.title));
    memcpy(p.title, "\xF4\x90\x80\x80\xE0\x80\x80", 7);  // > U+10FFFF і overlong 3-байтовий
    f = built(p, true, 1500);
    CHECK(S(f, "title") == "s:???????");
}

// Рядок без '\0' на повну довжину масиву (не повинно читати за межі).
void testNoTerminator() {
    PlayerInfo p = base();
    memset(p.title, 'T', sizeof(p.title));  // без '\0'
    Flat f = built(p, true, 1500);
    CHECK(f.valid);
    CHECK(S(f, "title").size() == 2 + sizeof(p.title));
}

void testTruncation() {
    PlayerInfo p = base();
    // Максимальні поля, усе — керувальні символи (найгірше екранування, 6 Б на символ) -> обрізання, JSON валідний.
    memset(p.artist, 0x01, sizeof(p.artist) - 1);
    memset(p.title, 0x02, sizeof(p.title) - 1);
    memset(p.album, 0x03, sizeof(p.album) - 1);
    p.bt = media_proto::BtStatus::Connected;
    memset(p.btName, 0x04, sizeof(p.btName) - 1);
    memset(p.errCode, 0x05, sizeof(p.errCode) - 1);
    memset(p.fwVersion, 0x06, sizeof(p.fwVersion) - 1);
    p.trackNo = 65535; p.trackTotal = 65535; p.posSec = 4294967295u; p.durSec = 4294967295u; p.timeRxMs = 1; p.errCount = 4294967295u;
    size_t n = 0;
    Flat f = built(p, true, 0xFFFFFFFFu, &n);
    CHECK(n > 0 && n < web_media_cfg::kJsonBufBytes);
    CHECK(f.valid);
    CHECK(S(f, "posMs") == "r:4294967295000");
    CHECK(S(f, "durMs") == "r:4294967295000");
    CHECK(S(f, "ageMs") == "r:4294967294");
    CHECK(S(f, "errCount") == "r:4294967295");
    CHECK(S(f, "track") == "r:65535");
    CHECK(f.v.size() == 22);  // [P4c-a] + scope
    CHECK(S(f, "fw").size() >= 2);  // ключ fw на місці: резерв спрацював
    for (const char* k : {"artist", "title", "album", "btName", "errCode", "fw"}) CHECK(utf8Ok(S(f, k)));

    // Реалістичний найгірший випадок: усі символи '"' (x2 при екрануванні) — вміщається БЕЗ обрізання.
    PlayerInfo q = base();
    memset(q.artist, '"', sizeof(q.artist) - 1);
    memset(q.title, '\\', sizeof(q.title) - 1);
    memset(q.album, '"', sizeof(q.album) - 1);
    q.bt = media_proto::BtStatus::Connected;
    memset(q.btName, '"', sizeof(q.btName) - 1);
    memset(q.errCode, '"', sizeof(q.errCode) - 1);
    memset(q.fwVersion, '"', sizeof(q.fwVersion) - 1);
    q.trackNo = 65535; q.trackTotal = 65535; q.posSec = 4294967295u; q.durSec = 4294967295u; q.timeRxMs = 1; q.errCount = 4294967295u;
    f = built(q, true, 0xFFFFFFFFu, &n);
    CHECK(f.valid);
    CHECK(S(f, "artist").size() == 2 + sizeof(q.artist) - 1);
    CHECK(S(f, "title").size() == 2 + sizeof(q.title) - 1);
    CHECK(S(f, "fw").size() == 2 + sizeof(q.fwVersion) - 1);
    printf("info: worst realistic JSON = %zu of %zu bytes\n", n, web_media_cfg::kJsonBufBytes);
}

// Обрізання посеред 2-, 3-, 4-байтових символів: для КОЖНОЇ місткості cap результат валідний і не рветься посеред символу.
void testUtf8Cut() {
    const char* samples[] = {"\xD0\x96\xD0\x96\xD0\x96\xD0\x96",          // 2-байтові
                             "\xE2\x82\xAC\xE2\x82\xAC\xE2\x82\xAC",       // 3-байтові
                             "\xF0\x9F\x8E\xB5\xF0\x9F\x8E\xB5\xF0\x9F\x8E\xB5"};  // 4-байтові
    for (const char* smp : samples) {
        PlayerInfo p = base();
        memset(p.artist, 0, sizeof(p.artist));
        memset(p.title, 0, sizeof(p.title));
        memset(p.album, 0, sizeof(p.album));
        strcpy(p.title, smp);
        // Знаходимо мінімальний cap, при якому build() успішний (фіксована частина + порожні рядки), і перебираємо вгору.
        size_t minCap = 0;
        for (size_t cap = 2; cap < 700; ++cap) {
            static char b[1024];
            if (player_json::build(b, cap, p, true, 2000) != 0) { minCap = cap; break; }
        }
        CHECK(minCap > 100);
        for (size_t cap = minCap; cap < minCap + 40; ++cap) {
            static char b[1024];
            size_t n = player_json::build(b, cap, p, true, 2000);
            CHECK(n > 0 && n < cap);
            Flat f = parseFlat(b);
            CHECK(f.valid);
            std::string t = S(f, "title");
            CHECK(t.rfind("s:", 0) == 0);
            std::string body = t.substr(2);
            CHECK(utf8Ok(body));
            CHECK(strncmp(smp, body.c_str(), body.size()) == 0);  // це префікс оригіналу
        }
    }
}

void testSmallBuffer() {
    PlayerInfo p = base();
    char b[8];
    CHECK(player_json::build(b, sizeof(b), p, true, 0) == 0);
    CHECK(player_json::build(nullptr, 100, p, true, 0) == 0);
    CHECK(player_json::build(b, 0, p, true, 0) == 0);
    CHECK(player_json::build(b, 1, p, true, 0) == 0);
}

void testAge() {
    PlayerInfo p = base();
    p.timeRxMs = 0xFFFFFF00u;  // millis() переповнився між TIME і запитом
    Flat f = built(p, true, 0x100u);
    CHECK(S(f, "ageMs") == "r:512");
    p.timeRxMs = 0;  // TIME ще не було
    f = built(p, true, 123456u);
    CHECK(S(f, "ageMs") == "r:0");
    p.timeRxMs = 5000;
    f = built(p, true, 5000u);
    CHECK(S(f, "ageMs") == "r:0");
}

// ----------------------------------------------------------------------------------------------
// Розбір тіл
// ----------------------------------------------------------------------------------------------
using player_json::ParseErr;

#define R(s) s, strlen(s)

void expectErr(player_json::ParseResult r, ParseErr e, const char* field, int line) {
    ++g_checks;
    bool fieldOk = (field == nullptr) ? (r.field == nullptr) : (r.field != nullptr && !strcmp(r.field, field));
    if (r.err != e || !fieldOk) {
        ++g_fail;
        printf("FAIL line %d: err=%s field=%s, expected %s / %s\n", line, player_json::errorCode(r.err) ? player_json::errorCode(r.err) : "ok",
               r.field ? r.field : "-", player_json::errorCode(e) ? player_json::errorCode(e) : "ok", field ? field : "-");
    }
}
#define EXPECT(r, e, f) expectErr((r), (e), (f), __LINE__)

void testParseCmd() {
    player_logic::Cmd c = player_logic::Cmd::None;
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"prev\"}"), c), ParseErr::Ok, nullptr);
    CHECK(c == player_logic::Cmd::Prev);
    EXPECT(player_json::parseCmd(R(" {\n \"cmd\" : \"next\" \t}\r\n"), c), ParseErr::Ok, nullptr);
    CHECK(c == player_logic::Cmd::Next);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"toggle\"}"), c), ParseErr::Ok, nullptr);
    CHECK(c == player_logic::Cmd::TogglePlayPause);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"ne\\u0078t\"}"), c), ParseErr::Ok, nullptr);  // escape у значенні
    CHECK(c == player_logic::Cmd::Next);
    EXPECT(player_json::parseCmd(R("{\"c\\u006dd\":\"prev\"}"), c), ParseErr::Ok, nullptr);  // escape у ключі
    CHECK(c == player_logic::Cmd::Prev);

    c = player_logic::Cmd::None;
    EXPECT(player_json::parseCmd(nullptr, 0, c), ParseErr::NoBody, nullptr);
    EXPECT(player_json::parseCmd("", 0, c), ParseErr::NoBody, nullptr);
    EXPECT(player_json::parseCmd(R("   "), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("not json"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("[\"cmd\"]"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("\"cmd\""), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\""), c), ParseErr::InvalidJson, nullptr);      // не закрито
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\"}}"), c), ParseErr::InvalidJson, nullptr);     // сміття в кінці
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\"} x"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\",}"), c), ParseErr::InvalidJson, nullptr);     // кома в кінці
    EXPECT(player_json::parseCmd(R("{\"cmd\" \"next\"}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{cmd:\"next\"}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{'cmd':'next'}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"nex\\qt\"}"), c), ParseErr::InvalidJson, nullptr);   // поганий escape
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"ne\nxt\"}"), c), ParseErr::InvalidJson, nullptr);    // сирий LF у рядку
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"\\u12\"}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":tru}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":truex}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":01}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":1.}"), c), ParseErr::InvalidJson, nullptr);
    // Дублікат ключа
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\",\"cmd\":\"prev\"}"), c), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\",\"cmd\":\"next\"}"), c), ParseErr::InvalidJson, nullptr);
    // Зайве поле (пріоритетніше за missing / invalid_value)
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"next\",\"x\":1}"), c), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseCmd(R("{\"x\":1,\"cmd\":\"next\"}"), c), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseCmd(R("{\"x\":1}"), c), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseCmd(R("{\"value\":\"next\"}"), c), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseCmd(R("{\"cmd\":5,\"x\":[1,{\"a\":null}]}"), c), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseCmd(R("{\"cmdcmdcmdcmdcmdcmdcmd\":\"next\"}"), c), ParseErr::UnknownField, "unknown");  // довгий ключ
    // Відсутнє поле
    EXPECT(player_json::parseCmd(R("{}"), c), ParseErr::MissingField, "cmd");
    EXPECT(player_json::parseCmd(R("{ }"), c), ParseErr::MissingField, "cmd");
    // Неправильний тип / невідоме значення
    EXPECT(player_json::parseCmd(R("{\"cmd\":5}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":null}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":true}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":[\"next\"]}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":{\"a\":1}}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":-1.5e+3}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"fast\"}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"\"}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"NEXT\"}"), c), ParseErr::InvalidValue, "cmd");    // регістр має значення
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"play\"}"), c), ParseErr::InvalidValue, "cmd");
    EXPECT(player_json::parseCmd(R("{\"cmd\":\"nextnextnextnextnext\"}"), c), ParseErr::InvalidValue, "cmd");  // довше за буфер
    // Глибоке вкладення в зайвому полі -> invalid_json (ліміт глибини)
    EXPECT(player_json::parseCmd(R("{\"x\":[[[[[[1]]]]]],\"cmd\":\"next\"}"), c), ParseErr::InvalidJson, nullptr);
    // Керувальний байт / NUL у тілі
    const char nul[] = "{\"cmd\":\"next\"}\0x";
    EXPECT(player_json::parseCmd(nul, sizeof(nul) - 1, c), ParseErr::InvalidJson, nullptr);
    // Помилка виводу не змінює out
    c = player_logic::Cmd::Prev;
    player_json::parseCmd(R("{\"cmd\":\"zzz\"}"), c);
    CHECK(c == player_logic::Cmd::Prev);
}

void testParseSource() {
    media_proto::Source s = media_proto::Source::Off;
    EXPECT(player_json::parseSource(R("{\"source\":\"sd\"}"), s), ParseErr::Ok, nullptr);
    CHECK(s == media_proto::Source::Sd);
    EXPECT(player_json::parseSource(R("{\"source\":\"usb\"}"), s), ParseErr::Ok, nullptr);
    CHECK(s == media_proto::Source::Usb);
    EXPECT(player_json::parseSource(R("{\"source\":\"bt\"}"), s), ParseErr::Ok, nullptr);
    CHECK(s == media_proto::Source::Bt);
    s = media_proto::Source::Off;
    EXPECT(player_json::parseSource(R("{\"source\":\"none\"}"), s), ParseErr::InvalidValue, "source");
    EXPECT(player_json::parseSource(R("{\"source\":\"off\"}"), s), ParseErr::InvalidValue, "source");
    EXPECT(player_json::parseSource(R("{\"source\":\"SD\"}"), s), ParseErr::InvalidValue, "source");
    EXPECT(player_json::parseSource(R("{\"source\":1}"), s), ParseErr::InvalidValue, "source");
    EXPECT(player_json::parseSource(R("{\"source\":null}"), s), ParseErr::InvalidValue, "source");
    EXPECT(player_json::parseSource(R("{}"), s), ParseErr::MissingField, "source");
    EXPECT(player_json::parseSource(R("{\"src\":\"sd\"}"), s), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseSource(R("{\"source\":\"sd\",\"source\":\"bt\"}"), s), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseSource(R(""), s), ParseErr::NoBody, nullptr);
    CHECK(s == media_proto::Source::Off);
}

void testParseShuffle() {
    bool b = false;
    EXPECT(player_json::parseShuffle(R("{\"value\":true}"), b), ParseErr::Ok, nullptr);
    CHECK(b);
    EXPECT(player_json::parseShuffle(R("{\"value\":false}"), b), ParseErr::Ok, nullptr);
    CHECK(!b);
    b = true;
    EXPECT(player_json::parseShuffle(R("{\"value\":1}"), b), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseShuffle(R("{\"value\":0}"), b), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseShuffle(R("{\"value\":\"true\"}"), b), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseShuffle(R("{\"value\":null}"), b), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseShuffle(R("{}"), b), ParseErr::MissingField, "value");
    EXPECT(player_json::parseShuffle(R("{\"shuffle\":true}"), b), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseShuffle(R("{\"value\":true,\"value\":false}"), b), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseShuffle(R("{\"value\":true,\"extra\":false}"), b), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseShuffle(R("{\"value\":True}"), b), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseShuffle(R("true"), b), ParseErr::InvalidJson, nullptr);
    CHECK(b);
}

void testParseRepeat() {
    uint8_t r = 9;
    EXPECT(player_json::parseRepeat(R("{\"value\":\"off\"}"), r), ParseErr::Ok, nullptr);
    CHECK(r == 0);
    EXPECT(player_json::parseRepeat(R("{\"value\":\"one\"}"), r), ParseErr::Ok, nullptr);
    CHECK(r == 1);
    EXPECT(player_json::parseRepeat(R("{\"value\":\"all\"}"), r), ParseErr::Ok, nullptr);
    CHECK(r == 2);
    r = 9;
    EXPECT(player_json::parseRepeat(R("{\"value\":\"track\"}"), r), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseRepeat(R("{\"value\":1}"), r), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseRepeat(R("{\"value\":true}"), r), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseRepeat(R("{\"value\":\"\"}"), r), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseRepeat(R("{\"value\":\"ALL\"}"), r), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseRepeat(R("{}"), r), ParseErr::MissingField, "value");
    EXPECT(player_json::parseRepeat(R("{\"mode\":\"all\"}"), r), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseRepeat(R("{\"value\":\"all\",\"value\":\"all\"}"), r), ParseErr::InvalidJson, nullptr);
    CHECK(r == 9);
}

// [P4c-a] scope у GET: all / folder / null (невідомо, не Player, не Online)
void testScope() {
    PlayerInfo p = base();
    char buf[web_media_cfg::kJsonBufBytes];

    p.scopeKnown = true;
    p.scopeFolder = false;
    size_t n = player_json::build(buf, sizeof(buf), p, true, 3500);
    CHECK(n > 0 && n < sizeof(buf));
    CHECK(strstr(buf, "\"scope\":\"all\"") != nullptr);
    CHECK(strstr(buf, "\"scope\":null") == nullptr);
    // порядок: scope стоїть одразу після repeat
    CHECK(strstr(buf, "\"repeat\":\"all\",\"scope\":\"all\"") != nullptr);

    p.scopeFolder = true;
    n = player_json::build(buf, sizeof(buf), p, true, 3500);
    CHECK(n > 0 && strstr(buf, "\"scope\":\"folder\"") != nullptr);
    Flat f = built(p, true, 3500);
    CHECK(f.valid);
    CHECK(S(f, "scope") == "s:folder");

    // Невідомий: модуль ще не звітував SCOPE -> null, навіть якщо scopeFolder = true (значущий лише при scopeKnown)
    p.scopeKnown = false;
    p.scopeFolder = true;
    n = player_json::build(buf, sizeof(buf), p, true, 3500);
    CHECK(n > 0 && strstr(buf, "\"scope\":null") != nullptr);
    CHECK(strstr(buf, "\"scope\":\"") == nullptr);
    f = built(p, true, 3500);
    CHECK(f.valid);
    CHECK(f.v.count("scope") == 1);
    CHECK(f.v.size() == 22);

    // Немає даних: не активний вхід / не Online -> null, навіть коли scope відомий
    p.scopeKnown = true;
    p.scopeFolder = true;
    n = player_json::build(buf, sizeof(buf), p, false, 3500);
    CHECK(n > 0 && strstr(buf, "\"scope\":null") != nullptr);
    const LinkState links[] = {LinkState::Offline, LinkState::Handshake, LinkState::Incompatible};
    for (int i = 0; i < 3; ++i) {
        p.link = links[i];
        n = player_json::build(buf, sizeof(buf), p, true, 3500);
        CHECK(n > 0 && strstr(buf, "\"scope\":null") != nullptr);
    }
}

// [P4c-a] тіло POST /api/player/scope: {"value":"all"|"folder"}
void testParseScope() {
    bool folder = false;
    EXPECT(player_json::parseScope(R("{\"value\":\"folder\"}"), folder), ParseErr::Ok, nullptr);
    CHECK(folder);
    EXPECT(player_json::parseScope(R("{\"value\":\"all\"}"), folder), ParseErr::Ok, nullptr);
    CHECK(!folder);
    folder = true;
    EXPECT(player_json::parseScope(R("{\"value\":\"ALL\"}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":\"Folder\"}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":\"none\"}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":\"\"}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":0}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":1}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":true}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":null}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{\"value\":\"all-and-more-than-16-bytes\"}"), folder), ParseErr::InvalidValue, "value");
    EXPECT(player_json::parseScope(R("{}"), folder), ParseErr::MissingField, "value");
    EXPECT(player_json::parseScope(R("{\"scope\":\"all\"}"), folder), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseScope(R("{\"value\":\"all\",\"x\":1}"), folder), ParseErr::UnknownField, "unknown");
    EXPECT(player_json::parseScope(R("{\"value\":\"all\",\"value\":\"folder\"}"), folder), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseScope(R("{\"value\":\"all\""), folder), ParseErr::InvalidJson, nullptr);
    EXPECT(player_json::parseScope(R(""), folder), ParseErr::NoBody, nullptr);
    CHECK(folder);  // жодна відмова не змінила вихідне значення
}

void testErrorCodes() {
    using player_json::errorCode;
    CHECK(errorCode(ParseErr::Ok) == nullptr);
    CHECK(!strcmp(errorCode(ParseErr::NoBody), "no_body"));
    CHECK(!strcmp(errorCode(ParseErr::InvalidJson), "invalid_json"));
    CHECK(!strcmp(errorCode(ParseErr::UnknownField), "unknown_field"));
    CHECK(!strcmp(errorCode(ParseErr::MissingField), "missing_field"));
    CHECK(!strcmp(errorCode(ParseErr::InvalidValue), "invalid_value"));
}

}  // namespace

int main() {
    testNames();
    testBasic();
    testInactive();
    testBtName();
    testEscaping();
    testNoTerminator();
    testTruncation();
    testUtf8Cut();
    testSmallBuffer();
    testAge();
    testParseCmd();
    testParseSource();
    testParseShuffle();
    testParseRepeat();
    testScope();
    testParseScope();
    testErrorCodes();
    printf("player_json_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
