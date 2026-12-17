#!/usr/bin/env python3
"""ПК-тест [P11a]: диспетчер IR-подій на РЕАЛЬНОМУ коді app_controller.cpp.

Вирізає з src/core/app_controller.cpp функції handleLocked, handleEqEvent, handleMainEvent,
handleMenuEvent, handleIrLearnEvent, selectInput, changeInput, inputAvailable, компілює їх із
заглушками решти контролера і перевіряє чотири дії INPUT_* у кожному режимі.
НЕ перевіряє: IR-приймач, декодер, line_path, реле, екран, NVS.
Запуск із кореня проєкту: python test/ir_dispatch_test.py   (потрібен g++ у PATH)
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = open(os.path.join(ROOT, "src", "core", "app_controller.cpp"), encoding="utf-8-sig").read()


def func(name):
    m = re.search(r"^(?:void|bool) %s\([^)]*\) \{.*?^\}" % name, SRC, re.M | re.S)
    if not m:
        sys.exit("FAIL: function %s not found in app_controller.cpp" % name)
    return m.group(0)


PRE = r'''
#include <stdio.h>
#include <string>
#include "config/inputs_config.h"
#include "core/events.h"
#include "core/ir_input_select.h"

#define APP_LOG(...) do {} while (0)
enum class Mode { Standby, Radio, ExternalInput, Menu, IrLearn, WifiSetup, OtaUpdate };
enum class MenuContext { None, StationList, EqBalance, PlayerFileList };
enum class AdjustTarget { Volume, Balance };
namespace defaults { const char* const kInputNames[4] = {"R", "C", "A", "P"}; }
namespace cfg { constexpr int kInputUpStep = -1, kInputDownStep = 1, kStationLeftStep = -1, kStationRightStep = 1; }
namespace player_logic { enum class Key { Left, Right, Ok }; int mapKey(Key, uint8_t, uint8_t) { return 0; } }

static Mode s_mode, s_irPrevMode;
static MenuContext s_menuCtx = MenuContext::None;
static uint8_t s_input, s_mask;
static bool s_offline, s_persistNeeded, s_restarting;
static uint32_t s_listLastActionMs;
static std::string g_trace;
static void t(const char* s) { g_trace += s; g_trace += ' '; }

static uint32_t millis() { return 0; }
static bool restarting() { return s_restarting; }
static bool inputEnabled(uint8_t i) { return i < 4 && (s_mask & (1u << i)); }
static const char* inputUnavailableWhy(uint8_t) { return ""; }
static bool eqOpen() { return s_mode == Mode::Menu && s_menuCtx == MenuContext::EqBalance; }
static void closeEq(const char*) { if (eqOpen()) { s_menuCtx = MenuContext::None; t("closeEq"); } }
static bool lineSkipsSettle(uint8_t a, uint8_t b) { return a != 0 && b != 0; }
static void captureActiveProfile() { t("capture"); }
static void playerPauseOnLeave(uint8_t p, uint8_t n) { if (p == inputs_cfg::kPlayer && n != p) t("playerPause"); }
static void startTransition() { t("mute"); }
static void stopStream() { t("stopStream"); }
static void loadActiveFromProfile(uint8_t) { t("loadProfile"); }
static void routeInput() { t("route"); }
static void publishStationName() {}
static void syncPlayerState(bool) {}
static void publishState() {}
static void persist() { t("persist"); }
static void beginRestart() {}
static void togglePower() {}
static void startOfflineLocked() {}
static void abortIrLearn() {}
static void enterStandby() {}
static void toggleUserMute() {}
static void adjustParam(AdjustTarget, int) {}
static void openEq() {}
static void eqTouch() {}
static void eqMoveSelection(int) {}
static void eqAdjustSelected(int) { t("eqAdj"); }
static void selectFromList() {}
static void closeStationList() {}
// [P17c4] Список файлів Player: заглушки без слідів у g_trace (логіку списку тест не перевіряє).
static void closeFileList(const char*) {}
static void handleFileListEvent(const Event&) {}
static bool fileListOpen() { return false; }
static void flSelect() {}
static void moveListSelection(int) { t("move"); }
static void openStationList() { t("stationList"); }
static void togglePlayPause() {}
static void stepInput(int) { t("step"); }
static void stepStation(int) {}
static void playerCommand(int) { t("playerCommand"); }
static void playerCycleSource() { t("cycle"); }
static void requestPlayerList() { t("list"); }
'''

POST = r'''
static int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; printf("FAIL line %d: %s  [mode=%d input=%d trace=%s]\n", \
    __LINE__, #x, (int)s_mode, (int)s_input, g_trace.c_str()); } } while (0)

static const Action kActs[4] = {Action::INPUT_RADIO, Action::INPUT_PC, Action::INPUT_AUX, Action::INPUT_TV};

static void reset(Mode m, uint8_t input) {
    s_mode = m; s_irPrevMode = Mode::Radio; s_menuCtx = MenuContext::None; s_input = input; s_mask = 0x0F;
    s_offline = s_persistNeeded = s_restarting = false; g_trace.clear();
}
static void send(Action a, bool repeat = false, bool longPress = false) {
    Event e{a, EventSource::IR, repeat};
    e.longPress = longPress;
    handleLocked(e);
}
static Mode modeFor(uint8_t in) { return in == 0 ? Mode::Radio : Mode::ExternalInput; }

int main() {
    for (int from = 0; from < 4; ++from) {
        for (int to = 0; to < 4; ++to) {
            const Action a = kActs[to];
            // Головний екран і екран «EQ + баланс».
            for (int eqScreen = 0; eqScreen < 2; ++eqScreen) {
                reset(eqScreen ? Mode::Menu : modeFor(from), from);
                if (eqScreen) s_menuCtx = MenuContext::EqBalance;
                send(a);
                CHECK(s_input == to);
                if (from == to) {
                    CHECK(g_trace.empty());  // поточний вхід: нічого не відбувається
                } else {
                    CHECK(s_mode == modeFor(to));
                    CHECK(g_trace.find("route") != std::string::npos);
                    CHECK(g_trace.find("persist") != std::string::npos);  // lastInput зберігається
                    CHECK((g_trace.find("closeEq") != std::string::npos) == (eqScreen == 1));
                    CHECK((g_trace.find("playerPause") != std::string::npos) == (from == 3));
                    CHECK((g_trace.find("stopStream") != std::string::npos) == (from == 0));
                }
                CHECK(g_trace.find("playerCommand") == std::string::npos);  // без автостарту на Player
            }
            // Вимкнений вхід.
            reset(modeFor(from), from);
            s_mask = static_cast<uint8_t>(0x0F & ~(1u << to));
            send(a);
            CHECK(s_input == from && g_trace.empty());
            // Офлайн: радіо недоступне.
            reset(modeFor(from), from);
            s_offline = true;
            send(a);
            CHECK(s_input == (to == 0 ? from : to));
            // Повтор і довге утримання.
            reset(modeFor(from), from);
            send(a, true, false);
            send(a, false, true);
            CHECK(s_input == from && g_trace.empty());
            // Режими, де дія ігнорується.
            const Mode blocked[] = {Mode::Standby, Mode::IrLearn, Mode::OtaUpdate, Mode::WifiSetup};
            for (Mode m : blocked) {
                reset(m, from);
                send(a);
                CHECK(s_input == from && s_mode == m && g_trace.empty());
            }
            // Список станцій (відкривається лише на радіо).
            reset(Mode::Menu, 0);
            s_menuCtx = MenuContext::StationList;
            send(a);
            CHECK(s_input == 0 && s_mode == Mode::Menu && g_trace.empty());
            // Перезапуск.
            reset(modeFor(from), from);
            s_restarting = true;
            send(a);
            CHECK(s_input == from && g_trace.empty());
        }
    }
    // [P17a] Кнопки DOWN / OK.
    auto btn = [](Action a, bool repeat, bool longPress, bool late) {
        Event e{a, EventSource::BUTTON, repeat};
        e.longPress = longPress;
        e.lateRelease = late;
        handleLocked(e);
    };
    for (int in = 0; in < 4; ++in) {
        const bool pl = (in == 3);
        reset(modeFor(in), in);
        btn(Action::DOWN, false, false, false);
        CHECK(g_trace.find("step") != std::string::npos);
        reset(modeFor(in), in);
        btn(Action::DOWN, false, true, false);
        CHECK(g_trace.find("cycle") != std::string::npos ? pl : !pl);
        CHECK(g_trace.find("step") == std::string::npos);
        reset(modeFor(in), in);
        btn(Action::DOWN, false, false, true);
        CHECK((g_trace.find("step") != std::string::npos) == pl);
        reset(modeFor(in), in);
        btn(Action::DOWN, true, false, false);
        CHECK(g_trace.find("step") == std::string::npos && g_trace.find("cycle") == std::string::npos);
        reset(modeFor(in), in);
        btn(Action::OK, false, true, false);
        CHECK((g_trace.find("list ") == 0) == pl);
        CHECK(g_trace.find("cycle") == std::string::npos);
        // EQ: довге / пізнє DOWN ігноруються, повтор працює.
        reset(Mode::Menu, in);
        s_menuCtx = MenuContext::EqBalance;
        btn(Action::DOWN, false, true, false);
        btn(Action::DOWN, false, false, true);
        CHECK(g_trace.empty());
        btn(Action::DOWN, true, false, false);
        CHECK(g_trace.find("eqAdj") != std::string::npos);
    }
    // Список станцій: довге / пізнє DOWN не дають зайвого кроку, повтор працює.
    reset(Mode::Menu, 0);
    s_menuCtx = MenuContext::StationList;
    btn(Action::DOWN, false, true, false);
    btn(Action::DOWN, false, false, true);
    CHECK(g_trace.empty());
    btn(Action::DOWN, true, false, false);
    CHECK(g_trace == "move ");

    printf("%s: %d checks, %d failed\n", g_failed ? "FAIL" : "OK", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
'''

NAMES = ["inputAvailable", "changeInput", "selectInput", "handleMenuEvent", "handleEqEvent",
         "handleMainEvent", "handleIrLearnEvent", "handleLocked"]

with tempfile.TemporaryDirectory() as tmp:
    cpp = os.path.join(tmp, "dispatch.cpp")
    exe = os.path.join(tmp, "dispatch.exe" if os.name == "nt" else "dispatch")
    with open(cpp, "w", encoding="utf-8") as f:
        f.write(PRE + "\n" + "\n\n".join(func(n) for n in NAMES) + "\n" + POST)
    subprocess.check_call(["g++", "-std=c++17", "-I", os.path.join(ROOT, "test", "stubs"),
                           "-I", os.path.join(ROOT, "src"), cpp,
                           os.path.join(ROOT, "src", "core", "ir_input_select.cpp"), "-o", exe])
    sys.exit(subprocess.call([exe]))
