// AppController: центральний координатор (Prompt 8).
//
// Усі переходи з очікуванням (мʼют -> зміна -> розмʼют) реалізовано як
// невеликий автомат Phase, який рухає tick() за збереженим часом, а не
// блокуючими затримками. Один внутрішній рекурсивний мʼютекс захищає і
// handleEvent(), і tick().
//
// [Prompt 11] Список станцій береться зі StationStore (LittleFS), а не з
// тестових констант плеєра.
//
// [Prompt 12] Стан Wi-Fi береться з WifiManager (прямі виклики WiFi.* прибрано).
// [Prompt 36] syncPlayer() додатково публікує AppState.wifiRssi (WifiManager::rssi(), квантування
// wifi_status_cfg) — для іконки рівня сигналу на екрані Radio.
// Коли WifiManager піднімає AP, а вхід — Radio, контролер переходить у
// Mode::WifiSetup (екран з назвою AP та адресою). Зовнішні входи від Wi-Fi не
// залежать і лишаються робочими; зі WifiSetup можна перемикати вхід і міняти
// гучність.
//
// [Prompt 13] ДОДАНО: AppController::setTone() для веб-сервера (див. app_controller.h).
//
// [Prompt 14] Список станцій може змінитись з вебу (видалення/перестановка/імпорт),
// тож s_station і s_menuSel можуть вказувати за межу списку. Додано
// clampStationIndex(): обрізає s_station до [0, count-1] (при count == 0 нічого
// не робить — це обробляють окремі перевірки) і викликається перед кожним
// використанням індексу та періодично з tickLocked(). Публічний API не змінено.
//
// [Prompt 15] ДОДАНО: навчання IR-пульта (beginIrLearn/cancelIrLearn/confirmIrOverwrite).
// Mode::IrLearn тепер реально вмикається: попередній Mode запамʼятовується й
// відновлюється після навчання. Звук і потік під час навчання НЕ чіпаємо (мʼют, ramp,
// плеєр — як були); для мʼюту «логічний Standby» = Standby АБО навчання, розпочате
// зі Standby (logicallyStandby()). Статус IrRc5 синхронізується в AppState щотакту
// tickLocked() (а не раз на kSyncPeriodMs), щоб екран і веб бачили кроки навчання без
// затримки; поки триває навчання, задача опитує чергу з активним періодом.
// Success/Timeout показуються ir_learn_ui_cfg::kResultHoldMs і лишаються в AppState як
// «останній результат» до нового навчання чи cancelIrLearn().
//
// [Prompt 16] ДОДАНО: OTA-оновлення (beginOta/setOtaProgress/otaFailed). Mode::OtaUpdate:
// звук зупинено (stopStream), атенюатори замʼючені (desiredMute()), усі події ігноруються
// (навіть POWER), setTone()/beginIrLearn() відмовляють. Попередній Mode запамʼятовується й
// відновлюється лише на невдачі; на успіху пристрій перезапускає web_server. Якщо
// otaFailed() не отримав мʼютекс, відновлення робить найближчий tickLocked().
//
// [Prompt 18] ДОДАНО: runWebCommand() — команди керування з вебу (абсолютна гучність, gain,
// мʼют/standby як set, вхід, play/pause, вибір станції за індексом). Переиспользує ті самі
// внутрішні дії, що й обробники подій (setVolumeTarget, changeInput, changeStation,
// stepStation, togglePlayPause, enterStandby/leaveStandby, adjustGain), тож поведінка
// (ramp, мʼют на переходах, збереження в Settings) ідентична кнопкам/пульту.
//
// [Prompt 20b] AppState.stationName = НАЗВА ЗІ СПИСКУ станцій (StationStore) для поточного
// s_station; ICY-назва потоку (AudioPlayer::currentMetadata) — лише запасний варіант, якщо
// назви у списку немає (порожній список / індекс поза межами / порожня назва). Усе вирішення
// — у resolveStationName(); споживачі (екран, /api/status) читають готове поле. Оновлення:
// кожен період syncPlayer() (ловить будь-яку зміну списку з вебу: перейменування, переміщення,
// видалення, імпорт) + негайно в publishStationName() при старті/виборі станції та зміні входу.
// Публічний API, AppStateData і StationStore не змінено.

// [Prompt 21b] Профілі звуку по входах. Гучність, бас, дискант, баланс, gain і loudness
// зберігаються й застосовуються ОКРЕМО для кожного входу. s_profiles[] — повна таблиця
// профілів (копія Settings::profiles); s_volume/s_bass/s_treble/s_balance/s_gain/s_loudness —
// робочі значення ПОТОЧНОГО входу (те, що в чипі й у AppState). Єдине місце запису в профіль —
// persist() (через captureActiveProfile()): усі джерела змін (енкодер, пульт, веб, setTone,
// runWebCommand) уже закінчують шлях викликом persist(). Перемикання входу з будь-якого
// джерела йде через changeInput(): профіль старого входу фіксується, потім під мʼютом
// (startTransition) вхід -> профіль нового входу (тембр, баланс, gain, loudness) -> розмʼют
// kUnmuteDelayMs -> ramp гучності до значення нового профілю. Те саме — при виході зі standby
// і на старті (powerOnTransition). Мʼют користувача глобальний і в профіль не входить.
// gain тепер веде сам контролер (s_gain), а не cachedState() драйвера.
//
// [Prompt 23b] AppState.inputName = користувацька назва ПОТОЧНОГО входу (Settings::inputNames),
// запасно defaults::kInputNames. ЄДИНЕ місце вирішення — resolveInputName(). Публікується в
// publishState() (старт, зміна входу з будь-якого джерела, вихід зі standby — усі ці шляхи
// закінчуються publishState()) і щоперіодно в syncPlayer() (kSyncPeriodMs): так назва, змінена
// на веб-сторінці (/api/settings пише лише в SettingsStore і контролер не повідомляє), зʼявляється
// на дисплеї без перемикання входу. Читання Settings — лише тут, у задачі контролера.
//
// [Prompt 23c] Пін standby підсилювача (AmpStandby, GPIO46: 1 = працює, 0 = standby). Пін у LOW
// з початку setup() (main.cpp). Вмикання (powerOnTransition: старт і вихід зі standby): якщо
// підсилювач вимкнений — пін HIGH лише ПІСЛЯ підтвердженого мʼюту атенюаторів, далі Settle не
// завершується, доки не мине kAmpWakeMs (мʼют лишається), і лише тоді розмʼют із ramp. Якщо
// підсилювач уже працює (зміна входу/станції, швидке повторне вмикання) — прогріву немає.
// Standby (enterStandby): штатний мʼют, через kAmpOffDelayMs пін LOW (за непідтвердженого мʼюту —
// не раніше kAmpOffMuteWaitMs). Усе без блокувань: стан рухає ampService() із tickLocked().
// Мʼют користувача, гучність, вхід, станція, OTA і IR пін не чіпають.

// [Prompt 48c] «Тихий» перезапуск тепер доступний і ззовні: AppController::prepareForRestart() запускає ту саму
// послідовність (beginRestart(external = true)), але ESP.restart() після паузи НЕ викликає: restartService() лише
// піднімає s_restartReady, а викликач (api_restart / ota_restart / wifi) сам перезапускає пристрій після
// resetToDefaults() / стирання мереж тощо. Фаза Pause у такому разі триває, поки не станеться перезапуск (звук
// лишається замʼючений, події й веб-команди ігноруються).

// [Prompt 28] Офлайн-режим і «тихий» перезапуск.
// Офлайн: у Mode::WifiSetup OK (кнопка / IR) або клік енкодера викликає startOfflineLocked():
// s_offline = true, WifiManager::stop() (AP, портал, WiFi.mode(WIFI_OFF)), далі changeInput() на
// перший вхід, що не є радіо (мʼют -> профіль входу -> розмʼют/ramp; підсилювач уже працює).
// «Радіо недоступне» вирішується в ОДНОМУ місці — inputAvailable(): його використовують
// stepInput(), selectInput(), веб InputSet/StationPlay, leaveStandby() і сторожа в changeInput();
// запуск потоку в офлайні блокує сам startStream(). Режим не зберігається в NVS.
// Перезапуск: подія POWER з veryLongPress (драйвер кнопок, input_cfg::kPowerRestartHoldMs) у БУДЬ-ЯКОМУ
// режимі: мʼют атенюаторів (desiredMute() через restarting()) + стоп потоку -> ampRequestOff()
// (пін LOW через kAmpOffDelayMs, P23c) -> пауза kRestartMuteMs -> ESP.restart(). Усе кроками
// restartService() із tickLocked(), без блокувань; kRestartMaxWaitMs — страховка.

// [S2c2b] Спливні вікна гучності / балансу прибрано (рішення власника): notifyPopup() / popupForEvent() і поля
// AppState popupTarget / popupSeq / popupDismissed видалено.
// [Prompt 31] Автоповернення цілі регулювання енкодера на гучність. Будь-яка подія енкодера
// (ENC_CW / ENC_CCW / ENC_PRESS, зокрема довге утримання = мʼют) оновлює s_lastEncMs; коли
// s_target != Volume і від останньої події енкодера минуло (константа kAdjustTimeoutMs ВИДАЛЕНА в P48c; ціль завжди Volume), tickLocked()
// повертає ціль на гучність і публікує стан (екран малює ціль за AppState.adjustTarget).
// Також ціль скидається на гучність при вході в Standby й при вмиканні (powerOnTransition).
// Публічний інтерфейс не змінено; у NVS ціль не зберігається.

// [Prompt 39] Холодний старт у standby і відключення зовнішніх входів.
// 1) begin(): якщо esp_reset_reason() ∈ app_controller_cfg::kColdStartResetReasons (подача живлення,
//    brownout) — гілка «boot in standby» (та сама, що для kBootInStandby): мʼют, пін підсилювача LOW
//    (з setup()), потік не запускається, жодного powerOnTransition(). Вихід — POWER штатно
//    (leaveStandby: lastInput/lastStation/профіль входу). ESP.restart() (веб reboot / OTA / «тихий»
//    перезапуск), паніка, watchdog тощо — поведінка без змін. Стан живлення в NVS НЕ зберігається.
// 2) Маска дозволених входів (Settings::inputEnabledMask, біт 0 = радіо завжди 1) живе в s_inputMask
//    (дзеркало Settings; пише лише цей файл через WebCmdType::InputsEnabledSet). ЄДИНЕ місце рішення
//    «чи доступний вхід» лишається inputAvailable(): тепер = апаратно є (inputCount) І дозволено маскою
//    І (в офлайні) не радіо. Тому циклічне перемикання (UP/DOWN), пряме вибирання (INPUT_*), веб
//    InputSet, відновлення lastInput (begin, leaveStandby) автоматично пропускають вимкнені входи.
//    Якщо вимикається активний вхід — перехід на перший доступний (радіо) через changeInput()
//    (у Standby — лише s_input і профіль, без чіпа). Веб InputSet на вимкнений вхід -> NotAllowed
//    "input_disabled" (409). Офлайн-режим не запускається, коли жодного зовнішнього входу не дозволено
//    (інакше пристрій лишився б без звуку на екрані WifiSetup до перезапуску).

// [Prompt 46a] Чип (TDA7318 / PT2313L) лишається ЛИШЕ селектором входів. Профіль входу = {гучність,
// пресет EQ}; контролер тримає лише гучності (s_volumes[]), пресет EQ живе в Settings і не дублюється:
// його пише веб-обробник /api/eq (SettingsStore::modify), а persist() записує в профілі ТІЛЬКИ гучність
// (інакше застарілу копію EQ було б записано поверх свіжої). Бас / дискант / баланс / gain / loudness
// прибрано з профілю, подій, команд і цілей енкодера; чіпа й I2C немає (P48a); [P50b] поля AppStateData
// bass/treble/balance/gain/loudness ВИДАЛЕНО (більше не публікуються). Ціль регулювання енкодера
// завжди Volume (цикл цілей і автоповернення P31 прибрано); короткий клік енкодера лише показує вікно
// гучності. Дії BASS_* .. GAIN_* (enum незмінний) ігноруються з одним коротким логом. Пресет EQ екземпляра
// радіо = profiles[0].eqGainsDb: застосовується в SettingsStore::load()/resetToDefaults(), у /api/eq при
// поточному вході 0 і applyRadioEq() при поверненні на вхід 0 / вмиканні на ньому.

// [Prompt 47a] ЦИФРОВА ГУЧНІСТЬ РАДІО. Підсилювач сидить на виході PCM5102, тож гучність радіо — це
// audio/radio_volume (DspVolume у хуку PCM, ядро 1): зміна гучності = setAttenuationDb(radioVolumeDb(vol)),
// мʼют = setMute() (плавно: 20 мс вниз, 100 мс вгору — рампу робить DSP, програмної рампи в контролері
// більше немає, Phase::Ramp прибрано). Чип гучність НЕ отримує (P48a: чипа немає). Цифровий мʼют дзеркалить desiredMute() (syncRadioMute()), і ПЕРЕД
// зупинкою плеєра / зміною станції / вимкненням підсилювача контролер чекає згасання (до kRadioMuteWaitMs;
// лише коли радіо грає): startTransition(), enterStandby(), beginRestart(), beginOta(), pauseRadio().
// Пауза радіо тримає DSP у мʼюті (s_stopHold) до наступного startStream(), щоб старий потік, що
// дограє після асинхронного stop(), не "виринув" з нового наростання. Екземпляр DSP стартує замʼюченим.

// [Prompt 47c] ЗОВНІШНІ ВХОДИ 1..4 ЧЕРЕЗ audio/line_path. Вибір зовнішнього входу запускає прохід PCM1808 -> DSP -> PCM5102,
// AppController сам його веде автоматом LineState (без блокувань, рух — lineService() у tickLocked()):
//   Off        — проходу немає (радіо / standby / перезапуск / OTA);
//   Starting   — WaitIdle (чекаємо AudioPlayer Idle; stop() асинхронний) -> requestStart() -> WaitRunning
//                (state()==Running і вихід чіпа стабілізовано) | WaitRetry (пауза перед єдиним автоповтором);
//   Active     — звучить; цифровий мʼют користувача = LinePath::setUserMute(desiredMute());
//   Switching  — вхід<->вхід БЕЗ перезапуску проходу: мʼют -> kExtMuteSettleMs -> setInput чіпа + гучність + EQ входу
//                -> kExtInputSettleMs -> Active (мʼют знімає syncLineMute());
//   Releasing  — мʼют -> kExtMuteSettleMs -> returnToRadio() -> чекаємо resourcesUp()==false (kLineReleaseTimeoutMs),
//                далі за ситуацією: радіо (startTransition + стрім, щоб RAM під TLS уже була вільна) | новий старт проходу |
//                Off (standby / OTA / перезапуск);
//   Failed     — старт не вдався двічі: тиша до наступного явного вибору входу (автоповернення на радіо НЕМАЄ).
// Мʼют проходу = desiredMute() || state != Active (lineMuteWanted()). Phase::Settle не завершується, поки прохід
// Starting / Switching / Releasing (lineBusy()). Вхід<->вхід не запускає Phase::Settle (250 мс потрібні лише для аналогового
// чипа / підсилювача). Чип-селектор міняється лише тоді, коли прохід цифрово замʼючений (applyChipForInput()).
// XSMT AppController у режимі проходу не чіпає. Усі виклики LinePath — неблокуючі (requestStart, returnToRadio,
// setUserMute, setVolumeDb, setEqAllDb). При LINE_PATH_ENABLE == 0 жодного виклику LinePath немає: зовнішні входи мовчать,
// поведінка радіо як у P47a.

// [Prompt 48a] АУДІОЧІПИ (TDA7318 / PT2313L) І I2C ВИРІЗАНО. AppController працює без AudioProcessor:
// begin() без параметрів; логічних входів 3 (0 радіо, 1 TV Box, 2 Computer), «вхід чіпа k - 1» скасовано.
// Входи 1 / 2 комутує реле (audio/input_selector::select()) у вже наявній послідовності P47c ПІД цифровим
// мʼютом проходу: мʼют -> kExtMuteSettleMs -> select() -> input_selector_cfg::kRelaySettleMs -> розмʼют.
// Радіо реле НЕ чіпає. Чип-мʼют (setMute) прибрано: s_hwMute = «цифровий мʼют виставлено» (потрібен
// піну підсилювача P23c). Тембр / gain / loudness видалено ([P50b] разом з WebCmdType::GainSet, WebCmdResult::Unsupported і
// setTone()). Профіль входу = {volume, eqGainsDb[eq_cfg::kBandCount], balanceDb}: контролер пише лише гучність;
// balanceDb поки не чіпає (P48b). inputAvailable() = маска входів (+ офлайн: без радіо).
// IR прямого вибору [P11a]: INPUT_RADIO / INPUT_PC / INPUT_AUX / INPUT_TV -> 0 / 1 / 2 / 3 (core/ir_input_select).

// [Prompt 49a] КЕРУВАННЯ ЕНКОДЕРОМ І ЕКРАН «EQ + БАЛАНС» (рішення власника 2026-10-20).
// Головний екран (Radio / ExternalInput): КОРОТКЕ натискання енкодера = мʼют (перемикання), ДОВГЕ утримання =
// відкрити екран «EQ + баланс»; обертання = гучність (завжди). Цикл цілі Volume <-> Balance, s_lastEncMs і
// автоповернення цілі (P31 / P48b) прибрано: s_target завжди Volume (поле лишено для AppState / ABI).
// Екран = Mode::Menu + MenuContext::EqBalance (за зразком StationList: відтворення, вхід і мʼют не зупиняються,
// режим лише перехоплює керування; новий Mode не вводився, щоб не чіпати web_api_common / web_server, які
// перелічують Mode). Редагується пресет EQ і баланс АКТИВНОГО входу: eq_cfg::kBandCount + 1 параметрів (0..kBandCount - 1 смуги EQ,
// kBandCount баланс) [E2a: 8 смуг + баланс = 9].
// LEFT / RIGHT — вибір (по колу), UP / DOWN / обертання — ±eq_screen_cfg::kStepDb дБ, клік енкодера — наступний
// параметр по колу (P49c; раніше — скинути вибраний у 0), довге утримання енкодера / BACK / таймаут eq_screen_cfg::kTimeoutMs — вихід. Зміни живі й
// зберігаються тими самими шляхами, що веб: EQ — Settings::profiles[s_input].eqGainsDb (SettingsStore::modify,
// NVS з дебаунсом) + екземпляр DSP (радіо eq::setAllDb / прохід LinePath::setEqAllDb); баланс — setBalanceTarget().
// [V1] Чутливість VU по входах: s_vuSens = Settings::profiles[s_input].vuSensDb (джерело правди — Settings). Застосовується
// через VuSource::setSensitivityDb() в loadActiveFromProfile() (старт, зміна входу, вихід зі standby, запасний вхід при
// вимкненні маскою) і в setVuSensTarget() (WebCmdType::VuSensSet для АКТИВНОГО входу). persist() vuSensDb НЕ чіпає (як
// баланс): веб-запис неактивного входу не затирається, factory-reset не отримує старе значення зі стану контролера.
// Лог — префікс [VUS].
// Примусове закриття: standby, OTA, початок навчання IR, зміна входу з будь-якого джерела, підняття AP (WifiSetup),
// веб-команди станцій. VOL_UP / VOL_DOWN (IR) у екрані працюють; решта дій ігнорується (крім INPUT_RADIO / PC / AUX / TV:
// вони міняють вхід і тим закривають екран). Лог — префікс [EQS].

#include "core/app_controller.h"
#include "core/amp_sequence.h"  // [P12a]

#include <Arduino.h>
#include <esp_system.h>  // [Prompt 39] esp_reset_reason()
#include <string.h>

#include "audio/amp_standby.h"  // [Prompt 23c]
#include "audio/audio_player.h"
#include "audio/eq.h"  // [Prompt 46a] applyRadioEq()
#include "audio/input_selector.h"  // [Prompt 48a] реле-селектор входів 1 / 2
#include "audio/line_path.h"     // [Prompt 47c]
#include "audio/radio_volume.h"  // [Prompt 47a]
#include "audio/vu_source.h"     // [V1] VuSource::setSensitivityDb()
#include "audio/xsmt_trace.h"    // [Prompt X1]
#include "config/amp_config.h"  // [Prompt 23c]
#include "config/balance_config.h"  // [Prompt 48b] діапазон / крок балансу, kSwapChannels
#include "config/app_controller_config.h"
#include "config/defaults.h"
#include "config/eq_screen_config.h"  // [Prompt 49a] таймаут / крок / вибір екрана «EQ + баланс»#include "config/station_list_config.h"   // [L1] station_list_cfg::kTimeoutMs (автозакриття списку станцій)
#include "config/station_list_config.h"   // [L1] station_list_cfg::kTimeoutMs (автозакриття списку станцій)
#include "config/file_list_config.h"      // [P17b] file_list_cfg::kTimeoutMs (автозакриття списку файлів Player)
#include "core/file_list_view.h"           // [P17b] чиста логіка списку файлів (курсор, закриття, repeat)
#include "core/folder_view.h"              // [P17c2] режим «за папками»: курсор (дерево й рядки — core/folder_nav)

#include "config/features.h"  // [Prompt 23c]
#include "config/input_selector_config.h"  // [Prompt 48a] kRelaySettleMs
#include "config/ir_learn_ui_config.h"  // [Prompt 15] ДОДАНО
#include "config/line_path_config.h"  // [Prompt 47c] LINE_PATH_ENABLE
#include "config/audio_config.h"     // [P47a] radioVolumeDb(); [P48a] kVolumeUiMin / kVolumeUiMax
#include "config/settings_config.h"  // [Prompt 39] normalizeInputMask, kInputMaskAll
#include "config/vu_sens_config.h"   // [V1] діапазон чутливості VU
#include "config/wifi_status_config.h"  // [Prompt 36]
#include "core/app_state.h"
#include "core/ir_input_select.h"  // [P11a] дія INPUT_* -> індекс входу
#include "core/settings.h"
#include "input/ir_rc5.h"            // [Prompt 15] ДОДАНО
#include "net/wifi_manager.h"       // [Prompt 12] ДОДАНО
#include "config/player_config.h"    // [P2]
#include "core/media_link.h"          // [P2] MediaLink (команди Player)
#include "core/player_logic.h"         // [P2]
#include "core/module_sleep.h"         // [P13a] сон / пробудження media-модуля
#include "core/player_settings.h"      // [P5a] налаштування плеєра (NVS `mp`, пауза після лінку)
#include "core/player_bridge.h"        // [P2] MediaState -> PlayerInfo
#include "core/heap_diag.h"            // [P15a]
#include "config/inputs_config.h"    // [D2a] inputs_cfg::usesLinePath(); [P6] 1 = Computer, 2 = Aux, 3 = Плеєр — усі через line_path
// [Prompt 25] Рівень виходу декодера по станціях (Station::levelDb). startStream() — ЄДИНЕ місце
// запуску потоку (старт, standby, вибір зі списку, LEFT/RIGHT, веб StationPlay, відкладений
// старт без Wi-Fi, зміна входу): воно виставляє рівень станції через
// AudioPlayer::setOutputTrimDb() ДО playUrl(), тож звук починається вже з потрібним рівнем.
// Живе редагування: syncStationLevel() у періодичному блоці tickLocked() порівнює рівень
// станції за s_station з застосованим і, якщо URL станції збігається з URL потоку, що грає,
// змінює рівень наживо (плавно, без перепідключення). Індекси позиційні (як у P20b): після
// move/remove станція за s_station може бути іншою, ніж та, що грає, — тоді URL не збігається
// й рівень НЕ чіпаємо (потік і його рівень узгоджені до наступного старту станції).
// Публічний API AppController, AppStateData, Settings і NVS не змінено.
#include "stations/station_store.h"  // [Prompt 11] ДОДАНО

namespace cfg = app_controller_cfg;

// [Prompt 28] Страховка перезапуску має перекривати найдовше очікування піна підсилювача (P23c).
static_assert(app_controller_cfg::kRestartMaxWaitMs >
                  amp_cfg::kAmpOffMuteWaitMs + app_controller_cfg::kRestartMuteMs,
              "kRestartMaxWaitMs must exceed amp off wait + restart pause");

// [Prompt 47c] Пауза мʼюту проходу вкладається в затримку вимкнення підсилювача при standby.
static_assert(app_controller_cfg::kExtMuteSettleMs < amp_cfg::kAmpOffDelayMs,
              "line mute settle must fit into the amp off delay");

#if APP_CONTROLLER_DEBUG
#define APP_LOG(...) Serial.printf("[APP] " __VA_ARGS__)
#define BAL_LOG(...) Serial.printf("[BAL] " __VA_ARGS__)  // [Prompt 48b]
#define EQS_LOG(...) Serial.printf("[EQS] " __VA_ARGS__)  // [Prompt 49a]
#define VUS_LOG(...) Serial.printf("[VUS] " __VA_ARGS__)  // [V1]
#else
#define APP_LOG(...) \
    do {             \
    } while (0)
#define BAL_LOG(...) \
    do {             \
    } while (0)
#define EQS_LOG(...) \
    do {             \
    } while (0)
#define VUS_LOG(...) \
    do {             \
    } while (0)
#endif

namespace {

// ---------------------------------------------------------------------------
// Стан контролера (єдиний письменник — цей файл, під s_lock)
// ---------------------------------------------------------------------------
// [Prompt 47a] Фаза Ramp прибрана: плавність гучності робить audio/dsp_volume.
enum class Phase : uint8_t {
    None,    // переходу немає
    Settle,  // мʼют, чекаємо kUnmuteDelayMs (і прогрів підсилювача), потім розмʼют
};

#if LINE_PATH_ENABLE
// [Prompt 47c] Автомат проходу зовнішніх входів (див. заголовок файлу).
enum class LineState : uint8_t { Off, Starting, Active, Switching, Releasing, Failed };
enum class LineStartStep : uint8_t { WaitIdle, WaitRetry, WaitRunning };
// Що робити після звільнення ресурсів, якщо пристрій «увімкнений» і вхід зовнішній.
enum class LineAfter : uint8_t { Auto, Retry, Fail };
#endif

SemaphoreHandle_t s_lock = nullptr;
bool s_started = false;
Mode s_mode = Mode::Standby;
uint8_t s_input = 0;
uint16_t s_station = 0;
int8_t s_volume = 0;  // ЦІЛЬОВА гучність
bool s_userMute = false;
// [Prompt 21b/46a] Гучності профілів усіх логічних входів (kInputCount = 3: радіо, TV Box, Computer).
// Пресет EQ у контролері НЕ дублюється (живе лише в Settings::profiles[i].eqGainsDb).
int8_t s_volumes[defaults::kInputCount] = {};
AdjustTarget s_target = AdjustTarget::Volume;  // [Prompt 49a] ціль обертання енкодера: ЗАВЖДИ Volume (цикл Volume <-> Balance прибрано)
// [Prompt 49a] Екран «EQ + баланс»: вибраний параметр (0..kBandCount - 1 = смуги EQ, kBandCount = баланс) і момент
// останньої дії в екрані (таймаут eq_screen_cfg::kTimeoutMs). Осмислені, лише поки eqOpen().
uint8_t s_eqSel = eq_screen_cfg::kDefaultSelected;
uint32_t s_eqLastActionMs = 0;
int8_t s_balance = balance_cfg::kDefaultDb;    // [Prompt 48b] баланс АКТИВНОГО входу, дБ (профіль входу s_input)
int8_t s_vuSens = vu_sens_cfg::kDefaultDb;     // [V1] чутливість VU АКТИВНОГО входу, дБ (профіль входу s_input)
MenuContext s_menuCtx = MenuContext::None;
uint16_t s_menuSel = 0;
uint32_t s_listLastActionMs = 0;  // [L1] момент останньої дії у списку станцій (автозакриття station_list_cfg::kTimeoutMs)
// [P17b] Список файлів Player (той самий s_menuSel = індекс файла, той самий s_listLastActionMs = таймер автозакриття).
uint16_t s_flBaseId = 0;            // LISTID, з яким працює список (0 = ще не зафіксовано; див. file_list_view::trackedListId)
media_proto::Source s_flSource = media_proto::Source::Off;  // джерело модуля, коли список «побачив» лінк Online
bool s_flLinkSeen = false;          // лінк Online бачили після відкриття (до цього «Немає зв'язку», закриття за лінком вимкнено)
bool s_flCursorPending = false;     // курсор ще треба поставити на поточний трек, коли список завантажиться
// [P17c2] Режим «за папками»: s_menuSel = номер рядка поточної папки. Вміст папки будується лише під мʼютексом кешу
// (MediaLink::listRead) при перемиканні режиму / вході / виході.
bool s_flFolders = false;
folder_nav::FolderNav s_flNav;
folder_nav::FolderContent s_flContent;
uint16_t s_flContentId = 0;         // LISTID, для якого побудовано s_flContent (0 = не побудовано)

Phase s_phase = Phase::None;
uint32_t s_phaseStartMs = 0;

bool s_hwMute = false;  // [P48a] цифровий мʼют виставлено (= desiredMute() на момент останнього applyHardwareMute())

// [Prompt 47a] Пауза радіо: DSP-мʼют тримається, поки не буде наступного startStream() (див. pauseRadio()).
bool s_stopHold = false;

#if LINE_PATH_ENABLE
// --- [Prompt 47c] Прохід зовнішніх входів ---
LineState s_lineState = LineState::Off;
LineStartStep s_lineStep = LineStartStep::WaitIdle;
LineAfter s_lineAfter = LineAfter::Auto;
bool s_lineRetryUsed = false;     // автоповтор після невдачі вже витрачено
bool s_lineApplied = false;       // вхід чіпа + гучність + EQ уже надіслано для поточної спроби старту
bool s_lineMuteSent = true;       // останній setUserMute(), надісланий у LinePath (LinePath стартує в мʼюті)
uint8_t s_lineSwitchStep = 0;     // Switching: 0 = чекаємо мʼют, 1 = чекаємо стабілізацію входу
uint8_t s_lineRelStep = 0;        // Releasing: 0 = чекаємо мʼют, 1 = чекаємо звільнення
bool s_lineRelCalled = false;     // returnToRadio() прийнято
uint32_t s_lineT0 = 0;            // початок поточного кроку (WaitRetry: момент повтору)
uint32_t s_lineRelayMs = 0;       // [P48a] коли востаннє виставляли реле-селектор
#endif

uint32_t s_lastSyncMs = 0;

// true: потік потрібен, але Wi-Fi ще немає; playUrl() відкладено до зʼєднання.
bool s_playPending = false;

// [Prompt 25] Що саме запущено: URL потоку, який прийняв AudioPlayer, і застосований рівень, дБ.
char s_playUrl[sizeof(Station::url)] = {};
bool s_playUrlValid = false;
int8_t s_levelDb = static_cast<int8_t>(station_level_cfg::kDefaultStationLevelDb);
bool s_persistNeeded = false;

// --- [Prompt 15] Навчання IR ---
Mode s_irPrevMode = Mode::Radio;  // режим ДО навчання; осмислений лише при s_mode == IrLearn
bool s_irHolding = false;         // фінальний результат (Success/Timeout) вже показується
uint32_t s_irHoldUntilMs = 0;
// Остання опублікована в AppState трійка (щоб не смикати мʼютекс стану щотакту).
IrLearnStatus s_irPubStatus = IrLearnStatus::Idle;
Action s_irPubTarget = Action::POWER;
Action s_irPubOther = Action::POWER;

// --- [Prompt 28] Офлайн-режим і «тихий» перезапуск ---
bool s_offline = false;  // Wi-Fi вимкнено, вхід Radio недоступний (до перезапуску)

// --- [Prompt 39] Маска входів, дозволених користувачем (дзеркало Settings::inputEnabledMask) ---
// Біт i = вхід i; біт 0 (радіо) завжди 1. Завантажується в begin(), міняється лише веб-командою
// InputsEnabledSet (під s_lock). Апаратну доступність входу цей прапорець не замінює (див. inputAvailable()).
uint8_t s_inputMask = settings_cfg::kInputMaskAll;

enum class RestartPhase : uint8_t {
    None,      // перезапуску немає
    WaitAmp,   // мʼют зроблено, чекаємо LOW піна підсилювача (ampBusy() == false)
    Pause,     // пін LOW, неблокуюча пауза kRestartMuteMs (для external — далі чекаємо перезапуск від викликача)
};
RestartPhase s_restartPhase = RestartPhase::None;
uint32_t s_restartDeadlineMs = 0;  // страховка: після цього моменту не чекаємо пін
uint32_t s_restartAtMs = 0;        // момент ESP.restart() (фаза Pause)
bool s_restartExternal = false;    // [Prompt 48c] перезапуск веде викликач (prepareForRestart): ESP.restart() не викликаємо
volatile bool s_restartReady = false;  // [Prompt 48c] external: пін LOW і пауза витримані (читає prepareForRestart без мʼютекса)

// --- [Prompt 16] OTA ---
Mode s_otaPrevMode = Mode::Radio;         // режим ДО OTA; осмислений лише при s_mode == OtaUpdate
volatile uint8_t s_otaPubPercent = 0;     // остання опублікована цифра (читає setOtaProgress без мʼютекса)
volatile bool s_otaAbortPending = false;  // otaFailed() не взяв мʼютекс -> tickLocked() відновить

#if FEATURE_AMP_STANDBY
// --- [Prompt 23c] Standby підсилювача ---
// [P12a] Послідовність STBY + MUTE веде чиста машина core/amp_sequence (тест на ПК); тут лише екземпляр.
constexpr amp_sequence::Config kAmpSeqCfg = {amp_cfg::kAmpWakeMs,       amp_cfg::kAmpOffDelayMs,
                                             amp_cfg::kAmpOffMuteWaitMs, amp_cfg::kMuteSettleMs,
                                             amp_cfg::kAmpUnmuteDelayMs, FEATURE_AMP_MUTE != 0};
amp_sequence::Machine s_amp(kAmpSeqCfg);
#endif

// [Prompt 47a] Реалізація нижче (потрібна startStream(), що визначена раніше за desiredMute()).
void syncRadioMute(bool waitSilent);

// ---------------------------------------------------------------------------
// Допоміжне
// ---------------------------------------------------------------------------
inline bool reached(uint32_t now, uint32_t t) {
    return static_cast<int32_t>(now - t) >= 0;
}

// [Prompt 28] Іде «тихий» перезапуск: звук заблоковано, події ігноруються.
inline bool restarting() {
    return s_restartPhase != RestartPhase::None;
}

// [Prompt 49a] Відкрито екран «EQ + баланс» (Mode::Menu + MenuContext::EqBalance).
inline bool eqOpen() {
    return s_mode == Mode::Menu && s_menuCtx == MenuContext::EqBalance;
}

inline int clampInt(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

const char* modeName(Mode m) {
    switch (m) {
        case Mode::Standby:       return "Standby";
        case Mode::Radio:         return "Radio";
        case Mode::ExternalInput: return "ExternalInput";
        case Mode::Menu:          return "Menu";
        case Mode::IrLearn:       return "IrLearn";
        case Mode::WifiSetup:     return "WifiSetup";
        case Mode::OtaUpdate:     return "OtaUpdate";  // [Prompt 16]
    }
    return "?";
}

#if APP_CONTROLLER_LOG_EVENTS && APP_CONTROLLER_DEBUG
const char* actionName(Action a) {
    switch (a) {
        case Action::POWER:        return "POWER";
        case Action::UP:           return "UP";
        case Action::DOWN:         return "DOWN";
        case Action::LEFT:         return "LEFT";
        case Action::RIGHT:        return "RIGHT";
        case Action::OK:           return "OK";
        case Action::ENC_CW:       return "ENC_CW";
        case Action::ENC_CCW:      return "ENC_CCW";
        case Action::ENC_PRESS:    return "ENC_PRESS";
        case Action::VOL_UP:       return "VOL_UP";
        case Action::VOL_DOWN:     return "VOL_DOWN";
        case Action::MUTE:         return "MUTE";
        case Action::MENU:         return "MENU";
        case Action::BACK:         return "BACK";
        case Action::INPUT_RADIO:  return "INPUT_RADIO";
        case Action::INPUT_TV:     return "INPUT_TV";
        case Action::INPUT_PC:     return "INPUT_PC";
        case Action::INPUT_AUX:    return "INPUT_AUX";
        case Action::DIGIT_0:      return "DIGIT_0";
        case Action::DIGIT_1:      return "DIGIT_1";
        case Action::DIGIT_2:      return "DIGIT_2";
        case Action::DIGIT_3:      return "DIGIT_3";
        case Action::DIGIT_4:      return "DIGIT_4";
        case Action::DIGIT_5:      return "DIGIT_5";
        case Action::DIGIT_6:      return "DIGIT_6";
        case Action::DIGIT_7:      return "DIGIT_7";
        case Action::DIGIT_8:      return "DIGIT_8";
        case Action::DIGIT_9:      return "DIGIT_9";
        case Action::BASS_UP:      return "BASS_UP";
        case Action::BASS_DOWN:    return "BASS_DOWN";
        case Action::TREBLE_UP:    return "TREBLE_UP";
        case Action::TREBLE_DOWN:  return "TREBLE_DOWN";
        case Action::BALANCE_UP:   return "BALANCE_UP";
        case Action::BALANCE_DOWN: return "BALANCE_DOWN";
        case Action::GAIN_UP:      return "GAIN_UP";
        case Action::GAIN_DOWN:    return "GAIN_DOWN";
        case Action::PLAYER_LIST_OPEN: return "PLAYER_LIST_OPEN";
    }
    return "?";
}

const char* sourceName(EventSource s) {
    switch (s) {
        case EventSource::BUTTON:  return "BUTTON";
        case EventSource::ENCODER: return "ENCODER";
        case EventSource::IR:      return "IR";
        case EventSource::WEB:     return "WEB";
    }
    return "?";
}
#endif

// --- Станції ---------------------------------------------------------------
// [Prompt 11] Список живе в StationStore (LittleFS + PSRAM). Station (≈258 байт)
// завжди локальна й короткоживуча (стек задачі app_ctrl).
uint16_t stationCount() {
    const size_t n = StationStore::count();
    return static_cast<uint16_t>(n > 0xFFFFu ? 0xFFFFu : n);
}

// [Prompt 14] Обрізає s_station до [0, count-1]. true — індекс було змінено.
// count == 0 не чіпаємо: порожній список обробляють startStream()/openStationList().
// Також обережно з count() == 0 через тайм-аут мʼютекса — тоді теж не чіпаємо.
bool clampStationIndex() {
    const uint16_t n = stationCount();
    if (n == 0 || s_station < n) {
        return false;
    }
    APP_LOG("station index %u out of range (%u), clamped to %u\n",
            static_cast<unsigned>(s_station), static_cast<unsigned>(n),
            static_cast<unsigned>(n - 1));
    s_station = static_cast<uint16_t>(n - 1);
    s_persistNeeded = true;
    return true;
}

// Копіює назву станції i в out; для недійсного індексу — порожній рядок.
void stationLabel(uint16_t i, char* out, size_t cap) {
    if (cap == 0) {
        return;
    }
    Station st;
    if (StationStore::get(i, st)) {
        strlcpy(out, st.name, cap);
    } else {
        out[0] = '\0';
    }
}

// [Prompt 20b] ЄДИНЕ місце вирішення назви поточної станції для AppState.stationName.
// Пріоритет: назва зі списку для s_station; якщо її немає (порожній список, індекс поза
// межами, порожня назва) — ICY-назва потоку (icyName, може бути nullptr); інакше "".
// Викликати лише з задачі контролера під s_lock (StationStore бере власний короткий мʼютекс;
// з колбека аудіо до нього звертатись не можна — тут це не так).
void resolveStationName(const char* icyName, char* out, size_t cap) {
    if (cap == 0) {
        return;
    }
    stationLabel(s_station, out, cap);
    if (out[0] == '\0' && icyName != nullptr) {
        strlcpy(out, icyName, cap);
    }
}

// [Prompt 23b] ЄДИНЕ місце вирішення назви входу для AppState.inputName.
// Пріоритет: Settings::inputNames[idx]; порожня назва чи недійсний індекс -> defaults::kInputNames[idx]
// (лише для idx < kInputCount); інакше "". Буфер out повністю обнуляється, а потім заповнюється
// (однакові назви -> однакові байти). Викликати лише з задачі контролера: бере мʼютекс Settings
// через SettingsStore::snapshot() (короткий; те саме робить leaveStandby()).
static_assert(sizeof(Settings::inputNames[0]) == kInputNameMax,
              "AppStateData::inputName must match Settings::inputNames[i] size");

void resolveInputName(uint8_t idx, char* out, size_t cap) {
    if (cap == 0) {
        return;
    }
    memset(out, 0, cap);
    if (idx >= defaults::kInputCount) {
        return;
    }
    const Settings st = SettingsStore::snapshot();
    strlcpy(out, st.inputNames[idx], cap);
    if (out[0] == '\0') {
        strlcpy(out, defaults::kInputNames[idx], cap);
    }
}

// --- Потік і Wi-Fi ---------------------------------------------------------
// AudioPlayer сам Wi-Fi не перевіряє, а без піднятого мережевого стеку
// бібліотека падає в assert (xQueueSemaphoreTake). Тому playUrl() викликаємо
// лише при підключеному Wi-Fi. [Prompt 12] Джерело — WifiManager.
bool wifiUp() {
    return WifiManager::isConnected();
}

// [Prompt 25] Рівень станції в межах kLevelMinDb..kLevelMaxDb (файл/імпорт/веб уже валідують,
// тут — страховка від пошкоджених даних).
int8_t clampLevelDb(int v) {
    if (v < station_level_cfg::kLevelMinDb) v = station_level_cfg::kLevelMinDb;
    if (v > station_level_cfg::kLevelMaxDb) v = station_level_cfg::kLevelMaxDb;
    return static_cast<int8_t>(v);
}

// [Prompt 25] Виставляє рівень виходу декодера й запамʼятовує його. Один рядок логу на
// застосування (без спаму: на старті станції й при реальній живій зміні).
void applyStationLevel(int8_t db, uint16_t idx, const char* why) {
    AudioPlayer::setOutputTrimDb(db);
    s_levelDb = db;
    APP_LOG("station level %d dB (#%u, %s)\n", static_cast<int>(db), static_cast<unsigned>(idx),
            why);
}

void startStream() {
    // [Prompt 47c] Радіо-потік лише на вході 0: на зовнішньому вході його запуск зіпсував би прохід
    // (мультиплексор GPIO18, 48 кГц на I2S0). Усі радіо-команди й так гейтяться за s_input.
    if (s_input != 0) {
        s_playPending = false;
        APP_LOG("stream start blocked (external input)\n");
        return;
    }
    // [Prompt 47a] Новий запуск знімає утримання мʼюту після паузи (DSP знову керується desiredMute()).
    if (s_stopHold) {
        s_stopHold = false;
        syncRadioMute(false);
    }
    // [Prompt 28] ЄДИНА точка, що блокує запуск потоку в офлайні (і під час перезапуску): усі
    // шляхи (старт, вибір станції, play/pause, відкладений старт, веб) проходять через неї.
    if (s_offline || restarting()) {
        s_playPending = false;
        APP_LOG("stream start blocked (%s)\n", s_offline ? "offline" : "restarting");
        return;
    }
    if (stationCount() == 0) {
        s_playPending = false;
        applyStationLevel(static_cast<int8_t>(station_level_cfg::kDefaultStationLevelDb),
                          s_station, "no stations");
        APP_LOG("no stations: nothing to play\n");
        return;
    }
    clampStationIndex();  // [Prompt 14] список міг скоротитись з вебу
    if (wifiUp()) {
        s_playPending = false;
        Station st;
        if (!StationStore::get(s_station, st)) {
            applyStationLevel(static_cast<int8_t>(station_level_cfg::kDefaultStationLevelDb),
                              s_station, "station not found");
            APP_LOG("station %u not found\n", static_cast<unsigned>(s_station));
            return;
        }
        // [Prompt 25] Рівень станції — ДО playUrl(): XSMT замʼючується в doPlay(), а перший
        // новий блок прийде лише після підключення, тож звук стартує вже з цим рівнем.
        const int8_t prevLevel = s_levelDb;
        applyStationLevel(clampLevelDb(st.levelDb), s_station, "start");
        if (AudioPlayer::playUrl(st.url)) {
            strlcpy(s_playUrl, st.url, sizeof(s_playUrl));
            s_playUrlValid = true;
        } else {
            APP_LOG("playUrl rejected\n");
            // Потік не змінився -> повертаємо рівень попереднього (якщо грав) без зайвого логу.
            AudioPlayer::setOutputTrimDb(prevLevel);
            s_levelDb = prevLevel;
        }
    } else {
        s_playPending = true;
        APP_LOG("no Wi-Fi: play deferred\n");
    }
}

void stopStream() {
    s_playPending = false;
    s_playUrlValid = false;  // [Prompt 25]
    AudioPlayer::stop();
}

// [Prompt 46a] Єдина підтримувана ціль регулювання — гучність (бас/дискант/баланс/gain прибрано).
// [Prompt 48b] Баланс повернувся (цифровий): підтримуються Volume і Balance.
bool targetSupported(AdjustTarget t) {
    return t == AdjustTarget::Volume || t == AdjustTarget::Balance;
}

// --- [Prompt 21b/46a] Профілі входів -------------------------------------------
// Робоча гучність поточного входу -> s_volumes[s_input].
void captureActiveProfile() {
    if (s_input >= defaults::kInputCount) {
        return;
    }
    s_volumes[s_input] = s_volume;
}

// [Prompt 47a] Цільова гучність -> цифрове послаблення радіо. У мʼюті (Settle, standby, ...) слух не
// змінюється: DSP тримає ціль 0, нове послаблення вступить у силу після розмʼюту.
void applyRadioVolume() {
    radio_volume::setAttenuationDb(audio_cfg::radioVolumeDb(s_volume));
}

// [Prompt 47c] Гучність зовнішніх входів: та сама крива, що в радіо, + kExtLevelTrimDb (LinePath обрізає до свого діапазону).
float extVolumeDb(int vol) {
    return audio_cfg::radioVolumeDb(vol) + cfg::kExtLevelTrimDb;
}

// [Prompt 47c] Цільова гучність -> LinePath (діє й до старту проходу; плавно через DspVolume).
void lineApplyVolume() {
#if LINE_PATH_ENABLE
    if (LinePath::isReady()) {
        LinePath::setVolumeDb(extVolumeDb(s_volume));
    }
#endif
}

// [Prompt 47c] Живе застосування гучності активного шляху: радіо (s_input == 0) або прохід.
void applyActiveVolume() {
    if (s_input == 0) {
        applyRadioVolume();
    } else {
        lineApplyVolume();
    }
}

// --- [Prompt 48b] Баланс (цифровий, ±balance_cfg::kMaxDb дБ, індивідуальний для кожного входу) ---------------
// s_balance — баланс АКТИВНОГО входу; джерело правди — Settings::profiles[i].balanceDb. Радіо: DSP радіо
// (radio_volume, хук audio_process_i2s); зовнішні входи: DSP проходу (LinePath). Перехід 30 мс робить DSP, тож
// застосування під мʼютом (зміна входу, standby) і «наживо» (енкодер / IR / веб) однакове.
void logBalance(uint8_t input, int8_t db) {
    const int l = db > 0 ? -static_cast<int>(db) : 0;  // послаблення лівого, дБ (≤ 0)
    const int r = db < 0 ? static_cast<int>(db) : 0;   // послаблення правого, дБ (≤ 0)
    (void)input;
    (void)l;
    (void)r;
    BAL_LOG("input=%u balance=%+d (L=%ddB R=%ddB)%s\n", static_cast<unsigned>(input), static_cast<int>(db), l, r,
            balance_cfg::kSwapChannels ? " [channels swapped]" : "");
}

void applyRadioBalance() {
    radio_volume::setBalanceDb(s_balance);
}

// Баланс поточного зовнішнього входу -> прохід (діє й до старту проходу; значення переживає stop / returnToRadio).
void lineApplyBalance() {
#if LINE_PATH_ENABLE
    if (LinePath::isReady()) {
        LinePath::setBalanceDb(s_balance);
    }
#endif
}

// Живе застосування балансу активного шляху: радіо (s_input == 0) або прохід.
void applyActiveBalance() {
    if (s_input == 0) {
        applyRadioBalance();
    } else {
        lineApplyBalance();
    }
}

// --- [V1] Чутливість VU (зсув рівня показу в дБ, ±vu_sens_cfg::kMaxDb, індивідуальна для кожного входу) ----------
// s_vuSens — чутливість АКТИВНОГО входу; джерело правди — Settings::profiles[i].vuSensDb. На звук не впливає: значення
// читає лише споживач VU (audio/vu_source, display-задача), тож застосування під мʼютом й «наживо» однакове.
void logVuSens(uint8_t input, int8_t db) {
    (void)input;
    (void)db;
    VUS_LOG("input=%u sens=%+d\n", static_cast<unsigned>(input), static_cast<int>(db));
}

void applyVuSens() {
    VuSource::setSensitivityDb(s_vuSens);
}

// s_volumes[idx] -> робоча гучність, обрізана за audio_cfg::kVolumeUiMin..Max ([P48a] capabilities чипа немає).
// Реле входу не торкається й AppState не публікує (це робить викликач). [P47a] Оновлює цифрову гучність радіо.
void loadActiveFromProfile(uint8_t idx) {
    if (idx >= defaults::kInputCount) {
        idx = 0;
    }
    s_volume = static_cast<int8_t>(clampInt(s_volumes[idx], audio_cfg::kVolumeUiMin, audio_cfg::kVolumeUiMax));
    // [Prompt 47c] Радіо — цифрова гучність одразу; для зовнішнього входу значення піде в LinePath разом з вибором
    // входу чіпа (lineApplyParams()), щоб не міняти звук старого входу, поки він ще згасає.
    if (idx == 0) {
        applyRadioVolume();
    }
    // [Prompt 48b] Баланс входу — з профілю в Settings (його пише контролер при зміні, веб — для неактивних входів).
    // Радіо — у DSP радіо одразу (воно в мʼюті / не грає); зовнішній — разом із гучністю й EQ (lineApplyParams()).
    {
        const Settings st = SettingsStore::snapshot();
        s_balance = balance_cfg::sanitizeDb(st.profiles[idx].balanceDb);
        // [V1] Чутливість VU входу — з профілю; застосовується одразу (лише показ VU, звуку не чіпає).
        s_vuSens = vu_sens_cfg::sanitizeDb(st.profiles[idx].vuSensDb);
    }
    applyVuSens();
    logVuSens(idx, s_vuSens);
    if (idx == 0) {
        applyRadioBalance();
    }
}

// [Prompt 46a] Екземпляр еквалайзера радіо = пресет входу 0 (Settings::profiles[0].eqGainsDb).
// Викликається, коли радіо знову стає активним (changeInput на 0, вмикання на вході 0): якщо в екземплярі
// вже той самий пресет — нічого не робить. На інших входах екземпляр радіо не чіпається.
void applyRadioEq() {
    const Settings st = SettingsStore::snapshot();
    int8_t have[eq_cfg::kBandCount];
    eq::getAllDb(have);
    if (memcmp(have, st.profiles[0].eqGainsDb, sizeof(have)) != 0) {
        eq::setAllDb(st.profiles[0].eqGainsDb);
        APP_LOG("radio EQ preset applied (input 0 profile)\n");
    }
}

// --- Мʼют ----------------------------------------------------------------------
// [Prompt 15] «Логічний» Standby: Standby АБО навчання IR, розпочате зі Standby. Без цього
// вхід у IrLearn зі Standby зняв би мʼют атенюаторів (desiredMute() бачив би
// mode != Standby) і зовнішній вхід заграв би на «вимкненому» пристрої.
bool logicallyStandby() {
    return s_mode == Mode::Standby ||
           (s_mode == Mode::IrLearn && s_irPrevMode == Mode::Standby);
}

bool desiredMute() {
    return s_userMute || logicallyStandby() || s_phase == Phase::Settle ||
           s_mode == Mode::OtaUpdate ||  // [Prompt 16]: під час прошивки тиша
           restarting() ||               // [Prompt 28]: перезапуск — тиша до кінця
           s_mode == Mode::WifiSetup;    // [Prompt 28]: екран налаштування Wi-Fi — тиша
}

// [Prompt 47c] Мʼют проходу: стан користувача/переходів + будь-який стан проходу, крім Active (старт, перемикання,
// звільнення, помилка). Внутрішніх мʼютів line_path (Stall тощо) не чіпаємо.
#if LINE_PATH_ENABLE
bool lineMuteWanted() {
    return desiredMute() || s_lineState != LineState::Active;
}

// Надсилає в LinePath актуальний мʼют користувача (лише при зміні). Мʼют плавний (DspVolume).
void syncLineMute() {
    if (!LinePath::isReady()) {
        return;
    }
    const bool want = lineMuteWanted();
    if (want == s_lineMuteSent) {
        return;
    }
    LinePath::setUserMute(want);
    s_lineMuteSent = want;
    APP_LOG("line user mute %s\n", want ? "on" : "off");
}
#else
inline void syncLineMute() {}
#endif

// [Prompt 47a] Чекає, поки цифровий мʼют радіо дозгасне. Лише коли радіо реально грає (інакше блоки
// хука не йдуть і згасати нічому): тоді просто просимо миттєвий мʼют для найближчого блоку.
// Блокуюче (vTaskDelay(1)) до kRadioMuteWaitMs; після таймауту — примусовий мʼют.
void radioFadeWait() {
    const uint32_t t0 = millis();
    while (!radio_volume::isSilent()) {
        if (static_cast<uint32_t>(millis() - t0) >= cfg::kRadioMuteWaitMs) {
            radio_volume::requestForceMute();
            APP_LOG("radio mute fade timeout, forced\n");
            return;
        }
        vTaskDelay(1);
    }
}

// [Prompt 47a] Приводить цифровий мʼют радіо у відповідність до desiredMute() (або утримання паузи).
// waitSilent=true — дочекатись згасання ПЕРЕД наступним кроком (зупинка плеєра, зміна станції, вимкнення
// підсилювача). Розмʼют — setMute(false): DSP сам плавно підніме звук з першого блоку.
void syncRadioMute(bool waitSilent) {
    const bool want = desiredMute() || s_stopHold;
    if (!want) {
        radio_volume::setMute(false);
        return;
    }
    radio_volume::setMute(true);
    const PlayerState ps = AudioPlayer::state();
    if (ps != PlayerState::Playing && ps != PlayerState::Buffering) {
        radio_volume::requestForceMute();  // звуку немає: наступний потік почнеться з тиші
        return;
    }
    if (waitSilent && !radio_volume::isSilent()) {
        radioFadeWait();
    }
}

// Мʼют: цифровий (радіо) + цифровий мʼют проходу зовнішніх входів. [P48a] Апаратного (чип) мʼюту немає:
// s_hwMute = desiredMute() (піну підсилювача P23c достатньо цього «підтвердження»: DSP радіо / прохід уже
// отримали запит на мʼют, а перед вимкненням підсилювача контролер чекає згасання через waitSilent).
void applyHardwareMute(bool waitSilent = false) {
    syncRadioMute(waitSilent);  // [Prompt 47a]
    syncLineMute();             // [Prompt 47c] у режимі радіо LinePath і так у мʼюті (стан != Active)
    const bool want = desiredMute();
    if (want != s_hwMute) {
        s_hwMute = want;
        XSMT_EVT("app digital mute %s (radio + line)", want ? "ON" : "OFF");  // [Prompt X1]
        APP_LOG("mute %s\n", want ? "on" : "off");
    }
}

// [Prompt 47a] Пауза радіо: плавний мʼют (чекаємо згасання) -> stop() плеєра. DSP лишається замʼюченим
// (s_stopHold) до наступного startStream(): stop() асинхронний, і розмʼют до фактичної зупинки дав би
// «виринання» старого потоку. Наступний запуск потоку починається з тиші й плавно нарощується.
void pauseRadio() {
    s_stopHold = true;
    syncRadioMute(true);
    stopStream();
}

// --- [Prompt 23c] Standby підсилювача -----------------------------------------
#if FEATURE_AMP_STANDBY
// [P12a] Входи автомата: цифровий мют виставлено (s_hwMute); тракт готовий = ЦАП розмючений (XSMT HIGH) —
// для радіо AudioPlayer::dacUnmuted(), для проходу LineState::Active (XSMT HIGH він ставить сам при Running).
bool ampTrackReady() {
    if (s_input == 0) {
        return AudioPlayer::dacUnmuted();
    }
#if LINE_PATH_ENABLE
    return s_lineState == LineState::Active;
#else
    return false;
#endif
}

amp_sequence::Inputs ampInputs() {
    return amp_sequence::Inputs{s_hwMute, ampTrackReady()};
}

// Виконує події машини на пінах у безпечному порядку: MUTE = 0 -> STBY = 0 -> STBY = 1 -> MUTE = 1.
void ampApply(uint8_t ev) {
    if (ev == 0) {
        return;
    }
    if (ev & amp_sequence::kEvMuteLow) {
        AmpStandby::setMute(false);
    }
    if (ev & amp_sequence::kEvStbyOff) {
        AmpStandby::set(false);
        APP_LOG("amp standby%s\n", (ev & amp_sequence::kEvForcedOff) ? " (mute not confirmed, forced)" : "");
    }
    if (ev & amp_sequence::kEvStbyOn) {
        AmpStandby::set(true);
        APP_LOG("amp on, warm-up %u ms\n", static_cast<unsigned>(amp_cfg::kAmpWakeMs));
    }
    if (ev & amp_sequence::kEvWarmDone) {
        APP_LOG("amp warm-up done\n");
    }
    if (ev & amp_sequence::kEvMuteHigh) {
        AmpStandby::setMute(true);
        APP_LOG("amp unmute (track ready, %u ms)\n", static_cast<unsigned>(amp_cfg::kAmpUnmuteDelayMs));
    }
}

// Єдиний рушій піна: викликається з tickLocked().
void ampService(uint32_t now) {
    ampApply(s_amp.tick(now, ampInputs()));
}

// Потрібен ПІСЛЯ startTransition() (мют уже надіслано). Повторне вмикання, поки STBY ще HIGH, скасовує
// вимкнення без прогріву. MUTE знімається окремо, лише коли тракт готовий (ampService).
void ampRequestOn() {
    ampApply(s_amp.requestOn(millis(), ampInputs()));
}

// [P12a] Апаратний MUTE = 0 НЕГАЙНО: першим кроком входу в standby / перезапуску, ДО решти кроків зупинки.
void ampMuteNow() {
    ampApply(s_amp.muteNow(millis()));
}

// Потрібен ПІСЛЯ applyHardwareMute() у enterStandby(); STBY опуститься в tick() через залишок kMuteSettleMs +
// kAmpOffDelayMs. MUTE = 0 тут теж гарантовано (якщо ampMuteNow() не викликали).
void ampRequestOff() {
    ampApply(s_amp.requestOff(millis()));
}

// [P12a] Безумовний запис MUTE = 0 поруч із AudioPlayer::forceDacMute() перед ESP.restart().
void ampForceMute() {
    AmpStandby::forceMute();
}

// Settle може завершитись (розмют), лише коли підсилювач не потрібен або прогрітий.
bool ampReady() {
    return s_amp.ready();
}

// Є що чекати: прогрів, відлік зняття MUTE (тракт готовий), падіння STBY — задача опитує чергу з активним періодом.
bool ampBusy() {
    return s_amp.busy();
}
#else
inline void ampService(uint32_t) {}
inline void ampRequestOn() {}
inline void ampRequestOff() {}
inline bool ampReady() { return true; }
inline bool ampBusy() { return false; }
inline void ampMuteNow() {}
inline void ampForceMute() {}
#endif

// --- Публікація в AppState / Settings --------------------------------------
struct PubCtx {
    Mode mode;
    uint8_t input;
    int8_t volume;
    bool mute;
    uint16_t station;
    AdjustTarget target;
    MenuContext menuCtx;
    uint16_t menuSel;
    bool offline;     // [Prompt 28]
    bool restarting;  // [Prompt 28]
    uint8_t inputEnabledMask;  // [Prompt 39]
    int8_t balanceDb;          // [Prompt 48b]
    uint8_t eqSelected;                      // [Prompt 49a]
    int8_t eqGainsDb[eq_cfg::kBandCount];    // [Prompt 49a]
    char inputName[kInputNameMax];  // [Prompt 23b]
    int8_t vuSensDb;                // [V1]
    bool fileListFolders;           // [P17c2]
    uint16_t fileListFolder;        // [P17c2]
};

void applyPub(AppStateData& s, void* c) {
    const PubCtx* p = static_cast<const PubCtx*>(c);
    s.mode = p->mode;
    s.inputIndex = p->input;
    s.volume = p->volume;
    s.mute = p->mute;
    s.stationIndex = p->station;
    s.adjustTarget = p->target;
    s.menuContext = p->menuCtx;
    s.menuSelection = p->menuSel;
    s.offline = p->offline;        // [Prompt 28]
    s.restarting = p->restarting;  // [Prompt 28]
    s.inputEnabledMask = p->inputEnabledMask;  // [Prompt 39]
    s.balanceDb = p->balanceDb;                // [Prompt 48b]
    s.eqSelected = p->eqSelected;              // [Prompt 49a]
    memcpy(s.eqGainsDb, p->eqGainsDb, sizeof(s.eqGainsDb));  // [Prompt 49a]
    memcpy(s.inputName, p->inputName, sizeof(s.inputName));  // [Prompt 23b]
    s.vuSensDb = p->vuSensDb;                                // [V1]
    s.fileListFolders = p->fileListFolders;                  // [P17c2]
    s.fileListFolder = p->fileListFolder;                    // [P17c2]
}

void publishState() {
    PubCtx p = {s_mode,        s_input,   s_volume,  s_userMute, s_station,
                s_target,      s_menuCtx, s_menuSel, s_offline,  restarting(),
                s_inputMask, s_balance};
    resolveInputName(s_input, p.inputName, sizeof(p.inputName));  // [Prompt 23b]
    p.vuSensDb = s_vuSens;                                        // [V1]
    p.fileListFolders = s_menuCtx == MenuContext::PlayerFileList && s_flFolders;   // [P17c2]
    p.fileListFolder = p.fileListFolders ? s_flNav.current() : folder_nav::kRoot;
    // [Prompt 49a] Поки відкритий екран «EQ + баланс» — вибраний параметр і пресет EQ активного входу (з Settings:
    // джерело правди, тож зміна з вебу теж видна); інакше нулі.
    if (eqOpen()) {
        p.eqSelected = s_eqSel;
        if (s_input < defaults::kInputCount) {
            const Settings st = SettingsStore::snapshot();
            memcpy(p.eqGainsDb, st.profiles[s_input].eqGainsDb, sizeof(p.eqGainsDb));
        }
    }
    AppState::modify(applyPub, &p);
}

// [Prompt 21b/46a] Єдине місце запису в Settings: lastInput/lastStation/lastMute + ГУЧНОСТІ всіх профілів
// входів (гучність поточного входу перед цим оновлюється з робочого значення). Пресети EQ профілів
// сюди НЕ входять: їх пише лише веб-обробник /api/eq.
struct PersistCtx {
    uint8_t input;
    uint16_t station;
    bool mute;
    const int8_t* volumes;
};

static_assert(sizeof(s_volumes) / sizeof(s_volumes[0]) ==
                  sizeof(Settings::profiles) / sizeof(Settings::profiles[0]),
              "controller volume table must have one entry per Settings profile");

void applyPersist(Settings& s, void* c) {
    const PersistCtx* p = static_cast<const PersistCtx*>(c);
    s.lastInput = p->input;
    s.lastStation = p->station;
    s.lastMute = p->mute;
    for (uint8_t i = 0; i < defaults::kInputCount; ++i) {
        s.profiles[i].volume = p->volumes[i];  // eqGainsDb профілів не чіпаємо
    }
}

// SettingsStore::modify() сама позначає кеш «брудним» (як requestSave()):
// фактичний запис відбудеться з дебаунсом (не на кожен крок енкодера).
void persist() {
    captureActiveProfile();
    PersistCtx p = {s_input, s_station, s_userMute, s_volumes};
    SettingsStore::modify(applyPersist, &p);
}

// [Prompt 39] Запис маски входів у Settings (окремо від persist(): маску пише лише команда вебу,
// а applyPersist() її не чіпає). SettingsStore::modify() — NVS з дебаунсом.
void applyMaskPersist(Settings& s, void* c) {
    s.inputEnabledMask = *static_cast<const uint8_t*>(c);
}

// [Prompt 20b] Негайне оновлення лише назви станції (без решти полів syncPlayer()), щоб після
// вибору станції/входу дисплей і веб не чекали на найближчий період синхронізації.
// Поза Radio (чи в логічному Standby) назва порожня — як і в syncPlayer().
struct NameCtx {
    char name[64];
};

void applyName(AppStateData& s, void* c) {
    const NameCtx* x = static_cast<const NameCtx*>(c);
    strlcpy(s.stationName, x->name, sizeof(s.stationName));
}

void publishStationName() {
    NameCtx c = {};
    if (s_input == 0 && !logicallyStandby()) {
        char icy[sizeof(c.name)];
        AudioPlayer::currentMetadata(icy, sizeof(icy), nullptr, 0);
        resolveStationName(icy, c.name, sizeof(c.name));
    }
    AppState::modify(applyName, &c);
}

struct SyncCtx {
    char station[64];
    char title[128];
    bool playing;
    bool wifi;
    StreamStatus status;  // [Prompt 10] ДОДАНО: детальний статус поток
    // [Prompt 12] ДОДАНО: дані WifiManager для екрана WifiSetup.
    char wifiSsid[33];
    char wifiIp[16];
    bool wifiApMode;
    char inputName[kInputNameMax];  // [Prompt 23b]: назва могла змінитись з вебу
    int8_t wifiRssi;                // [Prompt 36]: квантований RSSI STA (0 = невідомо)
};

void applySync(AppStateData& s, void* c) {
    const SyncCtx* x = static_cast<const SyncCtx*>(c);
    strlcpy(s.stationName, x->station, sizeof(s.stationName));
    strlcpy(s.trackTitle, x->title, sizeof(s.trackTitle));
    s.streamPlaying = x->playing;
    s.wifiConnected = x->wifi;
    s.streamStatus = x->status;  // [Prompt 10] ДОДАНО
    // [Prompt 12] memcpy усього буфера (хвіст обнулено в copyInfo): однакові рядки
    // дають однакові байти, тож screens не перемальовує екран без потреби.
    memcpy(s.wifiSsid, x->wifiSsid, sizeof(s.wifiSsid));
    memcpy(s.wifiIp, x->wifiIp, sizeof(s.wifiIp));
    s.wifiApMode = x->wifiApMode;
    memcpy(s.inputName, x->inputName, sizeof(s.inputName));  // [Prompt 23b]
    s.wifiRssi = x->wifiRssi;  // [Prompt 36]
}

// [Prompt 36] RSSI (дБм) -> значення для AppState: 0, якщо невідомо (>= 0), інакше обрізано знизу й
// округлено до кратного kRssiQuantDb. Від'ємний вхід ніколи не дає 0.
int8_t quantizeRssi(int32_t rssi) {
    if (rssi >= 0) {
        return 0;
    }
    if (rssi < wifi_status_cfg::kRssiFloorDb) {
        rssi = wifi_status_cfg::kRssiFloorDb;
    }
    const int32_t step = wifi_status_cfg::kRssiQuantDb;
    return static_cast<int8_t>(-(((-rssi) + step / 2) / step) * step);
}

// [Prompt 25] Жива зміна рівня станції, що грає (редагування з вебу). Викликається з
// періодичного блоку tickLocked() під s_lock. Застосовуємо лише якщо: вхід Radio, не standby,
// потік не зупинено, і станція за s_station — та сама (URL збігається з URL потоку). Якщо
// URL інший (move/remove зсунули індекс, URL відредаговано) — рівень лишається рівнем потоку.
void syncStationLevel() {
    if (s_input != 0 || logicallyStandby() || !s_playUrlValid || s_playPending) {
        return;
    }
    if (AudioPlayer::state() == PlayerState::Idle) {
        return;
    }
    Station st;
    if (!StationStore::get(s_station, st)) {
        return;
    }
    if (strcmp(st.url, s_playUrl) != 0) {
        return;
    }
    const int8_t want = clampLevelDb(st.levelDb);
    if (want != s_levelDb) {
        applyStationLevel(want, s_station, "live");
    }
}

void syncPlayer() {
    SyncCtx c = {};
    if (s_input == 0 && !logicallyStandby()) {  // [Prompt 15]: було s_mode != Standby
        // [Prompt 20b] ICY-назва — лише запасний варіант; пріоритет має назва зі списку.
        char icy[sizeof(c.station)];
        AudioPlayer::currentMetadata(icy, sizeof(icy), c.title, sizeof(c.title));
        resolveStationName(icy, c.station, sizeof(c.station));
    }
    c.playing = AudioPlayer::isPlaying();
    c.wifi = wifiUp();
    // [Prompt 12] ДОДАНО
    WifiManager::copyInfo(c.wifiSsid, sizeof(c.wifiSsid), c.wifiIp, sizeof(c.wifiIp));
    c.wifiApMode = WifiManager::isApMode();
    c.wifiRssi = c.wifi ? quantizeRssi(WifiManager::rssi()) : 0;  // [Prompt 36]
    resolveInputName(s_input, c.inputName, sizeof(c.inputName));  // [Prompt 23b]

    // [Prompt 10] ДОДАНО: маппінг PlayerState → StreamStatus за назвою
    // audio_player.h::PlayerState і core/app_state.h::StreamStatus мають однакові
    // стани, але різний порядок значень, тому маппуємо явно для безпеки й ясності.
    // Це дозволяє ui/screens розрізнити Buffering/Error/Reconnecting без
    // включення audio/audio_player.h.
    const PlayerState playerState = AudioPlayer::state();
    switch (playerState) {
        case PlayerState::Idle:         c.status = StreamStatus::Idle; break;
        case PlayerState::Connecting:   c.status = StreamStatus::Connecting; break;
        case PlayerState::Buffering:    c.status = StreamStatus::Buffering; break;
        case PlayerState::Playing:      c.status = StreamStatus::Playing; break;
        case PlayerState::Error:        c.status = StreamStatus::Error; break;
        case PlayerState::Reconnecting: c.status = StreamStatus::Reconnecting; break;
        default:                        c.status = StreamStatus::Idle; break;
    }
    
    AppState::modify(applySync, &c);
}

// --- Гучність ----------------------------------------------------------------
// [Prompt 47a] Змінює ЦІЛЬОВУ гучність і одразу застосовує цифрове послаблення радіо. Плавність
// (100 мс) забезпечує DSP; у мʼюті/Settle нове значення просто чекає на розмʼют. Чип не чіпаємо.
bool setVolumeTarget(int v) {
    v = clampInt(v, audio_cfg::kVolumeUiMin, audio_cfg::kVolumeUiMax);
    if (v == s_volume) {
        return false;
    }
    s_volume = static_cast<int8_t>(v);
    applyActiveVolume();  // [Prompt 47c] радіо або прохід
    return true;
}

// --- [Prompt 48b] Баланс ----------------------------------------------------------------------------------
// Запис балансу активного входу в Settings (окремо від persist(): persist() баланс НЕ чіпає, тож веб-запис
// балансу НЕАКТИВНОГО входу не буде затерто, а factory-reset не отримає «старий» баланс зі стану контролера).
struct BalancePersistCtx {
    uint8_t input;
    int8_t db;
};

void applyBalancePersist(Settings& st, void* c) {
    const BalancePersistCtx* p = static_cast<const BalancePersistCtx*>(c);
    if (p->input < defaults::kInputCount) {
        st.profiles[p->input].balanceDb = balance_cfg::sanitizeDb(p->db);
    }
}

// Змінює баланс активного входу (обрізається до балансових меж), застосовує в DSP й пише в профіль.
// true — значення змінилось. SettingsStore::modify() — NVS з дебаунсом (не на кожен крок енкодера).
bool setBalanceTarget(int v) {
    v = clampInt(v, balance_cfg::kMinDb, balance_cfg::kMaxDb);
    if (v == s_balance) {
        return false;
    }
    s_balance = static_cast<int8_t>(v);
    applyActiveBalance();
    BalancePersistCtx ctx = {s_input, s_balance};
    SettingsStore::modify(applyBalancePersist, &ctx);
    logBalance(s_input, s_balance);
    return true;
}

// --- [V1] Чутливість VU -----------------------------------------------------------------------------------
// Запис чутливості активного входу в Settings (окремо від persist(), за зразком балансу: persist() vuSensDb НЕ чіпає, тож
// веб-запис НЕАКТИВНОГО входу не буде затерто, а factory-reset не отримає «старе» значення зі стану контролера).
struct VuSensPersistCtx {
    uint8_t input;
    int8_t db;
};

void applyVuSensPersist(Settings& st, void* c) {
    const VuSensPersistCtx* p = static_cast<const VuSensPersistCtx*>(c);
    if (p->input < defaults::kInputCount) {
        st.profiles[p->input].vuSensDb = vu_sens_cfg::sanitizeDb(p->db);
    }
}

// Змінює чутливість VU активного входу (обрізається до vu_sens_cfg), застосовує до VU й пише в профіль.
// true — значення змінилось. SettingsStore::modify() — NVS з дебаунсом.
bool setVuSensTarget(int v) {
    v = clampInt(v, vu_sens_cfg::kMinDb, vu_sens_cfg::kMaxDb);
    if (v == s_vuSens) {
        return false;
    }
    s_vuSens = static_cast<int8_t>(v);
    applyVuSens();
    VuSensPersistCtx ctx = {s_input, s_vuSens};
    SettingsStore::modify(applyVuSensPersist, &ctx);
    logVuSens(s_input, s_vuSens);
    return true;
}

// --- [Prompt 49a] Екран «EQ + баланс» -------------------------------------------------------------------------
// Параметри екрана: 0..eq_cfg::kBandCount - 1 = смуги EQ, kEqBalanceIdx = баланс (останній, kBandCount-й).
constexpr uint8_t kEqBalanceIdx = eq_cfg::kBandCount;
constexpr uint8_t kEqParamCount = eq_cfg::kBandCount + 1;

// Дія в екрані: відлік таймауту починається знову.
void eqTouch() {
    s_eqLastActionMs = millis();
}

// Пресет EQ входу input -> Settings (SettingsStore::modify: NVS з дебаунсом; ТОЙ САМИЙ запис, що в веб /api/eq).
struct EqStoreCtx {
    uint8_t input;
    int8_t gains[eq_cfg::kBandCount];
};

void applyEqStore(Settings& st, void* c) {
    const EqStoreCtx* p = static_cast<const EqStoreCtx*>(c);
    if (p->input < defaults::kInputCount) {
        memcpy(st.profiles[p->input].eqGainsDb, p->gains, sizeof(p->gains));
    }
}

// Пресет АКТИВНОГО входу -> екземпляр DSP (як веб /api/eq): радіо — екземпляр g_radio, зовнішні входи — власний
// EQ проходу (діє й до старту проходу; решту входів застосує lineApplyEq() при перемиканні).
void applyEqToDsp(uint8_t input, const int8_t gains[eq_cfg::kBandCount]) {
    if (input == 0) {
        eq::setAllDb(gains);
        return;
    }
#if LINE_PATH_ENABLE
    if (LinePath::isReady()) {
        LinePath::setEqAllDb(gains);
    }
#endif
}

// Значення смуги band пресету активного входу -> value (обрізається до eq_cfg::kGainMinDb..kGainMaxDb). Читає свіжий
// Settings (веб міг змінити інші смуги), міняє лише одну смугу. true — значення змінилось.
bool eqSetBand(uint8_t band, int value) {
    if (band >= eq_cfg::kBandCount || s_input >= defaults::kInputCount) {
        return false;
    }
    value = clampInt(value, eq_cfg::kGainMinDb, eq_cfg::kGainMaxDb);
    const Settings st = SettingsStore::snapshot();
    EqStoreCtx ctx;
    ctx.input = s_input;
    memcpy(ctx.gains, st.profiles[s_input].eqGainsDb, sizeof(ctx.gains));
    if (ctx.gains[band] == value) {
        return false;
    }
    ctx.gains[band] = static_cast<int8_t>(value);
    SettingsStore::modify(applyEqStore, &ctx);  // профіль входу; NVS — з дебаунсом
    applyEqToDsp(s_input, ctx.gains);           // звук міняється одразу
    return true;
}

// Поточне значення вибраного параметра (EQ — з Settings, баланс — s_balance).
int eqSelectedValue() {
    if (s_eqSel == kEqBalanceIdx) {
        return s_balance;
    }
    if (s_eqSel >= eq_cfg::kBandCount || s_input >= defaults::kInputCount) {
        return 0;
    }
    const Settings st = SettingsStore::snapshot();
    return st.profiles[s_input].eqGainsDb[s_eqSel];
}

// Встановлює вибраний параметр (з обрізанням до меж). Повертає true, якщо значення змінилось; лог — лише при зміні.
bool eqSetSelected(int value) {
    bool changed;
    if (s_eqSel == kEqBalanceIdx) {
        changed = setBalanceTarget(value);  // обрізає до ±balance_cfg::kMaxDb, застосовує, пише профіль (лог [BAL])
    } else {
        changed = eqSetBand(s_eqSel, value);
    }
    if (changed) {
        EQS_LOG("sel=%u value=%+d\n", static_cast<unsigned>(s_eqSel), eqSelectedValue());
    }
    return changed;
}

// ±delta кроків eq_screen_cfg::kStepDb вибраного параметра.
void eqAdjustSelected(int delta) {
    eqSetSelected(eqSelectedValue() + delta * eq_screen_cfg::kStepDb);
}

// LEFT / RIGHT: вибір параметра по колу (0..kEqParamCount - 1).
void eqMoveSelection(int dir) {
    s_eqSel = static_cast<uint8_t>((static_cast<int>(s_eqSel) + dir + kEqParamCount) % kEqParamCount);
    EQS_LOG("select %u\n", static_cast<unsigned>(s_eqSel));
}

// Відкриття: лише з головного екрана (Radio / ExternalInput), не під час перезапуску. Відтворення не чіпаємо.
void openEq() {
    if ((s_mode != Mode::Radio && s_mode != Mode::ExternalInput) || restarting()) {
        return;
    }
    s_menuCtx = MenuContext::EqBalance;
    s_menuSel = 0;
    s_eqSel = eq_screen_cfg::kDefaultSelected;
    s_mode = Mode::Menu;
    eqTouch();
    EQS_LOG("open input=%u\n", static_cast<unsigned>(s_input));
}

// Закриття (безпечно викликати, коли екран не відкритий: нічого не робить). reason — для логу: long / back /
// timeout / standby / ota / ir_learn / input_change / wifi_setup / station. Режим -> Radio / ExternalInput за s_input
// (під WifiSetup / Standby викликач одразу перекриває s_mode). Збереження вже зроблено при кожній зміні
// (SettingsStore::modify); окремого flush тут немає (standby / перезапуск скидають NVS самі).
void closeEq(const char* reason) {
    if (!eqOpen()) {
        return;
    }
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    s_mode = (s_input == 0) ? Mode::Radio : Mode::ExternalInput;
    EQS_LOG("close reason=%s\n", reason != nullptr ? reason : "?");
}

// Початок переходу: мʼют ПЕРШИМ (цифровий радіо з очікуванням згасання, потім чип). Розмʼют — у tick()
// після kUnmuteDelayMs і прогріву підсилювача. Якщо перехід уже йде — просто перезапускає таймер.
void startTransition() {
    s_phase = Phase::Settle;
    s_phaseStartMs = millis();
    applyHardwareMute(true);
}

// ---------------------------------------------------------------------------
// [Prompt 47c] Маршрутизація входу: радіо або прохід зовнішніх входів
// ---------------------------------------------------------------------------
// [Prompt 48a] Реле-селектор для s_input: 1 -> TV Box, 2 -> Computer. Радіо (0) реле НЕ чіпає. Викликати лише
// коли прохід цифрово замʼючений або не працює (клацання реле не має потрапити в динаміки). Момент перемикання
// запамʼятовується: розмʼют не раніше input_selector_cfg::kRelaySettleMs.
void applyRelayForInput() {
    if (s_input != 0) {
        input_selector::select(s_input);
    }
#if LINE_PATH_ENABLE
    s_lineRelayMs = millis();
#endif
}

// Запуск радіо: пресет EQ входу 0, потік (профіль входу 0 уже в s_volume / radio_volume). Реле не чіпаємо.
void radioBegin() {
    applyRadioEq();  // [Prompt 46a]
    startStream();
}

#if LINE_PATH_ENABLE
inline bool lineBusy() {
    return s_lineState == LineState::Starting || s_lineState == LineState::Switching ||
           s_lineState == LineState::Releasing;
}

const char* lineStateName(LineState s) {
    switch (s) {
        case LineState::Off:       return "Off";
        case LineState::Starting:  return "Starting";
        case LineState::Active:    return "Active";
        case LineState::Switching: return "Switching";
        case LineState::Releasing: return "Releasing";
        case LineState::Failed:    return "Failed";
    }
    return "?";
}

void lineSetState(LineState st) {
    if (st == s_lineState) {
        return;
    }
    APP_LOG("line: %s -> %s\n", lineStateName(s_lineState), lineStateName(st));
    s_lineState = st;
    if (st == LineState::Active) {
        HEAP_DIAG("line_running");  // [P15a]
    }
    syncLineMute();  // мʼют проходу залежить від стану
}

// Є що звільняти: ресурси існують або модуль ще не в Off.
bool lineResourcesPresent() {
    return LinePath::resourcesUp() || LinePath::state() != LinePathState::Off;
}

// Пресет EQ входу idx (Settings::profiles) -> екземпляр EQ проходу.
void lineApplyEq(uint8_t idx) {
    if (!inputs_cfg::usesLinePath(idx) || !LinePath::isReady()) {  // [P6] радіо (0) — не прохід; Плеєр (3) іде через прохід
        return;
    }
    const Settings st = SettingsStore::snapshot();
    LinePath::setEqAllDb(st.profiles[idx].eqGainsDb);
}

// Гучність + EQ поточного зовнішнього входу -> прохід.
void lineApplyParams() {
    lineApplyVolume();
    lineApplyBalance();  // [Prompt 48b]
    lineApplyEq(s_input);
}

// Реле входу + гучність + EQ. Викликати лише коли прохід цифрово замʼючений або не працює.
void lineApplyChipAndParams() {
    applyRelayForInput();
    lineApplyParams();
    s_lineApplied = true;
}

void lineBeginRelease() {
    s_lineRelStep = 0;
    s_lineRelCalled = false;
    s_lineT0 = millis();
    lineSetState(LineState::Releasing);
}

// Свіжий старт проходу (стан Off / Failed). Чип і параметри надсилаються перед requestStart().
void lineBegin() {
    s_lineAfter = LineAfter::Auto;
    s_lineRetryUsed = false;
    s_lineApplied = false;
    s_lineStep = LineStartStep::WaitIdle;
    s_lineT0 = millis();
    lineSetState(LineState::Starting);
}

// Вхід<->вхід без перезапуску проходу (повторний виклик під час Switching перезапускає цикл).
void lineSwitch() {
    s_lineSwitchStep = 0;
    s_lineT0 = millis();
    lineSetState(LineState::Switching);
}

// Невдача старту / втрата проходу: звільнити ресурси, один автоповтор, далі Failed.
void lineFail(const char* why) {
    APP_LOG("line: FAILED (%s) err=%s state=%s\n", why, LinePath::errorName(LinePath::lastError()),
            LinePath::stateName(LinePath::state()));
    s_lineAfter = s_lineRetryUsed ? LineAfter::Fail : LineAfter::Retry;
    s_lineRetryUsed = true;
    lineBeginRelease();
}

// Зовнішній запит звільнення (standby / перезапуск / OTA): без радіо й без автоповторів.
void lineRelease() {
    s_lineAfter = LineAfter::Auto;
    s_lineRetryUsed = false;
    switch (s_lineState) {
        case LineState::Starting:
        case LineState::Active:
        case LineState::Switching:
            lineBeginRelease();
            break;
        case LineState::Failed:
            lineSetState(LineState::Off);
            break;
        default:
            break;  // Off / Releasing
    }
}

// Ресурси звільнено (або вийшов час): вирішуємо, що далі, за ПОТОЧНИМ станом пристрою.
void lineReleaseDone(uint32_t now) {
    HEAP_DIAG("line_released");  // [P15a] returnToRadio() виконано, ресурси проходу звільнено
    const LineAfter after = s_lineAfter;
    s_lineAfter = LineAfter::Auto;
    lineSetState(LineState::Off);
    if (logicallyStandby() || s_mode == Mode::OtaUpdate || restarting()) {
        return;  // тиша; новий старт — при виході зі standby / невдачі OTA
    }
    if (inputs_cfg::usesLinePath(s_input)) {  // [P6] входи 1..3 (Computer / Aux / Плеєр) — прохід
        if (after == LineAfter::Fail) {
            lineSetState(LineState::Failed);
            APP_LOG("line: giving up, silent until the input is selected again\n");
            return;
        }
        s_lineApplied = false;
        if (after == LineAfter::Retry) {
            s_lineStep = LineStartStep::WaitRetry;
            s_lineT0 = now + cfg::kLineRetryDelayMs;
            APP_LOG("line: retry in %u ms\n", static_cast<unsigned>(cfg::kLineRetryDelayMs));
        } else {
            s_lineStep = LineStartStep::WaitIdle;
            s_lineT0 = now;
        }
        lineSetState(LineState::Starting);
        return;
    }
    if (s_input != 0) {
        return;  // [P6] недосяжно для 1..3 (їх веде гілка вище); захист від недійсного s_input: радіо не стартуємо
    }
    // Вхід — радіо: RAM проходу вже звільнена, стартуємо потік. Settle перезапускаємо: радіо до розмʼюту в мʼюті.
    startTransition();
    radioBegin();
    publishStationName();
}

void lineServiceStarting(uint32_t now) {
    if (s_lineStep == LineStartStep::WaitRetry) {
        if (reached(now, s_lineT0)) {
            s_lineStep = LineStartStep::WaitIdle;
            s_lineT0 = now;
            s_lineApplied = false;
        }
        return;
    }
    if (s_lineStep == LineStartStep::WaitIdle) {
        const bool ready = LinePath::isReady();
        if (ready && AudioPlayer::state() == PlayerState::Idle) {
            if (!s_lineApplied) {
                lineApplyChipAndParams();  // прохід ще не працює: міняти чип безпечно
            }
            if (LinePath::requestStart()) {
                s_lineStep = LineStartStep::WaitRunning;
                s_lineT0 = now;
                APP_LOG("line: start requested (input %u)\n", static_cast<unsigned>(s_input));
                return;
            }
            if (LinePath::lastError() == LinePathError::AllocFailed) {
                lineFail("alloc failed");
                return;
            }
        }
        if (static_cast<uint32_t>(now - s_lineT0) >= cfg::kLineIdleWaitMs) {
            lineFail(ready ? "player not idle or start refused" : "line path not ready");
        }
        return;
    }
    // WaitRunning
    const uint32_t elapsed = now - s_lineT0;
    const LinePathState st = LinePath::state();
    if (st == LinePathState::Running && reached(now, s_lineRelayMs + input_selector_cfg::kRelaySettleMs)) {
        s_lineRetryUsed = false;  // успішний старт повертає право на автоповтор
        lineSetState(LineState::Active);  // syncLineMute() розмʼютить, якщо Settle / мʼют користувача не заважають
        return;
    }
    if (st == LinePathState::Off && LinePath::lastError() != LinePathError::None &&
        elapsed >= cfg::kLineErrCheckDelayMs) {
        lineFail("start aborted");
        return;
    }
    if (elapsed >= cfg::kLineStartTimeoutMs) {
        lineFail("start timeout");
    }
}

void lineServiceSwitching(uint32_t now) {
    if (!LinePath::resourcesUp() || LinePath::state() == LinePathState::Off) {
        lineFail("lost while switching");
        return;
    }
    if (s_lineSwitchStep == 0) {
        if (reached(now, s_lineT0 + cfg::kExtMuteSettleMs)) {
            lineApplyChipAndParams();  // прохід цифрово замʼючений (state != Active)
            s_lineSwitchStep = 1;
        }
        return;
    }
    if (reached(now, s_lineRelayMs + input_selector_cfg::kRelaySettleMs)) {
        lineSetState(LineState::Active);
    }
}

void lineServiceReleasing(uint32_t now) {
    if (s_lineRelStep == 0) {
        const bool present = lineResourcesPresent();
        if (present && static_cast<uint32_t>(now - s_lineT0) < cfg::kExtMuteSettleMs) {
            return;  // чекаємо, поки цифровий мʼют дозгасне
        }
        s_lineRelStep = 1;
        s_lineT0 = now;
        if (present) {
            s_lineRelCalled = LinePath::returnToRadio();
            APP_LOG("line: returnToRadio %s\n", s_lineRelCalled ? "requested" : "refused (will retry)");
        }
    }
    if (!lineResourcesPresent()) {
        lineReleaseDone(now);
        return;
    }
    if (!s_lineRelCalled) {
        s_lineRelCalled = LinePath::returnToRadio();
    }
    if (static_cast<uint32_t>(now - s_lineT0) >= cfg::kLineReleaseTimeoutMs) {
        APP_LOG("line: release timeout (resources=%d state=%s), continuing\n",
                LinePath::resourcesUp() ? 1 : 0, LinePath::stateName(LinePath::state()));
        lineReleaseDone(now);
    }
}

// Щотакту з tickLocked().
void lineService(uint32_t now) {
    switch (s_lineState) {
        case LineState::Starting:
            lineServiceStarting(now);
            break;
        case LineState::Active:
            if (!LinePath::resourcesUp() || LinePath::state() == LinePathState::Off) {
                lineFail("lost while active");  // напр. хтось викликав lp.radio повз контролер
            }
            break;
        case LineState::Switching:
            lineServiceSwitching(now);
            break;
        case LineState::Releasing:
            lineServiceReleasing(now);
            break;
        default:
            break;  // Off / Failed
    }
}

// Спрямувати звук на s_input (s_input / профіль уже встановлено; пристрій «увімкнений»).
void routeInput() {
    if (s_input == 0) {
        switch (s_lineState) {
            case LineState::Off:
            case LineState::Failed:
                lineSetState(LineState::Off);
                radioBegin();
                break;
            case LineState::Releasing:
                s_lineAfter = LineAfter::Auto;  // радіо стартує, коли ресурси звільнено
                break;
            default:
                s_lineAfter = LineAfter::Auto;
                lineBeginRelease();  // мʼют -> returnToRadio() -> радіо
                break;
        }
        return;
    }
    // [P6] Зовнішні входи 1..3 (Computer / Aux / Плеєр) — один шлях через прохід (реле: input_selector::select()).
    switch (s_lineState) {
        case LineState::Off:
        case LineState::Failed:
            lineBegin();
            break;
        case LineState::Releasing:
            s_lineAfter = LineAfter::Auto;  // після звільнення — свіжий старт на новому вході
            s_lineRetryUsed = false;
            break;
        case LineState::Starting:
            if (s_lineStep == LineStartStep::WaitRunning) {
                lineApplyChipAndParams();  // ресурси створюються, прохід ще замʼючений
            } else {
                s_lineApplied = false;  // перенадіслати з новим входом перед requestStart()
            }
            break;
        case LineState::Active:
        case LineState::Switching:
            lineSwitch();
            break;
    }
}

// Вхід<->вхід не потребує Phase::Settle (аналогового чипа/підсилювача на цьому шляху немає).
inline bool lineSkipsSettle(uint8_t prev, uint8_t next) {
    return inputs_cfg::usesLinePath(prev) && inputs_cfg::usesLinePath(next);  // [D2a] було prev != 0 && next != 0
}
#else  // LINE_PATH_ENABLE == 0: зовнішні входи мовчать, радіо як у P47a
inline bool lineBusy() { return false; }
inline void lineRelease() {}
inline void lineService(uint32_t) {}
inline bool lineSkipsSettle(uint8_t, uint8_t) { return false; }
inline void routeInput() {
    if (s_input == 0) {
        radioBegin();
    } else {
        applyRelayForInput();  // реле-селектор (звуку немає: прохід вимкнено збіркою)
    }
}
#endif

// Увімкнення: режим за s_input, перехід, вхід у чіпі, запуск потоку для Radio.
// Вхід/станцію викликач уже поклав у s_input/s_station.
void powerOnTransition() {
    HEAP_DIAGF("power_on_begin %u %s", static_cast<unsigned>(s_input),
               (s_input < defaults::kInputCount) ? defaults::kInputNames[s_input] : "?");  // [P15a]
    s_mode = (s_input == 0) ? Mode::Radio : Mode::ExternalInput;
    s_target = AdjustTarget::Volume;  // [Prompt 31] після вмикання/виходу зі standby — гучність
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    startTransition();
    ampRequestOn();  // [Prompt 23c]: після мʼюту; прогрів іде паралельно з налаштуванням чипа
    // [Prompt 21b/46a] Усе ще під мʼютом: профіль входу -> робоча гучність, вхід у чіп, потім нейтральні
    // гучність/тембр/баланс/gain/loudness. Цифрову гучність піднімає DSP після розмʼюту в tick().
    loadActiveFromProfile(s_input);
    routeInput();  // [Prompt 47c] радіо: чип + EQ + потік; зовнішній вхід: старт проходу (чип — перед requestStart())
    publishStationName();  // [Prompt 20b]
    HEAP_DIAG("power_on_done");  // [P15a]
}

// --- Дії -------------------------------------------------------------------
// --- [P2] Керування входом Player ------------------------------------------------------------------------
#if PLAYER_DEBUG
#define PLAYER_LOG(...) Serial.printf("[PLAYER] " __VA_ARGS__)
#else
#define PLAYER_LOG(...) \
    do {                \
    } while (0)
#endif

uint32_t s_playerRejectLogMs = 0;     // [P2] лог відхилених команд — не частіше kRejectLogPeriodMs
bool s_playerRejectLogged = false;

// Prev / Next / Play-Pause модулю. Не Online (Offline / Handshake / Incompatible) — команда відхиляється
// (MediaLink і сам поверне false), у лозі один рядок не частіше за pstate_cfg::kRejectLogPeriodMs.
void playerCommand(player_logic::Cmd c) {
    if (c == player_logic::Cmd::None) {
        return;
    }
    const char* name = "?";
    switch (c) {
        case player_logic::Cmd::Prev:            name = "prev"; break;
        case player_logic::Cmd::Next:            name = "next"; break;
        case player_logic::Cmd::TogglePlayPause: name = "toggle"; break;
        default: return;
    }
    const LinkState link = MediaLink::linkState();
    if (link != LinkState::Online) {
        if (player_logic::allowLog(millis(), s_playerRejectLogMs, pstate_cfg::kRejectLogPeriodMs,
                                   s_playerRejectLogged)) {
            PLAYER_LOG("%s ignored: link %s\n", name, linkStateName(link));
        }
        return;
    }
    bool ok = false;
    switch (c) {
        case player_logic::Cmd::Prev:            ok = MediaLink::prev(); break;
        case player_logic::Cmd::Next:            ok = MediaLink::next(); break;
        case player_logic::Cmd::TogglePlayPause: ok = MediaLink::togglePlayPause(); break;
        default: break;
    }
    PLAYER_LOG("%s %s\n", name, ok ? "sent" : "not queued");
}

MediaState* mediaStateBuf();  // [P2] визначено нижче (блок стану Player)

// Вихід з Player на інший вхід / у standby: pause модулю (лише з Player, лише Online і лише коли модуль грає:
// у Idle / Pause / Stop команда PAUSE дала б ERR bad_state).
void playerPauseOnLeave(uint8_t fromInput, uint8_t toInput) {
    const bool online = MediaLink::linkState() == LinkState::Online;
    if (!player_logic::shouldPauseOnLeave(fromInput, toInput, online, inputs_cfg::kPlayer,
                                          pstate_cfg::kPauseOnLeave)) {
        return;
    }
    MediaState* ms = mediaStateBuf();
    if (ms != nullptr && MediaLink::getState(*ms) &&
        (ms->play == media_proto::PlayState::Idle || ms->play == media_proto::PlayState::Pause ||
         ms->play == media_proto::PlayState::Stop)) {
        PLAYER_LOG("pause on leave skipped (play=%s)\n", media_proto::playStateName(ms->play));
        return;
    }
    const bool ok = MediaLink::pause();
    PLAYER_LOG("pause on leave (%s)\n", ok ? "sent" : "not queued");
}

// --- [P2] Стан Player в AppState + цикл джерел ------------------------------------------------------------
MediaState* s_mediaBuf = nullptr;   // копія дзеркала модуля (~600 Б): у PSRAM, не у стеку й не у внутрішній RAM
bool s_mediaBufTried = false;
uint32_t s_pubRev = 0;              // MediaState::rev останньої публікації повного стану
bool s_pubFull = false;             // в AppState зараз повний стан Player (а не лише link)
bool s_pubLinkValid = false;
LinkState s_pubLink = LinkState::Offline;
uint32_t s_pubSig = 0;              // підпис для логу «лише при зміні»

MediaState* mediaStateBuf() {
    if (s_mediaBuf == nullptr && !s_mediaBufTried) {
        s_mediaBufTried = true;
        void* m = ps_malloc(sizeof(MediaState));
        if (m != nullptr) {
            memset(m, 0, sizeof(MediaState));
            s_mediaBuf = static_cast<MediaState*>(m);
        } else {
            PLAYER_LOG("no PSRAM for media state mirror\n");
        }
    }
    return s_mediaBuf;
}

void applyPlayerFull(AppStateData& s, void* c) {
    player_bridge::fillPlayerInfo(s.player, *static_cast<const MediaState*>(c));
}

void applyPlayerLinkOnly(AppStateData& s, void* c) {
    const LinkState l = *static_cast<const LinkState*>(c);
    memset(&s.player, 0, sizeof(s.player));
    s.player.link = l;
}

// [P5a] Налаштування плеєра: запис NVS `mp` (з задачі AppController, внутрішній стек) і ОДНА пауза після того, як лінк
// модуля став Online, якщо активний вхід не Player (або standby) і модуль грає. Логіка — player_settings::gateStep (тести на ПК).
player_settings::PauseGate s_pauseGate = {0, false, 0};

void playerSettingsTick() {
    const uint32_t now = millis();
    PlayerSettings::flushIfDue(now);
    const uint32_t epoch = PlayerSettings::onlineEpoch();
    const bool online = MediaLink::linkState() == LinkState::Online;
#if PLAYER_DEBUG
    static uint32_t s_loggedEpoch = 0;  // лише діагностика [PSET]
    if (epoch != s_loggedEpoch) {
        s_loggedEpoch = epoch;
        Serial.printf("[PSET] link up #%lu: initial skip=0x%02X (0xFF = nothing to send)\n", static_cast<unsigned long>(epoch),
                      static_cast<unsigned>(PlayerSettings::lastInitialSkip()));
    }
#endif
    if (!player_settings::gateWantsState(s_pauseGate, epoch, online)) {
        return;
    }
    media_proto::PlayState play = media_proto::PlayState::Idle;
    MediaState* ms = mediaStateBuf();
    if (ms != nullptr && MediaLink::getState(*ms)) {
        play = ms->play;
    }
    const bool onPlayer = (s_input == inputs_cfg::kPlayer) && !logicallyStandby();
    if (player_settings::gateStep(s_pauseGate, now, epoch, online, onPlayer, play, player_settings_cfg::kPauseWaitMs)) {
        const bool ok = MediaLink::pause();
        PLAYER_LOG("pause after link up (%s)\n", ok ? "sent" : "not queued");
    }
}

// [P13a] Сон / пробудження media-модуля: SRC,off поза Player і в standby, SRC,<останнє> при вході на Player.
// Рішення — core/module_sleep_logic (тести на ПК); тут лише знімок стану й виклик.
void moduleSleepTick() {
#if FEATURE_MODULE_SLEEP
    MediaState* ms = mediaStateBuf();
    if (ms == nullptr) {
        return;
    }
    const bool have = MediaLink::getState(*ms);
    const bool standby = logicallyStandby();
    const bool onPlayer = (s_input == inputs_cfg::kPlayer) && !standby;
    const bool online = have && MediaLink::linkState() == LinkState::Online;
    ModuleSleep::tick(millis(), online, onPlayer, standby, PlayerSettings::get().autostart != 0, *ms);
#endif
}

// Міст MediaLink -> AppStateData::player. На вході Player — повний стан, коли змінилось дзеркало (rev);
// на інших входах — лише link (і одноразове очищення решти після виходу з Player). Викликати під s_lock.
void syncPlayerState(bool force) {
    playerSettingsTick();  // [P5a]
    moduleSleepTick();     // [P13a]
    const bool onPlayer = (s_input == inputs_cfg::kPlayer) && !logicallyStandby();
    if (!onPlayer) {
        LinkState link = MediaLink::linkState();
        if (s_pubFull || !s_pubLinkValid || link != s_pubLink) {
            AppState::modify(applyPlayerLinkOnly, &link);
            s_pubFull = false;
            s_pubLink = link;
            s_pubLinkValid = true;
        }
        return;
    }
    MediaState* ms = mediaStateBuf();
    if (ms == nullptr || !MediaLink::getState(*ms)) {
        return;
    }
    if (!force && s_pubFull && ms->rev == s_pubRev) {
        return;
    }
    AppState::modify(applyPlayerFull, ms);
    s_pubFull = true;
    s_pubRev = ms->rev;
    s_pubLink = ms->link;
    s_pubLinkValid = true;
#if PLAYER_DEBUG
    PlayerInfo info;  // лише для підпису / логу (268 Б у стеку AppController на мить)
    player_bridge::fillPlayerInfo(info, *ms);
    const uint32_t sig = player_bridge::infoSignature(info);
    if (sig != s_pubSig) {
        s_pubSig = sig;
        PLAYER_LOG("link=%s src=%s play=%s track=%u/%u bt=%s title=\"%s\" err=%s(%lu)\n", linkStateName(info.link),
                   media_proto::sourceName(info.source), media_proto::playStateName(info.play),
                   static_cast<unsigned>(info.trackNo), static_cast<unsigned>(info.trackTotal),
                   media_proto::btStatusName(info.bt), info.title, info.errCode,
                   static_cast<unsigned long>(info.errCount));
    }
#endif
}

// [P17a] Довге DOWN на Player (до P17a — довге OK): джерело SD -> USB -> BT -> SD (з none — SD). Недоступні джерела не пропускаємо:
// відповідь ERR модуля потрапляє в стан.
void playerCycleSource() {
    const LinkState link = MediaLink::linkState();
    if (link != LinkState::Online) {
        if (player_logic::allowLog(millis(), s_playerRejectLogMs, pstate_cfg::kRejectLogPeriodMs,
                                   s_playerRejectLogged)) {
            PLAYER_LOG("source cycle ignored: link %s\n", linkStateName(link));
        }
        return;
    }
    player_logic::SrcId cur = player_logic::SrcId::Off;
    MediaState* ms = mediaStateBuf();
    if (ms != nullptr && MediaLink::getState(*ms)) {
        cur = player_bridge::srcFromProto(ms->source);
    }
    const player_logic::SrcId next = player_logic::nextSource(cur);
    const media_proto::Source target = player_bridge::srcToProto(next);
    const bool ok = MediaLink::selectSource(target);
    PLAYER_LOG("source %s -> %s (%s)\n", media_proto::sourceName(player_bridge::srcToProto(cur)),
               media_proto::sourceName(target), ok ? "sent" : "not queued");
}

// --- [P17b] Список файлів Player (Mode::Menu + MenuContext::PlayerFileList) -----------------------------------
// Плоский список «усі файли» з кешу media_list (його наповнює задача media_link за подією LISTID; веб лише читає той
// самий кеш, окремого «запуску завантаження» немає — тож екран показує «Завантаження...», доки кеш не ready). Дані
// читаються лише через MediaLink::listRead (короткий мʼютекс). Логіка курсора / закриття / repeat — core/file_list_view.
// Екран малює ui/screens з AppState (menuSelection) і напряму з кешу. Режим «за папками», «..», SCOPE — P17c.
inline bool fileListOpen() {
    return s_mode == Mode::Menu && s_menuCtx == MenuContext::PlayerFileList;
}

struct FlSnap {
    bool ready;
    uint16_t id;
    uint16_t count;  // лише коли ready (поки кеш наповнюється, 0)
};

void flSnapFn(const media_list::MediaListCache& c, void* ctx) {
    FlSnap* sn = static_cast<FlSnap*>(ctx);
    sn->ready = c.ready();
    sn->id = c.id();
    sn->count = c.ready() ? c.trackCount() : static_cast<uint16_t>(0);
}

// Знімок кешу (id / ready / кількість). Мʼютекс лінка зайнятий довше kReadLockMs -> «ще немає» (наступний тік повторить).
FlSnap flSnap() {
    FlSnap sn = {false, 0, 0};
    if (!MediaLink::listRead(flSnapFn, &sn)) {
        sn = {false, 0, 0};
    }
    return sn;
}

bool flApplyMode(bool folders, const FlSnap& sn);  // [P17c3] визначено нижче (після flDirFn)

void closeFileList(const char* reason) {
    if (!fileListOpen()) {
        return;
    }
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    s_flFolders = false;  // [P17c2]
    s_mode = (s_input == 0) ? Mode::Radio : Mode::ExternalInput;  // список відкривається лише на Player (s_input != 0)
    PLAYER_LOG("list close (%s)\n", reason);
    (void)reason;  // PLAYER_DEBUG = 0: лог вимкнено
}

// Довге OK на Player (P17a: подія «відкрити список»; P17b: екран). Лише на вході Player, коли пристрій працює.
// Лінк не Online — список відкривається з написом «Немає зв'язку»; Online, але джерело не SD / USB (BT, off) — не відкриваємо.
void requestPlayerList() {
    if (s_mode != Mode::ExternalInput || s_input != inputs_cfg::kPlayer || restarting()) {
        return;
    }
    const bool online = MediaLink::linkState() == LinkState::Online;
    media_proto::Source src = media_proto::Source::Off;
    MediaState* ms = mediaStateBuf();
    const bool have = online && ms != nullptr && MediaLink::getState(*ms);
    if (have) {
        src = ms->source;
        if (src != media_proto::Source::Sd && src != media_proto::Source::Usb) {
            PLAYER_LOG("list not opened: source %s has no files\n", media_proto::sourceName(src));
            return;
        }
    }
    const FlSnap sn = flSnap();
    s_flBaseId = sn.id;
    s_flSource = src;
    s_flLinkSeen = have;
    s_menuSel = 0;
    s_flCursorPending = true;
    s_flFolders = false;  // [P17c3] режим екрана далі = scope модуля (нижче, а якщо кеш не готовий — fileListService)
    s_flContentId = 0;
    s_flNav.reset();
    if (sn.ready) {
        s_menuSel = file_list_view::initialSelection(MediaLink::currentListIndex(), sn.count);  // курсор на поточному треку
        s_flCursorPending = false;
        // [P17c3] Початковий режим = scope модуля (SCOPE 1 -> «за папками» в папці поточного треку). Не вдалося
        // (мʼютекс зайнятий) -> fileListService повторить, коли s_flCursorPending = true.
        if (have && sn.count > 0 &&
            folder_view::modeForScope(ms->scopeKnown, ms->scopeFolder) == folder_view::ListMode::Folders &&
            !flApplyMode(true, sn)) {
            s_flCursorPending = true;
        }
    }
    s_menuCtx = MenuContext::PlayerFileList;
    s_mode = Mode::Menu;
    s_listLastActionMs = millis();
    PLAYER_LOG("list open sel=%u count=%u id=%u ready=%d link=%d\n", static_cast<unsigned>(s_menuSel),
               static_cast<unsigned>(sn.count), static_cast<unsigned>(sn.id), sn.ready ? 1 : 0, online ? 1 : 0);
}

void flMove(int d) {
    const FlSnap sn = flSnap();
    if (!sn.ready || sn.count == 0) {
        return;
    }
    uint16_t count = sn.count;
    if (s_flFolders) {  // [P17c2] рух по рядках поточної папки
        if (sn.id != s_flContentId) return;   // список змінився: закриє fileListService()
        count = folder_view::selectableRows(s_flContent, s_flNav.atRoot());
    }
    s_menuSel = file_list_view::moveSelection(s_menuSel, count, d);
}

// --- [P17c2] Режим «за папками» ---
enum class FlDirOp : uint8_t { Open, Click };
struct FlDirCtx {
    FlDirOp op;
    int32_t track;     // Open: поточний трек (< 0 — невідомо)
    bool done;         // Open: режим можна вмикати
    bool stale;        // Click: кеш уже не той, з якого побудовано вміст
    bool play;         // Click: вибрано файл
    uint16_t index;    // Click: 0-базний трек
};

// Під мʼютексом кешу: всередині жодних викликів MediaLink.
void flDirFn(const media_list::MediaListCache& c, void* ctx) {
    FlDirCtx* d = static_cast<FlDirCtx*>(ctx);
    if (!c.ready()) return;
    const folder_nav::Tree t = folder_nav::makeTree(c);
    if (d->op == FlDirOp::Open) {
        uint16_t cursor = 0;
        const uint16_t track = (d->track >= 0 && d->track < c.trackCount()) ? static_cast<uint16_t>(d->track)
                                                                            : folder_nav::kNone;
        folder_nav::openAtTrack(t, track, s_flNav, cursor);   // не знайдено -> корінь, курсор 0
        if (!folder_nav::buildContent(t, s_flNav.current(), s_flContent)) return;
        s_flContentId = c.id();
        s_menuSel = folder_view::clampCursor(s_flContent, s_flNav.atRoot(), cursor);
        d->done = true;
        return;
    }
    if (c.id() != s_flContentId) {
        d->stale = true;
        return;
    }
    if (!s_flNav.revalidate(t)) {   // захист: дерево не відповідає стеку -> корінь
        folder_nav::buildContent(t, folder_nav::kRoot, s_flContent);
        s_menuSel = 0;
        return;
    }
    folder_nav::Row row;
    if (!folder_nav::rowAt(s_flContent, s_flNav.atRoot(), s_menuSel, row)) return;
    switch (row.kind) {
        case folder_nav::RowKind::File:
            d->play = true;
            d->index = row.index;
            break;
        case folder_nav::RowKind::Folder:
            if (s_flNav.enter(row.index, s_menuSel)) {
                folder_nav::buildContent(t, s_flNav.current(), s_flContent);
                s_menuSel = folder_view::enterCursor(s_flContent, s_flNav.atRoot());
            }
            break;
        case folder_nav::RowKind::Up: {
            const folder_nav::UpResult up = s_flNav.up();
            if (up.ok) {
                folder_nav::buildContent(t, s_flNav.current(), s_flContent);
                s_menuSel = folder_view::upCursor(s_flContent, s_flNav.atRoot(), up);
            }
            break;
        }
        default:
            break;
    }
}

// [P17c3] Перемикає ЕКРАН в режим folders (true = «за папками», false = «усі файли»). Політика курсора (як P17c2):
// «за папками» — папка поточного треку з курсором на ньому (openAtTrack; не знайдено -> корінь, курсор 0);
// «усі файли» — курсор на поточному треку. false — не вдалося (кеш не готовий, порожній, мʼютекс зайнятий):
// стан не змінено, fileListService повторить на наступному тіку.
bool flApplyMode(bool folders, const FlSnap& sn) {
    if (!sn.ready || sn.count == 0) {
        return false;
    }
    const int32_t cur = MediaLink::currentListIndex();
    if (folders) {
        FlDirCtx d = {FlDirOp::Open, cur, false, false, false, 0};
        if (!MediaLink::listRead(flDirFn, &d) || !d.done) {
            return false;
        }
        s_flFolders = true;
    } else {
        s_flFolders = false;
        s_menuSel = file_list_view::initialSelection(cur, sn.count);
    }
    s_flCursorPending = false;
    PLAYER_LOG("list view %s sel=%u\n", s_flFolders ? "folders" : "all", static_cast<unsigned>(s_menuSel));
    return true;
}

// [P17c3] RIGHT: НЕ перемикає екран сам, а шле SCOPE (як веб: «усі файли» = 0, «за папками» = 1) — протилежне поточному
// scope модуля. Екран перемкне fileListService, коли модуль підтвердить подією SCOPE (дзеркало). Лінк не Online або
// команду не прийнято — нічого не змінюється (екран при offline і так показує «Немає зв'язку»).
void flRequestScope() {
    if (MediaLink::linkState() != LinkState::Online) {
        PLAYER_LOG("list scope ignored: link not online\n");
        return;
    }
    MediaState* ms = mediaStateBuf();
    if (ms == nullptr || !MediaLink::getState(*ms)) {
        return;
    }
    const bool folderOnly = folder_view::nextScopeFolder(ms->scopeKnown, ms->scopeFolder);
    const bool ok = MediaLink::setScopeFolder(folderOnly);
    PLAYER_LOG("list scope %s (%s)\n", folderOnly ? "folder" : "all", ok ? "sent" : "not queued");
    (void)ok;
}

// [P17c3] BACK / MENU у «за папками» на глибині > 0: на рівень вгору, як «..» (курсор на папці, з якої вийшли).
struct FlBackCtx {
    bool stale;      // кеш уже не той, з якого побудовано вміст
    bool closeList;  // вже в корені / кеш не готовий: закрити список
};

// Під мʼютексом кешу: всередині жодних викликів MediaLink.
void flBackFn(const media_list::MediaListCache& c, void* ctx) {
    FlBackCtx* d = static_cast<FlBackCtx*>(ctx);
    if (!c.ready()) {
        d->closeList = true;
        return;
    }
    if (c.id() != s_flContentId) {
        d->stale = true;
        return;
    }
    const folder_nav::Tree t = folder_nav::makeTree(c);
    if (!s_flNav.revalidate(t)) {   // захист: дерево не відповідає стеку -> корінь
        folder_nav::buildContent(t, folder_nav::kRoot, s_flContent);
        s_menuSel = 0;
        return;
    }
    const folder_nav::UpResult up = s_flNav.up();
    if (!up.ok) {
        d->closeList = true;
        return;
    }
    folder_nav::buildContent(t, s_flNav.current(), s_flContent);
    s_menuSel = folder_view::upCursor(s_flContent, s_flNav.atRoot(), up);
}

void flBack() {
    if (folder_view::backAction(s_flFolders, s_flNav.atRoot()) == folder_view::BackAction::Close) {
        closeFileList("back");
        return;
    }
    FlBackCtx d = {false, false};
    if (!MediaLink::listRead(flBackFn, &d)) {
        return;   // мʼютекс зайнятий: користувач повторить
    }
    if (d.stale) {
        closeFileList("stale_list");
    } else if (d.closeList) {
        closeFileList("back");
    }
}

// Клік енкодера: відтворити вибраний файл (PLAYFILE, як у веб-API; id кешу передаємо завжди). Успіх / недійсний список -> закрити.
// [P17c2] У режимі «за папками» клік по папці / «..» лише змінює папку.
void flSelect() {
    const FlSnap sn = flSnap();
    if (!sn.ready || sn.count == 0) {
        PLAYER_LOG("list select ignored: list not ready\n");
        return;
    }
    uint16_t idx = file_list_view::clampSelection(s_menuSel, sn.count);
    uint16_t id = sn.id;
    if (s_flFolders) {
        FlDirCtx d = {FlDirOp::Click, -1, false, false, false, 0};
        if (!MediaLink::listRead(flDirFn, &d)) {
            return;   // мʼютекс зайнятий: користувач повторить клік
        }
        if (d.stale) {
            closeFileList("stale_list");
            return;
        }
        if (!d.play) {
            return;
        }
        idx = d.index;
        id = s_flContentId;
    }
    const media_list::PlayFileResult r = MediaLink::playFile(idx, id, true);
    PLAYER_LOG("list play %u: %s\n", static_cast<unsigned>(idx), file_list_view::playResultName(r));
    if (file_list_view::onPlayResult(r) == file_list_view::PlayAction::Close) {
        closeFileList(r == media_list::PlayFileResult::Ok ? "select" : file_list_view::playResultName(r));
    }
}

// Коротке OK у списку: shuffle вкл / викл; LEFT: repeat по колу off -> all -> one. Поточне значення — з дзеркала модуля
// (іконка в шапці й веб оновлюються, коли модуль підтвердить).
bool flMirror(bool& shuffle, uint8_t& repeat) {
    MediaState* ms = mediaStateBuf();
    if (ms == nullptr || !MediaLink::getState(*ms)) {
        return false;
    }
    shuffle = ms->shuffle;
    repeat = ms->repeat;
    return true;
}

void flToggleShuffle() {
    bool shuffle = false;
    uint8_t repeat = 0;
    if (!flMirror(shuffle, repeat)) {
        return;
    }
    const bool ok = MediaLink::setShuffle(!shuffle);
    PLAYER_LOG("list shuffle %s (%s)\n", shuffle ? "off" : "on", ok ? "sent" : "not queued");
    (void)ok;
}

void flCycleRepeat() {
    bool shuffle = false;
    uint8_t repeat = 0;
    if (!flMirror(shuffle, repeat)) {
        return;
    }
    const uint8_t next = file_list_view::nextRepeat(repeat);
    const bool ok = MediaLink::setRepeat(next);
    (void)ok;
    PLAYER_LOG("list repeat %u -> %u (%s)\n", static_cast<unsigned>(repeat), static_cast<unsigned>(next),
               ok ? "sent" : "not queued");
}

// Події у списку файлів. Таймер автозакриття скидає handleLocked() на КОЖНУ подію (включно з VOL_* / MUTE, які він
// обробляє ДО цієї функції). Обертання енкодера сюди доходить (handleLocked його не перехоплює) і рухає курсор;
// клік / утримання енкодера, MUTE, VOL_* — у handleLocked. UP / DOWN дублюють обертання (повтор утримання DOWN
// теж гортає; довге й «пізнє відпускання» DOWN відкинув handleLocked), RIGHT ігнорується (P17c: «файли» <-> «папки»).
void handleFileListEvent(const Event& e) {
    const int step = (e.delta > 0) ? e.delta : 1;
    switch (e.action) {
        case Action::UP:      flMove(-1); break;
        case Action::DOWN:    flMove(+1); break;
        case Action::ENC_CCW: flMove(-step); break;
        case Action::ENC_CW:  flMove(+step); break;
        case Action::OK:
            if (e.longPress) {
                closeFileList("long");
            } else if (!e.repeat) {
                flToggleShuffle();
            }
            break;
        case Action::LEFT:
            if (!e.longPress && !e.repeat) flCycleRepeat();
            break;
        case Action::RIGHT:   // [P17c3] шле SCOPE; екран перемикається за scope модуля (fileListService)
            if (!e.longPress && !e.repeat) flRequestScope();
            break;
        case Action::BACK:
        case Action::MENU:    // [P17c3] у папці вгору, у корені й у «усіх файлах» — закрити
            if (!e.longPress && !e.repeat) flBack();
            break;
        default:
            break;  // решта — ігноруються
    }
}

// Щотакту, поки список відкритий: курсор на поточний трек після завантаження; закриття за лінком, джерелом, носієм,
// LISTID, таймаутом (предикат — file_list_view::closeReason). Викликати під s_lock.
void fileListService(uint32_t now) {
    if (!fileListOpen()) {
        return;
    }
    const bool online = MediaLink::linkState() == LinkState::Online;
    MediaState* ms = mediaStateBuf();
    const bool have = online && ms != nullptr && MediaLink::getState(*ms);
    if (have && !s_flLinkSeen) {  // лінк став Online вже після відкриття: фіксуємо джерело
        s_flLinkSeen = true;
        s_flSource = ms->source;
    }
    const FlSnap sn = flSnap();
    s_flBaseId = file_list_view::trackedListId(s_flBaseId, sn.id);
    // [P17c3] scope модуля — єдине джерело правди для режиму екрана (зміна з веба / з RIGHT теж узгоджується).
    // Невідомий scope = «усі файли». Без актуального дзеркала (have = false) режим НЕ міняємо.
    if (sn.ready) {
        const folder_view::ListMode want =
            have ? folder_view::modeForScope(ms->scopeKnown, ms->scopeFolder) : folder_view::ListMode::All;
        bool changed = false;
        if (s_flCursorPending) {
            s_flCursorPending = false;
            if (want == folder_view::ListMode::Folders && sn.count > 0) {
                if (flApplyMode(true, sn)) {
                    changed = true;
                } else {
                    s_flCursorPending = true;   // мʼютекс зайнятий: повторимо
                }
            } else {
                s_menuSel = file_list_view::initialSelection(MediaLink::currentListIndex(), sn.count);
            }
        } else if (have && folder_view::needsSwitch(s_flFolders, want)) {
            changed = flApplyMode(want == folder_view::ListMode::Folders, sn);
        }
        if (changed) {
            publishState();
        }
    }
    file_list_view::CloseInput in = {};
    in.onPlayer = (s_input == inputs_cfg::kPlayer);
    in.standby = logicallyStandby();
    in.otaActive = (s_mode == Mode::OtaUpdate);
    in.irLearn = (s_mode == Mode::IrLearn);
    in.wifiSetup = (s_mode == Mode::WifiSetup);
    in.linkLost = s_flLinkSeen && !online;
    in.sourceChanged = s_flLinkSeen && have && ms->source != s_flSource;
    in.mediaGone = s_flLinkSeen && have &&
                   ((ms->source == media_proto::Source::Sd && !ms->sdMounted) ||
                    (ms->source == media_proto::Source::Usb && !ms->usbPresent));
    in.listId = sn.id;
    in.baseId = s_flBaseId;
    in.timedOut = file_list_view::timedOut(now, s_listLastActionMs, file_list_cfg::kTimeoutMs);
    const file_list_view::CloseReason why = file_list_view::closeReason(in);
    if (why != file_list_view::CloseReason::None) {
        closeFileList(file_list_view::closeReasonName(why));
        publishState();
    }
}

void enterStandby() {
    ampMuteNow();  // [P12a] апаратний MUTE = 0 негайно, ДО решти кроків входу в standby
    APP_LOG("standby on\n");
    closeEq("standby");  // [Prompt 49a]
    closeFileList("standby");  // [P17b]
    playerPauseOnLeave(s_input, player_logic::kNoInput);  // [P2] standby з Player: pause модулю
    s_phase = Phase::None;
    s_target = AdjustTarget::Volume;  // [Prompt 31]
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    s_mode = Mode::Standby;
    applyHardwareMute(true);  // Standby входить у desiredMute(): [P47a] радіо згасає ДО stopStream()
    ampRequestOff();      // [Prompt 23c]: пін LOW через kAmpOffDelayMs (у tick())
    stopStream();
    lineRelease();        // [Prompt 47c]: прохід замʼючено (desiredMute()), returnToRadio() через kExtMuteSettleMs
    persist();
    SettingsStore::flush();
    s_persistNeeded = false;
}

// [Prompt 28] ЄДИНЕ місце рішення «чи доступний вхід»: індекс у межах логічних входів ([P48a]: kInputCount = 3,
// радіо + TV Box + Computer) і,
// в офлайні, не радіо (вхід 0). Усі вибори входу (кнопки, пульт, веб, вихід зі standby) йдуть
// через цю функцію.
// [Prompt 39] + дозволено маскою входів (вхід 0 завжди дозволений: біт 0 нормалізується).
bool inputEnabled(uint8_t idx) {
    return idx < defaults::kInputCount && ((s_inputMask >> idx) & 1u) != 0;
}

bool inputAvailable(uint8_t idx) {  // [P48a] = маска входів (+ офлайн: без радіо)
    return inputEnabled(idx) && !(s_offline && idx == 0);
}

// Текстова причина недоступності входу для логів (лише коли inputAvailable(idx) == false).
const char* inputUnavailableWhy(uint8_t idx) {
    if (idx >= defaults::kInputCount) return "no such input";
    if (!inputEnabled(idx)) return "disabled";
    return "offline";
}

// [Prompt 39] Чи є хоч один дозволений зовнішній вхід (1..inputCount-1) — потрібен офлайн-режиму,
// де радіо недоступне. Офлайн-стан сюди не входить (зовнішні входи від нього не залежать).
bool anyExternalInputEnabled() {
    for (uint8_t i = 1; i < defaults::kInputCount; ++i) {
        if (inputEnabled(i)) {
            return true;
        }
    }
    return false;
}

// Перший доступний вхід за порядком 0..inputCount-1 (в офлайні це перший не-радіо вхід).
uint8_t firstAvailableInput() {
    for (uint8_t i = 0; i < defaults::kInputCount; ++i) {
        if (inputAvailable(i)) {
            return i;
        }
    }
    // [Prompt 39] Недосяжно: радіо (0) дозволене завжди, а офлайн-режим не стартує без дозволеного
    // зовнішнього входу (startOfflineLocked()).
    return 0;
}

void leaveStandby() {
    captureActiveProfile();  // [Prompt 21b] профіль «старого» входу, поки s_input ще його
    const Settings st = SettingsStore::snapshot();
    s_input = (st.lastInput < defaults::kInputCount) ? st.lastInput : 0;
    if (!inputAvailable(s_input)) {  // [Prompt 28] офлайн: lastInput = радіо -> перший не-радіо вхід
        s_input = firstAvailableInput();
    }
    s_station = (st.lastStation < stationCount()) ? st.lastStation : 0;
    APP_LOG("standby off: input=%u station=%u\n", static_cast<unsigned>(s_input),
            static_cast<unsigned>(s_station));
    powerOnTransition();
}

void togglePower() {
    if (s_mode == Mode::Standby) {
        leaveStandby();
    } else {
        enterStandby();
    }
}

void toggleUserMute() {
    s_userMute = !s_userMute;
    applyHardwareMute();  // [P47a] цифровий мʼют/розмʼют радіо: плавно (20 / 100 мс)
    s_persistNeeded = true;
    APP_LOG("mute %s\n", s_userMute ? "on" : "off");
}

void changeInput(uint8_t newIdx) {
    if (newIdx == s_input) {
        return;
    }
    if (!inputAvailable(newIdx)) {  // [Prompt 28] сторожа: у офлайні радіо недоступне з будь-якого шляху
        APP_LOG("input %u unavailable (%s)\n", static_cast<unsigned>(newIdx),
                inputUnavailableWhy(newIdx));  // [Prompt 39]: + disabled
        return;
    }
    APP_LOG("input %u -> %u (%s)\n", static_cast<unsigned>(s_input),
            static_cast<unsigned>(newIdx),
            newIdx < defaults::kInputCount ? defaults::kInputNames[newIdx] : "?");
    HEAP_DIAGF("input_change_begin %u>%u %s", static_cast<unsigned>(s_input), static_cast<unsigned>(newIdx),
               newIdx < defaults::kInputCount ? defaults::kInputNames[newIdx] : "?");  // [P15a]

    closeEq("input_change");  // [Prompt 49a] зміна входу з будь-якого джерела закриває екран «EQ + баланс»
    closeFileList("input_change");  // [P17b] ... і список файлів Player
    captureActiveProfile();  // [Prompt 21b] профіль старого входу фіксуємо ДО зміни s_input
    const uint8_t prevIdx = s_input;
    playerPauseOnLeave(prevIdx, newIdx);  // [P2] вихід з Player: pause модулю
    s_input = newIdx;
    s_mode = (newIdx == 0) ? Mode::Radio : Mode::ExternalInput;
    // [Prompt 47c] Вхід<->вхід через прохід: без Phase::Settle (мʼют проходу веде автомат Switching).
    if (!lineSkipsSettle(prevIdx, newIdx)) {
        startTransition();  // мʼют (цифровий радіо + прохід + чип)
    }
    if (prevIdx == 0) {
        stopStream();  // залишаємо радіо
    }
    // [Prompt 21b/46a] Профіль нового входу -> робоча гучність (s_volume = ціль майбутнього розмʼюту).
    loadActiveFromProfile(newIdx);
    // [Prompt 47c] Далі: радіо — чип, EQ входу 0, потік (після звільнення проходу, якщо він був); зовнішній —
    // старт проходу / Switching (чип, гучність і EQ входу надсилаються, коли прохід цифрово замʼючений).
    routeInput();
    publishStationName();  // [Prompt 20b]: вхід Radio -> назва зі списку, інакше порожньо
    syncPlayerState(true);  // [P2] вхід на Player — повний стан одразу; вихід — лише link
    s_persistNeeded = true;
    HEAP_DIAGF("input_change_done %u %s", static_cast<unsigned>(newIdx),
               newIdx < defaults::kInputCount ? defaults::kInputNames[newIdx] : "?");  // [P15a]
}

void stepInput(int dir) {
    const int count = defaults::kInputCount;  // [D2a] 4 логічні входи (радіо, Computer, Aux, Плеєр); вимкнені маскою пропускаються
    // [Prompt 28] Недоступні входи (в офлайні — радіо) пропускаються. Без офлайну перший же
    // крок доступний, тож поведінка не змінилась.
    int n = s_input;
    for (int i = 0; i < count; ++i) {
        n = (n + dir + count) % count;
        if (inputAvailable(static_cast<uint8_t>(n))) {
            changeInput(static_cast<uint8_t>(n));
            return;
        }
    }
}

void selectInput(uint8_t idx) {
    if (!inputAvailable(idx)) {  // [Prompt 28] у межах чипа й, в офлайні, не радіо
        APP_LOG("input %u unavailable (%s) - ignored\n", static_cast<unsigned>(idx),
                inputUnavailableWhy(idx));  // [Prompt 39]: no such input / disabled / offline
        return;
    }
    changeInput(idx);
}

// [Prompt 28] Запуск офлайн-режиму. Лише з Mode::WifiSetup; викликати під s_lock. Порядок:
// 1) s_offline (радіо одразу стає недоступним), 2) вимкнення Wi-Fi (неблокуюче, виконує задача
// WifiManager), 3) перший не-радіо вхід через changeInput() — мʼют, профіль входу, розмʼют
// як при звичайній зміні входу (підсилювач у WifiSetup уже працює: прогріву немає).
bool startOfflineLocked() {
    if (s_offline || restarting() || s_mode != Mode::WifiSetup) {
        return false;
    }
    // [Prompt 39] Офлайн без радіо потребує хоч одного дозволеного зовнішнього входу, інакше звуку
    // не буде взагалі, а екран лишився б у WifiSetup до перезапуску.
    if (!anyExternalInputEnabled()) {
        APP_LOG("offline refused: no external input enabled\n");
        return false;
    }
    s_offline = true;
    s_playPending = false;
    APP_LOG("offline: requested in WifiSetup, Wi-Fi off\n");
    WifiManager::stop();
    // Уже на доступному не-радіо вході — лишаємось на ньому; інакше перший не-радіо вхід.
    const uint8_t first = inputAvailable(s_input) ? s_input : firstAvailableInput();
    APP_LOG("offline: start on input %u (%s)\n", static_cast<unsigned>(first),
            first < defaults::kInputCount ? defaults::kInputNames[first] : "?");
    if (first != s_input) {
        changeInput(first);
    } else {
        // Той самий не-радіо вхід: changeInput() нічого б не зробив, тож виходимо з WifiSetup
        // вручну (мʼют -> розмʼют, профіль входу вже застосований).
        s_mode = Mode::ExternalInput;
        startTransition();
    }
    return true;
}

void changeStation(uint16_t idx) {
    char nm[sizeof(Station::name)];
    stationLabel(idx, nm, sizeof(nm));
    APP_LOG("station %u -> %u (%s)\n", static_cast<unsigned>(s_station),
            static_cast<unsigned>(idx), nm);
    s_station = idx;
    startTransition();  // [P47a] радіо згасає до playUrl() нової станції
    startStream();
    publishStationName();  // [Prompt 20b]
    s_persistNeeded = true;
}

void stepStation(int dir) {
    const int count = stationCount();
    if (count < 1) {
        return;
    }
    if (count == 1) {
        // [Prompt 14] Єдина станція: якщо індекс застарів (список скоротився) —
        // переходимо на неї; якщо вже на ній — нічого не робимо.
        if (s_station != 0) {
            changeStation(0);
        }
        return;
    }
    clampStationIndex();  // [Prompt 14] крок рахуємо від дійсного індексу
    changeStation(static_cast<uint16_t>((static_cast<int>(s_station) + dir + count) % count));
}

void togglePlayPause() {
    // Idle = пауза/зупинка; будь-який інший стан (Connecting/Buffering/Playing/
    // Error/Reconnecting) вважаємо «грає» — OK зупиняє, зокрема скасовує backoff.
    // [P47a] Пауза: плавний цифровий мʼют радіо -> stop() (pauseRadio()); XSMT ЦАП керує сам плеєр.
    if (AudioPlayer::state() != PlayerState::Idle || s_playPending) {
        pauseRadio();
        APP_LOG("pause\n");
    } else {
        char nm[sizeof(Station::name)];
        stationLabel(s_station, nm, sizeof(nm));
        APP_LOG("play %s\n", nm);
        startStream();
    }
}

// Один «крок» цілі t у напрямку знака d (|d| = кількість detent-ів).
// [Prompt 46a] Регулюється лише гучність (бас/дискант/баланс/gain і цикл цілей прибрано).
// [Prompt 48b] Підтримуються гучність і баланс (±balance_cfg::kStepDb на крок; d — кількість кроків зі знаком).
// [Prompt 49a] Енкодер керує лише гучністю; Balance сюди приходить лише з IR BALANCE_UP / BALANCE_DOWN.
void adjustParam(AdjustTarget t, int d) {
    if (t == AdjustTarget::Balance) {
        setBalanceTarget(static_cast<int>(s_balance) + d * balance_cfg::kStepDb);
        return;
    }
    if (t != AdjustTarget::Volume) {
        return;
    }
    if (setVolumeTarget(static_cast<int>(s_volume) + d * cfg::kVolumeStep)) {
        s_persistNeeded = true;
        APP_LOG("volume=%d\n", static_cast<int>(s_volume));
    }
}

// --- Список станцій --------------------------------------------------------
void openStationList() {
    if (s_mode != Mode::Radio) {
        return;
    }
    if (stationCount() == 0) {
        APP_LOG("list not opened: no stations\n");
        return;
    }
    clampStationIndex();  // [Prompt 14]
    s_menuCtx = MenuContext::StationList;
    s_menuSel = s_station;
    s_mode = Mode::Menu;
    s_listLastActionMs = millis();  // [L1]
    APP_LOG("list open sel=%u\n", static_cast<unsigned>(s_menuSel));
}

void closeStationList() {
    s_menuCtx = MenuContext::None;
    s_mode = Mode::Radio;  // список відкривається лише з Radio
    APP_LOG("list close\n");
}

void moveListSelection(int d) {
    const int count = stationCount();
    if (count <= 0) {
        return;  // список спорожнів (майбутній веб-імпорт): ділити на 0 не можна
    }
    if (s_menuSel >= count) {
        s_menuSel = static_cast<uint16_t>(count - 1);  // [Prompt 14] список скоротився
    }
    int n = (static_cast<int>(s_menuSel) + d) % count;
    if (n < 0) n += count;
    s_menuSel = static_cast<uint16_t>(n);
    char nm[sizeof(Station::name)];
    stationLabel(s_menuSel, nm, sizeof(nm));
    APP_LOG("list sel=%u (%s)\n", static_cast<unsigned>(s_menuSel), nm);
}

void selectFromList() {
    const uint16_t sel = s_menuSel;
    closeStationList();
    if (sel >= stationCount()) {
        return;  // список скоротився, поки був відкритий
    }
    // Та сама станція вже грає — нічого не робимо; якщо стоїть пауза — запускаємо.
    if (sel != s_station || AudioPlayer::state() == PlayerState::Idle) {
        changeStation(sel);
    }
}

// --- Обробники подій -------------------------------------------------------
void handleMenuEvent(const Event& e) {
    if (s_menuCtx == MenuContext::PlayerFileList) {  // [P17b]
        handleFileListEvent(e);
        return;
    }
    if (s_menuCtx == MenuContext::StationList) {
        s_listLastActionMs = millis();  // [L1] будь-яка дія у списку перезапускає таймер автозакриття
    }
    const int step = (e.delta > 0) ? e.delta : 1;
    switch (e.action) {
        case Action::UP:      moveListSelection(-1); break;
        case Action::DOWN:    moveListSelection(+1); break;
        case Action::ENC_CCW: moveListSelection(-step); break;
        case Action::ENC_CW:  moveListSelection(+step); break;
        case Action::OK:
            if (!e.longPress && !e.repeat) selectFromList();
            break;
        case Action::BACK:
        case Action::MENU:
        case Action::LEFT:
            if (!e.longPress && !e.repeat) closeStationList();
            break;
        default:
            break;
    }
}

// [Prompt 49a] Події в екрані «EQ + баланс». Знак обертання енкодера береться без акселерації (delta ігнорується).
// UP / DOWN повторюються при утриманні (repeat), LEFT / RIGHT — лише одиночні. Усе, що тут не перелічено, ігнорується
// (MUTE, BALANCE_*, MENU, OK ...). INPUT_RADIO / PC / AUX / TV міняють вхід (changeInput закриває екран); POWER обробляє
// handleLocked() вище (standby закриває екран).
void handleEqEvent(const Event& e) {
    const bool plain = !e.repeat && !e.longPress;
    switch (e.action) {
        case Action::LEFT:
            if (plain) {
                eqMoveSelection(-1);
                eqTouch();
            }
            break;
        case Action::RIGHT:
            if (plain) {
                eqMoveSelection(+1);
                eqTouch();
            }
            break;
        case Action::UP:
            if (!e.longPress) {  // plain або repeat (утримання)
                eqAdjustSelected(+1);
                eqTouch();
            }
            break;
        case Action::DOWN:
            if (!e.longPress) {
                eqAdjustSelected(-1);
                eqTouch();
            }
            break;
        case Action::ENC_CW:
            eqAdjustSelected(+1);
            eqTouch();
            break;
        case Action::ENC_CCW:
            eqAdjustSelected(-1);
            eqTouch();
            break;
        case Action::ENC_PRESS:
            // [Prompt 49c] Коротке натискання = наступний параметр по колу (як RIGHT); скидання в 0 з енкодера прибрано.
            if (e.longPress) {
                closeEq("long");
            } else if (!e.repeat) {
                eqMoveSelection(+1);
                eqTouch();
            }
            break;
        case Action::BACK:
            if (plain) closeEq("back");
            break;
        case Action::VOL_UP:  // гучність працює й тут (IR); скидає таймаут
            adjustParam(AdjustTarget::Volume, +1);
            eqTouch();
            break;
        case Action::VOL_DOWN:
            adjustParam(AdjustTarget::Volume, -1);
            eqTouch();
            break;
        case Action::INPUT_RADIO:  // [P11a] прямий вибір входу з пульта
        case Action::INPUT_PC:
        case Action::INPUT_AUX:
        case Action::INPUT_TV:
            if (plain) selectInput(static_cast<uint8_t>(ir_input_select::directInputForAction(e.action)));
            break;
        default:
            break;  // решта дій у екрані ігнорується
    }
}

void handleMainEvent(const Event& e) {
    const int step = (e.delta > 0) ? e.delta : 1;
    const bool plain = !e.repeat && !e.longPress;
    switch (e.action) {
        case Action::UP:
            if (plain) stepInput(cfg::kInputUpStep);
            break;
        case Action::DOWN:
            // [P17a] Довге DOWN буває лише від кнопки й лише на Player (фільтр у handleLocked):
            // наступне джерело. lateRelease має repeat = longPress = false, тобто проходить як plain.
            if (e.longPress) {
                if (s_input == inputs_cfg::kPlayer) playerCycleSource();
            } else if (!e.repeat) {
                stepInput(cfg::kInputDownStep);
            }
            break;
        case Action::LEFT:
            if (plain && s_input == 0 && s_mode != Mode::WifiSetup) {
                stepStation(cfg::kStationLeftStep);
            } else if (plain && s_input == inputs_cfg::kPlayer && s_mode != Mode::WifiSetup) {
                playerCommand(player_logic::mapKey(player_logic::Key::Left, s_input, inputs_cfg::kPlayer));  // [P2]
            }
            break;
        case Action::RIGHT:
            if (plain && s_input == 0 && s_mode != Mode::WifiSetup) {
                stepStation(cfg::kStationRightStep);
            } else if (plain && s_input == inputs_cfg::kPlayer && s_mode != Mode::WifiSetup) {
                playerCommand(player_logic::mapKey(player_logic::Key::Right, s_input, inputs_cfg::kPlayer));  // [P2]
            }
            break;
        case Action::OK:
            if (s_input == 0 && s_mode != Mode::WifiSetup) {  // [Prompt 12]: у WifiSetup потоку немає
                if (e.longPress) {
                    openStationList();
                } else if (!e.repeat) {
                    togglePlayPause();
                }
            } else if (s_input == inputs_cfg::kPlayer && s_mode != Mode::WifiSetup) {  // [P2]
                // Коротке OK = play / pause модуля; [P17a] довге = відкрити список файлів.
                if (e.longPress) {
                    requestPlayerList();
                } else if (!e.repeat) {
                    playerCommand(player_logic::mapKey(player_logic::Key::Ok, s_input, inputs_cfg::kPlayer));
                }
            }
            break;
        case Action::PLAYER_LIST_OPEN:  // [P17a] та сама дія, якщо прийде подією
            if (plain && s_input == inputs_cfg::kPlayer) requestPlayerList();
            break;
        case Action::ENC_CW:  adjustParam(AdjustTarget::Volume, +step); break;   // [Prompt 49a] завжди гучність
        case Action::ENC_CCW: adjustParam(AdjustTarget::Volume, -step); break;
        case Action::INPUT_RADIO:  // [P11a] прямий вибір входу з пульта
        case Action::INPUT_PC:
        case Action::INPUT_AUX:
        case Action::INPUT_TV:
            if (plain) selectInput(static_cast<uint8_t>(ir_input_select::directInputForAction(e.action)));
            break;
        default:
            APP_LOG("event ignored (not in Prompt 8 scope)\n");
            break;
    }
}

// --- [Prompt 15] Навчання IR -------------------------------------------------
// Явний мапінг (як PlayerState -> StreamStatus): AppState не залежить від ir_rc5.h.
IrLearnStatus mapIrStatus(IrRc5::LearnStatus st) {
    switch (st) {
        case IrRc5::LearnStatus::Idle:     return IrLearnStatus::Idle;
        case IrRc5::LearnStatus::Waiting:  return IrLearnStatus::Waiting;
        case IrRc5::LearnStatus::Confirm:  return IrLearnStatus::Confirm;
        case IrRc5::LearnStatus::Success:  return IrLearnStatus::Success;
        case IrRc5::LearnStatus::Timeout:  return IrLearnStatus::Timeout;
        case IrRc5::LearnStatus::Conflict: return IrLearnStatus::Conflict;
    }
    return IrLearnStatus::Idle;
}

// Навчання триває й чекає користувача (на відміну від Success/Timeout/Idle).
bool irStatusActive(IrLearnStatus st) {
    return st == IrLearnStatus::Waiting || st == IrLearnStatus::Confirm ||
           st == IrLearnStatus::Conflict;
}

bool irStatusFinal(IrLearnStatus st) {
    return st == IrLearnStatus::Success || st == IrLearnStatus::Timeout;
}

struct IrPubCtx {
    IrLearnStatus status;
    Action target;
    Action other;
};

void applyIrPub(AppStateData& s, void* c) {
    const IrPubCtx* p = static_cast<const IrPubCtx*>(c);
    s.irLearnStatus = p->status;
    s.irLearnTarget = p->target;
    s.irLearnConflictWith = p->other;
}

void publishIrLearn(IrLearnStatus st, Action target, Action other) {
    if (st == s_irPubStatus && target == s_irPubTarget && other == s_irPubOther) {
        return;
    }
    s_irPubStatus = st;
    s_irPubTarget = target;
    s_irPubOther = other;
    IrPubCtx p = {st, target, other};
    AppState::modify(applyIrPub, &p);
}

// Вихід з Mode::IrLearn у збережений режим. Викликати лише під s_lock і лише коли
// s_mode == IrLearn. IrRc5 приводимо в Idle (cancelLearn скидає й Success/Timeout) —
// це гарантує, що звичайна генерація Action з пульта відновлена. Статус у AppState
// НЕ чіпаємо: викликач сам вирішує, лишати «липкий» результат чи скидати в Idle.
void leaveIrLearnMode() {
    IrRc5::cancelLearn();
    s_mode = s_irPrevMode;
    s_irHolding = false;
    APP_LOG("IR learn end, mode -> %s\n", modeName(s_mode));
    publishState();
}

// Явне скасування: одразу назад, статус Idle.
void abortIrLearn() {
    publishIrLearn(IrLearnStatus::Idle, s_irPubTarget, s_irPubTarget);
    leaveIrLearnMode();
}

// Щотакту (tickLocked): переносить стан IrRc5 в AppState і завершує навчання.
void syncIrLearn(uint32_t now) {
    if (s_mode != Mode::IrLearn) {
        return;
    }
    const IrLearnStatus st = mapIrStatus(IrRc5::status());
    if (st == IrLearnStatus::Idle) {
        // Навчання зникло з-під нас (хтось викликав IrRc5::cancelLearn() повз контролер).
        abortIrLearn();
        return;
    }
    const Action target = IrRc5::learnTarget();
    Action other = target;
    if (st == IrLearnStatus::Conflict) {
        Action o;
        if (IrRc5::learnConflictWith(o)) {
            other = o;
        }
    }
    publishIrLearn(st, target, other);

    if (irStatusFinal(st)) {
        if (!s_irHolding) {
            s_irHolding = true;
            s_irHoldUntilMs = now + ir_learn_ui_cfg::kResultHoldMs;
            APP_LOG("IR learn result %s, hold %u ms\n",
                    st == IrLearnStatus::Success ? "Success" : "Timeout",
                    static_cast<unsigned>(ir_learn_ui_cfg::kResultHoldMs));
        } else if (reached(now, s_irHoldUntilMs)) {
            leaveIrLearnMode();  // статус Success/Timeout лишається в AppState
        }
    } else {
        s_irHolding = false;
    }
}

// Події під час навчання. Звичайні кнопки/енкодер ігноруються; пульт і так
// призупинений в IrRc5. POWER -> Standby, MENU/BACK -> попередній режим.
void handleIrLearnEvent(const Event& e) {
    if (e.repeat || e.longPress) {
        return;
    }
    switch (e.action) {
        case Action::POWER: {
            const bool wasStandby = (s_irPrevMode == Mode::Standby);
            abortIrLearn();
            if (!wasStandby) {
                enterStandby();
            }
            break;
        }
        case Action::MENU:
        case Action::BACK:
            abortIrLearn();
            break;
        default:
            break;
    }
}

bool beginIrLearnLocked(Action target) {
    if (s_mode == Mode::OtaUpdate || restarting()) {
        return false;  // [Prompt 16]; [Prompt 28] і під час перезапуску
    }
    if (s_mode == Mode::IrLearn) {
        if (irStatusActive(mapIrStatus(IrRc5::status()))) {
            return false;  // навчання триває: спершу cancelIrLearn()
        }
        leaveIrLearnMode();  // на екрані ще результат попереднього - знімаємо одразу
    }
    if (!IrRc5::beginLearn(target)) {
        return false;
    }
    closeEq("ir_learn");  // [Prompt 49a] навчання IR закриває екран «EQ + баланс» (до запамʼятовування режиму)
    closeFileList("ir_learn");  // [P17b] ... і список файлів Player (до запамʼятовування режиму)
    s_irPrevMode = s_mode;
    s_mode = Mode::IrLearn;
    s_irHolding = false;
    IrLearnStatus st = mapIrStatus(IrRc5::status());
    if (st == IrLearnStatus::Idle) {
        st = IrLearnStatus::Waiting;
    }
    publishIrLearn(st, target, target);
    APP_LOG("IR learn begin, mode %s -> IrLearn\n", modeName(s_irPrevMode));
    publishState();
    return true;
}

bool confirmIrOverwriteLocked() {
    if (s_mode != Mode::IrLearn || mapIrStatus(IrRc5::status()) != IrLearnStatus::Conflict) {
        return false;
    }
    if (!IrRc5::confirmOverwrite()) {
        return false;
    }
    syncIrLearn(millis());  // одразу публікуємо Success (запускає паузу показу результату)
    return true;
}

void cancelIrLearnLocked() {
    if (s_mode == Mode::IrLearn) {
        abortIrLearn();
        return;
    }
    IrRc5::cancelLearn();  // поза навчанням: лише скидаємо «липкий» результат
    publishIrLearn(IrLearnStatus::Idle, s_irPubTarget, s_irPubTarget);
}

// --- [Prompt 16] OTA ---------------------------------------------------------
void applyOtaPub(AppStateData& s, void* c) {
    s.otaProgress = *static_cast<uint8_t*>(c);
}

void publishOtaProgress(uint8_t p) {
    s_otaPubPercent = p;
    AppState::modify(applyOtaPub, &p);
}

// Викликати лише під s_lock. Повертає збережений Mode і відновлює звук. Standby: мʼют
// лишається (desiredMute()), потік не потрібен. Інакше — мʼют, розмʼют у tick() через Settle.
void leaveOtaLocked() {
    if (s_mode != Mode::OtaUpdate) {
        return;
    }
    s_mode = s_otaPrevMode;
    APP_LOG("OTA end, mode -> %s\n", modeName(s_mode));
    if (s_mode == Mode::Standby) {
        applyHardwareMute();
    } else {
        startTransition();
        if (s_input != 0) {
            routeInput();  // [Prompt 47c] прохід звільнено при beginOta(): запускаємо знову
        } else if (s_mode == Mode::Radio || s_mode == Mode::Menu) {
            startStream();  // сам відкладе, якщо немає Wi-Fi
        }
    }
    publishState();
    publishOtaProgress(0);
}

// --- [Prompt 28] «Тихий» перезапуск -------------------------------------------
// Викликати лише під s_lock. Послідовність (без блокувань, окрім ≤ kRadioMuteWaitMs згасання радіо
// [P47a]): мʼют (desiredMute() уже true через restarting()) -> стоп потоку (плеєр сам мʼютить XSMT)
// -> ampRequestOff() (пін LOW через kAmpOffDelayMs, P23c) -> restartService() чекає LOW, паузу
// kRestartMuteMs і ESP.restart().
// [Prompt 48c] external = true: після паузи ESP.restart() НЕ викликаємо (див. restartService()).
void beginRestart(bool external = false) {
    if (restarting()) {
        return;
    }
    APP_LOG("restart: quiet restart (%s)\n", external ? "requested by caller" : "POWER held");
    ampMuteNow();  // [P12a] апаратний MUTE = 0 негайно, ДО решти кроків «тихого» перезапуску
    s_phase = Phase::None;  // Settle скасовано (як у beginOta)
    s_playPending = false;
    s_restartExternal = external;
    s_restartReady = false;
    s_restartPhase = RestartPhase::WaitAmp;
    s_restartDeadlineMs = millis() + cfg::kRestartMaxWaitMs;
    applyHardwareMute(true);  // мʼют ПЕРШИМ ([P47a]: радіо згасає до stopStream())
    if (AudioPlayer::state() != PlayerState::Idle) {
        stopStream();  // плеєр мʼютить XSMT ЦАП
    } else {
        s_playUrlValid = false;
    }
    ampRequestOff();  // ПІСЛЯ applyHardwareMute(), як у enterStandby()
    lineRelease();    // [Prompt 47c] прохід замʼючено (restarting() у desiredMute()), звільняємо ресурси
    PlayerSettings::flush();  // [P5a] налаштування плеєра (NVS `mp`) теж із дебаунсом
    // Остання зміна гучності/входу могла не дійти до NVS (запис із дебаунсом) — скидаємо зараз.
    persist();
    SettingsStore::flush();
    s_persistNeeded = false;
    publishState();  // AppState.restarting -> екран «Restarting...»
}

// Викликається щотакту з tickLocked(). ESP.restart() не повертається (крім external — [Prompt 48c]).
void restartService(uint32_t now) {
    if (s_restartPhase == RestartPhase::None) {
        return;
    }
    if (s_restartPhase == RestartPhase::WaitAmp) {
        const bool deadline = reached(now, s_restartDeadlineMs);
        if (!ampBusy() || deadline) {  // пін LOW (або підсилювача немає) чи вичерпано страховку
            s_restartPhase = RestartPhase::Pause;
            s_restartAtMs = now + cfg::kRestartMuteMs;
            APP_LOG("restart: amp %s, pause %u ms\n", deadline && ampBusy() ? "NOT low (timeout)" : "low",
                    static_cast<unsigned>(cfg::kRestartMuteMs));
        }
        return;
    }
    if (reached(now, s_restartAtMs)) {
        if (s_restartExternal) {
            // [Prompt 48c] Звук замʼючено, пін LOW, пауза витримана: сигналізуємо викликачу й лишаємось тут
            // (restarting() = true), доки він не викличе ESP.restart().
            if (!s_restartReady) {
                ampForceMute();  // [P12a]
                AudioPlayer::forceDacMute();  // [Prompt X1] XSMT LOW гарантовано ДО ESP.restart() викликача
                APP_LOG("restart: hardware muted, waiting for caller\n");
                s_restartReady = true;
            }
            return;
        }
        ampForceMute();  // [P12a]
        AudioPlayer::forceDacMute();  // [Prompt X1] XSMT LOW гарантовано ДО ESP.restart()
        APP_LOG("restart: now\n");
        Serial.flush();
        ESP.restart();
    }
}

void handleLocked(const Event& e) {
#if APP_CONTROLLER_LOG_EVENTS && APP_CONTROLLER_DEBUG
    Serial.printf("[APP] evt %s %s%s%s delta=%d\n", sourceName(e.source), actionName(e.action),
                  e.repeat ? " repeat" : "", e.longPress ? " long" : "",
                  static_cast<int>(e.delta));
#endif

    // [Prompt 28] Довге утримання POWER = «тихий» перезапуск у БУДЬ-ЯКОМУ режимі (Standby,
    // WifiSetup, офлайн, звичайна робота, IrLearn, OtaUpdate). Стоїть ПЕРЕД гілкою OTA.
    if (e.action == Action::POWER && e.veryLongPress) {
        beginRestart();
        return;
    }
    if (restarting()) {
        return;  // [Prompt 28] перезапуск іде: решту подій ігноруємо
    }

    if (s_mode == Mode::OtaUpdate) {
        return;  // [Prompt 16] під час прошивки ігноруємо все, включно з POWER
    }

    // [P17a] Довге й «пізнє відпускання» DOWN існують лише заради входу Player. В усіх інших
    // контекстах (інші входи, список станцій, EQ, standby, WifiSetup, IrLearn) відкидаємо ТУТ,
    // щоб поведінка DOWN лишилась такою, як до P17a.
    if (e.action == Action::DOWN && e.source == EventSource::BUTTON && (e.longPress || e.lateRelease) &&
        (s_mode != Mode::ExternalInput || s_input != inputs_cfg::kPlayer)) {
        return;
    }

    if (s_mode == Mode::IrLearn) {
        // [Prompt 15] Навчання IR: окрема гілка (POWER тут НЕ перемикає Standby, а
        // скасовує навчання й веде в Standby).
        handleIrLearnEvent(e);
    } else if (e.action == Action::POWER) {
        if (!e.longPress && !e.repeat) {
            togglePower();
        } else {
            APP_LOG("POWER long/repeat ignored\n");  // [Prompt 28]: veryLong обробляється вище
        }
    } else if (s_mode == Mode::WifiSetup) {
        // [Prompt 28] Екран налаштування Wi-Fi (AP піднята, будь-який вхід): реагуємо лише на
        // POWER (гілка вище) і коротке OK / клік енкодера = офлайн-режим; усе інше ігноруємо.
        if (!e.repeat && !e.longPress &&
            (e.action == Action::OK || e.action == Action::ENC_PRESS)) {
            startOfflineLocked();
        }
    } else if (s_mode == Mode::Standby) {
        // Standby: усе, крім POWER, ігнорується.
        // [Prompt 12] WifiSetup тут більше не ігнорується: перемикання входу й
        // гучність працюють (радіо без Wi-Fi недоступне, зовнішні входи — так).
    } else {
        // [P17b] Список файлів Player: КОЖНА подія користувача (енкодер, кнопки, IR, у т.ч. VOL_* / MUTE, які обробляються
        // нижче ДО handleMenuEvent) скидає таймер автозакриття (на відміну від списку станцій, де є відома межа L1).
        if (fileListOpen()) {
            s_listLastActionMs = millis();
        }
        // [Prompt 49a] Екран «EQ + баланс» перехоплює ВСІ події (окрема розкладка), у т.ч. енкодера й VOL_*.
        if (eqOpen()) {
            handleEqEvent(e);
        } else {
            bool handled = true;
            switch (e.action) {
                // Глобальні дії: однакові на головному екрані й у списку.
                case Action::MUTE:
                    if (!e.repeat && !e.longPress) toggleUserMute();
                    break;
                case Action::VOL_UP:       adjustParam(AdjustTarget::Volume, +1); break;
                case Action::VOL_DOWN:     adjustParam(AdjustTarget::Volume, -1); break;
                // [Prompt 46a] Дії тембру/балансу/gain (enum не змінено — значення зберігаються в мапі IR):
                // ігноруються з одним коротким логом на натискання (повтори утримання не логуються).
                case Action::BASS_UP:
                case Action::BASS_DOWN:
                case Action::TREBLE_UP:
                case Action::TREBLE_DOWN:
                case Action::GAIN_UP:
                case Action::GAIN_DOWN:
                    if (!e.repeat) APP_LOG("tone/gain action ignored (controls removed)\n");
                    break;
                // [Prompt 48b] Баланс повернувся: IR BALANCE_UP / BALANCE_DOWN = ±kStepDb (повтор утримання — як у гучності).
                case Action::BALANCE_UP:   adjustParam(AdjustTarget::Balance, +1); break;
                case Action::BALANCE_DOWN: adjustParam(AdjustTarget::Balance, -1); break;
                case Action::ENC_PRESS:
                    // [Prompt 49a] Головний екран (Radio / ExternalInput): коротке натискання = мʼют, довге утримання =
                    // екран «EQ + баланс». У списку станцій: довге = мʼют, коротке = запустити вибрану станцію (P49c, як OK).
                    if (s_mode == Mode::Radio || s_mode == Mode::ExternalInput) {
                        if (e.longPress) {
                            openEq();
                        } else if (!e.repeat) {
                            toggleUserMute();
                        }
                    } else if (e.longPress) {
                        toggleUserMute();
                    } else if (!e.repeat && s_mode == Mode::Menu && s_menuCtx == MenuContext::StationList) {
                        // [Prompt 49c] Список станцій: коротке натискання енкодера = запустити вибрану станцію (як OK).
                        selectFromList();
                    } else if (!e.repeat && fileListOpen()) {
                        flSelect();  // [P17b] Список файлів: коротке натискання енкодера = відтворити вибраний файл
                    }
                    break;
                default:
                    handled = false;
                    break;
            }
            if (!handled) {
                if (s_mode == Mode::Menu) {
                    handleMenuEvent(e);
                } else {
                    handleMainEvent(e);
                }
            }
        }
    }

    publishState();
    if (s_persistNeeded) {
        persist();
        s_persistNeeded = false;
    }
}

// --- Wi-Fi і Mode::WifiSetup ------------------------------------------------
// [Prompt 12] AP піднято + вхід Radio -> WifiSetup; AP зникла -> назад у Radio.
// Зовнішні входи, Standby, Menu/IrLearn не чіпаємо. Режим міняється тут, у tick(),
// тож публікуємо стан одразу (handleLocked() цього не зробить).
void followWifiMode() {
    if (s_offline) {
        return;  // [Prompt 28] офлайн: Wi-Fi вимкнено, WifiSetup/Radio більше не настають
    }
    const bool ap = WifiManager::isApMode();
    Mode want = s_mode;
    // [Prompt 28] AP піднята -> екран WifiSetup на БУДЬ-ЯКОМУ вході (раніше лише на радіо);
    // у ньому все заблоковане, крім OK/POWER, а звук замʼючено (desiredMute()).
    if (ap && (s_mode == Mode::Radio || s_mode == Mode::ExternalInput || s_mode == Mode::Menu)) {
        want = Mode::WifiSetup;
    } else if (!ap && s_mode == Mode::WifiSetup) {
        want = (s_input == 0) ? Mode::Radio : Mode::ExternalInput;
    }
    if (want == s_mode) {
        return;
    }
    closeEq("wifi_setup");  // [Prompt 49a] AP піднято (Menu -> WifiSetup): екран «EQ + баланс» закривається
    closeFileList("wifi_setup");  // [P17b] ... і список файлів (s_mode далі перекривається на WifiSetup)
    s_mode = want;
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    applyHardwareMute();  // [Prompt 28] вхід/вихід з WifiSetup міняє desiredMute()
    // WifiSetup: відкладений старт потоку не потрібен (AP завершується перезапуском).
    // Назад у Radio: дозволити відкладений старт, коли зʼявиться Wi-Fi.
    s_playPending = (want == Mode::Radio) && !s_offline;
    APP_LOG("mode -> %s (Wi-Fi)\n", modeName(s_mode));
    publishState();
}

// --- Періодика (розмʼют, таймери, синхронізація) ---------------------------
void tickLocked() {
    const uint32_t now = millis();

    ampService(now);  // [Prompt 23c]
    restartService(now);  // [Prompt 28] (ESP.restart() не повертається)
    lineService(now);     // [Prompt 47c] автомат проходу зовнішніх входів

    // [Prompt 49a] Екран «EQ + баланс»: вихід за таймаутом від останньої дії в екрані. (Автоповернення цілі
    // енкодера P31 / P48b прибрано: ціль завжди Volume; константа kAdjustTimeoutMs видалена в P48c.)
    if (eqOpen() && static_cast<uint32_t>(now - s_eqLastActionMs) >= eq_screen_cfg::kTimeoutMs) {
        closeEq("timeout");
        publishState();
    }

    // [L1] Список станцій: автозакриття після station_list_cfg::kTimeoutMs без дій. Той самий вихід, що й «назад»
    // (closeStationList()); станція не змінюється й не запускається. Різниця зі знаком: захист від now < останньої дії.
    if (s_mode == Mode::Menu && s_menuCtx == MenuContext::StationList &&
        static_cast<int32_t>(now - s_listLastActionMs) >= static_cast<int32_t>(station_list_cfg::kTimeoutMs)) {
        APP_LOG("list timeout\n");
        closeStationList();
        publishState();
    }

    fileListService(now);  // [P17b] список файлів Player: курсор після завантаження, закриття за лінком / джерелом / носієм / LISTID / таймаутом

    if (s_otaAbortPending) {  // [Prompt 16] otaFailed() не отримав мʼютекс
        s_otaAbortPending = false;
        leaveOtaLocked();
    }

    // [Prompt 23c] Розмʼют лише коли підсилювач прогрітий (або не потрібен).
    // [Prompt 47a] Програмної рампи немає: applyHardwareMute() знімає цифровий мʼют радіо, DSP сам плавно
    // (kRampMs) піднімає звук з першого блоку; мʼют користувача/Standby/WifiSetup лишаються (desiredMute()).
    // [Prompt 47c] Settle не завершується, поки прохід стартує / перемикається / звільняється.
    if (s_phase == Phase::Settle && reached(now, s_phaseStartMs + cfg::kUnmuteDelayMs) &&
        ampReady() && !lineBusy()) {
        s_phase = Phase::None;
        applyHardwareMute();
        APP_LOG("unmute, vol=%d (%.2f dB)\n", static_cast<int>(s_volume),
                static_cast<double>(s_input == 0 ? audio_cfg::radioVolumeDb(s_volume) : extVolumeDb(s_volume)));
    }

    if (desiredMute() != s_hwMute) {  // [P48a] страховка: цифровий мʼют завжди відповідає desiredMute()
        applyHardwareMute();
    }

    followWifiMode();  // [Prompt 12] ДОДАНО
    syncIrLearn(now);  // [Prompt 15] ДОДАНО

    if (s_playPending && s_input == 0 && !s_offline && !restarting() &&  // [Prompt 28]
        (s_mode == Mode::Radio || s_mode == Mode::Menu) && wifiUp()) {
        APP_LOG("Wi-Fi up: starting deferred play\n");
        startStream();
    }

    if (static_cast<uint32_t>(now - s_lastSyncMs) >= cfg::kSyncPeriodMs) {
        s_lastSyncMs = now;
        // [Prompt 14] Список міг змінитись з вебу: тримаємо s_station у межах і
        // публікуємо виправлений індекс (AppState.stationIndex, Settings.lastStation).
        if (clampStationIndex()) {
            publishState();
            persist();
            s_persistNeeded = false;
        }
        syncStationLevel();  // [Prompt 25]
        syncPlayer();
        syncPlayerState(false);  // [P2]
        if (eqOpen()) {
            publishState();  // [Prompt 49a] зміна пресету / балансу з вебу при відкритому екрані — видно без події
        }
    }
}

void tick() {
    if (s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return;
    }
    tickLocked();
    xSemaphoreGiveRecursive(s_lock);
}

void taskMain(void*) {
    for (;;) {
        // Читаємо без мʼютекса: це лише вибір тайм-ауту, хибне значення безпечне.
        // [Prompt 15]: під час навчання IR теж активний (короткий) період опитування.
        const bool active =
            (s_phase != Phase::None) || (s_mode == Mode::IrLearn) ||
            lineBusy() ||  // [Prompt 47c]: автомат проходу рухається з активним періодом
            ampBusy() ||  // [Prompt 23c]
            restarting();  // [Prompt 28]: чекаємо пін/паузу з активним періодом
        Event ev;
        const TickType_t timeout =
            pdMS_TO_TICKS(active ? cfg::kActivePollMs : cfg::kIdlePollMs);
        if (EventBus::poll(ev, timeout)) {
            AppController::handleEvent(ev);
        }
        tick();
    }
}

// --- [Prompt 18] Команди з вебу -----------------------------------------------
// Викликати лише під s_lock. Перевірка меж і гейти — ДО будь-якої зміни стану, тож
// відмова (NotAllowed/OutOfRange) нічого не чіпає (список станцій на
// пристрої теж лишається відкритим).

// [Prompt 49a] Веб-команда станції/плеєра закриває те, що відкрито на пристрої: список станцій (як було) або екран
// «EQ + баланс» (reason — для логу [EQS]). Поза Mode::Menu нічого не робить.
void closeAnyMenu(const char* eqReason) {
    if (eqOpen()) {
        closeEq(eqReason);
    } else if (fileListOpen()) {
        closeFileList(eqReason);  // [P17b] без цього closeStationList() повернув би режим Radio посеред Player
    } else if (s_mode == Mode::Menu) {
        closeStationList();
    }
}

// Станційні/плеєрні команди мають сенс лише на вході Radio, і не в WifiSetup (потоку немає).
bool webRadioGate(const char*& why) {
    if (s_input != 0) {
        why = "not_radio_input";
        return false;
    }
    if (s_mode == Mode::WifiSetup) {
        why = "wifi_setup";
        return false;
    }
    return true;
}

// Той самий критерій «грає», що в togglePlayPause(): будь-який стан, окрім Idle, або
// відкладений старт.
bool playerActive() {
    return AudioPlayer::state() != PlayerState::Idle || s_playPending;
}

WebCmdResult execWebCommandLocked(const WebCommand& c, const char*& why) {
    why = nullptr;
    if (restarting()) {  // [Prompt 28] наявний код "busy" (503): нових reason не додаємо
        why = "busy";
        return WebCmdResult::Busy;
    }
    if (s_mode == Mode::OtaUpdate) {
        why = "ota_in_progress";
        return WebCmdResult::NotAllowed;
    }
    if (s_mode == Mode::IrLearn) {
        why = "ir_learn_active";
        return WebCmdResult::NotAllowed;
    }
    const bool powerCmd =
        (c.type == WebCmdType::StandbySet || c.type == WebCmdType::StandbyToggle);
    // [Prompt 39] Налаштування масок входів дозволено і в Standby (після холодного старту пристрій
    // саме там, а сторінка налаштувань має працювати): стан звуку воно не чіпає.
    if (s_mode == Mode::Standby && !powerCmd && c.type != WebCmdType::InputsEnabledSet) {
        why = "standby";  // як і події: у Standby все, крім POWER, ігнорується
        return WebCmdResult::NotAllowed;
    }

    switch (c.type) {
        case WebCmdType::VolumeSet:
            if (c.value < audio_cfg::kVolumeUiMin || c.value > audio_cfg::kVolumeUiMax) {
                why = "volume_out_of_range";
                return WebCmdResult::OutOfRange;
            }
            if (setVolumeTarget(static_cast<int>(c.value))) {
                s_persistNeeded = true;
                APP_LOG("volume=%d (WEB)\n", static_cast<int>(s_volume));
            }
            break;

        case WebCmdType::VolumeStep: {
            const int d = clampInt(static_cast<int>(c.value), -1000, 1000);
            if (setVolumeTarget(static_cast<int>(s_volume) + d)) {  // обрізається до меж
                s_persistNeeded = true;
                APP_LOG("volume=%d (WEB step %d)\n", static_cast<int>(s_volume), d);
            }
            break;
        }

        case WebCmdType::MuteSet:
            if (s_userMute != c.flag) {
                toggleUserMute();
            }
            break;

        case WebCmdType::MuteToggle:
            toggleUserMute();
            break;

        case WebCmdType::BalanceSet:  // [Prompt 48b] баланс АКТИВНОГО входу, абсолютне значення, дБ
            if (!balance_cfg::isValidDb(static_cast<int>(c.value))) {
                why = "balance_out_of_range";
                return WebCmdResult::OutOfRange;
            }
            if (setBalanceTarget(static_cast<int>(c.value))) {
                APP_LOG("balance=%d (WEB)\n", static_cast<int>(s_balance));
            }
            break;

        case WebCmdType::VuSensSet:  // [V1] чутливість VU АКТИВНОГО входу, абсолютне значення, дБ
            if (!vu_sens_cfg::isValidDb(static_cast<int>(c.value))) {
                why = "vu_sens_out_of_range";
                return WebCmdResult::OutOfRange;
            }
            if (setVuSensTarget(static_cast<int>(c.value))) {
                APP_LOG("vu sens=%d (WEB)\n", static_cast<int>(s_vuSens));
            }
            break;

        case WebCmdType::StandbySet:
            if (c.flag) {
                if (s_mode != Mode::Standby) enterStandby();
            } else if (s_mode == Mode::Standby) {
                leaveStandby();
            }
            break;

        case WebCmdType::StandbyToggle:
            togglePower();
            break;

        case WebCmdType::InputSet:
            if (c.value < 0 || c.value >= defaults::kInputCount) {
                why = "input_unavailable";  // поза 0..kInputCount-1 (0..3)
                return WebCmdResult::OutOfRange;
            }
            // [Prompt 39] Вхід вимкнено користувачем (маска) — не помилка значення, а стан
            // налаштувань: 409 input_disabled (на відміну від апаратно відсутнього входу -> 400).
            if (!inputEnabled(static_cast<uint8_t>(c.value))) {
                why = "input_disabled";
                return WebCmdResult::NotAllowed;
            }
            if (!inputAvailable(static_cast<uint8_t>(c.value))) {  // [Prompt 28]: офлайн -> без радіо
                why = "input_unavailable";
                return WebCmdResult::OutOfRange;
            }
            if (s_mode == Mode::Menu && s_menuCtx == MenuContext::StationList) closeStationList();  // [P49a] EQ закриє changeInput()
            changeInput(static_cast<uint8_t>(c.value));
            break;

        case WebCmdType::InputsEnabledSet: {
            // [Prompt 39] value = нова маска; нормалізується тут ще раз (біт радіо = 1, зайві біти
            // скинуто) — валідацію запиту робить веб-обробник, тут лише страховка.
            const uint8_t want =
                settings_cfg::normalizeInputMask(static_cast<uint8_t>(c.value & 0xFF));
            if (want == s_inputMask) {
                break;  // нічого не змінилось: ні запису в NVS, ні перемикань
            }
            APP_LOG("inputs enabled mask 0x%02X -> 0x%02X (WEB)\n",
                    static_cast<unsigned>(s_inputMask), static_cast<unsigned>(want));
            s_inputMask = want;
            uint8_t maskToStore = want;  // modify() приймає void* ctx (fn викликається синхронно)
            SettingsStore::modify(applyMaskPersist, &maskToStore);  // NVS з дебаунсом; лише при зміні
            if (!inputAvailable(s_input)) {
                // Активний вхід щойно вимкнено (або lastInput у Standby): на перший доступний (радіо).
                const uint8_t fb = firstAvailableInput();
                APP_LOG("active input %u disabled -> input %u\n", static_cast<unsigned>(s_input),
                        static_cast<unsigned>(fb));
                if (s_mode == Mode::Standby) {
                    // Standby: чіп і потік не чіпаємо (профіль застосує leaveStandby()); лише
                    // тримаємо s_input / профіль / AppState узгодженими.
                    captureActiveProfile();
                    s_input = fb;
                    loadActiveFromProfile(fb);
                    s_persistNeeded = true;
                } else {
                    if (s_mode == Mode::Menu && s_menuCtx == MenuContext::StationList) closeStationList();  // [P49a]
                    changeInput(fb);  // мʼют -> профіль -> розмʼют, зупинка/запуск потоку; persist (+ закриває екран EQ)
                }
            }
            break;
        }

        case WebCmdType::MediaPlayFile: {  // [P8a] запуск файлу зі списку media-модуля (вхід Player)
            // Ті самі відмови й порядок, що в блоку MediaCmd / MediaSource: standby, навчання IR, налаштування Wi-Fi, не Player,
            // лінк не online. Далі перевірки списку (готовий -> id -> діапазон -> темп) робить MediaLink::playFile().
            if (logicallyStandby()) {
                why = "standby";
                return WebCmdResult::NotAllowed;
            }
            if (s_mode == Mode::IrLearn) {
                why = "ir_learn_active";
                return WebCmdResult::NotAllowed;
            }
            if (s_mode == Mode::WifiSetup) {
                why = "wifi_setup";
                return WebCmdResult::NotAllowed;
            }
            if (s_input != inputs_cfg::kPlayer) {
                why = "not_player_input";
                return WebCmdResult::NotAllowed;
            }
            if (MediaLink::linkState() != LinkState::Online) {
                why = "link_not_online";
                return WebCmdResult::NotAllowed;
            }
            const uint32_t packed = static_cast<uint32_t>(c.value);
            const uint16_t fileIndex = static_cast<uint16_t>(packed & 0xFFFFu);
            const uint16_t listId = static_cast<uint16_t>(packed >> 16);
            switch (MediaLink::playFile(fileIndex, listId, c.flag)) {
                case media_list::PlayFileResult::Ok:
                    break;
                case media_list::PlayFileResult::NotOnline:
                    why = "link_not_online";
                    return WebCmdResult::NotAllowed;
                case media_list::PlayFileResult::NotReady:
                    why = "list_not_ready";
                    return WebCmdResult::NotAllowed;
                case media_list::PlayFileResult::Stale:
                    why = "stale_list";
                    return WebCmdResult::NotAllowed;
                case media_list::PlayFileResult::OutOfRange:
                    why = "out_of_range";
                    return WebCmdResult::OutOfRange;
                case media_list::PlayFileResult::TooFast:
                case media_list::PlayFileResult::QueueFull:
                default:
                    why = "busy";
                    return WebCmdResult::Busy;
            }
            PLAYER_LOG("web playfile %u sent\n", static_cast<unsigned>(fileIndex));
            break;
        }

        case WebCmdType::PlayerPlay:
        case WebCmdType::PlayerPause:
        case WebCmdType::PlayerToggle: {
            if (!webRadioGate(why)) return WebCmdResult::NotAllowed;
            const bool active = playerActive();
            const bool wantPlay = (c.type == WebCmdType::PlayerPlay) ||
                                  (c.type == WebCmdType::PlayerToggle && !active);
            if (wantPlay) {
                if (stationCount() == 0) {
                    why = "no_stations";
                    return WebCmdResult::NotAllowed;
                }
                if (!active) startStream();  // уже грає -> нічого не робимо
            } else if (active) {
                pauseRadio();  // [Prompt 47a] плавний мʼют -> stop()
            }
            break;
        }

        // [P4a] media-плеєр з вебу: ті самі виклики MediaLink, що в кнопок Player (playerCommand / playerCycleSource),
        // але з відповіддю клієнту. Лише на вході Player і при зв'язку Online (інакше 409 з причиною). false від
        // MediaLink (черга команд повна / мютекс зайнятий) -> Busy (503). Модуль не підтверджує команду:
        // Ok = прийнято в чергу відправки.
        case WebCmdType::MediaCmd:
        case WebCmdType::MediaSource:
        case WebCmdType::MediaShuffle:
        case WebCmdType::MediaRepeat:
        case WebCmdType::MediaScope: {
            if (s_mode == Mode::WifiSetup) {
                why = "wifi_setup";
                return WebCmdResult::NotAllowed;
            }
            if (s_input != inputs_cfg::kPlayer) {
                why = "not_player_input";
                return WebCmdResult::NotAllowed;
            }
            if (MediaLink::linkState() != LinkState::Online) {
                why = "link_not_online";
                return WebCmdResult::NotAllowed;
            }
            bool queued = false;
            const char* what = "?";
            switch (c.type) {
                case WebCmdType::MediaCmd:
                    switch (static_cast<player_logic::Cmd>(c.value)) {
                        case player_logic::Cmd::Prev:
                            what = "prev";
                            queued = MediaLink::prev();
                            break;
                        case player_logic::Cmd::Next:
                            what = "next";
                            queued = MediaLink::next();
                            break;
                        case player_logic::Cmd::TogglePlayPause:
                            what = "toggle";
                            queued = MediaLink::togglePlayPause();
                            break;
                        default:
                            why = "invalid_value";
                            return WebCmdResult::OutOfRange;
                    }
                    break;
                case WebCmdType::MediaSource: {
                    const media_proto::Source src = static_cast<media_proto::Source>(c.value);
                    if (src != media_proto::Source::Sd && src != media_proto::Source::Usb &&
                        src != media_proto::Source::Bt) {
                        why = "invalid_value";
                        return WebCmdResult::OutOfRange;
                    }
                    what = media_proto::sourceName(src);
                    queued = MediaLink::selectSource(src);
                    break;
                }
                case WebCmdType::MediaShuffle:
                    what = c.flag ? "shuffle on" : "shuffle off";
                    queued = MediaLink::setShuffle(c.flag);
                    break;
                case WebCmdType::MediaScope:  // [P4c-a] SCOPE,0|1; підтвердження - подія SCOPE модуля (дзеркало)
                    what = c.flag ? "scope folder" : "scope all";
                    queued = MediaLink::setScopeFolder(c.flag);
                    break;
                default:  // MediaRepeat
                    if (c.value < 0 || c.value > 2) {
                        why = "invalid_value";
                        return WebCmdResult::OutOfRange;
                    }
                    what = "repeat";
                    queued = MediaLink::setRepeat(static_cast<uint8_t>(c.value));
                    break;
            }
            PLAYER_LOG("web %s %s\n", what, queued ? "sent" : "not queued");
            if (!queued) return WebCmdResult::Busy;
            break;
        }

        case WebCmdType::StationPlay: {
            const int n = stationCount();
            if (n == 0) {
                why = "no_stations";
                return WebCmdResult::NotAllowed;
            }
            if (c.value < 0 || c.value >= n) {
                why = "station_out_of_range";
                return WebCmdResult::OutOfRange;
            }
            const uint16_t idx = static_cast<uint16_t>(c.value);
            if (s_offline) {  // [Prompt 28] радіо недоступне (веб в офлайні й так не працює)
                why = "input_unavailable";
                return WebCmdResult::OutOfRange;
            }
            if (s_input != 0) {
                if (!c.flag) {
                    why = "not_radio_input";
                    return WebCmdResult::NotAllowed;
                }
                if (WifiManager::isApMode()) {
                    why = "wifi_setup";
                    return WebCmdResult::NotAllowed;
                }
                s_station = idx;  // changeInput(0) сам запустить потік зі s_station
                changeInput(0);
            } else {
                if (s_mode == Mode::WifiSetup) {
                    why = "wifi_setup";
                    return WebCmdResult::NotAllowed;
                }
                closeAnyMenu("station");  // [P49a] список станцій або екран «EQ + баланс»
                // Та сама станція вже грає — нічого не робимо; на паузі — запускаємо
                // (так само, як selectFromList()).
                if (idx != s_station || AudioPlayer::state() == PlayerState::Idle) {
                    changeStation(idx);
                }
            }
            break;
        }

        case WebCmdType::StationNext:
        case WebCmdType::StationPrev:
            if (!webRadioGate(why)) return WebCmdResult::NotAllowed;
            if (stationCount() == 0) {
                why = "no_stations";
                return WebCmdResult::NotAllowed;
            }
            closeAnyMenu("station");  // [P49a] список станцій або екран «EQ + баланс»
            stepStation(c.type == WebCmdType::StationNext ? cfg::kStationRightStep
                                                          : cfg::kStationLeftStep);
            break;
    }

    publishState();
    if (s_persistNeeded) {
        persist();
        s_persistNeeded = false;
    }
    return WebCmdResult::Ok;
}

}  // namespace

// ---------------------------------------------------------------------------
// Публічний API
// ---------------------------------------------------------------------------
void AppController::handleEvent(const Event& event) {
    if (s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return;
    }
    handleLocked(event);
    xSemaphoreGiveRecursive(s_lock);
}

// [Prompt 15] ДОДАНО: навчання IR
bool AppController::beginIrLearn(Action target) {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    const bool ok = beginIrLearnLocked(target);
    xSemaphoreGiveRecursive(s_lock);
    return ok;
}

void AppController::cancelIrLearn() {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return;
    }
    cancelIrLearnLocked();
    xSemaphoreGiveRecursive(s_lock);
}

bool AppController::confirmIrOverwrite() {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    const bool ok = confirmIrOverwriteLocked();
    xSemaphoreGiveRecursive(s_lock);
    return ok;
}

// [Prompt 16] ДОДАНО: OTA
bool AppController::beginOta() {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    if (s_mode != Mode::IrLearn && s_mode != Mode::OtaUpdate && !restarting()) {  // [Prompt 28]
        closeEq("ota");  // [Prompt 49a] OTA закриває екран «EQ + баланс» (до запамʼятовування режиму)
        closeFileList("ota");  // [P17b] ... і список файлів Player
        s_otaPrevMode = s_mode;
        s_otaAbortPending = false;
        publishOtaProgress(0);  // спершу 0, потім режим: екран не покаже старий відсоток
        s_mode = Mode::OtaUpdate;
        s_phase = Phase::None;  // Settle скасовано
        applyHardwareMute(true);  // desiredMute() уже true; мʼют ПЕРЕД зупинкою потоку ([P47a]: з очікуванням згасання)
        stopStream();
        lineRelease();  // [Prompt 47c] звільнити RAM проходу (≈ 21 КБ) для OTA; мʼют — desiredMute()
        publishState();
        APP_LOG("OTA begin, mode %s -> OtaUpdate\n", modeName(s_otaPrevMode));
        ok = true;
    }
    xSemaphoreGiveRecursive(s_lock);
    return ok;
}

void AppController::setOtaProgress(uint8_t percent) {
    if (percent > 100) {
        percent = 100;
    }
    // Читання без мʼютекса: хибне значення безпечне (пропущений чи зайвий кадр).
    if (!s_started || s_mode != Mode::OtaUpdate || percent == s_otaPubPercent) {
        return;
    }
    publishOtaProgress(percent);
}

void AppController::otaFailed(const char* reason) {
    APP_LOG("OTA failed: %s\n", reason != nullptr ? reason : "?");
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        s_otaAbortPending = true;
        return;
    }
    leaveOtaLocked();
    xSemaphoreGiveRecursive(s_lock);
}

// [Prompt 48c] ДОДАНО: «тихий» перезапуск для викликачів поза контролером. Блокує ЛИШЕ викликаючу задачу
// (vTaskDelay-опитування прапорця s_restartReady, який піднімає restartService() у задачі контролера); мʼютекс
// тримається тільки на час запуску послідовності (радіо згасає до kRadioMuteWaitMs, як у beginRestart()).
bool AppController::prepareForRestart() {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    // Якщо перезапуск уже веде сам контролер (довге POWER), він скине пристрій без нашої участі: чекаємо цього
    // (до таймауту), а не повертаємо «готово», щоб викликач не перезапустився раніше за тиху послідовність.
    const bool selfDriven = restarting() && !s_restartExternal;
    if (!restarting()) {
        beginRestart(true);
    }
    xSemaphoreGiveRecursive(s_lock);
    (void)selfDriven;  // використовується лише в APP_LOG (при APP_CONTROLLER_DEBUG == 0 — без попередження)

    const uint32_t t0 = millis();
    while (!s_restartReady) {
        if (static_cast<uint32_t>(millis() - t0) >= cfg::kPrepareRestartWaitMs) {
            APP_LOG("prepareForRestart: timeout (%s)\n", selfDriven ? "controller-driven restart" : "not ready");
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

// [Prompt 18] ДОДАНО: команди з вебу
WebCmdResult AppController::runWebCommand(const WebCommand& cmd, const char** reasonOut) {
    if (reasonOut != nullptr) {
        *reasonOut = nullptr;
    }
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        if (reasonOut != nullptr) {
            *reasonOut = "busy";
        }
        return WebCmdResult::Busy;
    }
    const char* why = nullptr;
    const WebCmdResult r = execWebCommandLocked(cmd, why);
    xSemaphoreGiveRecursive(s_lock);
    if (reasonOut != nullptr) {
        *reasonOut = why;
    }
    return r;
}

// [Prompt 28] ДОДАНО: офлайн-режим
bool AppController::startOffline() {
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    const bool ok = startOfflineLocked();
    if (ok) {
        publishState();
        if (s_persistNeeded) {
            persist();
            s_persistNeeded = false;
        }
    }
    xSemaphoreGiveRecursive(s_lock);
    return ok;
}

// [Prompt 47c] ДОДАНО: живий пресет EQ поточного зовнішнього входу (викликає веб-обробник /api/eq)
bool AppController::applyLineEq(uint8_t input, const int8_t gains[eq_cfg::kBandCount]) {
#if LINE_PATH_ENABLE
    if (!s_started || s_lock == nullptr ||
        xSemaphoreTakeRecursive(s_lock, pdMS_TO_TICKS(cfg::kLockTimeoutMs)) != pdTRUE) {
        return false;
    }
    if (inputs_cfg::usesLinePath(input) && input == s_input && LinePath::isReady()) {  // [P6] входи 1..3 (в т.ч. Плеєр) — прохід
        LinePath::setEqAllDb(gains);  // неблокуюче; діє й до старту проходу
        APP_LOG("line EQ preset applied live (input %u)\n", static_cast<unsigned>(input));
    }
    xSemaphoreGiveRecursive(s_lock);
#else
    (void)input;
    (void)gains;
#endif
    return true;
}

bool AppController::begin() {
    if (s_started) {
        return true;
    }

    // ПЕРШИМ ділом: до цього AppState::begin() ніхто не викликав.
    if (!AppState::begin()) {
        Serial.println("[APP] AppState::begin failed");
        return false;
    }
    // [Prompt 11] StationStore не залежить від AppState (порядок байдужий), але
    // МАЄ бути готовий до читання Settings.lastStation нижче (обрізання індексу
    // за stationCount()). Збій не фатальний: без станцій Radio просто мовчить.
    if (!StationStore::begin()) {
        Serial.println("[APP] StationStore::begin failed or empty: no stations");
    }
    if (!EventBus::isReady()) {
        Serial.println("[APP] EventBus is not ready");
        return false;
    }
    s_lock = xSemaphoreCreateRecursiveMutex();
    if (s_lock == nullptr) {
        Serial.println("[APP] mutex create failed");
        return false;
    }

    // Налаштування — лише з Settings; гучність обрізаємо за audio_cfg::kVolumeUiMin..kVolumeUiMax
    // (Settings діапазон гучності не валідує).
    // [Prompt 21b/46a] Гучності профілів усіх входів — у таблицю контролера, робоча гучність — з профілю
    // останнього активного входу. Пресети EQ профілів лишаються в Settings (контролер їх не копіює).
    const Settings st = SettingsStore::snapshot();
    for (uint8_t i = 0; i < defaults::kInputCount; ++i) {
        s_volumes[i] = st.profiles[i].volume;
    }
    // [Prompt 39] Маска входів — ДО вибору s_input: lastInput, вимкнений (або апаратно відсутній),
    // замінюється на перший доступний вхід (радіо).
    s_inputMask = settings_cfg::normalizeInputMask(st.inputEnabledMask);
    s_input = inputAvailable(st.lastInput) ? st.lastInput : firstAvailableInput();
    s_station = (st.lastStation < stationCount()) ? st.lastStation : 0;
    loadActiveFromProfile(s_input);  // [P47a] також виставляє цифрове послаблення радіо (DSP у мʼюті)
    s_userMute = st.lastMute;
    s_target = AdjustTarget::Volume;
    s_menuCtx = MenuContext::None;
    s_menuSel = 0;
    s_phase = Phase::None;
    s_mode = Mode::Standby;  // до завершення старту — тиша (desiredMute() == true)

    // Спершу тиша, потім решта. [P47a] Цифровий мʼют радіо (DSP стартує замʼюченим) + чип.
    s_hwMute = false;
    applyHardwareMute();

    // [Prompt 39] Причина скидання: подача живлення / brownout (cfg::kColdStartResetReasons) —
    // стартуємо у Standby, як після POWER. Інші причини (ESP.restart(), паніка, watchdog, ...) —
    // як раніше (kBootInStandby = false -> увімкнутись і відновити lastInput/lastStation).
    const esp_reset_reason_t resetReason = esp_reset_reason();
    const bool coldStart = cfg::kStandbyOnColdStart && cfg::isColdStartReason(resetReason);
    if (coldStart) {
        APP_LOG("cold start (reset reason %d) -> standby\n", static_cast<int>(resetReason));
    } else {
        APP_LOG("reset reason %d (not a cold start)\n", static_cast<int>(resetReason));
    }

    if (cfg::kBootInStandby || coldStart) {
        APP_LOG("boot in standby\n");
        // [Prompt 48a / D2a] Реле не чіпаємо (лишається в Computer після input_selector::begin()), тиша: профіль
        // входу застосується повністю при виході зі standby.
    } else {
        powerOnTransition();  // режим, реле / старт проходу + профіль, playUrl для Radio, розмʼют у tick()
    }
    publishState();

    BaseType_t ok = xTaskCreatePinnedToCore(taskMain, "app_ctrl", cfg::kTaskStackBytes, nullptr,
                                            cfg::kTaskPriority, nullptr, cfg::kTaskCore);
    if (ok != pdPASS) {
        Serial.println("[APP] task create failed");
        return false;
    }

    s_started = true;
    APP_LOG("ready: mode=%s input=%u station=%u vol=%d mute=%d inputMask=0x%02X\n", modeName(s_mode),
            static_cast<unsigned>(s_input), static_cast<unsigned>(s_station),
            static_cast<int>(s_volume), s_userMute ? 1 : 0, static_cast<unsigned>(s_inputMask));
    return true;
}
