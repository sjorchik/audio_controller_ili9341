#pragma once

// Керування входами підсилювача: STBY (pins::kAmpStby, GPIO46) і [P12a] апаратний MUTE (pins::kAmpMute, GPIO21).
// Рівні: STBY «працює» = amp_cfg::kRunLevelHigh, MUTE «грає» = amp_cfg::kMuteRunLevelHigh.
// Модуль лише ставить рівні пінів: затримки, порядок і інваріанти (MUTE не знімається при STBY = 0, STBY не падає
// при знятому MUTE) веде core/amp_sequence, яку викликає AppController (core/app_controller.cpp).
// Нових задач немає, блокувань немає.
//
// [Prompt 23c] Створено. Тіло компілюється лише при FEATURE_AMP_STANDBY == 1 (config/features.h).
// [P12a] ДОДАНО: setMute() / isMuteReleased() / forceMute(). При FEATURE_AMP_MUTE == 0 GPIO21 не чіпається
// (методи MUTE — порожні, isMuteReleased() == false).

class AmpStandby {
public:
    // Піни -> виходи, одразу безпечні рівні (без глітчу: рівень защолкується ДО увімкнення виходу):
    // [P12a] MUTE = мют ПЕРШИМ, потім STBY = standby. Викликати якомога раніше (перший рядок setup()).
    // Повторний виклик безпечний і знову ставить мют + standby. true — піни налаштовано.
    static bool begin();

    // true — підсилювач працює, false — standby. Негайно, без затримок. Якщо begin() ще не викликався —
    // викликає його. Повторне встановлення того самого стану нічого не робить.
    static void set(bool run);

    // Останній ЗАПИТАНИЙ стан STBY (не вимір піна).
    static bool isRunning();

    // [P12a] true — MUTE знято (підсилювач грає), false — мют. Негайно; повторне встановлення нічого не робить.
    static void setMute(bool play);

    // [P12a] Останній запитаний стан MUTE (true = знято). При FEATURE_AMP_MUTE == 0 завжди false.
    static bool isMuteReleased();

    // [P12a] Лише рівень піна MUTE = мют (як AudioPlayer::forceDacMute()): безпечно з будь-якої задачі, навіть
    // якщо кеш стану вважає, що мют уже є. Для «тихого» перезапуску перед ESP.restart().
    static void forceMute();
};
