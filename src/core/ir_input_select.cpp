#include "core/ir_input_select.h"

#include "config/inputs_config.h"

namespace ir_input_select {

int directInputForAction(Action action) {
    switch (action) {
        case Action::INPUT_RADIO: return inputs_cfg::kRadio;
        case Action::INPUT_PC:    return inputs_cfg::kComputer;
        case Action::INPUT_AUX:   return inputs_cfg::kAux;
        case Action::INPUT_TV:    return inputs_cfg::kPlayer;  // входу TV немає: ця дія = Player
        default:                  return -1;
    }
}

}  // namespace ir_input_select
