// audio/amp_standby.cpp (Prompt 23c, P12a): вихідні піни STBY і MUTE підсилювача.

#include "config/features.h"

#if FEATURE_AMP_STANDBY

#include "audio/amp_standby.h"
#include "audio/xsmt_trace.h"  // [Prompt X1]

#include <Arduino.h>
#include <driver/gpio.h>
#include <stddef.h>

#include "config/amp_config.h"
#include "config/pins.h"

#if AMP_DEBUG
// [P12a] Мітка часу в кожному рядку: за нею власник перевіряє порядок і тривалість кроків.
#define AMP_LOG(fmt, ...) Serial.printf("[AMP] t=%lu " fmt, static_cast<unsigned long>(millis()), ##__VA_ARGS__)
#else
#define AMP_LOG(...) \
    do {             \
    } while (0)
#endif

namespace {

constexpr int kPin = pins::kAmpStby;
#if FEATURE_AMP_MUTE
constexpr int kMutePin = pins::kAmpMute;
#endif

// ---------------------------------------------------------------------------
// Перевірки на етапі компіляції
// ---------------------------------------------------------------------------
// Усі ІНШІ піни проєкту (pins.h). Новий пін у pins.h — додати сюди.
constexpr int kOtherPins[] = {
    pins::kSt7789Sclk, pins::kSt7789Mosi, pins::kSt7789Cs, pins::kSt7789Dc, pins::kSt7789Rst, pins::kSt7789Blk,
    pins::kI2sBclk,    pins::kI2sWs,      pins::kI2sDout,  pins::kI2sMclk,   pins::kI2sDin,     pins::kXsmt,
    pins::kInputRelay, pins::kPlayerRelay, pins::kEncA,    pins::kEncB,      pins::kEncBtn,
    pins::kBtnPower,   pins::kBtnDown,    pins::kBtnLeft,  pins::kBtnRight,  pins::kBtnOk,
    pins::kIrIn,       pins::kUart1Tx,    pins::kUart1Rx,  pins::kUart0Tx,   pins::kUart0Rx,
};

constexpr bool pinUnused(int pin) {
    for (size_t i = 0; i < sizeof(kOtherPins) / sizeof(kOtherPins[0]); ++i) {
        if (kOtherPins[i] == pin) {
            return false;
        }
    }
    return true;
}

// Заборонені піни ESP32-S3: 26..37 (flash/PSRAM), 19/20 (USB).
constexpr bool pinAllowed(int pin) {
    return pin >= 0 && pin <= 48 && !(pin >= 26 && pin <= 37) && pin != 19 && pin != 20;
}

static_assert(pinAllowed(kPin), "amp standby pin is out of range or forbidden (flash/PSRAM/USB)");
static_assert(pinUnused(kPin), "amp standby pin collides with another pin from pins.h");
// Чи здатен пін бути виходом — перевіряє сам SDK (макрос є в IDF 5.x; якщо його немає в
// конкретній збірці, перевірка тихо пропускається).
#ifdef GPIO_IS_VALID_OUTPUT_GPIO
static_assert(GPIO_IS_VALID_OUTPUT_GPIO(kPin), "amp standby pin cannot be an output on this SoC");
#endif
#if FEATURE_AMP_MUTE
static_assert(pinAllowed(kMutePin), "amp mute pin is out of range or forbidden (flash/PSRAM/USB)");
static_assert(pinUnused(kMutePin), "amp mute pin collides with another pin from pins.h (GPIO21 was kBtnUp)");
static_assert(kMutePin != kPin, "amp mute pin must differ from amp standby pin");
#ifdef GPIO_IS_VALID_OUTPUT_GPIO
static_assert(GPIO_IS_VALID_OUTPUT_GPIO(kMutePin), "amp mute pin cannot be an output on this SoC");
#endif
#endif

volatile bool s_run = false;
bool s_ready = false;
#if FEATURE_AMP_MUTE
volatile bool s_muteReleased = false;
#endif

inline uint8_t levelFor(bool run) {
    return (run == amp_cfg::kRunLevelHigh) ? HIGH : LOW;
}

#if FEATURE_AMP_MUTE
inline uint8_t muteLevelFor(bool play) {
    return (play == amp_cfg::kMuteRunLevelHigh) ? HIGH : LOW;
}
#endif

}  // namespace

bool AmpStandby::begin() {
    s_run = false;
#if FEATURE_AMP_MUTE
    // [P12a] MUTE — ПЕРШИМ (раніше за STBY): рівень «мют» защолкується ДО увімкнення драйвера, на піні немає імпульсу.
    s_muteReleased = false;
    gpio_set_level(static_cast<gpio_num_t>(kMutePin), muteLevelFor(false));
    pinMode(kMutePin, OUTPUT);
    digitalWrite(kMutePin, muteLevelFor(false));
    AMP_LOG("GPIO%d -> mute\n", kMutePin);
#endif
    // Защолкуємо рівень standby в регістрі виходу, ПОКИ пін ще вхід (після скидання — з
    // внутрішнім pulldown), потім вмикаємо драйвер: на піні немає короткого імпульсу.
    gpio_set_level(static_cast<gpio_num_t>(kPin), levelFor(false));
    pinMode(kPin, OUTPUT);
    digitalWrite(kPin, levelFor(false));
    s_ready = true;
    AMP_LOG("GPIO%d -> standby\n", kPin);
    XSMT_EVT("amp STBY LOW (begin)");
    return true;
}

void AmpStandby::set(bool run) {
    if (!s_ready && !begin()) {
        return;
    }
    if (run == s_run) {
        return;
    }
    s_run = run;
    digitalWrite(kPin, levelFor(run));
    AMP_LOG("stby %s\n", run ? "on" : "off");
    XSMT_EVT("amp STBY %s", run ? "HIGH (run)" : "LOW (standby)");
}

bool AmpStandby::isRunning() {
    return s_run;
}

void AmpStandby::setMute(bool play) {
#if FEATURE_AMP_MUTE
    if (!s_ready && !begin()) {
        return;
    }
    if (play == s_muteReleased) {
        return;
    }
    s_muteReleased = play;
    digitalWrite(kMutePin, muteLevelFor(play));
    AMP_LOG("%s\n", play ? "unmute" : "mute on");
    XSMT_EVT("amp MUTE %s", play ? "released (play)" : "asserted (mute)");
#else
    (void)play;
#endif
}

bool AmpStandby::isMuteReleased() {
#if FEATURE_AMP_MUTE
    return s_muteReleased;
#else
    return false;
#endif
}

void AmpStandby::forceMute() {
#if FEATURE_AMP_MUTE
    if (!s_ready) {
        return;  // begin() ще не викликався: пін і так не під керуванням прошивки
    }
    digitalWrite(kMutePin, muteLevelFor(false));
    s_muteReleased = false;
    AMP_LOG("mute forced\n");
    XSMT_EVT("amp MUTE forced");
#endif
}

#endif  // FEATURE_AMP_STANDBY
