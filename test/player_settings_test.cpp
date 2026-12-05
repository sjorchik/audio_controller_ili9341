// Тест на ПК для core/player_settings_logic.*: g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I src
//   test/player_settings_test.cpp src/core/player_settings_logic.cpp -o /tmp/ps_test && /tmp/ps_test
#include <stdio.h>
#include <string.h>

#include <string>

#include "core/player_settings_logic.h"

using namespace player_settings;
using media_proto::PlayState;

static int g_fail = 0, g_n = 0;
#define CHECK(c)                                                          \
    do {                                                                  \
        ++g_n;                                                            \
        if (!(c)) { ++g_fail; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

static ParseResult P(const char* s, Partial& p) { return parseSettings(s, strlen(s), p); }
static bool is(const char* s, ParseErr e, const char* field = nullptr) {
    Partial p;
    const ParseResult r = P(s, p);
    if (r.err != e) { printf("  body %s -> err %d (want %d)\n", s, (int)r.err, (int)e); return false; }
    if (field && (r.field == nullptr || strcmp(r.field, field) != 0)) { printf("  body %s -> field %s (want %s)\n", s, r.field ? r.field : "(null)", field); return false; }
    return true;
}

static void testValidation() {
    CHECK(isValidLvl(-40) && isValidLvl(0) && isValidLvl(-20));
    CHECK(!isValidLvl(-41) && !isValidLvl(1) && !isValidLvl(127));
    Values v = makeUnset();
    CHECK(isValid(v));
    v.autostart = 2; CHECK(!isValid(v));
    v = makeUnset(); v.lvl[kBt] = -41; CHECK(!isValid(v));
    // межі в JSON
    CHECK(is("{\"lvl\":{\"sd\":-40}}", ParseErr::Ok));
    CHECK(is("{\"lvl\":{\"sd\":0}}", ParseErr::Ok));
    CHECK(is("{\"lvl\":{\"sd\":-41}}", ParseErr::OutOfRange, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"usb\":1}}", ParseErr::OutOfRange, "lvl.usb"));
    CHECK(is("{\"lvl\":{\"bt\":99999999999}}", ParseErr::OutOfRange, "lvl.bt"));
    CHECK(is("{\"lvl\":{\"sd\":\"-6\"}}", ParseErr::InvalidValue, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"sd\":-6.0}}", ParseErr::InvalidValue, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"sd\":1e1}}", ParseErr::InvalidValue, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"sd\":true}}", ParseErr::InvalidValue, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"sd\":[1]}}", ParseErr::InvalidValue, "lvl.sd"));
    CHECK(is("{\"lvl\":{\"sd\":-}}", ParseErr::InvalidJson));
    CHECK(is("{\"lvl\":{\"sd\":-06}}", ParseErr::InvalidJson));
    CHECK(is("{\"lvl\":{\"sd\":+6}}", ParseErr::InvalidJson));
    CHECK(is("{\"autostart\":1}", ParseErr::InvalidValue, "autostart"));
    CHECK(is("{\"autostart\":\"true\"}", ParseErr::InvalidValue, "autostart"));
    CHECK(is("{\"autostart\":true}", ParseErr::Ok));
    CHECK(is("{\"autostart\":null}", ParseErr::Ok));
    CHECK(is("{\"lvl\":5}", ParseErr::InvalidValue, "lvl"));
    CHECK(is("{\"lvl\":null}", ParseErr::InvalidValue, "lvl"));
    // суворі випадки
    CHECK(is("", ParseErr::NoBody));
    CHECK(is("  \r\n ", ParseErr::NoBody));
    CHECK(is("not json", ParseErr::InvalidJson));
    CHECK(is("[]", ParseErr::InvalidJson));
    CHECK(is("{", ParseErr::InvalidJson));
    CHECK(is("{\"autostart\":true", ParseErr::InvalidJson));
    CHECK(is("{\"autostart\":true,}", ParseErr::InvalidJson));
    CHECK(is("{\"autostart\":true} x", ParseErr::InvalidJson));
    CHECK(is("{\"autostart\" true}", ParseErr::InvalidJson));
    CHECK(is("{}", ParseErr::MissingField));
    CHECK(is("{\"lvl\":{}}", ParseErr::MissingField, "lvl"));
    CHECK(is("{\"foo\":1}", ParseErr::UnknownField, "unknown"));
    CHECK(is("{\"autostart\":true,\"foo\":1}", ParseErr::UnknownField, "unknown"));
    CHECK(is("{\"lvl\":{\"aux\":-6}}", ParseErr::UnknownField, "unknown"));
    CHECK(is("{\"lvl\":{\"s\\u0064\":-6}}", ParseErr::UnknownField, "unknown"));  // escape в ключі не збігається з відомим
    CHECK(is("{\"autostart\":true,\"autostart\":false}", ParseErr::InvalidJson));
    CHECK(is("{\"lvl\":{\"sd\":-6,\"sd\":-7}}", ParseErr::InvalidJson));
    CHECK(is("{\"lvl\":{\"sd\":-6},\"lvl\":{\"usb\":-7}}", ParseErr::InvalidJson));
    CHECK(is(" { \"autostart\" : false , \"lvl\" : { \"sd\" : -6 , \"bt\" : null } } \n", ParseErr::Ok));
    CHECK(is("{\"autostart\":\n\"unterminated}", ParseErr::InvalidValue, "autostart"));
}

static void testMerge() {
    Values v = makeUnset();
    Partial p;
    CHECK(P("{\"autostart\":true}", p).err == ParseErr::Ok);
    CHECK(merge(v, p));
    CHECK(v.autostart == 1 && v.lvl[kSd] == player_settings_cfg::kUnsetLvl);
    CHECK(!merge(v, p));  // те саме значення — без змін
    CHECK(P("{\"lvl\":{\"sd\":-12}}", p).err == ParseErr::Ok);
    CHECK(merge(v, p));
    CHECK(v.autostart == 1 && v.lvl[kSd] == -12 && v.lvl[kUsb] == player_settings_cfg::kUnsetLvl);
    CHECK(P("{\"lvl\":{\"usb\":-6,\"bt\":-30},\"autostart\":false}", p).err == ParseErr::Ok);
    CHECK(merge(v, p));
    CHECK(v.autostart == 0 && v.lvl[kSd] == -12 && v.lvl[kUsb] == -6 && v.lvl[kBt] == -30);
    CHECK(P("{\"lvl\":{\"sd\":null},\"autostart\":null}", p).err == ParseErr::Ok);
    CHECK(merge(v, p));
    CHECK(v.autostart == kAutoUnset && v.lvl[kSd] == player_settings_cfg::kUnsetLvl && v.lvl[kUsb] == -6);
    CHECK(partialIsEmpty(makePartial()));
    CHECK(!partialIsEmpty(p));
    // помилковий розбір не залишає часткових даних? (out скинуто на початку)
    CHECK(P("{\"lvl\":{\"sd\":-6,\"usb\":5}}", p).err == ParseErr::OutOfRange);
}

static void testBlob() {
    Values v = makeUnset();
    v.autostart = 0; v.lvl[kSd] = -40; v.lvl[kUsb] = 0; v.lvl[kBt] = -13;
    uint8_t b[player_settings_cfg::kBlobBytes];
    encodeBlob(v, b);
    Values o;
    CHECK(decodeBlob(b, sizeof(b), o) && equal(v, o));
    Values u = makeUnset();
    encodeBlob(u, b);
    CHECK(decodeBlob(b, sizeof(b), o) && equal(u, o));
    encodeBlob(v, b);
    uint8_t c[player_settings_cfg::kBlobBytes];
    // обрізаний / задовгий / порожній / nullptr
    CHECK(!decodeBlob(b, sizeof(b) - 1, o) && equal(o, makeUnset()));
    CHECK(!decodeBlob(b, 0, o) && equal(o, makeUnset()));
    CHECK(!decodeBlob(nullptr, sizeof(b), o));
    uint8_t big[16]; memcpy(big, b, sizeof(b));
    CHECK(!decodeBlob(big, sizeof(big), o));
    // пошкодження кожного байта (CRC) -> усе null
    for (size_t i = 0; i < sizeof(b); ++i) {
        memcpy(c, b, sizeof(b)); c[i] ^= 0x5A;
        CHECK(!decodeBlob(c, sizeof(c), o) && equal(o, makeUnset()));
    }
    // версія
    memcpy(c, b, sizeof(b)); c[0] = 2; c[5] = crc8(c, 5);
    CHECK(!decodeBlob(c, sizeof(c), o));
    // правильний CRC, але значення поза контрактом
    memcpy(c, b, sizeof(b)); c[2] = (uint8_t)(int8_t)-41; c[5] = crc8(c, 5);
    CHECK(!decodeBlob(c, sizeof(c), o));
    memcpy(c, b, sizeof(b)); c[1] = 3; c[5] = crc8(c, 5);
    CHECK(!decodeBlob(c, sizeof(c), o));
    // pack / unpack: усі межі
    const int vals[] = {player_settings_cfg::kUnsetLvl, -40, -39, -20, -1, 0};
    for (int a : {-1, 0, 1}) for (int s : vals) for (int d : vals) for (int t : vals) {
        Values x; x.autostart = (int8_t)a; x.lvl[kSd] = (int8_t)s; x.lvl[kUsb] = (int8_t)d; x.lvl[kBt] = (int8_t)t;
        CHECK(equal(unpack(pack(x)), x));
    }
    CHECK(pack(makeUnset()) == 0);
    CHECK(equal(unpack(0), makeUnset()));
}

static void testPlan() {
    InitialPlan p = planInitial(makeUnset());
    CHECK(!p.any && !p.sendAutostart && !p.sendLvl[kSd] && !p.sendLvl[kUsb] && !p.sendLvl[kBt]);
    Values v = makeUnset();
    v.autostart = 0;
    p = planInitial(v);
    CHECK(p.any && p.sendAutostart && !p.autostart && !p.sendLvl[kSd] && !p.sendLvl[kUsb] && !p.sendLvl[kBt]);
    v = makeUnset(); v.lvl[kUsb] = -7;
    p = planInitial(v);
    CHECK(p.any && !p.sendAutostart && !p.sendLvl[kSd] && p.sendLvl[kUsb] && p.lvl[kUsb] == -7 && !p.sendLvl[kBt]);
    v.autostart = 1; v.lvl[kSd] = 0; v.lvl[kBt] = -40;
    p = planInitial(v);
    CHECK(p.sendAutostart && p.autostart && p.sendLvl[kSd] && p.lvl[kSd] == 0 && p.sendLvl[kBt] && p.lvl[kBt] == -40);
    // мапінг слотів на протокол
    CHECK(slotToProto(kSd) == media_proto::LvlSlot::Sd);
    CHECK(slotToProto(kUsb) == media_proto::LvlSlot::Usb);
    CHECK(slotToProto(kBt) == media_proto::LvlSlot::Bt);
    CHECK(strcmp(slotName(kSd), "sd") == 0 && strcmp(slotName(kUsb), "usb") == 0 && strcmp(slotName(kBt), "bt") == 0);
}

static void testJson() {
    char buf[200];
    size_t n = buildSettingsJson(buf, sizeof(buf), makeUnset());
    CHECK(n > 0 && std::string(buf) == "{\"autostart\":null,\"lvl\":{\"sd\":null,\"usb\":null,\"bt\":null},\"lvlMin\":-40,\"lvlMax\":0}");
    Values v = makeUnset(); v.autostart = 1; v.lvl[kSd] = -6; v.lvl[kBt] = 0;
    n = buildSettingsJson(buf, sizeof(buf), v);
    CHECK(std::string(buf) == "{\"autostart\":true,\"lvl\":{\"sd\":-6,\"usb\":null,\"bt\":0},\"lvlMin\":-40,\"lvlMax\":0}");
    CHECK(n == strlen(buf));
    v.autostart = 0; v.lvl[kUsb] = -40;
    buildSettingsJson(buf, sizeof(buf), v);
    CHECK(std::string(buf).find("\"autostart\":false") == 1);
    // відповідь GET не є валідним тілом POST (lvlMin / lvlMax — невідомі поля)
    Partial p;
    CHECK(P(buf, p).err == ParseErr::UnknownField);
    char small[10];
    CHECK(buildSettingsJson(small, sizeof(small), v) == 0 && small[0] == '\0');  // замалий буфер
    CHECK(buildSettingsJson(nullptr, 10, v) == 0);
    CHECK(buildSettingsJson(buf, 0, v) == 0);
    CHECK(strcmp(errorCode(ParseErr::OutOfRange), "out_of_range") == 0 && errorCode(ParseErr::Ok) == nullptr);
}

static void testBt() {
    BtAction a;
    auto B = [&](const char* s) { return parseBt(s, strlen(s), a); };
    CHECK(B("{\"action\":\"pair\"}").err == ParseErr::Ok && a == BtAction::Pair);
    CHECK(B(" {\"action\" : \"forget\" } ").err == ParseErr::Ok && a == BtAction::Forget);
    CHECK(B("").err == ParseErr::NoBody);
    CHECK(B("{}").err == ParseErr::MissingField);
    CHECK(B("{\"action\":\"PAIR\"}").err == ParseErr::InvalidValue);
    CHECK(B("{\"action\":\"pa\\u0069r\"}").err == ParseErr::InvalidValue);
    CHECK(B("{\"action\":1}").err == ParseErr::InvalidValue);
    CHECK(B("{\"action\":\"pair\",\"action\":\"forget\"}").err == ParseErr::InvalidJson);
    CHECK(B("{\"action\":\"pair\",\"x\":1}").err == ParseErr::UnknownField);
    CHECK(B("{\"x\":1}").err == ParseErr::UnknownField);
    CHECK(B("{\"action\":\"pair\"} z").err == ParseErr::InvalidJson);
    CHECK(B("nope").err == ParseErr::InvalidJson);
    // перевірки за дзеркалом модуля
    using S = media_proto::Source; using T = media_proto::BtStatus;
    CHECK(checkBtAction(BtAction::Pair, false, S::Bt, T::Disconnected) == BtVerdict::LinkNotOnline);
    CHECK(checkBtAction(BtAction::Forget, false, S::Bt, T::Connected) == BtVerdict::LinkNotOnline);
    CHECK(checkBtAction(BtAction::Pair, true, S::Sd, T::Disconnected) == BtVerdict::NotBtSource);
    CHECK(checkBtAction(BtAction::Pair, true, S::Off, T::Disconnected) == BtVerdict::NotBtSource);
    CHECK(checkBtAction(BtAction::Pair, true, S::Bt, T::Connected) == BtVerdict::BtBusy);
    CHECK(checkBtAction(BtAction::Pair, true, S::Bt, T::Disconnected) == BtVerdict::Ok);
    CHECK(checkBtAction(BtAction::Pair, true, S::Bt, T::Pairing) == BtVerdict::Ok);   // повторний pair лише перезапускає таймер
    CHECK(checkBtAction(BtAction::Forget, true, S::Sd, T::Connected) == BtVerdict::Ok);
    CHECK(btVerdictCode(BtVerdict::Ok) == nullptr && strcmp(btVerdictCode(BtVerdict::BtBusy), "bt_busy") == 0);
}

static void testPauseGate() {
    const uint32_t W = player_settings_cfg::kPauseWaitMs;
    const PlayState states[] = {PlayState::Play, PlayState::Scan, PlayState::Pause, PlayState::Stop, PlayState::Idle};
    // onPlayerActive: false = інший вхід / standby, true = Player активний
    for (int active = 0; active < 2; ++active) {
        for (PlayState st : states) {
            for (int repeat = 0; repeat < 2; ++repeat) {  // 0 = перший Online після старту, 1 = повторний (перезапуск модуля)
                PauseGate g; gateInit(g, 0);
                uint32_t epoch = 1;
                if (repeat) {  // спершу перший Online й рішення, потім перезапуск модуля
                    gateStep(g, 100, epoch, true, active != 0, PlayState::Pause, W);
                    gateStep(g, 5000, epoch, true, active != 0, PlayState::Pause, W);
                    ++epoch;
                }
                const bool wantsBefore = gateWantsState(g, epoch, true);
                CHECK(wantsBefore);  // нова епоха -> потрібен стан
                const bool send = gateStep(g, 10000, epoch, true, active != 0, st, W);
                const bool playing = (st == PlayState::Play || st == PlayState::Scan);
                CHECK(send == (!active && playing));
                // одноразовість: після рішення (крім Idle = «стану ще немає») далі ніколи
                if (st != PlayState::Idle) {
                    CHECK(!gateStep(g, 10100, epoch, true, active != 0, PlayState::Play, W));
                    CHECK(!gateStep(g, 10200, epoch, true, active != 0, PlayState::Scan, W));
                    CHECK(!gateWantsState(g, epoch, true));
                }
            }
        }
    }
    // очікування стану: Idle (STATE ще не прийшов), потім play у вікні -> PAUSE один раз
    {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, PlayState::Idle, W));
        CHECK(gateWantsState(g, 1, true));
        CHECK(gateStep(g, 1500, 1, true, false, PlayState::Play, W));
        CHECK(!gateWantsState(g, 1, true));
        CHECK(!gateStep(g, 1600, 1, true, false, PlayState::Play, W));
    }
    // Pause / Stop у вікні завершують рішення: пізніший play (користувач сам) не викликає паузу
    for (PlayState st : {PlayState::Pause, PlayState::Stop}) {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, st, W));
        CHECK(!gateStep(g, 1500, 1, true, false, PlayState::Play, W));
    }
    // вікно минуло: play пізніше НЕ викликає паузу (користувач міг запустити сам)
    {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, PlayState::Idle, W));
        CHECK(!gateStep(g, 1000 + W + 1, 1, true, false, PlayState::Play, W));
        CHECK(!gateWantsState(g, 1, true));
    }
    // межа вікна: рівно W — ще можна
    {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, PlayState::Idle, W));
        CHECK(gateStep(g, 1000 + W, 1, true, false, PlayState::Play, W));
    }
    // лінк упав у вікні -> рішення скасовано; нова епоха — нове рішення
    {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, PlayState::Idle, W));
        CHECK(!gateStep(g, 1200, 1, false, false, PlayState::Play, W));
        CHECK(!gateWantsState(g, 1, true));
        CHECK(gateStep(g, 9000, 2, true, false, PlayState::Play, W));
    }
    // не Online зовсім: стан не потрібен
    { PauseGate g; gateInit(g, 0); CHECK(!gateWantsState(g, 0, false)); CHECK(!gateWantsState(g, 5, false)); }
    // користувач перейшов на Player у вікні -> рішення скасовано
    {
        PauseGate g; gateInit(g, 0);
        CHECK(!gateStep(g, 1000, 1, true, false, PlayState::Idle, W));
        CHECK(!gateStep(g, 1500, 1, true, true, PlayState::Play, W));
        CHECK(!gateStep(g, 1600, 1, true, false, PlayState::Play, W));
    }
    // переповнення millis(): старт близько до UINT32_MAX
    {
        PauseGate g; gateInit(g, 0);
        const uint32_t t0 = 0xFFFFFF00u;
        CHECK(!gateStep(g, t0, 1, true, false, PlayState::Idle, W));
        CHECK(gateStep(g, t0 + 1000u, 1, true, false, PlayState::Play, W));  // обгорнулося через 0
    }
    // епоха не змінилась і рішення немає -> нічого
    { PauseGate g; gateInit(g, 3); CHECK(!gateWantsState(g, 3, true)); CHECK(!gateStep(g, 1, 3, true, false, PlayState::Play, W)); }
}

int main() {
    testValidation();
    testMerge();
    testBlob();
    testPlan();
    testJson();
    testBt();
    testPauseGate();
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail == 0 ? 0 : 1;
}
