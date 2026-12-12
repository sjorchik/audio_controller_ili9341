// test/media_list_native/test_media_list.cpp [P8a]: тести клієнта списку файлів на ПК.
// Збірка: python tools/run_media_list_tests.py  (g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined).
// «Модуль» у сценаріях збирає кадри справжнім ListCodec (src/proto/list_codec.h з media_esp32; поруч лише заглушки
// його залежностей) — тобто S3-розбір перевіряється проти справжнього кодувальника модуля.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "config/media_list_config.h"
#include "core/media_link_core.h"
#include "core/media_list.h"
#include "core/media_protocol.h"
#include "net/media_list_json.h"
#include "proto/list_codec.h"

namespace cfg = media_list_cfg;
using namespace media_proto;
using media_list::MediaListCache;
using media_list::MediaListLoader;
using media_list::PlayFileResult;

static long g_checks = 0, g_fail = 0;
#define CHECK(c)                                                           \
    do {                                                                   \
        ++g_checks;                                                        \
        if (!(c)) {                                                        \
            ++g_fail;                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);            \
        }                                                                  \
    } while (0)
#define CHECK_EQ_S(a, b)                                                                              \
    do {                                                                                              \
        ++g_checks;                                                                                   \
        std::string _a = (a), _b = (b);                                                               \
        if (_a != _b) {                                                                               \
            ++g_fail;                                                                                 \
            printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, _a.c_str(), _b.c_str());     \
        }                                                                                             \
    } while (0)

// ---------------------------------------------------------------------------------------------
// Допоміжне
// ---------------------------------------------------------------------------------------------
static std::string frameOf(const std::string& body) {
    char buf[300];
    const uint8_t x = xorChecksum(body.data(), body.size());
    snprintf(buf, sizeof buf, "$%s*%02X\n", body.c_str(), x);
    return buf;
}

[[maybe_unused]] static std::string esc(const std::string& s) {  // екранування як у контракті розд. 2
    std::string o;
    char t[4];
    for (unsigned char c : s) {
        if (c < 0x20 || c == '%' || c == ',' || c == '*' || c == '$') {
            snprintf(t, sizeof t, "%%%02X", c);
            o += t;
        } else o += (char)c;
    }
    return o;
}

// «Модуль»: список треків і папок + відповіді через справжній ListCodec.
struct FakeModule {
    std::vector<std::string> names;
    struct F { uint16_t first, count; std::string name; uint8_t depth = 0; };  // [P8f-b] depth: 0 = корінь
    std::vector<F> folders;
    uint16_t id = 7;
    bool trunc = false;

    struct Names {
        const FakeModule* m;
        bool trackName(uint16_t num, char* out, size_t cap) const {
            if (num < 1 || num > m->names.size()) return false;
            snprintf(out, cap, "%s", m->names[num - 1].c_str());
            return true;
        }
    };
    struct Folders {
        const FakeModule* m;
        bool folder(uint16_t k, uint8_t& depth, uint16_t& ft, uint16_t& cnt, char* name, size_t cap) const {
            if (k < 1 || k > m->folders.size()) return false;
            depth = m->folders[k - 1].depth;
            ft = m->folders[k - 1].first;
            cnt = m->folders[k - 1].count;
            snprintf(name, cap, "%s", m->folders[k - 1].name.c_str());
            return true;
        }
    };

    // Рівномірно розкласти треки по папкам (перша — корінь "/").
    void makeFolders(size_t nFolders) {
        folders.clear();
        const size_t n = names.size();
        if (n == 0 || nFolders == 0) return;
        size_t first = 1;
        for (size_t k = 0; k < nFolders; ++k) {
            size_t cnt = (k + 1 == nFolders) ? (n - first + 1) : std::max<size_t>(1, n / nFolders);
            if (first + cnt - 1 > n) cnt = n - first + 1;
            folders.push_back({(uint16_t)first, (uint16_t)cnt, k == 0 ? "/" : "Папка " + std::to_string(k), (uint8_t)(k == 0 ? 0 : 1)});
            first += cnt;
        }
    }
    std::string listId() const {
        char b[64];
        size_t n = ListCodec::buildListId(b, sizeof b, id, (uint16_t)names.size(), (uint16_t)folders.size(), trunc);
        return frameOf(std::string(b, n));
    }
    std::string listPage(uint16_t first, uint16_t count) const {
        char b[ListCodec::kBufCap];
        auto r = ListCodec::buildList(b, sizeof b, id, first, count, (uint16_t)names.size(), Names{this});
        if (!r.n) return "";
        char fr[ListCodec::kFrameBufCap];
        size_t n = ListCodec::wrapBody(b, r.len, fr, sizeof fr);
        return std::string(fr, n);
    }
    std::string folderPage(uint16_t first, uint16_t count) const {
        char b[ListCodec::kBufCap];
        auto r = ListCodec::buildFolderList(b, sizeof b, id, first, count, (uint16_t)folders.size(), Folders{this});
        if (!r.n) return "";
        char fr[ListCodec::kFrameBufCap];
        size_t n = ListCodec::wrapBody(b, r.len, fr, sizeof fr);
        return std::string(fr, n);
    }
};

struct Rig {
    MediaLinkCore* core;
    std::vector<uint8_t> mem;
    std::string txAll;
    size_t txPos = 0;
    uint32_t now = 100000;  // не 0: перевіряємо арифметику часу
    std::vector<std::string> log;
    size_t txSpace = 100000;

    static size_t wr(void* c, const uint8_t* d, size_t n) {
        static_cast<Rig*>(c)->txAll.append(reinterpret_cast<const char*>(d), n);
        return n;
    }
    static size_t sp(void* c) { return static_cast<Rig*>(c)->txSpace; }
    static void lg(void* c, const char* m) { static_cast<Rig*>(c)->log.push_back(m); }

    explicit Rig(bool attach = true) {
        core = new MediaLinkCore();
        mem.assign(cfg::kMaxCacheBytes, 0xAB);  // сміття: перевіряємо, що логіка не покладається на нулі
        if (attach) CHECK(core->attachListMemory(mem.data(), mem.size()));
        MediaLinkCore::Io io;
        io.write = wr;
        io.space = sp;
        io.log = lg;
        io.ctx = this;
        core->begin(io, now);
    }
    ~Rig() { delete core; }
    void feed(const std::string& frame) { core->onBytes(reinterpret_cast<const uint8_t*>(frame.data()), frame.size(), now); }
    void feedBody(const std::string& body) { feed(frameOf(body)); }
    std::vector<std::string> newTx() {
        std::vector<std::string> v;
        while (true) {
            size_t e = txAll.find('\n', txPos);
            if (e == std::string::npos) break;
            v.push_back(txAll.substr(txPos, e - txPos + 1));
            txPos = e + 1;
        }
        return v;
    }
    void goOnline() {
        core->tick(now);
        feedBody("READY,1.2.0,6");
    }
};

static bool startsWith(const std::string& s, const char* p) { return s.compare(0, strlen(p), p) == 0; }

// Симуляція часу + «модуль». Політика: що робити з кожним запитом.
struct Sim {
    Rig& r;
    FakeModule& m;
    struct Pending { uint32_t due; std::string frame; };
    std::vector<Pending> pend;
    uint32_t latency = 3;
    int listReqs = 0, folderReqs = 0, getReqs = 0, playReqs = 0;
    std::vector<std::string> allReqs;
    // reqIndex (з 0) -> 0 = відповісти, 1 = загубити, 2 = відповісти двічі
    std::function<int(const std::string& req, int idx)> policy;
    int violations = 0;
    uint32_t lastReqAt = 0;
    bool outstanding = false;
    std::string lastReq;

    Sim(Rig& rr, FakeModule& mm) : r(rr), m(mm) {}

    void onTx(const std::string& line) {
        if (startsWith(line, "$LIST,") || startsWith(line, "$FLIST,")) {
            bool isF = startsWith(line, "$FLIST,");
            // один запит у польоті: новий (інший) запит до відповіді й раніше ніж за 500 мс — порушення
            if (outstanding && line != lastReq && (r.now - lastReqAt) < cfg::kReqTimeoutMs) ++violations;
            if (outstanding && line == lastReq && (r.now - lastReqAt) < cfg::kReqTimeoutMs - 1) ++violations;
            lastReq = line;
            lastReqAt = r.now;
            outstanding = true;
            int idx = (int)allReqs.size();
            allReqs.push_back(line);
            (isF ? folderReqs : listReqs)++;
            int act = policy ? policy(line, idx) : 0;
            unsigned a = 0, b = 0;
            sscanf(line.c_str() + (isF ? 7 : 6), "%u,%u", &a, &b);
            std::string page = isF ? m.folderPage(a, b) : m.listPage(a, b);
            if (act == 1 || page.empty()) return;
            pend.push_back({r.now + latency, page});
            if (act == 2) pend.push_back({r.now + latency + 1, page});
        } else if (startsWith(line, "$GET*")) {
            ++getReqs;
            pend.push_back({r.now + latency, m.listId()});
        } else if (startsWith(line, "$PLAYFILE,")) {
            ++playReqs;
        }
    }
    uint32_t lastHb = 0;
    uint16_t hbSeq = 0;
    bool hb = true;  // модуль шле HB щосекунди (розд. 3), інакше лінк упав би в Offline через 3 с
    void step(uint32_t ms) {
        for (uint32_t i = 0; i < ms; ++i) {
            ++r.now;
            if (hb && r.now - lastHb >= 1000) {
                lastHb = r.now;
                r.feedBody("HB," + std::to_string(hbSeq++));
            }
            for (size_t k = 0; k < pend.size();) {
                if ((int32_t)(r.now - pend[k].due) >= 0) {
                    std::string fr = pend[k].frame;
                    pend.erase(pend.begin() + k);
                    if (startsWith(fr, "$LIST,") || startsWith(fr, "$FLIST,")) outstanding = false;
                    r.feed(fr);
                } else ++k;
            }
            r.core->tick(r.now);
            for (auto& l : r.newTx()) onTx(l);
        }
    }
    void runUntilReady(uint32_t maxMs) {
        for (uint32_t t = 0; t < maxMs && !r.core->listCache().ready(); ++t) step(1);
    }
};

static std::vector<std::string> makeNames(size_t n, size_t base = 0) {
    std::vector<std::string> v;
    for (size_t i = 0; i < n; ++i) {
        char b[64];
        snprintf(b, sizeof b, "Track %04zu", i + base);
        v.push_back(b);
    }
    return v;
}

static void sameAsModule(const MediaListCache& c, const FakeModule& m, bool exact = true) {
    CHECK(c.ready());
    if (exact) CHECK(c.trackCount() == m.names.size());
    for (size_t i = 0; i < c.trackCount() && i < m.names.size(); ++i) {
        std::string want = m.names[i];
        if (want.size() > cfg::kTrackNameMax) {
            size_t k = cfg::kTrackNameMax;
            while (k > 0 && ((unsigned char)want[k] & 0xC0) == 0x80) --k;
            want.resize(k);
        }
        CHECK_EQ_S(c.trackName((uint16_t)i), want);
    }
    if (exact) {
        CHECK(c.folderCount() == m.folders.size());
        for (size_t k = 0; k < c.folderCount(); ++k) {
            uint16_t f, n;
            const char* nm;
            CHECK(c.folder((uint16_t)k, f, n, nm));
            CHECK(f == m.folders[k].first - 1);
            CHECK(n == m.folders[k].count);
            CHECK(c.folderDepth((uint16_t)k) == m.folders[k].depth);
            CHECK_EQ_S(nm, m.folders[k].name);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Мінімальний суворий валідатор JSON (для перевірки виводу збирачів)
// ---------------------------------------------------------------------------------------------
struct JV {
    const char* p;
    const char* e;
    bool ws() {
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p;
        return true;
    }
    bool str() {
        if (p >= e || *p != '"') return false;
        ++p;
        while (p < e) {
            unsigned char c = *p++;
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c == '\\') {
                if (p >= e) return false;
                char x = *p++;
                if (x == 'u') { for (int i = 0; i < 4; ++i) { if (p >= e || !isxdigit((unsigned char)*p)) return false; ++p; } }
                else if (!strchr("\"\\/bfnrt", x)) return false;
            }
        }
        return false;
    }
    bool val() {
        ws();
        if (p >= e) return false;
        if (*p == '"') return str();
        if (*p == '{') {
            ++p; ws();
            if (p < e && *p == '}') { ++p; return true; }
            for (;;) {
                ws();
                if (!str()) return false;
                ws();
                if (p >= e || *p != ':') return false;
                ++p;
                if (!val()) return false;
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; return true; }
                return false;
            }
        }
        if (*p == '[') {
            ++p; ws();
            if (p < e && *p == ']') { ++p; return true; }
            for (;;) {
                if (!val()) return false;
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; return true; }
                return false;
            }
        }
        if (!strncmp(p, "true", 4)) { p += 4; return true; }
        if (!strncmp(p, "false", 5)) { p += 5; return true; }
        if (!strncmp(p, "null", 4)) { p += 4; return true; }
        if (*p == '-') ++p;
        if (p >= e || !isdigit((unsigned char)*p)) return false;
        while (p < e && isdigit((unsigned char)*p)) ++p;
        return true;
    }
    static bool valid(const char* s, size_t n) {
        JV j{s, s + n};
        if (!j.val()) return false;
        j.ws();
        return j.p == j.e;
    }
};

// Ключові числа з JSON (для звірки)
static long jnum(const std::string& js, const char* key) {
    std::string k = std::string("\"") + key + "\":";
    size_t p = js.find(k);
    if (p == std::string::npos) return -999999;
    return atol(js.c_str() + p + k.size());
}
static size_t countOf(const std::string& s, const std::string& sub) {
    size_t n = 0, p = 0;
    while ((p = s.find(sub, p)) != std::string::npos) { ++n; p += sub.size(); }
    return n;
}

// ---------------------------------------------------------------------------------------------
// 1. Протокол: кадри з розд. 8 контракту
// ---------------------------------------------------------------------------------------------
static void testProtocol() {
    printf("[protocol]\n");
    char b[64];
    auto enc = [&](const Command& c) { size_t n = encodeCommand(c, b, sizeof b); return std::string(b, n); };
    CHECK_EQ_S(enc(cmdList(1, 16)), "$LIST,1,16*34\n");
    CHECK_EQ_S(enc(cmdList(1201, 32)), "$LIST,1201,32*01\n");
    CHECK_EQ_S(enc(cmdFList(1, 8)), "$FLIST,1,8*4D\n");
    CHECK_EQ_S(enc(cmdPlayFile(57, -1)), "$PLAYFILE,57*2C\n");
    CHECK_EQ_S(enc(cmdPlayFile(57, 3)), "$PLAYFILE,57,3*33\n");
    CHECK_EQ_S(enc(cmdArg(CmdType::Hello, 6)), "$HELLO,6*58\n");
    CHECK_EQ_S(enc(cmdArg(CmdType::Hello, 5)), "$HELLO,5*5B\n");  // v5 — лише як «чужа» версія
    CHECK(media_link_cfg::kProtoVer == 6);
    CHECK(encodeCommand(cmdList(0, 5), b, sizeof b) == 0);
    CHECK(encodeCommand(cmdList(1, 33), b, sizeof b) == 0);
    CHECK(encodeCommand(cmdList(1, 0), b, sizeof b) == 0);
    CHECK(encodeCommand(cmdPlayFile(0, -1), b, sizeof b) == 0);
    CHECK(!validateCommand(cmdPlayFile(1, 70000)));
    CHECK(validateCommand(cmdPlayFile(65535, 65535)));

    // LISTID
    auto parse = [&](const std::string& body, Event& e) {
        Frame f;
        memcpy(f.body, body.c_str(), body.size() + 1);
        f.len = (uint16_t)body.size();
        Message m;
        if (!splitFrame(f, m)) return ParseStatus::BadArgs;
        return parseEvent(m, e);
    };
    Event e;
    CHECK(parse("LISTID,3,1235,3,1", e) == ParseStatus::Ok);
    CHECK(e.type == EventType::ListId && e.listId == 3 && e.listTracks == 1235 && e.listFolders == 3 && e.listTrunc);
    CHECK(parse("LISTID,0,0,0,0", e) == ParseStatus::Ok);
    CHECK(e.listId == 0 && e.listTracks == 0 && !e.listTrunc);
    CHECK(parse("LISTID,0,5,5,1", e) == ParseStatus::Ok && e.listTracks == 0 && e.listFolders == 0 && !e.listTrunc);
    CHECK(parse("LISTID,3,1235,3", e) == ParseStatus::BadArgs);
    CHECK(parse("LISTID,3,1235,3,2", e) == ParseStatus::BadArgs);
    CHECK(parse("LISTID,x,1,1,0", e) == ParseStatus::BadArgs);
    CHECK(parse("LISTID,70000,1,1,0", e) == ParseStatus::BadArgs);
    CHECK(parse("LISTID,+3,1,1,0", e) == ParseStatus::BadArgs);

    // Прикладні кадри розд. 8 розбираються справжнім парсером кадрів (сума XOR)
    FrameParser fp;
    Frame fr;
    const char* ex[] = {"$LISTID,3,1235,3,1*3B\n", "$LISTID,0,0,0,0*0F\n", "$LIST,3,1,4,Intro,Song %2C one,Привіт,Track 04*38\n",
                        "$FLIST,3,1,3,0,1,12,/,1,13,40,Rock,1,53,1183,Привіт*4A\n", "$ERR,stale_list,PLAYFILE*75\n",
                        "$FLIST,7,1,8,0,1,2,/,1,3,0,Music,2,3,0,Classic,3,3,3,Bach,2,6,4,Rock,2,10,1,New,1,11,0,Other,2,11,2,New*15\n"};
    for (const char* s : ex) {
        bool got = false;
        for (const char* q = s; *q; ++q) if (fp.feed((uint8_t)*q, fr)) got = true;
        CHECK(got);
    }
}

// ---------------------------------------------------------------------------------------------
// 2. Кадри розд. 8 через автомат: розбір і кеш
// ---------------------------------------------------------------------------------------------
static void testContractFrames() {
    printf("[contract frames]\n");
    Rig r;
    r.goOnline();
    r.feedBody("STATE,usb,play,0,0");
    r.feed("$LISTID,3,4,2,0*00\n");  // погана сума -> ігнорується
    CHECK(r.core->listLoader().state() == MediaListLoader::State::Idle);
    // власний набір: 4 треки / 2 папки з прикладу (імена з кому, кирилицею)
    r.feedBody("LISTID,3,4,2,0");
    CHECK(r.core->listLoader().state() == MediaListLoader::State::Wait);
    CHECK(!r.core->listCache().ready());
    r.now += 400;
    r.core->tick(r.now);
    auto tx = r.newTx();
    bool sawList = false;
    for (auto& l : tx) if (l == frameOf("LIST,1,4")) sawList = true;
    CHECK(sawList);
    r.feedBody("LIST,3,1,4,Intro,Song %2C one,Привіт,Track 04");
    CHECK(r.core->listLoader().state() == MediaListLoader::State::Folders);
    r.now += 5;
    r.core->tick(r.now);
    bool sawF = false;
    for (auto& l : r.newTx()) if (l == frameOf("FLIST,1,2")) sawF = true;
    CHECK(sawF);
    r.feedBody("FLIST,3,1,2,0,1,2,/,1,3,2,Rock");
    const MediaListCache& c = r.core->listCache();
    CHECK(c.ready() && c.id() == 3 && c.trackCount() == 4 && c.folderCount() == 2 && !c.truncated());
    CHECK(c.folderDepth(0) == 0 && c.folderDepth(1) == 1 && c.folderDepth(2) == 0);  // k поза межами -> 0
    CHECK_EQ_S(c.trackName(0), "Intro");
    CHECK_EQ_S(c.trackName(1), "Song , one");
    CHECK_EQ_S(c.trackName(2), "Привіт");
    CHECK_EQ_S(c.trackName(3), "Track 04");
    CHECK(c.folderOfTrack(0) == 0 && c.folderOfTrack(1) == 0 && c.folderOfTrack(2) == 1 && c.folderOfTrack(3) == 1);
    CHECK(c.folderOfTrack(4) == MediaListCache::kNoFolder);
    // LISTID,0 -> порожньо
    r.feedBody("LISTID,0,0,0,0");
    CHECK(!c.ready() && c.id() == 0 && c.trackCount() == 0 && r.core->listLoader().state() == MediaListLoader::State::Idle);
}

// ---------------------------------------------------------------------------------------------
// 3. Повний збір проти справжнього кодувальника модуля
// ---------------------------------------------------------------------------------------------
static void testFullLoad() {
    printf("[full load]\n");
    FakeModule m;
    m.names = makeNames(100);
    m.names[5] = "Song, with comma";
    m.names[6] = "100% *star* $dollar";
    m.names[7] = "Привіт, світ — ґанок Є Ї";
    m.names[8] = "quote\" back\\slash";
    m.makeFolders(3);
    Rig r;
    Sim s(r, m);
    r.goOnline();
    r.feedBody("STATE,sd,play,0,0");
    r.feed(m.listId());
    s.runUntilReady(5000);
    CHECK(r.core->listCache().ready());
    sameAsModule(r.core->listCache(), m);
    CHECK(s.violations == 0);
    CHECK(s.listReqs > 1 && s.folderReqs >= 1);
    CHECK(r.core->listLoader().stats().pagesBad == 0);
    CHECK(r.core->listLoader().stats().timeouts == 0);
    // повторний LISTID з тим самим id (відповідь на GET) не перезапускає збір
    uint32_t loads = r.core->listLoader().stats().loads;
    r.feed(m.listId());
    CHECK(r.core->listLoader().stats().loads == loads && r.core->listCache().ready());
    // жодних списків у черзі команд: черга лишилась порожньою
    CHECK(r.core->queued() == 0);

    // великі імена (96 Б кирилиці = 48 символів) і довші (обрізання 96 Б)
    FakeModule m2;
    for (int i = 0; i < 40; ++i) {
        std::string n;
        for (int k = 0; k < 48 + (i % 3) * 5; ++k) n += "Щ";  // 2 Б на символ: 96, 106, 116 Б
        n += std::to_string(i);
        m2.names.push_back(n);
    }
    m2.makeFolders(2);
    Rig r2;
    Sim s2(r2, m2);
    r2.goOnline();
    r2.feedBody("STATE,usb,play,0,0");
    r2.feed(m2.listId());
    s2.runUntilReady(8000);
    sameAsModule(r2.core->listCache(), m2);
    CHECK(s2.violations == 0);

    // тисяча коротких треків, багато папок
    FakeModule m3;
    m3.names = makeNames(300);
    m3.makeFolders(40);
    Rig r3;
    Sim s3(r3, m3);
    r3.goOnline();
    r3.feedBody("STATE,usb,play,0,0");
    r3.feed(m3.listId());
    s3.runUntilReady(20000);
    sameAsModule(r3.core->listCache(), m3);
    CHECK(s3.violations == 0);
    CHECK(r3.core->listLoader().stats().lastLoadMs > 0);

    // порожній список із id ≠ 0 (захисно)
    FakeModule m4;
    m4.id = 9;
    Rig r4;
    r4.goOnline();
    r4.feedBody("STATE,sd,stop,0,0");
    r4.feed(m4.listId());
    CHECK(r4.core->listCache().ready() && r4.core->listCache().trackCount() == 0);
    // без папок
    FakeModule m5;
    m5.names = makeNames(5);
    Rig r5;
    Sim s5(r5, m5);
    r5.goOnline();
    r5.feedBody("STATE,sd,stop,0,0");
    r5.feed(m5.listId());
    s5.runUntilReady(3000);
    CHECK(r5.core->listCache().ready() && r5.core->listCache().folderCount() == 0 && s5.folderReqs == 0);
}

// ---------------------------------------------------------------------------------------------
// 4. Таймаути, повтори, дублікати, обриви
// ---------------------------------------------------------------------------------------------
static void testRetriesAndDup() {
    printf("[retries / duplicates]\n");
    FakeModule m;
    m.names = makeNames(60);
    m.makeFolders(2);
    {  // загубити першу відповідь двічі -> успіх на третій відправці
        Rig r;
        Sim s(r, m);
        int sentFirst = 0;
        s.policy = [&](const std::string& req, int) {
            if (startsWith(req, "$LIST,1,32*")) { ++sentFirst; return sentFirst <= 2 ? 1 : 0; }
            return 0;
        };
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(10000);
        CHECK(r.core->listCache().ready());
        sameAsModule(r.core->listCache(), m);
        CHECK(sentFirst == 3);
        CHECK(r.core->listLoader().stats().retries == 2);
        CHECK(r.core->listLoader().stats().timeouts == 2);
        CHECK(r.core->listLoader().stats().failures == 0);
        CHECK(s.violations == 0);
    }
    {  // три втрати -> збій, потім автоперезапуск і успіх
        Rig r;
        Sim s(r, m);
        int sentFirst = 0;
        s.policy = [&](const std::string& req, int) {
            if (startsWith(req, "$LIST,1,32*")) { ++sentFirst; return sentFirst <= 3 ? 1 : 0; }
            return 0;
        };
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.step(2500);
        CHECK(r.core->listLoader().state() == MediaListLoader::State::Failed);
        CHECK(!r.core->listCache().ready() && r.core->listCache().trackCount() == 0);
        CHECK(r.core->listLoader().stats().failures == 1);
        s.runUntilReady(15000);
        CHECK(r.core->listCache().ready());
        sameAsModule(r.core->listCache(), m);
        CHECK(r.core->listLoader().stats().restarts == 1);
    }
    {  // дубль відповіді (запізніла оригінальна + повтор) ігнорується
        Rig r;
        Sim s(r, m);
        s.policy = [](const std::string&, int) { return 2; };
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(5000);
        sameAsModule(r.core->listCache(), m);
        CHECK(r.core->listLoader().stats().pagesDup > 0);
    }
    {  // модуль завжди мовчить: рівно kMaxRestarts перезапусків, далі тиша (без нескінченних запитів)
        Rig r;
        Sim s(r, m);
        s.policy = [](const std::string&, int) { return 1; };
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.step(60000);
        CHECK(r.core->listLoader().state() == MediaListLoader::State::Failed);
        CHECK(r.core->listLoader().stats().restarts == cfg::kMaxRestarts);
        CHECK(s.listReqs == (int)(3 * (cfg::kMaxRestarts + 1)));
        int before = s.listReqs;
        s.step(20000);
        CHECK(s.listReqs == before);
        // новий LISTID оживляє
        m.id = 8;
        s.policy = nullptr;
        r.feed(m.listId());
        s.runUntilReady(10000);
        CHECK(r.core->listCache().ready() && r.core->listCache().id() == 8);
    }
}

static void testInterrupts() {
    printf("[interrupts]\n");
    FakeModule m;
    m.names = makeNames(200);
    m.makeFolders(4);
    {  // новий LISTID посеред збору
        FakeModule mA = m;
        Rig r;
        Sim s(r, mA);
        r.goOnline();
        r.feedBody("STATE,usb,play,0,0");
        r.feed(m.listId());
        s.step(330);
        CHECK(!r.core->listCache().ready());
        FakeModule m2;
        m2.id = 8;
        m2.names = makeNames(50, 1000);
        m2.makeFolders(2);
        s.pend.clear();
        s.m = m2;
        r.feed(m2.listId());
        s.runUntilReady(8000);
        CHECK(r.core->listCache().ready() && r.core->listCache().id() == 8);
        sameAsModule(r.core->listCache(), m2);
    }
    {  // запізніла сторінка зі старим id після нового LISTID -> відкинути + пересинхронізація GET
        FakeModule mB = m;
        Rig r;
        Sim s(r, mB);
        r.goOnline();
        r.feedBody("STATE,usb,play,0,0");
        r.feed(m.listId());
        std::string oldPage = m.listPage(1, 32);
        FakeModule m2 = m;
        m2.id = 8;
        s.m = m2;
        r.feed(m2.listId());
        r.feed(oldPage);
        CHECK(r.core->listLoader().stats().pagesStale == 1);
        CHECK(r.core->listCache().trackCount() == 0);
        s.runUntilReady(8000);
        CHECK(r.core->listCache().ready() && r.core->listCache().id() == 8);
        CHECK(s.getReqs >= 1);
    }
    {  // втрата Online / перезапуск модуля / зміна джерела / скан очищають кеш
        FakeModule mm;
        mm.names = makeNames(20);
        mm.makeFolders(2);
        auto ready = [&](Rig& r, Sim& s) {
            r.goOnline();
            r.feedBody("STATE,sd,play,0,0");
            r.feed(mm.listId());
            s.runUntilReady(5000);
            CHECK(r.core->listCache().ready());
        };
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("STATE,usb,play,0,0"); CHECK(!r.core->listCache().ready() && r.core->listCache().id() == 0); }
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("STATE,sd,scan,0,0"); CHECK(!r.core->listCache().ready()); }
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("LISTID,0,0,0,0"); CHECK(!r.core->listCache().ready()); }
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("READY,1.2.0,6"); CHECK(!r.core->listCache().ready()); }  // модуль перезапустився
        { Rig r; Sim s(r, mm); ready(r, s); r.now += 4000; r.core->tick(r.now); CHECK(r.core->link() == LinkState::Offline); CHECK(!r.core->listCache().ready()); }
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("ERR,no_media,LIST"); CHECK(!r.core->listCache().ready()); }
        { Rig r; Sim s(r, mm); ready(r, s); r.feedBody("STATE,sd,pause,0,0"); CHECK(r.core->listCache().ready()); }  // пауза список не чіпає
    }
    {  // ERR stale_list для PLAYFILE -> GET пересинхронізації, далі новий id -> перезбір
        FakeModule mm;
        mm.names = makeNames(20);
        mm.makeFolders(2);
        Rig r;
        Sim s(r, mm);
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(mm.listId());
        s.runUntilReady(5000);
        mm.id = 11;
        mm.names = makeNames(10, 500);
        mm.makeFolders(1);
        r.feedBody("ERR,stale_list,PLAYFILE");
        s.step(50);
        CHECK(s.getReqs == 1);
        s.runUntilReady(8000);
        CHECK(r.core->listCache().id() == 11 && r.core->listCache().trackCount() == 10);
    }
    {  // сторінки поза Online ігноруються й не шкодять
        Rig r;
        r.core->tick(r.now);
        r.feed(frameOf("LIST,1,1,1,A"));
        r.feed(frameOf("FLIST,1,1,1,0,1,1,A"));
        CHECK(!r.core->listCache().ready());
    }
    {  // без пам'яті кешу клієнт вимкнено
        Rig r(false);
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feedBody("LISTID,3,5,1,0");
        r.now += 1000;
        r.core->tick(r.now);
        CHECK(!r.core->listCache().ready());
        for (auto& l : r.newTx()) CHECK(!startsWith(l, "$LIST,"));
    }
}

// ---------------------------------------------------------------------------------------------
// 5. Погані сторінки
// ---------------------------------------------------------------------------------------------
static void testBadPages() {
    printf("[bad pages]\n");
    auto start = [](Rig& r) {
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feedBody("LISTID,5,10,2,0");
        r.now += 400;
        r.core->tick(r.now);
        r.newTx();
    };
    Rig r;
    start(r);
    auto bad0 = [&] { return r.core->listLoader().stats().pagesBad; };
    uint32_t b = bad0();
    r.feedBody("LIST,5,1,3,A,B");            // n=3, імен 2
    r.feedBody("LIST,5,1,2,A,B,C");          // імен більше за n
    r.feedBody("LIST,5,2,1,A");              // не з того треку
    r.feedBody("LIST,5,1,0");                // n=0
    r.feedBody("LIST,5,1,33,A");             // n > 32
    r.feedBody("LIST,5,1,11,A");             // за межі списку
    r.feedBody("LIST,5,x,1,A");              // не число
    r.feedBody("LIST,5,+1,1,A");             // плюс
    r.feedBody("LIST,5,1");                  // обірваний
    r.feedBody("LIST");
    CHECK(bad0() >= b + 8);
    CHECK(r.core->listCache().trackCount() == 0 && !r.core->listCache().ready());
    // коректна сторінка після сміття проходить
    r.feedBody("LIST,5,1,2,A,B");
    CHECK(r.core->listCache().trackCount() == 2);
    // дубль першої: ігнор
    r.feedBody("LIST,5,1,2,A,B");
    CHECK(r.core->listCache().trackCount() == 2);
    // керувальні символи й некоректний UTF-8 в імені
    r.feedBody("LIST,5,3,2,Bad%00Name%0A,\xC3\x28xx");
    CHECK(r.core->listCache().trackCount() == 4);
    CHECK_EQ_S(r.core->listCache().trackName(2), "Bad Name ");
    CHECK_EQ_S(r.core->listCache().trackName(3), "?(xx");
    // порожнє ім'я допустиме
    r.feedBody("LIST,5,5,2,,");
    CHECK(r.core->listCache().trackCount() == 6);
    CHECK_EQ_S(r.core->listCache().trackName(4), "");
    r.feedBody("LIST,5,7,4,a,b,c,d");
    CHECK(r.core->listCache().trackCount() == 10);
    CHECK(r.core->listLoader().state() == MediaListLoader::State::Folders);
    // FLIST: розрив діапазонів / сума / порожня папка / зайві поля -> відкинуто
    uint32_t b2 = bad0();
    r.feedBody("FLIST,5,1,2,0,1,4,/,1,6,4,X");       // пропуск трек 5
    r.feedBody("FLIST,5,1,2,0,1,5,/,1,6,6,X");       // вихід за 10
    r.feedBody("FLIST,5,1,2,0,1,0,/,1,2,9,X");       // count = 0, але наступний запис не з того треку (діапазон 1 -> 2)
    r.feedBody("FLIST,5,1,2,0,1,5,/,1,6,5");         // немає поля імені
    r.feedBody("FLIST,5,1,1,0,1,5,/,1,6,5,X");       // зайві поля
    r.feedBody("FLIST,5,2,1,0,1,5,/");               // не з тієї папки
    r.feedBody("FLIST,5,1,2,1,1,5,/,1,6,5,X");       // v5-кадр / перший запис не з глибиною 0
    r.feedBody("FLIST,5,1,2,1,5,/,6,5,X");           // старий формат v5 (3 поля на запис)
    CHECK(bad0() >= b2 + 8);
    CHECK(!r.core->listCache().ready());
    r.feedBody("FLIST,5,1,2,0,1,5,/,1,6,5,X");
    CHECK(r.core->listCache().ready() && r.core->listCache().folderCount() == 2);
    // Σ ≠ треків на останній сторінці -> збій
    Rig r2;
    start(r2);
    r2.feedBody("LIST,5,1,10,a,b,c,d,e,f,g,h,i,j");
    r2.feedBody("FLIST,5,1,2,0,1,4,/,1,5,4,X");  // сума 8 ≠ 10
    CHECK(r2.core->listLoader().state() == MediaListLoader::State::Failed);
}

// ---------------------------------------------------------------------------------------------
// 6. Переповнення кешу, обрізаний список
// ---------------------------------------------------------------------------------------------
static void testOverflow() {
    printf("[overflow / truncated]\n");
    {  // обрізаний модулем
        FakeModule m;
        m.names = makeNames(50);
        m.makeFolders(2);
        m.trunc = true;
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,usb,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(5000);
        CHECK(r.core->listCache().ready() && r.core->listCache().truncated() && r.core->listCache().moduleTruncated());
        CHECK(!r.core->listCache().localOverflow());
    }
    {  // пул імен переповнено (імена по 96 Б)
        FakeModule m;
        for (int i = 0; i < 800; ++i) {
            std::string n = "N" + std::to_string(i) + "_";
            while (n.size() < 96) n += "x";
            m.names.push_back(n);
        }
        m.makeFolders(6);
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,usb,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(60000);
        const MediaListCache& c = r.core->listCache();
        CHECK(c.ready() && c.localOverflow() && c.truncated());
        CHECK(c.trackCount() > 100 && c.trackCount() < 800);
        CHECK(c.trackCount() * 97 <= c.poolBytes());
        sameAsModule(c, m, false);
        // Пул заповнено треками, тож імена папок можуть не вміститись: папки — суцільний префікс від 0,
        // Σ <= trackCount; «хвіст» треків без папки допустимий (folderOfTrack дає kNoFolder).
        uint32_t next = 0;
        for (uint16_t k = 0; k < c.folderCount(); ++k) {
            uint16_t f, n;
            const char* nm;
            CHECK(c.folder(k, f, n, nm));
            CHECK(f == next && n >= 1);
            next += n;
        }
        CHECK(c.folderCount() >= 1 && next >= 1 && next <= c.trackCount());
        CHECK(s.violations == 0);
    }
    {  // [P8a2] межа kMaxTracks: на 1 менше, рівно, +1 і +1000 коротких імен
        const size_t kMax = cfg::kMaxTracks;
        const size_t counts[] = {kMax - 1, kMax, kMax + 1, kMax + 1000};
        for (size_t count : counts) {
            const bool over = count > kMax;
            FakeModule m;
            m.names = makeNames(count);
            m.makeFolders(30);
            Rig r;
            Sim s(r, m);
            r.goOnline();
            r.feedBody("STATE,usb,play,0,0");
            r.feed(m.listId());
            s.runUntilReady(120000);
            const MediaListCache& c = r.core->listCache();
            CHECK(c.ready());
            CHECK(c.localOverflow() == over);
            CHECK(c.truncated() == over);
            CHECK(!c.moduleTruncated());
            CHECK(c.trackCount() == (over ? kMax : count));
            sameAsModule(c, m, !over);
            uint32_t next = 0;
            for (uint16_t k = 0; k < c.folderCount(); ++k) {
                uint16_t f, n;
                const char* nm;
                CHECK(c.folder(k, f, n, nm));
                CHECK(f == next);
                next += n;
            }
            CHECK(next == c.trackCount());
            CHECK(s.violations == 0);
        }
    }
    {  // [P8a2] реальний випадок власника: модуль віддав 1235 і сам позначив обрізання — S3 бере все, localOverflow = false
        FakeModule m;
        m.names = makeNames(1235);
        m.makeFolders(9);
        m.trunc = true;
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,usb,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(120000);
        const MediaListCache& c = r.core->listCache();
        CHECK(c.ready() && c.trackCount() == 1235);
        CHECK(c.moduleTruncated() && !c.localOverflow() && c.truncated());
        sameAsModule(c, m);
        CHECK(s.violations == 0);
    }
}

// ---------------------------------------------------------------------------------------------
// 7. Пріоритет команд, TX
// ---------------------------------------------------------------------------------------------
static void testPriority() {
    printf("[priority]\n");
    FakeModule m;
    m.names = makeNames(100);
    m.makeFolders(2);
    Rig r;
    Sim s(r, m);
    r.goOnline();
    r.feedBody("STATE,sd,play,0,0");
    r.feed(m.listId());
    s.runUntilReady(5000);
    CHECK(r.core->listCache().ready());
    // нема місця в TX: запити списку не йдуть, і стан не псується
    FakeModule m2 = m;
    m2.id = 20;
    s.m = m2;
    r.txSpace = 0;
    r.feed(m2.listId());
    uint32_t before = s.listReqs;
    s.step(3000);
    CHECK(s.listReqs == (int)before);
    CHECK(r.core->listLoader().state() == MediaListLoader::State::Tracks);
    r.txSpace = 100000;
    s.runUntilReady(10000);
    CHECK(r.core->listCache().ready() && r.core->listCache().id() == 20);
    // Пріоритет команд: поки черга команд непорожня (TX недоступний), запити списку не йдуть; після звільнення каналу
    // команди користувача відправляються РАНІШЕ за перший запит списку, а список не займає чергу.
    FakeModule m3 = m;
    m3.id = 21;
    s.m = m3;
    r.txSpace = 0;
    for (int i = 0; i < 10; ++i) CHECK(r.core->send(cmd(CmdType::Next)));
    CHECK(r.core->queued() == 10);
    r.feed(m3.listId());
    const int reqsBefore = s.listReqs;
    s.step(800);
    CHECK(s.listReqs == reqsBefore);              // черга не порожня -> списку нема ходу
    CHECK(r.core->queued() == 10);                // і список чергу не поповнював
    r.txSpace = 100000;
    const size_t posBefore = r.txAll.size();
    s.step(30);
    const std::string after = r.txAll.substr(posBefore);
    const size_t firstNext = after.find("$NEXT*");
    const size_t firstList = after.find("$LIST,");
    CHECK(firstNext != std::string::npos);
    CHECK(firstList == std::string::npos || firstNext < firstList);
    CHECK(r.core->queued() == 0);
    s.runUntilReady(10000);
    CHECK(r.core->listCache().ready() && r.core->listCache().id() == 21);
    CHECK(s.violations == 0);
}

// ---------------------------------------------------------------------------------------------
// 8. PLAYFILE, cur
// ---------------------------------------------------------------------------------------------
static void testPlayFile() {
    printf("[playfile / cur]\n");
    FakeModule m;
    m.names = makeNames(30);
    m.makeFolders(3);
    Rig r;
    Sim s(r, m);
    CHECK(r.core->playFile(0, 0, false, r.now) == PlayFileResult::NotOnline);
    r.goOnline();
    r.feedBody("STATE,sd,play,0,0");
    CHECK(r.core->playFile(0, 0, false, r.now) == PlayFileResult::NotReady);
    r.feed(m.listId());
    CHECK(r.core->playFile(0, 0, false, r.now) == PlayFileResult::NotReady);  // ще вантажиться
    s.runUntilReady(5000);
    CHECK(r.core->playFile(30, 0, false, r.now) == PlayFileResult::OutOfRange);
    CHECK(r.core->playFile(5, 99, true, r.now) == PlayFileResult::Stale);
    CHECK(r.core->playFile(5, m.id, true, r.now) == PlayFileResult::Ok);
    s.step(10);
    bool saw = false;
    for (auto& l : r.txAll.empty() ? std::vector<std::string>() : std::vector<std::string>{r.txAll}) {
        if (l.find("$PLAYFILE,6,7*") != std::string::npos) saw = true;  // 0-базний 5 -> 6, id списку 7
    }
    CHECK(saw);
    CHECK(r.core->playFile(6, m.id, true, r.now) == PlayFileResult::TooFast);  // < 300 мс
    s.step(301);
    CHECK(r.core->playFile(29, 0, false, r.now) == PlayFileResult::Ok);
    s.step(10);
    CHECK(r.txAll.find(frameOf("PLAYFILE,30,7")) != std::string::npos);  // без id клієнта шлемо id кешу
    // повна черга
    s.step(301);
    r.txSpace = 0;
    for (int i = 0; i < 16; ++i) r.core->send(cmd(CmdType::Next));
    CHECK(r.core->playFile(1, 0, false, r.now) == PlayFileResult::QueueFull);
    r.txSpace = 100000;

    // cur: SCOPE=0
    r.feedBody("SCOPE,0");
    r.feedBody("TRACK,7,30");
    CHECK(r.core->currentListIndex() == 6);
    r.feedBody("TRACK,7,29");  // не збігається з довжиною списку
    CHECK(r.core->currentListIndex() == -1);
    r.feedBody("TRACK,31,30");
    CHECK(r.core->currentListIndex() == -1);
    // SCOPE=1: папка "Папка 1" (за makeFolders: 30/3 = 10 треків, друга папка з треку 11)
    r.feedBody("SCOPE,1");
    r.feedBody("FOLDER,Папка 1,10");
    r.feedBody("TRACK,3,10");
    CHECK(r.core->currentListIndex() == 10 + 2);
    r.feedBody("FOLDER,Немає такої,10");
    CHECK(r.core->currentListIndex() == -1);
    r.feedBody("FOLDER,Папка 1,11");
    CHECK(r.core->currentListIndex() == -1);
    // не sd/usb
    r.feedBody("STATE,bt,play,0,0");
    CHECK(r.core->currentListIndex() == -1);
}

// ---------------------------------------------------------------------------------------------
// 9. JSON, query, тіло play
// ---------------------------------------------------------------------------------------------
static MediaListCache* makeCache(std::vector<uint8_t>& mem, const FakeModule& m, bool ready = true) {
    mem.assign(cfg::kMaxCacheBytes, 0);
    MediaListCache* c = new MediaListCache();
    c->attach(mem.data(), mem.size());
    c->begin(m.id, (uint16_t)m.names.size(), (uint16_t)m.folders.size(), false);
    for (auto& n : m.names) c->addTrack(n.data(), n.size());
    for (auto& f : m.folders) c->addFolder(f.first - 1, f.count, f.depth, f.name.data(), f.name.size());
    if (ready) c->finish(false);
    return c;
}

static void testJson() {
    printf("[json]\n");
    FakeModule m;
    m.names = makeNames(120);
    m.names[1] = "q\"uote \\ back";
    m.names[2] = "Привіт Є Ї Ґ";
    m.names[3] = "tab\tnl\n";  // керувальні: кеш санітизує у пробіл
    m.makeFolders(3);
    std::vector<uint8_t> mem;
    MediaListCache* c = makeCache(mem, m);
    char buf[cfg::kWebJsonBufBytes];

    size_t n = media_list_json::buildList(buf, sizeof buf, *c, 0, 50);
    std::string js(buf, n);
    CHECK(n > 0 && JV::valid(buf, n));
    CHECK(jnum(js, "id") == 7 && jnum(js, "total") == 120 && jnum(js, "offset") == 0);
    CHECK(js.find("\"ready\":true") != std::string::npos && js.find("\"truncated\":false") != std::string::npos);
    CHECK(countOf(js, "\"i\":") == 50);
    CHECK(js.find("\"n\":\"q\\\"uote \\\\ back\"") != std::string::npos);
    CHECK(js.find("Привіт Є Ї Ґ") != std::string::npos);
    CHECK(js.find("\"n\":\"tab nl \"") != std::string::npos);
    CHECK(js.find("\"i\":0,\"n\":\"Track 0000\",\"f\":0}") != std::string::npos);
    // межі
    n = media_list_json::buildList(buf, sizeof buf, *c, 110, 50);
    js.assign(buf, n);
    CHECK(JV::valid(buf, n) && countOf(js, "\"i\":") == 10 && jnum(js, "offset") == 110);
    CHECK(js.find("\"i\":119,") != std::string::npos);
    n = media_list_json::buildList(buf, sizeof buf, *c, 120, 50);
    js.assign(buf, n);
    CHECK(JV::valid(buf, n) && js.find("\"items\":[]") != std::string::npos);
    n = media_list_json::buildList(buf, sizeof buf, *c, 4000000000u, 5);
    CHECK(JV::valid(buf, n) && std::string(buf, n).find("\"items\":[]") != std::string::npos);
    n = media_list_json::buildList(buf, sizeof buf, *c, 3, 1);
    js.assign(buf, n);
    CHECK(countOf(js, "\"i\":") == 1 && js.find("\"i\":3,") != std::string::npos);
    // не готовий
    std::vector<uint8_t> mem2;
    MediaListCache* c2 = makeCache(mem2, m, false);
    n = media_list_json::buildList(buf, sizeof buf, *c2, 0, 50);
    js.assign(buf, n);
    CHECK(JV::valid(buf, n) && js.find("\"ready\":false") != std::string::npos && jnum(js, "total") == 0 &&
          js.find("\"items\":[]") != std::string::npos);
    MediaListCache empty;
    n = media_list_json::buildList(buf, sizeof buf, empty, 0, 50);
    CHECK(JV::valid(buf, n) && jnum(std::string(buf, n), "id") == 0);
    // обрізаний
    FakeModule mt = m;
    mt.trunc = true;
    std::vector<uint8_t> mem3;
    MediaListCache* c3 = new MediaListCache();
    mem3.assign(cfg::kMaxCacheBytes, 0);
    c3->attach(mem3.data(), mem3.size());
    c3->begin(5, 2, 0, true);
    c3->addTrack("a", 1);
    c3->addTrack("b", 1);
    c3->finish(false);
    n = media_list_json::buildList(buf, sizeof buf, *c3, 0, 50);
    js.assign(buf, n);
    CHECK(js.find("\"truncated\":true") != std::string::npos && js.find("\"f\"") == std::string::npos && JV::valid(buf, n));

    // найгірші імена 96 Б: сторінка коротша за limit, але валідна, без розриву UTF-8
    FakeModule big;
    for (int i = 0; i < 80; ++i) {
        std::string s;
        for (int k = 0; k < 48; ++k) s += "\"";  // кожна лапка -> \" (2 Б) -> 96 + 96 = ...
        s = std::string(96, '"');
        big.names.push_back(s);
    }
    big.makeFolders(2);
    std::vector<uint8_t> mem4;
    MediaListCache* c4 = makeCache(mem4, big);
    n = media_list_json::buildList(buf, sizeof buf, *c4, 0, 50);
    js.assign(buf, n);
    CHECK(n > 0 && n < sizeof buf && JV::valid(buf, n));
    size_t items = countOf(js, "\"i\":");
    CHECK(items >= 10 && items < 50);
    // малий буфер: не виходить за межі й лишається валідним
    for (size_t cap = 128; cap < 700; cap += 37) {
        std::vector<char> sm(cap + 8, 'Z');
        size_t k = media_list_json::buildList(sm.data(), cap, *c, 0, 50);
        CHECK(k < cap);
        if (k) CHECK(JV::valid(sm.data(), k));
        for (size_t i = cap; i < cap + 8; ++i) CHECK(sm[i] == 'Z');
    }
    CHECK(media_list_json::buildList(buf, 64, *c, 0, 5) == 0);

    // папки
    n = media_list_json::buildFolders(buf, sizeof buf, *c, 0, 50);
    js.assign(buf, n);
    CHECK(JV::valid(buf, n) && jnum(js, "total") == 3 && countOf(js, "\"from\":") == 3);
    CHECK(js.find("{\"i\":0,\"n\":\"/\",\"from\":0,\"count\":40,\"d\":0}") != std::string::npos);
    CHECK(countOf(js, "\"d\":") == 3 && js.find("\"d\":1}") != std::string::npos);
    n = media_list_json::buildFolders(buf, sizeof buf, *c, 2, 1);
    js.assign(buf, n);
    CHECK(JV::valid(buf, n) && countOf(js, "\"from\":") == 1 && js.find("\"i\":2,") != std::string::npos);
    n = media_list_json::buildFolders(buf, sizeof buf, *c2, 0, 50);
    CHECK(JV::valid(buf, n) && std::string(buf, n).find("\"folders\":[]") != std::string::npos);

    // appendCur
    char pb[128];
    strcpy(pb, "{\"a\":1}");
    size_t pn = media_list_json::appendCur(pb, sizeof pb, strlen(pb), 12);
    CHECK_EQ_S(pb, "{\"a\":1,\"cur\":12}");
    CHECK(pn == strlen(pb));
    strcpy(pb, "{\"a\":1}");
    media_list_json::appendCur(pb, sizeof pb, strlen(pb), -1);
    CHECK_EQ_S(pb, "{\"a\":1,\"cur\":-1}");
    strcpy(pb, "{\"a\":1}");
    CHECK(media_list_json::appendCur(pb, 12, strlen(pb), 5) == 0);
    strcpy(pb, "{\"a\":1");
    CHECK(media_list_json::appendCur(pb, sizeof pb, strlen(pb), 5) == 0);
    strcpy(pb, "{\"a\":1}");
    media_list_json::appendCur(pb, sizeof pb, strlen(pb), 0);
    CHECK(JV::valid(pb, strlen(pb)));

    delete c; delete c2; delete c3; delete c4;
}

static void testQueryAndBody() {
    printf("[query / body]\n");
    using namespace media_list_json;
    uint32_t o, l;
    CHECK(parseQuery(nullptr, nullptr, o, l) == QueryErr::Ok && o == 0 && l == 50);
    CHECK(parseQuery("10", "20", o, l) == QueryErr::Ok && o == 10 && l == 20);
    CHECK(parseQuery("0", "50", o, l) == QueryErr::Ok && l == 50);
    CHECK(parseQuery(nullptr, "51", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "0", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "-1", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "5x", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "+5", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery(nullptr, "1.5", o, l) == QueryErr::LimitInvalid);
    CHECK(parseQuery("abc", nullptr, o, l) == QueryErr::OffsetInvalid);
    CHECK(parseQuery("-1", nullptr, o, l) == QueryErr::OffsetInvalid);
    CHECK(parseQuery("", nullptr, o, l) == QueryErr::OffsetInvalid);
    CHECK(parseQuery("99999999999", nullptr, o, l) == QueryErr::OffsetInvalid);
    CHECK(parseQuery("4294967295", nullptr, o, l) == QueryErr::Ok && o == 4294967295u);

    uint16_t idx, id;
    bool has;
    auto P = [&](const char* s) { return parsePlay(s, s ? strlen(s) : 0, idx, id, has); };
    PlayParse r = P("{\"index\":27}");
    CHECK(r.err == ParseErr::Ok && idx == 27 && !has);
    r = P("{\"index\":27,\"id\":3}");
    CHECK(r.err == ParseErr::Ok && idx == 27 && id == 3 && has);
    r = P(" { \"id\" : 65535 , \"index\" : 0 } ");
    CHECK(r.err == ParseErr::Ok && idx == 0 && id == 65535 && has);
    r = P("{\"index\":65534}");
    CHECK(r.err == ParseErr::Ok && idx == 65534);
    CHECK(P("{\"index\":65535}").err == ParseErr::OutOfRange);
    CHECK(P("{\"index\":99999999999999}").err == ParseErr::OutOfRange);
    CHECK(P(nullptr).err == ParseErr::NoBody);
    CHECK(P("").err == ParseErr::NoBody);
    CHECK(P("{").err == ParseErr::InvalidJson);
    CHECK(P("[1]").err == ParseErr::InvalidJson);
    CHECK(P("{\"index\":1,}").err == ParseErr::InvalidJson);
    CHECK(P("{\"index\":1}x").err == ParseErr::InvalidJson);
    CHECK(P("{\"index\":1,\"index\":2}").err == ParseErr::InvalidJson);   // дублікат
    CHECK(P("{\"index\":1,\"id\":1,\"id\":2}").err == ParseErr::InvalidJson);
    r = P("{\"index\":1,\"x\":2}");
    CHECK(r.err == ParseErr::UnknownField && !strcmp(r.field, "unknown"));
    r = P("{\"x\":[1,{\"a\":2}]}");
    CHECK(r.err == ParseErr::UnknownField);
    r = P("{}");
    CHECK(r.err == ParseErr::MissingField && !strcmp(r.field, "index"));
    r = P("{\"id\":3}");
    CHECK(r.err == ParseErr::MissingField);
    r = P("{\"index\":\"5\"}");
    CHECK(r.err == ParseErr::InvalidValue && !strcmp(r.field, "index"));
    CHECK(P("{\"index\":-1}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":1.5}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":1e2}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":true}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":null}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":[1]}").err == ParseErr::InvalidValue);
    r = P("{\"index\":1,\"id\":0}");
    CHECK(r.err == ParseErr::InvalidValue && !strcmp(r.field, "id"));
    CHECK(P("{\"index\":1,\"id\":65536}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":1,\"id\":\"3\"}").err == ParseErr::InvalidValue);
    CHECK(P("{\"index\":01}").err == ParseErr::InvalidJson);
    CHECK(P("{\"ind\\u0065x\":4}").err == ParseErr::Ok && idx == 4);
    CHECK(P("{\"index\":1,\"verylongkeyverylongkey\":1}").err == ParseErr::UnknownField);
    CHECK(P("{\"x\":{\"a\":{\"b\":{\"c\":{\"d\":{\"e\":1}}}}}}").err == ParseErr::InvalidJson);  // надто глибоко
    CHECK(P("{\"x\":{\"a\":{\"b\":{\"c\":{\"d\":1}}}}}").err == ParseErr::UnknownField);     // у межах kWebMaxNestDepth
    CHECK_EQ_S(errorCode(ParseErr::OutOfRange), "out_of_range");
    CHECK(errorCode(ParseErr::Ok) == nullptr);
}

// ---------------------------------------------------------------------------------------------
// 10. Регресія: рукостискання з proto 5, сумісність
// ---------------------------------------------------------------------------------------------
static void testHandshake() {
    printf("[handshake]\n");
    {
        Rig r;
        CHECK(r.txAll.find("$HELLO,6*58\n") != std::string::npos);
        CHECK(r.txAll.find("$HELLO,5*5B\n") == std::string::npos);
        r.core->tick(r.now);
        r.feedBody("READY,1.2.0,6");
        CHECK(r.core->link() == LinkState::Online);
    }
    for (int badVer : {5, 7, 4}) {  // v5 більше не підтримується; «майбутня» версія — теж несумісна
        Rig r;
        r.core->tick(r.now);
        r.feedBody("READY,1.1.1," + std::to_string(badVer));
        CHECK(r.core->link() == LinkState::Incompatible);
    }
    {
        Rig r;
        r.core->tick(r.now);
        r.feedBody("READY,1.1.1,5");  // модуль із v5: Incompatible, список не збираємо
        CHECK(r.core->link() == LinkState::Incompatible);
        r.feedBody("LISTID,3,10,1,0");
        CHECK(!r.core->listCache().ready() && r.core->listLoader().state() == MediaListLoader::State::Idle);
    }
}

// ---------------------------------------------------------------------------------------------
// 10b. [P8f-b] Дерево папок (proto 6): глибина, проміжні папки, некоректні записи
// ---------------------------------------------------------------------------------------------
static void checkInvariants(const MediaListCache& c);

// Запис дерева для сценаріїв: глибина, кількість ПРЯМИХ треків, ім'я. first обчислюється за порядком (pre-order).
struct TreeRec {
    uint8_t depth;
    uint16_t count;
    std::string name;
};

static void setTree(FakeModule& m, const std::vector<TreeRec>& t) {
    m.folders.clear();
    uint32_t total = 0;
    for (auto& r : t) total += r.count;
    m.names = makeNames(total);
    uint32_t first = 1;
    for (auto& r : t) {
        m.folders.push_back({(uint16_t)first, r.count, r.name, r.depth});
        first += r.count;
    }
}

// Батько запису k (найближчий попередній із глибиною d − 1): -1 = корінь, -2 = батька немає (порушення).
static int parentOf(const MediaListCache& c, uint16_t k) {
    const uint8_t d = c.folderDepth(k);
    if (d == 0) return -1;
    for (int j = (int)k - 1; j >= 0; --j)
        if (c.folderDepth((uint16_t)j) == d - 1) return j;
    return -2;
}

// LISTID + (після паузи) готовність приймати сторінки; Rig онлайн, sd грає.
static void startLoad(Rig& r, unsigned id, unsigned tracks, unsigned folders) {
    r.goOnline();
    r.feedBody("STATE,sd,play,0,0");
    r.feedBody("LISTID," + std::to_string(id) + "," + std::to_string(tracks) + "," + std::to_string(folders) + ",0");
    r.now += 400;
    r.core->tick(r.now);
    r.newTx();
}

static void feedTracks(Rig& r, unsigned id, unsigned n) {
    for (unsigned first = 1; first <= n;) {
        const unsigned cnt = std::min(32u, n - first + 1);
        std::string b = "LIST," + std::to_string(id) + "," + std::to_string(first) + "," + std::to_string(cnt);
        for (unsigned k = 0; k < cnt; ++k) b += ",T" + std::to_string(first + k);
        r.feedBody(b);
        first += cnt;
    }
}

static void testFolderTree() {
    printf("[folder tree / depth]\n");
    // 1. Вектор з контракту v6 (розд. 8): сума XOR, 8 записів, дві «New» розрізняються батьком
    {
        const std::string body =
            "FLIST,7,1,8,0,1,2,/,1,3,0,Music,2,3,0,Classic,3,3,3,Bach,2,6,4,Rock,2,10,1,New,1,11,0,Other,2,11,2,New";
        CHECK_EQ_S(frameOf(body),
                   "$FLIST,7,1,8,0,1,2,/,1,3,0,Music,2,3,0,Classic,3,3,3,Bach,2,6,4,Rock,2,10,1,New,1,11,0,Other,2,11,2,New*15\n");
        Rig r;
        startLoad(r, 7, 12, 8);
        feedTracks(r, 7, 12);
        CHECK(r.core->listLoader().state() == MediaListLoader::State::Folders);
        r.feedBody(body);
        const MediaListCache& c = r.core->listCache();
        CHECK(c.ready() && !c.truncated() && c.trackCount() == 12 && c.folderCount() == 8);
        struct E { uint8_t d; uint16_t from, count; const char* n; };
        const E want[] = {{0, 0, 2, "/"},     {1, 2, 0, "Music"}, {2, 2, 0, "Classic"}, {3, 2, 3, "Bach"},
                          {2, 5, 4, "Rock"}, {2, 9, 1, "New"},   {1, 10, 0, "Other"},   {2, 10, 2, "New"}};
        uint32_t sum = 0;
        for (uint16_t k = 0; k < 8; ++k) {
            uint16_t f, n;
            const char* nm;
            CHECK(c.folder(k, f, n, nm));
            CHECK(f == want[k].from && n == want[k].count && c.folderDepth(k) == want[k].d);
            CHECK_EQ_S(nm, want[k].n);
            sum += n;
        }
        CHECK(sum == 12);
        CHECK(parentOf(c, 3) == 2 && parentOf(c, 2) == 1 && parentOf(c, 1) == 0);  // Bach -> Classic -> Music -> /
        CHECK(parentOf(c, 4) == 1 && parentOf(c, 5) == 1);                          // Rock, New -> Music
        CHECK(parentOf(c, 6) == 0 && parentOf(c, 7) == 6);                          // Other -> /, друга New -> Other
        CHECK(parentOf(c, 0) == -1);
        // трек -> запис: проміжні (count = 0) ніколи не повертаються
        const int want_f[12] = {0, 0, 3, 3, 3, 4, 4, 4, 4, 5, 7, 7};
        for (uint16_t i = 0; i < 12; ++i) CHECK(c.folderOfTrack(i) == want_f[i]);
        CHECK(r.core->listLoader().stats().pagesBad == 0 && r.core->listLoader().stats().failures == 0);
        // JSON: поле "d", валідність, точний запис
        std::vector<uint8_t> dummy;
        char buf[4096];
        size_t n = media_list_json::buildFolders(buf, sizeof buf, c, 0, 50);
        std::string js(buf, n);
        CHECK(n > 0 && JV::valid(buf, n));
        CHECK(js.find("{\"i\":3,\"n\":\"Bach\",\"from\":2,\"count\":3,\"d\":3}") != std::string::npos);
        CHECK(js.find("{\"i\":1,\"n\":\"Music\",\"from\":2,\"count\":0,\"d\":1}") != std::string::npos);
        CHECK(js.find("{\"i\":7,\"n\":\"New\",\"from\":10,\"count\":2,\"d\":2}") != std::string::npos);
        n = media_list_json::buildFolders(buf, sizeof buf, c, 6, 50);  // пагінація не змінилась
        js.assign(buf, n);
        CHECK(JV::valid(buf, n) && js.find("\"offset\":6") != std::string::npos && js.find("\"i\":6,") != std::string::npos &&
              js.find("\"i\":5,") == std::string::npos);
    }
    // 2. Глибоке дерево (5 рівнів), проміжні папки, однакові імена в різних гілках — повний збір через Sim, кілька сторінок
    {
        std::vector<TreeRec> t = {{0, 1, "/"}};
        for (int i = 0; i < 8; ++i) {
            t.push_back({1, 0, "Dir " + std::to_string(i)});
            t.push_back({2, 0, "Sub"});
            t.push_back({3, 0, "Deep"});
            t.push_back({4, 0, "Deeper"});
            t.push_back({5, (uint16_t)(1 + i % 3), "Deepest"});
            t.push_back({2, 2, "Leaf"});
        }
        FakeModule m;
        setTree(m, t);
        CHECK(m.folders.size() == 49);
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(8000);
        const MediaListCache& c = r.core->listCache();
        CHECK(c.ready() && !c.truncated());
        sameAsModule(c, m);
        checkInvariants(c);
        CHECK(s.violations == 0 && s.folderReqs >= 2);  // не менше двох сторінок FLIST
        CHECK(r.core->listLoader().stats().pagesBad == 0 && r.core->listLoader().stats().failures == 0);
        int deepest = 0;
        for (uint16_t k = 0; k < c.folderCount(); ++k) {
            CHECK(parentOf(c, k) != -2);
            if (c.folderDepth(k) == 5) ++deepest;
        }
        CHECK(deepest == 8);
        std::vector<uint8_t> mem;
        char buf[4096];
        size_t n = media_list_json::buildFolders(buf, sizeof buf, c, 0, 50);
        CHECK(n > 0 && JV::valid(buf, n));
        CHECK(std::string(buf, n).find("\"d\":5}") != std::string::npos);
    }
    // 3. Глибина 15 приймається (межа); 16 / -1 / не число / порожня / «+1» / «01x» — сторінка bad
    {
        std::vector<TreeRec> t = {{0, 1, "/"}};
        for (int d = 1; d <= 15; ++d) t.push_back({(uint8_t)d, (uint16_t)(d == 15 ? 1 : 0), "L" + std::to_string(d)});
        FakeModule m;
        setTree(m, t);
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(8000);
        CHECK(r.core->listCache().ready() && r.core->listCache().folderCount() == 16);
        CHECK(r.core->listCache().folderDepth(15) == 15);
        sameAsModule(r.core->listCache(), m);
        checkInvariants(r.core->listCache());
    }
    {
        Rig r;
        startLoad(r, 5, 4, 2);
        feedTracks(r, 5, 4);
        CHECK(r.core->listLoader().state() == MediaListLoader::State::Folders);
        auto bad0 = [&] { return r.core->listLoader().stats().pagesBad; };
        const char* badBodies[] = {
            "FLIST,5,1,2,0,1,2,/,16,3,2,X",   // глибина 16 (> 15)
            "FLIST,5,1,2,0,1,2,/,-1,3,2,X",   // від'ємна
            "FLIST,5,1,2,0,1,2,/,x,3,2,X",    // не число
            "FLIST,5,1,2,0,1,2,/,,3,2,X",     // порожня
            "FLIST,5,1,2,0,1,2,/,+1,3,2,X",   // з плюсом
            "FLIST,5,1,2,0,1,2,/,01x,3,2,X",  // сміття
            "FLIST,5,1,2,0,1,2,/,1,3,2",      // немає імені
            "FLIST,5,1,2,1,1,2,/,1,3,2,X",    // перший запис списку не з глибиною 0
            "FLIST,5,1,2,0,1,2,/,0,3,2,X",    // другий запис знову глибини 0 (батька немає)
            "FLIST,5,1,2,0,1,2,/,2,3,2,X",    // стрибок глибини 0 -> 2 (батька з d = 1 немає)
            "FLIST,5,1,2,0,1,0,/,1,1,4,X",    // count = 0, і наступний запис знову з треку 1 (Σ не росте) — допустимо?
        };
        // останній варіант коректний за форматом: корінь без файлів + папка з 4 треками. Перевіряємо окремо нижче.
        uint32_t b = bad0();
        for (size_t i = 0; i + 1 < sizeof(badBodies) / sizeof(badBodies[0]); ++i) r.feedBody(badBodies[i]);
        CHECK(bad0() == b + 10);
        CHECK(!r.core->listCache().ready() && r.core->listCache().folderCount() == 0);
        // «хвостовий» запис із count = 0, що вказує за останній трек (контракт цього не допускає)
        r.feedBody("FLIST,5,1,2,0,1,4,/,1,5,0,X");
        CHECK(bad0() == b + 11 && !r.core->listCache().ready());
        // корінь без файлів + папка з усіма треками — коректно (корінь видається завжди)
        r.feedBody(badBodies[10]);
        CHECK(bad0() == b + 11 && r.core->listCache().ready() && r.core->listCache().folderCount() == 2);
        CHECK(r.core->listCache().folderDepth(0) == 0 && r.core->listCache().folderDepth(1) == 1);
        uint16_t f, n;
        const char* nm;
        CHECK(r.core->listCache().folder(0, f, n, nm) && f == 0 && n == 0 && std::string(nm) == "/");
        CHECK(r.core->listCache().folder(1, f, n, nm) && f == 0 && n == 4);
        CHECK(r.core->listCache().folderOfTrack(0) == 1 && r.core->listCache().folderOfTrack(3) == 1);
    }
    // 4. Порожній список: ні кеша папок, ні запитів FLIST
    {
        Rig r;
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feedBody("LISTID,9,0,0,0");
        CHECK(r.core->listCache().ready() && r.core->listCache().trackCount() == 0 && r.core->listCache().folderCount() == 0);
        CHECK(r.core->listCache().folderDepth(0) == 0);
    }
    // 5. Переповнення таблиці записів: корінь (count = 0) + 299 папок по 1 треку = 300 записів > kMaxFolders (256)
    {
        std::vector<TreeRec> t = {{0, 0, "/"}};
        for (int i = 0; i < 299; ++i) t.push_back({1, 1, "F" + std::to_string(i)});
        FakeModule m;
        setTree(m, t);
        CHECK(m.folders.size() == 300 && m.names.size() == 299);
        Rig r;
        Sim s(r, m);
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        r.feed(m.listId());
        s.runUntilReady(12000);
        const MediaListCache& c = r.core->listCache();
        CHECK(c.ready() && c.localOverflow() && c.truncated());
        CHECK(c.folderCount() == cfg::kMaxFolders && c.trackCount() == 299);
        CHECK(c.folderDepth(0) == 0 && c.folderDepth(255) == 1 && c.folderDepth(256) == 0);
        checkInvariants(c);
        CHECK(r.core->listLoader().stats().failures == 0);
    }
    // 6. Розкладка кешу: блок рівно kMaxCacheBytes, +1 Б глибини на запис, пул не менший за kNamePoolBytes
    {
        CHECK(cfg::kMaxCacheBytes == 2u * cfg::kMaxTracks + 7u * cfg::kMaxFolders + cfg::kNamePoolBytes);
        std::vector<uint8_t> mem(cfg::kMaxCacheBytes, 0xCD);
        MediaListCache c;
        CHECK(c.attach(mem.data(), mem.size()));
        CHECK(c.poolBytes() == cfg::kNamePoolBytes);
        c.begin(1, 3, 3, false);
        CHECK(c.addTrack("a", 1) && c.addTrack("b", 1) && c.addTrack("c", 1));
        CHECK(c.addFolder(0, 1, 0, "/", 1) && c.addFolder(1, 1, 1, "x", 1) && c.addFolder(2, 1, 200, "y", 1));  // 200 затискається до 15
        c.finish(false);
        CHECK(c.folderDepth(0) == 0 && c.folderDepth(1) == 1 && c.folderDepth(2) == cfg::kMaxFolderDepth);
        // глибина не псує сусідні таблиці: імена й діапазони на місці
        uint16_t f, n;
        const char* nm;
        CHECK(c.folder(2, f, n, nm) && f == 2 && n == 1 && std::string(nm) == "y" && std::string(c.trackName(2)) == "c");
        // менший блок (без місця під таблицю глибин) не приймається
        std::vector<uint8_t> small(2u * cfg::kMaxTracks + 6u * cfg::kMaxFolders + 100, 0);
        MediaListCache c2;
        CHECK(!c2.attach(small.data(), small.size()));
    }
}

// ---------------------------------------------------------------------------------------------
// 11. Fuzz: випадкові й мутовані кадри — без падінь, інваріанти кешу
// ---------------------------------------------------------------------------------------------
static void checkInvariants(const MediaListCache& c) {
    CHECK(c.trackCount() <= cfg::kMaxTracks && c.folderCount() <= cfg::kMaxFolders);
    for (uint16_t i = 0; i < c.trackCount(); ++i) CHECK(strlen(c.trackName(i)) <= cfg::kTrackNameMax);
    if (c.ready()) {
        uint32_t next = 0;
        uint32_t prevD = 0;
        bool anyFolders = c.folderCount() > 0;
        for (uint16_t k = 0; k < c.folderCount(); ++k) {
            uint16_t f, n;
            const char* nm;
            CHECK(c.folder(k, f, n, nm));
            CHECK(f == next && strlen(nm) <= cfg::kFolderNameMax);  // [P8f-b] n = 0 допустимий (проміжні папки)
            const uint8_t d = c.folderDepth(k);
            CHECK(d <= cfg::kMaxFolderDepth);
            CHECK(k == 0 ? d == 0 : (d >= 1 && d <= prevD + 1));  // pre-order: батько існує
            prevD = d;
            next += n;
        }
        if (anyFolders && !c.localOverflow()) CHECK(next == c.trackCount());  // при локальному переповненні записи — префікс
    }
}

static void testFuzz() {
    printf("[fuzz]\n");
    srand(12345);
    FakeModule m;
    m.names = makeNames(150);
    m.names[3] = "Привіт, ґ%*$";
    m.makeFolders(5);
    FakeModule mt;  // [P8f-b] глибоке дерево (проміжні папки, 4 рівні): непарні раунди мутують записи v6
    setTree(mt, {{0, 2, "/"}, {1, 0, "A"}, {2, 3, "B"}, {3, 1, "C"}, {2, 4, "D"}, {1, 2, "E"}, {2, 0, "F"}, {3, 5, "G"}});
    mt.id = 9;
    std::string goodPages[10];
    goodPages[4] = frameOf("ERR,bad_arg,LIST");
    goodPages[5] = frameOf("STATE,sd,play,0,0");
    goodPages[6] = frameOf("ERR,stale_list,PLAYFILE");
    goodPages[7] = frameOf("LISTID,0,0,0,0");
    int readyHits = 0, deepHits = 0;
    for (int round = 0; round < 40; ++round) {
        const FakeModule& mod = (round & 1) ? mt : m;
        goodPages[0] = mod.listPage(1, 32);
        goodPages[1] = mod.listPage((uint16_t)std::min<size_t>(40, mod.names.size()), 32);
        goodPages[2] = mod.folderPage(1, 32);
        goodPages[3] = mod.listId();
        goodPages[8] = mod.folderPage(2, 32);
        goodPages[9] = mod.folderPage(1, 3);
        Rig r;
        r.goOnline();
        r.feedBody("STATE,sd,play,0,0");
        for (int it = 0; it < 1500; ++it) {
            std::string f = goodPages[rand() % 10];
            int mode = rand() % 4;
            if (mode == 1 && !f.empty()) {  // випадкова мутація байта (сума зламається — кадр відкинуто)
                f[rand() % (f.size() - 1)] = (char)(rand() & 0xFF);
            } else if (mode == 2) {  // мутація тіла з перерахунком суми
                size_t e = f.find('*');
                if (e != std::string::npos && e > 2) {
                    std::string body = f.substr(1, e - 1);
                    body[rand() % body.size()] = (char)(32 + rand() % 90);
                    if (rand() % 3 == 0) body += "," + std::string(rand() % 40, 'x');
                    if (body.size() > 250) body.resize(250);
                    f = frameOf(body);
                }
            } else if (mode == 3) {  // випадковий шум
                f.clear();
                for (int k = rand() % 60; k > 0; --k) f += (char)(rand() & 0xFF);
                f += '\n';
            }
            r.feed(f);
            r.now += rand() % 400;
            r.core->tick(r.now);
            r.newTx();
            checkInvariants(r.core->listCache());
            {
                const MediaListCache& cc = r.core->listCache();
                if (cc.ready() && cc.folderCount() > 0) {
                    ++readyHits;
                    for (uint16_t k = 0; k < cc.folderCount(); ++k)
                        if (cc.folderDepth(k) >= 2) { ++deepHits; break; }
                }
            }
        }
    }
    CHECK(readyHits > 100);  // fuzz справді доходить до готового кешу з папками...
    CHECK(deepHits > 20);    // ...і з вкладеними записами (глибина ≥ 2)
    printf("  fuzz: ready %d, deep %d\n", readyHits, deepHits);
}

int main() {
    testProtocol();
    testContractFrames();
    testFullLoad();
    testRetriesAndDup();
    testInterrupts();
    testBadPages();
    testOverflow();
    testPriority();
    testPlayFile();
    testJson();
    testQueryAndBody();
    testHandshake();
    testFolderTree();
    testFuzz();
    printf("\n%ld checks, %ld failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
