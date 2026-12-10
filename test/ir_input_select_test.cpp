// ПК-тест [P11a]. Із кореня проєкту:
//   g++ -std=c++17 -Wall -Wextra -I test/stubs -I src test/ir_input_select_test.cpp src/core/ir_input_select.cpp src/core/action_names.cpp -o ir_input_select_test
#include <stdio.h>
#include <string.h>

#include "core/action_names.h"
#include "core/ir_input_select.h"

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Числові значення зберігаються в NVS (мапа IR): не мають зсуватися.
static_assert(static_cast<int>(Action::INPUT_RADIO) == 14, "enum moved");
static_assert(static_cast<int>(Action::INPUT_TV) == 15, "enum moved");
static_assert(static_cast<int>(Action::INPUT_PC) == 16, "enum moved");
static_assert(static_cast<int>(Action::INPUT_AUX) == 17, "enum moved");
static_assert(static_cast<int>(Action::GAIN_DOWN) == 35, "kActionCount changed");

int main() {
    using ir_input_select::directInputForAction;

    // Усі 256 значень: лише чотири дії вибирають вхід.
    for (int v = 0; v < 256; ++v) {
        const Action a = static_cast<Action>(v);
        int want = -1;
        if (a == Action::INPUT_RADIO) want = 0;
        if (a == Action::INPUT_PC) want = 1;
        if (a == Action::INPUT_AUX) want = 2;
        if (a == Action::INPUT_TV) want = 3;
        CHECK(directInputForAction(a) == want);
    }

    CHECK(action_names::isLearnable(Action::INPUT_RADIO));
    CHECK(action_names::isLearnable(Action::INPUT_PC));
    CHECK(action_names::isLearnable(Action::INPUT_AUX));
    CHECK(action_names::isLearnable(Action::INPUT_TV));

    // Таблиця: 36 дій, 27 навчальних (вміщаються в ir_cfg::kMaxMapEntries = 40).
    CHECK(action_names::count() == 36);
    int learnable = 0;
    for (size_t i = 0; i < action_names::count(); ++i) {
        const action_names::Info& info = action_names::at(i);
        const bool excluded = strncmp(info.name, "ENC_", 4) == 0 || strncmp(info.name, "BASS_", 5) == 0 ||
                              strncmp(info.name, "TREBLE_", 7) == 0 || strncmp(info.name, "GAIN_", 5) == 0;
        CHECK(info.learnable == !excluded);
        if (info.learnable) ++learnable;
        Action back;
        CHECK(action_names::fromName(info.name, back) && back == info.action);
    }
    CHECK(learnable == 27);

    printf("OK: %d checks\n", g_checks);
    return 0;
}
