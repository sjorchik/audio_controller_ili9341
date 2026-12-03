// [P6] Чиста логіка «логічний вхід -> стан двох реле». Інтерфейс і правила — у core/input_route.h.

#include "core/input_route.h"

#include "config/inputs_config.h"

namespace input_route {

bool routeFor(uint8_t logicalInput, const RelayState& prev, RelayState& out) {
    out = prev;
    switch (logicalInput) {
        case inputs_cfg::kComputer:
            out.aux = false;
            out.player = false;
            return true;
        case inputs_cfg::kAux:
            out.aux = true;
            out.player = false;
            return true;
        case inputs_cfg::kPlayer:
            out.player = true;  // реле 1 не чіпаємо
            return true;
        default:
            return false;  // 0 (радіо) й недійсні індекси
    }
}

}  // namespace input_route
