// test/media_link_native/test_media_link.cpp [P1]: тести на ПК (без Arduino) для протоколу S3 <-> media-модуль
// (core/media_protocol.*) і автомата зв'язку (core/media_link_core.*) на симуляції часу.
//
// Запуск (з кореня проєкту):  python tools/run_media_link_tests.py
// або вручну:
//   g++ -std=c++17 -Wall -Wextra -Isrc test/media_link_native/test_media_link.cpp src/core/media_protocol.cpp
//       src/core/media_link_core.cpp -o media_link_tests   (потім ./media_link_tests)
// (каталог називається не test_*, тому `pio test` його не підхоплює й збірку esp32s3 не чіпає).

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "core/media_link_core.h"
#include "core/media_protocol.h"

using namespace media_proto;
namespace cfg = media_link_cfg;

// ---------------------------------------------------------------------------------------------
// Мінімальний каркас
// ---------------------------------------------------------------------------------------------
static int g_fail = 0;
static int g_checks = 0;
static const char* g_test = "";

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        ++g_checks;                                                                       \
        if (!(cond)) {                                                                    \
            ++g_fail;                                                                     \
            printf("  FAIL [%s] %s:%d: %s\n", g_test, __FILE__, __LINE__, #cond);         \
        }                                                                                 \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                                          \
    do {                                                                                            \
        ++g_checks;                                                                                 \
        const std::string _a = (a);                                                                 \
        const std::string _b = (b);                                                                 \
        if (_a != _b) {                                                                             \
            ++g_fail;                                                                               \
            printf("  FAIL [%s] %s:%d: \"%s\" != \"%s\"\n", g_test, __FILE__, __LINE__, _a.c_str(), \
                   _b.c_str());                                                                     \
        }                                                                                           \
    } while (0)

#define RUN(fn)                      \
    do {                             \
        g_test = #fn;                \
        const int before = g_fail;   \
        fn();                        \
        printf("%s %s\n", g_fail == before ? "PASS" : "FAIL", #fn); \
    } while (0)

// ---------------------------------------------------------------------------------------------
// Допоміжне (незалежне від тестованого коду: власна контрольна сума)
// ---------------------------------------------------------------------------------------------
static std::string frameOf(const std::string& body) {
    uint8_t x = 0;
    for (char c : body) x ^= static_cast<uint8_t>(c);
    char hx[8];
    snprintf(hx, sizeof(hx), "%02X", x);
    return "$" + body + "*" + hx + "\n";
}

static bool validUtf8(const char* s) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s);
    while (*p) {
        size_t n = 1;
        if (*p >= 0xF0) n = 4;
        else if (*p >= 0xE0) n = 3;
        else if (*p >= 0xC0) n = 2;
        else if (*p >= 0x80) return false;
        for (size_t k = 1; k < n; ++k) {
            if ((p[k] & 0xC0) != 0x80) return false;
        }
        p += n;
    }
    return true;
}

static std::vector<std::string> feedAll(FrameParser& fp, const std::string& bytes) {
    std::vector<std::string> out;
    Frame f;
    for (unsigned char c : bytes) {
        if (fp.feed(c, f)) out.push_back(std::string(f.body, f.len));
    }
    return out;
}

static ParseStatus parseBody(const std::string& body, Event& e) {
    Frame f;
    memcpy(f.body, body.c_str(), body.size() + 1);
    f.len = static_cast<uint16_t>(body.size());
    Message m;
    if (!splitFrame(f, m)) return ParseStatus::BadArgs;
    return parseEvent(m, e);
}

static std::string enc(const Command& c) {
    char buf[cfg::kMaxFrameBytes + 1];
    const size_t n = encodeCommand(c, buf, sizeof(buf));
    return std::string(buf, n);
}

// ---------------------------------------------------------------------------------------------
// Симулятор: автомат + «UART» + годинник
// ---------------------------------------------------------------------------------------------
struct Sim {
    MediaLinkCore core;
    uint32_t now = 1000;
    std::string txRaw;
    size_t spaceLimit = 100000;
    std::vector<std::string> logs;

    static size_t wr(void* c, const uint8_t* d, size_t n) {
        static_cast<Sim*>(c)->txRaw.append(reinterpret_cast<const char*>(d), n);
        return n;
    }
    static size_t sp(void* c) { return static_cast<Sim*>(c)->spaceLimit; }
    static void lg(void* c, const char* m) { static_cast<Sim*>(c)->logs.push_back(m); }

    void start(uint32_t t0 = 1000) {
        now = t0;
        MediaLinkCore::Io io;
        io.write = wr;
        io.space = sp;
        io.log = lg;
        io.ctx = this;
        core.begin(io, now);
    }
    void rx(const std::string& body) {
        const std::string f = frameOf(body);
        core.onBytes(reinterpret_cast<const uint8_t*>(f.data()), f.size(), now);
    }
    void run(uint32_t ms, uint32_t step = 10) {
        for (uint32_t t = 0; t < ms; t += step) {
            now += step;
            core.tick(now);
        }
    }
    // Розбирає накопичені TX-байти на BODY і очищає буфер.
    std::vector<std::string> tx() {
        std::vector<std::string> out;
        size_t pos = 0;
        while (pos < txRaw.size()) {
            const size_t e = txRaw.find('\n', pos);
            if (e == std::string::npos) break;
            const std::string line = txRaw.substr(pos, e - pos);
            pos = e + 1;
            if (line.size() >= 4 && line[0] == '$' && line[line.size() - 3] == '*') {
                const std::string body = line.substr(1, line.size() - 4);
                CHECK_EQ_STR(frameOf(body), line + "\n");  // кожен наш кадр має правильну суму
                out.push_back(body);
            } else {
                CHECK(false);
            }
        }
        txRaw.clear();
        return out;
    }
    // Тільки ненасправжні (без HB) команди.
    std::vector<std::string> txNoHb() {
        std::vector<std::string> all = tx(), out;
        for (const auto& b : all) {
            if (b.compare(0, 3, "HB,") != 0) out.push_back(b);
        }
        return out;
    }
    MediaState st() {
        MediaState s;
        core.snapshot(s);
        return s;
    }
    size_t countLogs(const char* prefix) {
        size_t n = 0;
        for (const auto& l : logs) {
            if (l.compare(0, strlen(prefix), prefix) == 0) ++n;
        }
        return n;
    }
};

static size_t countName(const std::vector<std::string>& v, const char* name) {
    const size_t n = strlen(name);
    size_t c = 0;
    for (const auto& b : v) {
        if (b.compare(0, n, name) == 0 && (b.size() == n || b[n] == ',')) ++c;
    }
    return c;
}

static bool providerFn(MediaLinkCore::InitialValues& iv, void*) {
    iv.shuffle = true;
    iv.repeat = 2;
    iv.scopeFolder = true;
    iv.autostart = false;
    iv.lvlBtDb = -10;
    iv.lvlSdDb = -20;
    iv.lvlUsbDb = -30;
    return true;
}

// Доводить симулятор до Online (з відповіддю READY на HELLO) і зливає TX.
static void goOnline(Sim& s, bool withState = true) {
    s.start();
    s.run(100);
    s.rx("READY,1.2.3,6");
    if (withState) s.rx("STATE,off,idle,0,0");
    s.run(50);
    s.tx();
}

// ---------------------------------------------------------------------------------------------
// ТЕСТИ: кадри
// ---------------------------------------------------------------------------------------------
static void test_contract_examples() {
    // Приклади з контракту (розд. 2): мають розбиратися й серіалізуватися бай-у-бай.
    struct Ex { const char* frame; const char* body; };
    const Ex ex[] = {
        {"$HB,1*17\n", "HB,1"},   {"$PLAY*04\n", "PLAY"},         {"$SRC,sd*79\n", "SRC,sd"},
        {"$STATE,sd,play,0,0*44\n", "STATE,sd,play,0,0"},         {"$LVL,sd,-20*6E\n", "LVL,sd,-20"},
        {"$BTPAIR*1C\n", "BTPAIR"}, {"$BTFORGET*1B\n", "BTFORGET"}, {"$BT,pairing,*7C\n", "BT,pairing,"},
        {"$SCOPE,1*57\n", "SCOPE,1"}, {"$AUTOSTART,0*53\n", "AUTOSTART,0"},
    };
    for (const Ex& e : ex) {
        FrameParser fp;
        const auto got = feedAll(fp, e.frame);
        CHECK(got.size() == 1);
        if (got.size() == 1) CHECK_EQ_STR(got[0], e.body);
        CHECK_EQ_STR(frameOf(e.body), e.frame);
    }
    CHECK_EQ_STR(enc(cmdArg(CmdType::Hb, 1)), "$HB,1*17\n");
    CHECK_EQ_STR(enc(cmd(CmdType::Play)), "$PLAY*04\n");
    CHECK_EQ_STR(enc(cmdSrc(Source::Sd)), "$SRC,sd*79\n");
    CHECK_EQ_STR(enc(cmdLvl(LvlSlot::Sd, -20)), "$LVL,sd,-20*6E\n");
    CHECK_EQ_STR(enc(cmd(CmdType::BtPair)), "$BTPAIR*1C\n");
    CHECK_EQ_STR(enc(cmd(CmdType::BtForget)), "$BTFORGET*1B\n");
    CHECK_EQ_STR(enc(cmdArg(CmdType::Scope, 1)), "$SCOPE,1*57\n");
    CHECK_EQ_STR(enc(cmdArg(CmdType::Autostart, 0)), "$AUTOSTART,0*53\n");

    Event e;
    CHECK(parseBody("STATE,sd,play,0,0", e) == ParseStatus::Ok);
    CHECK(e.type == EventType::State && e.src == Source::Sd && e.play == PlayState::Play && !e.shuffle && e.repeat == 0);
    CHECK(parseBody("BT,pairing,", e) == ParseStatus::Ok);
    CHECK(e.type == EventType::Bt && e.bt == BtStatus::Pairing && e.s0[0] == '\0');
}

static void test_parser_robustness() {
    FrameParser fp;
    // CR ігнорується
    CHECK(feedAll(fp, "$HB,1*17\r\n").size() == 1);
    // два кадри підряд
    CHECK(feedAll(fp, "$HB,1*17\n$PLAY*04\n").size() == 2);
    // кадр без LF перед наступним $: перший втрачено, другий розібрано (ресинхронізація)
    {
        FrameParser p;
        const auto g = feedAll(p, "$HB,1*17$PLAY*04\n");
        CHECK(g.size() == 1 && g[0] == "PLAY");
        CHECK(p.counters().resync >= 1);
    }
    // обірваний кадр і новий кадр
    {
        FrameParser p;
        const auto g = feedAll(p, "$HB,1*1$PLAY*04\n");
        CHECK(g.size() == 1 && g[0] == "PLAY");
    }
    // поганий формат суми: нижній регістр, не hex
    {
        FrameParser p;
        CHECK(feedAll(p, "$BTPAIR*1c\n").empty());
        CHECK(feedAll(p, "$BTFORGET*1b\n").empty());
        CHECK(feedAll(p, "$PLAY*0G\n").empty());
        CHECK(feedAll(p, "$PLAY*04").empty());  // без LF ще не кадр
        CHECK(feedAll(p, "$PLAY*04\n").size() == 1);
    }
    // неправильна сума: лічильник, далі нормальний кадр
    {
        FrameParser p;
        const auto g = feedAll(p, "$HB,1*18\n$HB,1*17\n");
        CHECK(g.size() == 1);
        CHECK(p.counters().badChecksum == 1);
    }
    // сміття між кадрами, включно з нулями й 0xFF
    {
        FrameParser p;
        std::string s = std::string("ab\x01\xff") + std::string(1, '\0') + "xyz" + frameOf("PLAY") + "junk\r\n" +
                        frameOf("STOP") + "$$$" + frameOf("NEXT");
        const auto g = feedAll(p, s);
        CHECK(g.size() == 3 && g[0] == "PLAY" && g[1] == "STOP" && g[2] == "NEXT");
        CHECK(p.counters().noise > 0);
    }
    // LF посеред тіла
    {
        FrameParser p;
        CHECK(feedAll(p, "$HB,\n1*17\n").empty());
        CHECK(feedAll(p, frameOf("PLAY")).size() == 1);
    }
    // побайтово == шматками (однаковий результат)
    {
        FrameParser a, b;
        const std::string s = frameOf("STATE,sd,play,1,2") + frameOf("TIME,5,200");
        const auto g1 = feedAll(a, s);
        std::vector<std::string> g2;
        Frame f;
        for (size_t i = 0; i < s.size(); i += 3) {
            for (size_t k = i; k < s.size() && k < i + 3; ++k) {
                if (b.feed(static_cast<uint8_t>(s[k]), f)) g2.push_back(std::string(f.body, f.len));
            }
        }
        CHECK(g1 == g2 && g1.size() == 2);
    }
}

static void test_parser_size_limits() {
    // Загалом 255 байтів: тіло 250 — проходить; 251 — відкидається.
    FrameParser p;
    const std::string b250(250, 'A');
    const std::string b251(251, 'A');
    CHECK(frameOf(b250).size() == 255);
    CHECK(frameOf(b251).size() == 256);
    auto g = feedAll(p, frameOf(b250));
    CHECK(g.size() == 1 && g[0] == b250);
    g = feedAll(p, frameOf(b251));
    CHECK(g.empty());
    CHECK(p.counters().overflow == 1);
    g = feedAll(p, frameOf("PLAY"));  // після завеликого — нормальний кадр
    CHECK(g.size() == 1 && g[0] == "PLAY");
    // завеликий без LF, одразу за ним '$': ресинхронізація
    {
        FrameParser q;
        const auto h = feedAll(q, "$" + std::string(400, 'B') + frameOf("STOP"));
        CHECK(h.size() == 1 && h[0] == "STOP");
    }
    // нескінченна «довга» послідовність без '$' і LF не росте й не ламає
    {
        FrameParser q;
        feedAll(q, "$" + std::string(100000, 'C'));
        CHECK(feedAll(q, "\n" + frameOf("NEXT")).size() == 1);
    }
    // кодування: тіло > 250 не кодується
    char buf[512];
    CHECK(encodeFrame(b251.c_str(), b251.size(), buf, sizeof(buf)) == 0);
    CHECK(encodeFrame(b250.c_str(), b250.size(), buf, sizeof(buf)) == 255);
    CHECK(encodeFrame("PLAY", 4, buf, 5) == 0);   // не влізло в cap
    CHECK(encodeFrame("PLAY", 4, buf, 8) == 0);
    CHECK(encodeFrame("PLAY", 4, buf, 9) == 9);
    CHECK(encodeFrame("PLAY", 4, buf, 10) == 9);
}

static void test_split_and_percent() {
    Frame f;
    Message m;
    auto mk = [&](const char* body) {
        memcpy(f.body, body, strlen(body) + 1);
        f.len = static_cast<uint16_t>(strlen(body));
        return splitFrame(f, m);
    };
    CHECK(mk("HB") && m.argc == 0 && strcmp(m.name, "HB") == 0);
    CHECK(mk("BT,pairing,") && m.argc == 2 && strcmp(m.arg(0), "pairing") == 0 && m.len[1] == 0);
    CHECK(mk("X,") && m.argc == 1 && m.len[0] == 0);
    CHECK(!mk(""));
    CHECK(!mk(",x"));
    CHECK(mk("X,1,2,3,4,5,6,7,8") && m.argc == 8);
    CHECK(!mk("X,1,2,3,4,5,6,7,8,9"));  // забагато полів
    CHECK(mk("ABCDEFGHIJKLMNOPQRS,1") && m.nameTooLong);

    Event e;
    // відсоткове кодування: , * $ % і керувальні
    CHECK(parseBody("META,A%2CB,t%25,%24%2A", e) == ParseStatus::Ok);
    CHECK_EQ_STR(e.s0, "A,B");
    CHECK_EQ_STR(e.s1, "t%");
    CHECK_EQ_STR(e.s2, "$*");
    CHECK(parseBody("META,a%0Ab%0d,%00x,y", e) == ParseStatus::Ok);
    CHECK_EQ_STR(e.s0, "a b ");   // %0A, %0d -> пробіли (керувальні), нижній регістр hex допустимий
    CHECK_EQ_STR(e.s1, " x");     // %00 -> пробіл, не обрізає рядок
    CHECK(parseBody("META,100%,%zz,%2", e) == ParseStatus::Ok);  // некоректне % лишається як є
    CHECK_EQ_STR(e.s0, "100%");
    CHECK_EQ_STR(e.s1, "%zz");
    CHECK_EQ_STR(e.s2, "%2");
    // невідома подія / ім'я задовге
    CHECK(parseBody("FOO,1", e) == ParseStatus::Unknown);
    CHECK(parseBody("ABCDEFGHIJKLMNOPQRS,1", e) == ParseStatus::Unknown);
}

static void test_utf8() {
    char out[64];
    // кирилиця: обрізання по межі символу
    size_t n = copyUtf8Sanitized(out, 8, "Привіт", strlen("Привіт"));
    CHECK_EQ_STR(out, "При");
    CHECK(n == 6 && validUtf8(out));
    n = copyUtf8Sanitized(out, 7, "Привіт", strlen("Привіт"));
    CHECK_EQ_STR(out, "При");
    n = copyUtf8Sanitized(out, 6, "Привіт", strlen("Привіт"));
    CHECK_EQ_STR(out, "Пр");
    CHECK(copyUtf8Sanitized(out, 1, "abc", 3) == 0 && out[0] == '\0');
    CHECK(copyUtf8Sanitized(out, 0, "abc", 3) == 0);
    // 3- і 4-байтові символи
    copyUtf8Sanitized(out, 5, "\xE2\x82\xAC\xE2\x82\xAC", 6);  // € €  (cap 5 -> room 4 -> один €)
    CHECK_EQ_STR(out, "\xE2\x82\xAC");
    copyUtf8Sanitized(out, 4, "\xF0\x9F\x98\x80", 4);  // 😀 потребує 4 + '\0'
    CHECK_EQ_STR(out, "");
    copyUtf8Sanitized(out, 5, "\xF0\x9F\x98\x80", 4);
    CHECK_EQ_STR(out, "\xF0\x9F\x98\x80");
    // керувальні -> пробіл
    copyUtf8Sanitized(out, sizeof(out), "a\x07" "b\x7F" "c\n", 6);
    CHECK_EQ_STR(out, "a b c ");
    // некоректний UTF-8 -> '?'
    copyUtf8Sanitized(out, sizeof(out), "\xC0\xAF", 2);   // надмірне кодування
    CHECK_EQ_STR(out, "??");
    copyUtf8Sanitized(out, sizeof(out), "\x80", 1);        // зайве продовження
    CHECK_EQ_STR(out, "?");
    copyUtf8Sanitized(out, sizeof(out), "ab\xD0", 3);      // обірвана в кінці
    CHECK_EQ_STR(out, "ab?");
    copyUtf8Sanitized(out, sizeof(out), "\xE0\x80\x80", 3);  // надмірне 3-байтове
    CHECK_EQ_STR(out, "???");
    copyUtf8Sanitized(out, sizeof(out), "\xED\xA0\x80", 3);  // сурогат
    CHECK_EQ_STR(out, "???");
    copyUtf8Sanitized(out, sizeof(out), "\xF4\x90\x80\x80", 4);  // > U+10FFFF
    CHECK_EQ_STR(out, "????");
    copyUtf8Sanitized(out, sizeof(out), "\xFF\xFE", 2);
    CHECK_EQ_STR(out, "??");
    // довге поле: результат завжди коректний UTF-8
    std::string longCyr;
    for (int i = 0; i < 200; ++i) longCyr += "Ж";
    for (size_t cap = 2; cap < 40; ++cap) {
        copyUtf8Sanitized(out, cap, longCyr.c_str(), longCyr.size());
        CHECK(validUtf8(out) && strlen(out) < cap && strlen(out) % 2 == 0);
    }
}

static void test_event_parsing() {
    Event e;
    CHECK(parseBody("HB,65535", e) == ParseStatus::Ok && e.type == EventType::Hb && e.hbSeq == 65535);
    CHECK(parseBody("READY,1.2.3,4", e) == ParseStatus::Ok && e.type == EventType::Ready && e.proto == 4);
    CHECK_EQ_STR(e.s0, "1.2.3");
    CHECK(parseBody("STATE,usb,scan,1,2", e) == ParseStatus::Ok && e.src == Source::Usb &&
          e.play == PlayState::Scan && e.shuffle && e.repeat == 2);
    CHECK(parseBody("STATE,off,idle,0,0", e) == ParseStatus::Ok && e.src == Source::Off);
    CHECK(parseBody("STATE,bt,stop,0,1", e) == ParseStatus::Ok && e.play == PlayState::Stop);
    CHECK(parseBody("STATE,bt,pause,0,1", e) == ParseStatus::Ok && e.play == PlayState::Pause);
    CHECK(parseBody("MEDIA,1,0", e) == ParseStatus::Ok && e.sd && !e.usb);
    CHECK(parseBody("BT,connected,Pixel", e) == ParseStatus::Ok && e.bt == BtStatus::Connected);
    CHECK_EQ_STR(e.s0, "Pixel");
    CHECK(parseBody("BT,disconnected,", e) == ParseStatus::Ok && e.bt == BtStatus::Disconnected);
    CHECK(parseBody("META,Artist,Title,Album", e) == ParseStatus::Ok && e.type == EventType::Meta);
    CHECK_EQ_STR(e.s0, "Artist");
    CHECK_EQ_STR(e.s1, "Title");
    CHECK_EQ_STR(e.s2, "Album");
    CHECK(parseBody("META,,,", e) == ParseStatus::Ok && e.s0[0] == '\0' && e.s1[0] == '\0' && e.s2[0] == '\0');
    CHECK(parseBody("SCOPE,1", e) == ParseStatus::Ok && e.type == EventType::Scope && e.flag);
    CHECK(parseBody("AUTOSTART,0", e) == ParseStatus::Ok && e.type == EventType::Autostart && !e.flag);
    CHECK(parseBody("TRACK,3,120", e) == ParseStatus::Ok && e.track == 3 && e.total == 120);
    CHECK(parseBody("FOLDER,Rock,12", e) == ParseStatus::Ok && e.total == 12);
    CHECK_EQ_STR(e.s0, "Rock");
    CHECK(parseBody("TIME,0,0", e) == ParseStatus::Ok && e.posSec == 0 && e.durSec == 0);
    CHECK(parseBody("TIME,12,345", e) == ParseStatus::Ok && e.posSec == 12 && e.durSec == 345);
    CHECK(parseBody("ERR,no_media", e) == ParseStatus::Ok && e.type == EventType::Err);
    CHECK_EQ_STR(e.s0, "no_media");
    CHECK(parseBody("ERR,bad_arg,LVL", e) == ParseStatus::Ok);
    CHECK_EQ_STR(e.s1, "LVL");

    const char* bad[] = {
        "STATE,sd,play,0",     "STATE,xx,play,0,0",  "STATE,sd,xx,0,0",   "STATE,sd,play,2,0", "STATE,sd,play,0,3",
        "STATE,sd,play,0,0,0", "HB,+1",              "HB, 1",             "HB,0x1",            "HB,",
        "HB,65536",            "HB,-1",              "HB",                "TRACK,-1,5",        "TRACK,1",
        "TIME,1.5,2",          "TIME,1",             "MEDIA,1",           "MEDIA,2,0",         "BT,weird,x",
        "BT,connected",        "META,a,b",           "META,a,b,c,d",      "SCOPE,2",           "SCOPE",
        "AUTOSTART,01x",       "ERR",                "ERR,a,b,c",         "READY,fw",          "READY,fw,x",
        "READY,fw,70000",      "FOLDER,x,y",         "FOLDER,x",
    };
    for (const char* b : bad) {
        CHECK(parseBody(b, e) == ParseStatus::BadArgs);
        if (parseBody(b, e) != ParseStatus::BadArgs) printf("    ^ body: %s\n", b);
    }
    // сувора десяткова
    uint32_t v = 0;
    CHECK(parseUnsigned("007", 10, v) && v == 7);
    CHECK(!parseUnsigned("", 10, v) && !parseUnsigned("11", 10, v) && !parseUnsigned("1 ", 10, v));
    CHECK(!parseUnsigned("99999999999999999999", 0xFFFFFFFFu, v));
    CHECK(parseUnsigned("4294967295", 0xFFFFFFFFu, v) && v == 0xFFFFFFFFu);
}

static void test_command_serialization() {
    struct Ex { Command c; const char* body; };
    const Ex ex[] = {
        {cmdArg(CmdType::Hello, 4), "HELLO,4"},      {cmd(CmdType::Get), "GET"},
        {cmdSrc(Source::Bt), "SRC,bt"},              {cmdSrc(Source::Sd), "SRC,sd"},
        {cmdSrc(Source::Usb), "SRC,usb"},            {cmdSrc(Source::Off), "SRC,off"},
        {cmd(CmdType::Play), "PLAY"},                {cmd(CmdType::Pause), "PAUSE"},
        {cmd(CmdType::Toggle), "TOGGLE"},            {cmd(CmdType::Stop), "STOP"},
        {cmd(CmdType::Next), "NEXT"},                {cmd(CmdType::Prev), "PREV"},
        {cmd(CmdType::FNext), "FNEXT"},              {cmd(CmdType::FPrev), "FPREV"},
        {cmdArg(CmdType::Shuf, 0), "SHUF,0"},        {cmdArg(CmdType::Shuf, 1), "SHUF,1"},
        {cmdArg(CmdType::Rep, 0), "REP,0"},          {cmdArg(CmdType::Rep, 1), "REP,1"},
        {cmdArg(CmdType::Rep, 2), "REP,2"},          {cmdArg(CmdType::Scope, 0), "SCOPE,0"},
        {cmdArg(CmdType::Autostart, 1), "AUTOSTART,1"},
        {cmdLvl(LvlSlot::Bt, -40), "LVL,bt,-40"},    {cmdLvl(LvlSlot::Sd, 0), "LVL,sd,0"},
        {cmdLvl(LvlSlot::Usb, -1), "LVL,usb,-1"},    {cmd(CmdType::BtPair), "BTPAIR"},
        {cmd(CmdType::BtForget), "BTFORGET"},        {cmdArg(CmdType::Hb, 0), "HB,0"},
        {cmdArg(CmdType::Hb, 65535), "HB,65535"},
    };
    for (const Ex& e : ex) {
        CHECK_EQ_STR(enc(e.c), frameOf(e.body));
        CHECK(validateCommand(e.c));
    }
    // некоректні аргументи -> кадр не будується
    const Command bad[] = {
        cmdArg(CmdType::Src, 4),   cmdArg(CmdType::Src, -1), cmdArg(CmdType::Shuf, 2), cmdArg(CmdType::Scope, -1),
        cmdArg(CmdType::Autostart, 5), cmdArg(CmdType::Rep, 3), cmdLvl(LvlSlot::Sd, -41), cmdLvl(LvlSlot::Sd, 1),
        cmdArg(CmdType::Hb, 65536), cmdArg(CmdType::Hb, -1), cmdArg(CmdType::Hello, 256),
    };
    for (const Command& c : bad) {
        CHECK(!validateCommand(c));
        CHECK(enc(c).empty());
    }
    Command badSlot = cmdLvl(LvlSlot::Sd, -5);
    badSlot.b = 3;
    CHECK(enc(badSlot).empty());
    // мало місця в буфері
    char tiny[6];
    CHECK(encodeCommand(cmd(CmdType::Play), tiny, sizeof(tiny)) == 0);
    // імена й зворотний розбір
    Source s;
    LvlSlot l;
    CHECK(sourceFromName("usb", s) && s == Source::Usb && !sourceFromName("USB", s) && !sourceFromName("", s));
    CHECK(lvlSlotFromName("sd", l) && l == LvlSlot::Sd && !lvlSlotFromName("off", l));
}

// ---------------------------------------------------------------------------------------------
// ТЕСТИ: автомат зв'язку на симуляції часу
// ---------------------------------------------------------------------------------------------
static void test_link_start_and_offline() {
    Sim s;
    s.start();
    CHECK(s.core.link() == LinkState::Handshake);
    auto t = s.tx();
    CHECK(countName(t, "HELLO") == 1);
    CHECK_EQ_STR(t[0], "HELLO,6");
    s.run(2990);
    CHECK(s.core.link() == LinkState::Handshake);
    s.run(20);
    CHECK(s.core.link() == LinkState::Offline);
    auto t2 = s.tx();
    CHECK(countName(t, "HELLO") + countName(t2, "HELLO") == 1 + 2);  // t=0 (вище) + 1000 + 2000; далі тиша
    // 30 с тиші без модуля: жодного HELLO, HB приблизно раз на секунду, жодного спаму в лозі
    const size_t logsBefore = s.logs.size();
    s.run(30000);
    auto t3 = s.tx();
    CHECK(countName(t3, "HELLO") == 0);
    CHECK(countName(t3, "HB") >= 29 && countName(t3, "HB") <= 31);
    CHECK(s.core.link() == LinkState::Offline);
    CHECK(s.logs.size() == logsBefore);
    CHECK(s.core.stats().helloSent == 3);
    CHECK(s.core.stats().linkLosses == 0);  // Handshake -> Offline без Online втратою не вважаємо
    // команди в Offline відхиляються
    CHECK(!s.core.send(cmd(CmdType::Play)));
}

static void test_link_wake_from_offline() {
    Sim s;
    s.start();
    s.run(3500);
    CHECK(s.core.link() == LinkState::Offline);
    s.tx();
    s.rx("HB,7");  // будь-який валідний кадр -> Handshake + HELLO одразу
    CHECK(s.core.link() == LinkState::Handshake);
    auto t = s.tx();
    CHECK(countName(t, "HELLO") == 1);
    // модуль «щойно завантажився»: READY до нашого HELLO не рахується відповіддю, але HELLO уже пішов
    Sim s2;
    s2.start();
    s2.run(3500);
    s2.tx();
    s2.rx("READY,1.0.0,6");  // перший кадр після Offline = READY
    CHECK(s2.core.link() == LinkState::Handshake);
    CHECK(countName(s2.tx(), "HELLO") == 1);
    s2.now += 30;
    s2.rx("READY,1.0.0,6");  // відповідь на наш HELLO
    CHECK(s2.core.link() == LinkState::Online);
}

static void test_link_online_and_initial_values() {
    // без провайдера (P1): нічого зайвого не шлеться
    {
        Sim s;
        s.start();
        s.tx();
        s.run(100);
        s.rx("READY,1.2.3,6");
        CHECK(s.core.link() == LinkState::Online);
        s.rx("STATE,off,idle,0,0");
        s.run(100);
        const auto t = s.txNoHb();
        CHECK(t.empty());
        const MediaState m = s.st();
        CHECK(m.protoVer == 6);
        CHECK_EQ_STR(m.fwVersion, "1.2.3");
    }
    // з провайдером: порядок за контрактом SHUF, REP, SCOPE, AUTOSTART, LVL bt, sd, usb
    {
        Sim s;
        s.core.setInitialValuesProvider(providerFn, nullptr);
        s.start();
        s.tx();
        s.run(100);
        s.rx("READY,1.2.3,6");
        s.rx("STATE,off,idle,0,0");
        s.run(50);
        const auto t = s.txNoHb();
        const std::vector<std::string> want = {"SHUF,1", "REP,2", "SCOPE,1", "AUTOSTART,0",
                                               "LVL,bt,-10", "LVL,sd,-20", "LVL,usb,-30"};
        CHECK(t == want);
        if (t != want) {
            for (const auto& b : t) printf("    got: %s\n", b.c_str());
        }
    }
}

static void test_link_mirror() {
    Sim s;
    goOnline(s);
    s.rx("STATE,sd,play,1,2");
    s.rx("MEDIA,1,0");
    s.rx("BT,connected,Pixel%2C7");
    s.rx("SCOPE,1");
    s.rx("AUTOSTART,1");
    s.rx("TRACK,3,120");
    s.rx("FOLDER,Альбоми,12");
    s.rx("META,Виконавець,Назва треку,Альбом");
    s.now += 1000;
    s.rx("TIME,10,200");
    MediaState m = s.st();
    CHECK(m.link == LinkState::Online);
    CHECK(m.source == Source::Sd && m.play == PlayState::Play && m.shuffle && m.repeat == 2);
    CHECK(m.mediaKnown && m.sdMounted && !m.usbPresent);
    CHECK(m.bt == BtStatus::Connected);
    CHECK_EQ_STR(m.btName, "Pixel,7");
    CHECK(m.scopeKnown && m.scopeFolder && m.autostartKnown && m.autostart);
    CHECK(m.trackNo == 3 && m.trackTotal == 120 && m.folderTracks == 12);
    CHECK_EQ_STR(m.folderName, "Альбоми");
    CHECK_EQ_STR(m.artist, "Виконавець");
    CHECK_EQ_STR(m.title, "Назва треку");
    CHECK_EQ_STR(m.album, "Альбом");
    CHECK(m.posSec == 10 && m.durSec == 200 && m.timeRxMs == s.now);
    const uint32_t rev = m.rev;

    // той самий src у STATE не стирає метадані (порядок TRACK, FOLDER, META, TIME, STATE)
    s.rx("STATE,sd,pause,1,2");
    m = s.st();
    CHECK(m.play == PlayState::Pause && m.title[0] != '\0' && m.trackNo == 3);
    CHECK(m.rev > rev);

    // зміна джерела очищає дані треку
    s.rx("STATE,bt,stop,1,2");
    m = s.st();
    CHECK(m.source == Source::Bt && m.title[0] == '\0' && m.artist[0] == '\0' && m.trackNo == 0 &&
          m.folderName[0] == '\0' && m.posSec == 0 && m.durSec == 0);
    CHECK(m.sdMounted);  // MEDIA не стирається

    // довгі метадані: обрізання по межі символу, керувальні -> пробіл
    std::string longTitle;
    for (int i = 0; i < 90; ++i) longTitle += "Ж";  // 180 байтів у кадрі (< 250)
    s.rx("META,a%0Ab," + longTitle + ",c");
    m = s.st();
    CHECK(validUtf8(m.title) && strlen(m.title) <= cfg::kTitleMax - 1 && strlen(m.title) % 2 == 0);
    CHECK_EQ_STR(m.artist, "a b");

    // ERR
    s.rx("ERR,bad_state,BTPAIR");
    m = s.st();
    CHECK(m.errCount == 1 && m.lastErrMs == s.now);
    CHECK_EQ_STR(m.lastErrCode, "bad_state");
    CHECK_EQ_STR(m.lastErrDetail, "BTPAIR");
    s.rx("ERR,no_media");
    m = s.st();
    CHECK(m.errCount == 2 && m.lastErrDetail[0] == '\0');

    // BAD ARGS і невідомі події не псують стан, але живими зараховуються
    const MediaState before = s.st();
    s.rx("STATE,sd,play,9,0");
    s.rx("FOO,1,2");
    s.rx("TRACK,x,y");
    const MediaState after = s.st();
    CHECK(after.source == before.source && after.play == before.play && after.trackNo == before.trackNo);
    CHECK(s.core.stats().rxBadArgs == 2 && s.core.stats().rxUnknown == 1);
    CHECK(after.lastRxMs == s.now);
}

static void test_link_commands() {
    Sim s;
    goOnline(s);
    CHECK(s.core.send(cmdSrc(Source::Sd)));
    CHECK(s.core.send(cmd(CmdType::Play)));
    CHECK(s.core.send(cmd(CmdType::Next)));
    CHECK(s.core.send(cmdLvl(LvlSlot::Usb, -12)));
    CHECK(s.core.send(cmd(CmdType::BtPair)));
    CHECK(!s.core.send(cmdArg(CmdType::Rep, 3)));       // некоректне
    CHECK(!s.core.send(cmdLvl(LvlSlot::Bt, 5)));        // поза діапазоном
    CHECK(s.core.queued() == 5);
    s.run(10);
    const auto t = s.txNoHb();
    const std::vector<std::string> want = {"SRC,sd", "PLAY", "NEXT", "LVL,usb,-12", "BTPAIR"};
    CHECK(t == want);
    CHECK(s.core.queued() == 0);
}

static void test_link_incompatible() {
    Sim s;
    s.start();
    s.tx();
    s.run(100);
    s.rx("READY,0.9.0,3");
    CHECK(s.core.link() == LinkState::Incompatible);
    MediaState m = s.st();
    CHECK(m.protoVer == 3);
    CHECK_EQ_STR(m.fwVersion, "0.9.0");
    CHECK(!s.core.send(cmd(CmdType::Play)));
    s.rx("STATE,sd,play,0,0");  // події ігноруються
    CHECK(s.st().source == Source::Off);
    // живий (HB), тому не Offline; HELLO більше не шлемо
    for (int i = 0; i < 6; ++i) {
        s.run(1000);
        s.rx("HB,1");
    }
    CHECK(s.core.link() == LinkState::Incompatible);
    CHECK(countName(s.tx(), "HELLO") <= 1);
    // модуль перепрошито: READY з proto 6 без нашого HELLO -> Handshake + HELLO
    s.rx("READY,2.0.0,6");
    CHECK(s.core.link() == LinkState::Handshake);
    CHECK(countName(s.tx(), "HELLO") == 1);
    s.now += 20;
    s.rx("READY,2.0.0,6");
    CHECK(s.core.link() == LinkState::Online);
    // втрата зв'язку в Incompatible -> Offline
    Sim s2;
    s2.start();
    s2.run(100);
    s2.rx("READY,x,7");  // «майбутня» версія (наша тепер 6) — несумісна
    CHECK(s2.core.link() == LinkState::Incompatible);
    s2.run(3100);
    CHECK(s2.core.link() == LinkState::Offline);
    CHECK(s2.core.stats().linkLosses == 1);
    // [P8f-b] модуль із proto 5 (fw 1.1.1) — несумісний; HELLO,5 ми не шлемо; керувати ним не можна
    Sim s5;
    s5.start();
    s5.run(100);
    s5.rx("READY,1.1.1,5");
    CHECK(s5.core.link() == LinkState::Incompatible);
    CHECK(s5.st().protoVer == 5);
    CHECK(!s5.core.send(cmd(CmdType::Play)));
    {
        const auto tx5 = s5.tx();
        for (const auto& l : tx5) CHECK(l.find("HELLO,5") == std::string::npos);
    }
    // ...а після перепрошивки на v6 (READY без нашого HELLO) — Handshake -> Online
    s5.rx("READY,1.2.0,6");
    CHECK(s5.core.link() == LinkState::Handshake);
    s5.now += 20;
    s5.rx("READY,1.2.0,6");
    CHECK(s5.core.link() == LinkState::Online && s5.st().protoVer == 6);
}

static void test_link_silence_and_recovery() {
    Sim s;
    s.core.setInitialValuesProvider(providerFn, nullptr);
    goOnline(s);
    CHECK(s.core.send(cmd(CmdType::Play)));
    s.rx("STATE,sd,play,0,0");
    s.rx("META,A,B,C");
    // тиша 3000 мс -> Offline, дзеркало скинуто, черга очищена
    s.run(2900);
    CHECK(s.core.link() == LinkState::Online);
    s.run(200);
    CHECK(s.core.link() == LinkState::Offline);
    MediaState m = s.st();
    CHECK(m.source == Source::Off && m.title[0] == '\0' && m.protoVer == 0 && m.fwVersion[0] == '\0');
    CHECK(s.core.queued() == 0);
    CHECK(!s.core.send(cmd(CmdType::Play)));
    CHECK(s.core.stats().linkLosses == 1);
    s.tx();
    // повернення: кадр -> Handshake -> READY -> Online, початкові значення шлються знову
    s.rx("HB,1");
    CHECK(s.core.link() == LinkState::Handshake);
    CHECK(countName(s.tx(), "HELLO") == 1);
    s.now += 20;
    s.rx("READY,1.2.3,6");
    s.rx("STATE,sd,idle,0,0");
    CHECK(s.core.link() == LinkState::Online);
    s.run(50);
    const auto t = s.txNoHb();
    CHECK(countName(t, "SHUF") == 1 && countName(t, "LVL") == 3);
    CHECK(s.core.send(cmd(CmdType::Play)));
}

static void test_link_module_restart_no_ping_pong() {
    Sim s;
    s.core.setInitialValuesProvider(providerFn, nullptr);
    goOnline(s);
    for (int i = 0; i < 5; ++i) { s.rx("HB,1"); s.run(1000); }
    s.tx();
    // модуль перезапустився: READY без нашого HELLO
    s.rx("READY,1.2.3,6");
    CHECK(s.core.link() == LinkState::Handshake);
    CHECK(s.core.stats().restarts == 1);
    CHECK(countName(s.tx(), "HELLO") == 1);
    s.now += 30;
    s.rx("READY,1.2.3,6");  // відповідь на HELLO
    s.rx("STATE,off,idle,0,0");
    CHECK(s.core.link() == LinkState::Online);
    // більше жодних HELLO: ping-pong неможливий
    for (int i = 0; i < 5; ++i) { s.rx("HB,2"); s.run(1000); }
    const auto t = s.txNoHb();
    CHECK(countName(t, "HELLO") == 0);
    CHECK(s.core.stats().restarts == 1);

    // два HELLO (повтор) -> дві відповіді READY: обидві «наші», стан лишається Online
    Sim s2;
    s2.start();
    s2.run(1000);  // другий HELLO
    CHECK(s2.core.stats().helloSent == 2);
    s2.rx("READY,1.2.3,6");
    s2.rx("READY,1.2.3,6");
    s2.rx("STATE,off,idle,0,0");
    CHECK(s2.core.link() == LinkState::Online);
    CHECK(s2.core.stats().restarts == 0);
}

// Біжимо вперед, імітуючи живий модуль (HB кожні 500 мс), щоб не спрацював таймаут тиші.
static void runAlive(Sim& s, uint32_t ms) {
    for (uint32_t t = 0, i = 0; t < ms; t += 100, ++i) {
        s.run(100);
        if (i % 5 == 4) s.rx("HB,1");
    }
}

static void test_link_get_fallback() {
    Sim s;
    goOnline(s, /*withState=*/false);  // Online з моменту ≈ 1100 мс
    runAlive(s, 800);
    CHECK(countName(s.tx(), "GET") == 0);
    runAlive(s, 300);
    CHECK(countName(s.tx(), "GET") == 1);   // перша спроба через kStateWaitMs
    runAlive(s, 1000);
    CHECK(countName(s.tx(), "GET") == 1);   // друга через kGetRetryMs
    runAlive(s, 1000);
    CHECK(countName(s.tx(), "GET") == 1);   // третя
    runAlive(s, 5000);
    CHECK(countName(s.tx(), "GET") == 0);   // максимум kGetMaxAttempts = 3
    // STATE скасовує GET
    Sim s2;
    goOnline(s2, false);
    runAlive(s2, 500);
    s2.rx("STATE,sd,idle,0,0");
    runAlive(s2, 3000);
    CHECK(countName(s2.tx(), "GET") == 0);
}

static void test_link_queue_and_tx_space() {
    Sim s;
    goOnline(s);
    for (int i = 0; i < cfg::kCmdQueueLen; ++i) CHECK(s.core.send(cmd(CmdType::Next)));
    CHECK(!s.core.send(cmd(CmdType::Prev)));  // черга повна
    s.spaceLimit = 0;                         // TX-буфер повний: команди чекають, не губляться
    s.run(100);
    CHECK(s.core.queued() == cfg::kCmdQueueLen);
    CHECK(s.txRaw.empty());
    s.spaceLimit = 100000;
    s.run(20);
    const auto t = s.txNoHb();
    CHECK(countName(t, "NEXT") == cfg::kCmdQueueLen);
    CHECK(s.core.queued() == 0);
    // у Handshake команди не приймаються
    Sim s2;
    s2.start();
    CHECK(!s2.core.send(cmd(CmdType::Play)));
    // raw-кадри
    Sim s3;
    s3.start();
    s3.tx();
    CHECK(s3.core.sendRawBody("PLAY"));
    CHECK(s3.core.sendRawFrame("$PLAY*FF"));
    const std::string raw = s3.txRaw;
    CHECK(raw == "$PLAY*04\n$PLAY*FF\n");
}

static void test_hb_wrap_and_time_wrap() {
    // seq HB: 65535 -> 0
    Sim s;
    s.start();
    uint32_t prev = 0;
    bool first = true;
    bool wrapped = false;
    for (uint32_t i = 0; i < 65540; ++i) {
        s.now += 1000;
        s.core.tick(s.now);
        s.rx("HB,1");  // модуль «живий», але READY не шле: лишаємось у Handshake
        for (const auto& b : s.tx()) {
            if (b.compare(0, 3, "HB,") == 0) {
                const uint32_t v = static_cast<uint32_t>(atoi(b.c_str() + 3));
                if (!first) {
                    if (v == 0 && prev == 65535) wrapped = true;
                    else CHECK(v == prev + 1);
                }
                prev = v;
                first = false;
            }
        }
    }
    CHECK(wrapped);

    // перехід millis() через 2^32: рукостискання й таймаути працюють
    Sim w;
    w.start(0xFFFFFC18u);  // 1000 мс до переходу
    w.run(2900);
    CHECK(w.core.link() == LinkState::Handshake);
    w.run(200);
    CHECK(w.core.link() == LinkState::Offline);
    CHECK(w.core.stats().helloSent == 3);
    Sim w2;
    w2.start(0xFFFFFC18u);
    w2.run(100);
    w2.rx("READY,1,6");
    w2.rx("STATE,off,idle,0,0");
    CHECK(w2.core.link() == LinkState::Online);
    for (int i = 0; i < 6; ++i) { w2.run(1000); w2.rx("HB,1"); }
    CHECK(w2.core.link() == LinkState::Online);  // живий через перехід
    w2.run(3100);
    CHECK(w2.core.link() == LinkState::Offline);
}

static uint32_t g_rng = 12345;
static uint32_t rnd() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng >> 8;
}

static void test_garbage_and_fuzz() {
    Sim s;
    s.core.setInitialValuesProvider(providerFn, nullptr);
    goOnline(s);
    s.rx("STATE,sd,play,1,2");
    s.rx("META,A,B,C");
    const MediaState ref = s.st();
    s.logs.clear();
    // 20 с сміття (50 випадкових байтів щомілісекунди, часто '$' / '*' / LF) + живий HB раз на секунду
    for (uint32_t ms = 0; ms < 20000; ++ms) {
        uint8_t junk[50];
        for (auto& b : junk) {
            const uint32_t r = rnd() % 64;
            b = (r == 0) ? '$' : (r == 1) ? '*' : (r == 2) ? '\n' : (r == 3) ? '\r' : static_cast<uint8_t>(rnd());
        }
        s.core.onBytes(junk, sizeof(junk), s.now);
        s.now += 1;
        s.core.tick(s.now);
        if (ms % 1000 == 999) s.rx("HB,1");
        if (ms % 997 == 0) s.tx();  // не копимо гігабайти
    }
    const MediaState after = s.st();
    CHECK(after.link == LinkState::Online);
    CHECK(after.source == ref.source && strcmp(after.title, ref.title) == 0);
    CHECK(s.countLogs("rx errors") <= 5);   // 20 с / 5 с + 1
    CHECK(s.logs.size() <= 12);             // сміття не засмічує консоль
    // мутовані валідні кадри: сума майже завжди не збігається; станів не псує (перевіряємо лише відсутність збоїв)
    const std::string good = frameOf("STATE,usb,scan,0,0") + frameOf("META,x,y,z") + frameOf("TIME,1,2");
    for (int i = 0; i < 20000; ++i) {
        std::string m = good;
        m[rnd() % m.size()] = static_cast<char>(rnd());
        s.core.onBytes(reinterpret_cast<const uint8_t*>(m.data()), m.size(), s.now);
    }
    s.core.tick(s.now + 1);
    CHECK(s.core.parserCounters().badChecksum + s.core.parserCounters().malformed > 0);
    // нормальний кадр після всього цього працює
    s.rx("STATE,sd,pause,0,0");
    CHECK(s.st().play == PlayState::Pause);
    // завеликий кадр із правильною сумою (251 байт тіла) ігнорується
    const uint64_t okBefore = s.core.stats().rxFrames;
    s.rx(std::string(251, 'Q'));
    CHECK(s.core.stats().rxFrames == okBefore);
}

int main() {
    printf("media_link native tests (proto_ver %u)\n", static_cast<unsigned>(cfg::kProtoVer));
    RUN(test_contract_examples);
    RUN(test_parser_robustness);
    RUN(test_parser_size_limits);
    RUN(test_split_and_percent);
    RUN(test_utf8);
    RUN(test_event_parsing);
    RUN(test_command_serialization);
    RUN(test_link_start_and_offline);
    RUN(test_link_wake_from_offline);
    RUN(test_link_online_and_initial_values);
    RUN(test_link_mirror);
    RUN(test_link_commands);
    RUN(test_link_incompatible);
    RUN(test_link_silence_and_recovery);
    RUN(test_link_module_restart_no_ping_pong);
    RUN(test_link_get_fallback);
    RUN(test_link_queue_and_tx_space);
    RUN(test_hb_wrap_and_time_wrap);
    RUN(test_garbage_and_fuzz);
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
