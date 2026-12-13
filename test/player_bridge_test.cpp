// ПК-тест: g++ -std=c++17 -I src -I <тека з media_link_config.h / media_state.h / media_protocol.h> test/player_bridge_test.cpp src/core/player_bridge.cpp src/core/player_logic.cpp
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "core/player_bridge.h"
using namespace player_bridge;
using namespace media_proto;

static int g = 0;
#define CHECK(x) do { ++g; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    // Відповідність джерел (обидва напрямки, усі значення)
    CHECK(srcFromProto(Source::Off) == player_logic::SrcId::Off);
    CHECK(srcFromProto(Source::Sd) == player_logic::SrcId::Sd);
    CHECK(srcFromProto(Source::Usb) == player_logic::SrcId::Usb);
    CHECK(srcFromProto(Source::Bt) == player_logic::SrcId::Bt);
    for (auto s : {Source::Off, Source::Sd, Source::Usb, Source::Bt}) CHECK(srcToProto(srcFromProto(s)) == s);
    // Повний цикл через мапінг: Off -> Sd -> Usb -> Bt -> Sd
    Source cur = Source::Off;
    const Source expect[] = {Source::Sd, Source::Usb, Source::Bt, Source::Sd};
    for (Source e : expect) {
        cur = srcToProto(player_logic::nextSource(srcFromProto(cur)));
        CHECK(cur == e);
    }

    static MediaState ms;
    memset(&ms, 0, sizeof ms);
    ms.link = LinkState::Online;
    ms.source = Source::Sd;
    ms.play = PlayState::Play;
    ms.shuffle = true; ms.repeat = 2;
    ms.scopeKnown = true; ms.scopeFolder = true;  // [P4c-a]
    ms.sdMounted = true; ms.usbPresent = false;
    ms.bt = BtStatus::Disconnected;
    strcpy(ms.btName, "Phone");  // лишилось у дзеркалі
    ms.trackNo = 3; ms.trackTotal = 12; ms.posSec = 61; ms.durSec = 200; ms.timeRxMs = 5000;
    strcpy(ms.title, "Пісня про дуже довгу назву, яка точно не вміститься у шістдесят чотири байти");
    strcpy(ms.artist, "Океан Ельзи");
    strcpy(ms.album, "Album");
    strcpy(ms.lastErrCode, "no_media"); ms.errCount = 2;
    strcpy(ms.fwVersion, "m6c");

    PlayerInfo p;
    memset(&p, 0xAA, sizeof p);
    fillPlayerInfo(p, ms);
    CHECK(p.link == LinkState::Online && p.source == Source::Sd && p.play == PlayState::Play);
    CHECK(p.shuffle && p.repeat == 2 && p.sdMounted && !p.usbPresent);
    CHECK(p.scopeKnown && p.scopeFolder);             // [P4c-a] scope з дзеркала
    CHECK(p.trackNo == 3 && p.trackTotal == 12 && p.posSec == 61 && p.durSec == 200 && p.timeRxMs == 5000);
    CHECK(strcmp(p.artist, "Океан Ельзи") == 0 && strcmp(p.album, "Album") == 0);
    CHECK(strcmp(p.errCode, "no_media") == 0 && p.errCount == 2 && strcmp(p.fwVersion, "m6c") == 0);
    CHECK(p.btName[0] == '\0');                       // bt != Connected -> ім'я не публікується
    // Довга назва обрізана по межі символу: у межах буфера, валідний UTF-8, без обірваного хвоста
    const size_t tl = strlen(p.title);
    CHECK(tl > 0 && tl < sizeof p.title);
    CHECK((static_cast<uint8_t>(p.title[tl - 1]) & 0xC0) != 0xC0);   // не лишився початок символу без хвоста
    bool valid = true;
    for (size_t i = 0; i < tl;) {
        uint8_t c = static_cast<uint8_t>(p.title[i]);
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (n == 0 || i + n > tl) { valid = false; break; }
        for (size_t k = 1; k < n; ++k) if ((static_cast<uint8_t>(p.title[i + k]) & 0xC0) != 0x80) valid = false;
        i += n;
    }
    CHECK(valid);
    CHECK(p.title[sizeof p.title - 1] == '\0');
    // Хвіст обнулено
    CHECK(p.title[tl] == '\0' && p.title[sizeof p.title - 1] == '\0');

    // Connected -> ім'я є
    ms.bt = BtStatus::Connected;
    fillPlayerInfo(p, ms);
    CHECK(strcmp(p.btName, "Phone") == 0);

    // [P4c-a] scope: all / folder / невідомо переходять у PlayerInfo без змін (розрізнення known робить JSON)
    ms.scopeKnown = true;  ms.scopeFolder = false;
    fillPlayerInfo(p, ms);
    CHECK(p.scopeKnown && !p.scopeFolder);
    ms.scopeKnown = true;  ms.scopeFolder = true;
    fillPlayerInfo(p, ms);
    CHECK(p.scopeKnown && p.scopeFolder);
    ms.scopeKnown = false; ms.scopeFolder = false;
    fillPlayerInfo(p, ms);
    CHECK(!p.scopeKnown && !p.scopeFolder);
    ms.scopeKnown = true;  ms.scopeFolder = true;  // як було до блока
    fillPlayerInfo(p, ms);

    // Підпис: позиція не впливає, трек / назва / ERR — впливають
    PlayerInfo a = p;
    const uint32_t s0 = infoSignature(a);
    a.posSec += 5; a.timeRxMs += 1000;
    CHECK(infoSignature(a) == s0);
    a.trackNo++;
    CHECK(infoSignature(a) != s0);
    a = p; a.title[0] = 'X';
    CHECK(infoSignature(a) != s0);
    a = p; a.errCount++;
    CHECK(infoSignature(a) != s0);
    a = p; a.play = PlayState::Pause;
    CHECK(infoSignature(a) != s0);

    // Offline: нульове дзеркало -> нульовий PlayerInfo з link = Offline
    memset(&ms, 0, sizeof ms);
    fillPlayerInfo(p, ms);
    CHECK(p.link == LinkState::Offline && p.source == Source::Off && p.title[0] == '\0' && p.trackNo == 0);
    CHECK(!p.scopeKnown && !p.scopeFolder);           // [P4c-a] нульове дзеркало -> scope невідомий

    printf("OK: %d checks, sizeof(PlayerInfo)=%zu, sizeof(MediaState)=%zu\n", g, sizeof(PlayerInfo), sizeof(MediaState));
    return 0;
}
