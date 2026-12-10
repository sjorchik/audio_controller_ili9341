#pragma once

// [P11a] Прямий вибір входу з IR-пульта: «дія -> логічний індекс входу».
// Чиста функція без стану й заліза (тести на ПК: test/ir_input_select_test.cpp).
// Рішення «виконати / ігнорувати» тут НЕ дублюється: режими (standby, IrLearn, OTA ...)
// перевіряє AppController::handleLocked(), маску входів і офлайн — selectInput(),
// повтор поточного входу — changeInput().

#include "core/events.h"

namespace ir_input_select {

// Індекс входу (inputs_cfg::*) або -1, якщо дія не вибирає вхід.
int directInputForAction(Action action);

}  // namespace ir_input_select
