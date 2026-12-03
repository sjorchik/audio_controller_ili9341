// Реле-селектор зовнішніх входів (Computer / Aux / Player). [Prompt 48a]; [D2a] нова полярність і мапінг входів;
// [P6] друге реле (Player). Інтерфейс і правила використання — у audio/input_selector.h.

#include "audio/input_selector.h"

#include <Arduino.h>
#include <driver/gpio.h>

#include "config/input_selector_config.h"
#include "config/pins.h"
#include "core/input_route.h"

namespace {

namespace cfg = input_selector_cfg;

static_assert(pins::kInputRelay != pins::kPlayerRelay, "relay pins must differ");

bool s_ready = false;
input_route::RelayState s_relays = input_route::kStartState;  // обидва реле вимкнено після begin()

// Рівень піна реле 1 / реле 2 для логічного стану «реле увімкнено».
inline uint8_t levelRelay1(bool on) {
    return (on == cfg::kRelayActiveHigh) ? HIGH : LOW;
}
inline uint8_t levelRelay2(bool on) {
    return (on == cfg::kPlayerRelayActiveHigh) ? HIGH : LOW;
}

}  // namespace

namespace input_selector {

bool begin() {
    if (s_ready) {
        return true;
    }
    // [D2a] Рівень «вимкнено» (Computer) спершу пишемо драйвером GPIO, а НЕ digitalWrite(): до pinMode()
    // Arduino-обгортка друкує «IO n is not set as GPIO». Регістр виходу тримає рівень, тож після pinMode(OUTPUT)
    // реле одразу в Computer, без проміжного стану (зовнішній pulldown на драйвері реле тримає його вимкненим
    // до цього моменту). Після pinMode рівень дублюється для певності. [P6] Те саме для GPIO2 (реле Player).
    gpio_set_level(static_cast<gpio_num_t>(pins::kInputRelay), levelRelay1(false));
    gpio_set_level(static_cast<gpio_num_t>(pins::kPlayerRelay), levelRelay2(false));
    pinMode(pins::kInputRelay, OUTPUT);
    pinMode(pins::kPlayerRelay, OUTPUT);
    digitalWrite(pins::kInputRelay, levelRelay1(false));
    digitalWrite(pins::kPlayerRelay, levelRelay2(false));
    s_relays = input_route::kStartState;
    s_ready = true;
    Serial.printf("[SEL] relay pins=%d/%d activeHigh=%d/%d -> Computer\n", pins::kInputRelay, pins::kPlayerRelay,
                  cfg::kRelayActiveHigh ? 1 : 0, cfg::kPlayerRelayActiveHigh ? 1 : 0);
    return true;
}

bool select(uint8_t logicalInput) {
    if (!s_ready) {
        return false;
    }
    input_route::RelayState next;
    if (!input_route::routeFor(logicalInput, s_relays, next)) {
        return false;  // 0 (радіо) й недійсні індекси: реле не чіпаємо
    }
    // Порядок: реле 1, потім реле 2 (див. input_selector.h). Обидва пини перезаписуємо завжди.
    digitalWrite(pins::kInputRelay, levelRelay1(next.aux));
    digitalWrite(pins::kPlayerRelay, levelRelay2(next.player));
    s_relays = next;
    Serial.printf("[SEL] input=%u relay=%s player=%s\n", static_cast<unsigned>(logicalInput),
                  next.aux ? "on" : "off", next.player ? "on" : "off");
    return true;
}

uint8_t current() {
    return s_relays.aux ? cfg::kInputAux : cfg::kInputComputer;
}

bool playerRouted() {
    return s_relays.player;
}

}  // namespace input_selector
