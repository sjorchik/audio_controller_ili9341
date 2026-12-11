# Підсилювач: STBY і апаратний MUTE (P12a)

## Проводка й піни

| Сигнал | GPIO | Напрямок | Рівні | Примітка |
|---|---:|---|---|---|
| STBY | 46 (`pins::kAmpStby`) | вихід S3 | 1 = працює, 0 = standby | strapping-пін; рекомендовано 10 кОм до GND |
| MUTE | 21 (`pins::kAmpMute`) | вихід S3 | 1 = грає, 0 = мют (`amp_cfg::kMuteRunLevelHigh`) | колишній `kBtnUp`; **потрібен резистор 10 кОм GPIO21 → GND** (мют до старту прошивки й під час скидання) |

GPIO21 більше не кнопка: рядок UP прибрано з `input/buttons.cpp`. `Action::UP` лишився в `enum` (IR / веб).
Рівень 3,3 В має бути сумісним із входом MUTE підсилювача (перевірити за документацією на конкретний модуль).

## Послідовності (`core/amp_sequence`, виконує `AppController`)

| Подія | Кроки |
|---|---|
| Холодний старт | `AmpStandby::begin()` (перший рядок `setup()`): MUTE = 0, потім STBY = 0; пристрій у standby |
| Вхід у standby | MUTE = 0 негайно → (радіо згасає ≤ 60 мс) → зупинка потоку / проходу → пауза `kMuteSettleMs` від MUTE = 0 + `kAmpOffDelayMs` → STBY = 0 |
| Вихід зі standby | STBY = 1 (під цифровим мютом, MUTE = 0) → прогрів `kAmpWakeMs` → тракт готовий (ЦАП розмючений XSMT / прохід `Active`) безперервно `kAmpUnmuteDelayMs` → MUTE = 1 |
| «Тихий» перезапуск (POWER ≥ 3 с, веб reboot / factory-reset / wifi-reset, OTA, портал Wi-Fi) | MUTE = 0 на початку `beginRestart()` → як standby → перед `ESP.restart()` ще раз безумовний MUTE = 0 (`AmpStandby::forceMute()`) |

Інваріанти (гарантує `amp_sequence::Machine`, перевірено `test/amp_sequence_test.cpp`):
MUTE не знімається при STBY = 0; STBY не падає при знятому MUTE; STBY не піднімається при знятому MUTE.
MUTE знімається один раз за вмикання; пауза радіо / зміна входу його не опускають (поза обсягом P12a).

`FEATURE_AMP_MUTE` = 0: GPIO21 не чіпається, поведінка STBY ідентична P23c (перевірено тестом проти еталона старої логіки).

## Константи (`config/amp_config.h`, підбираються на слух по одній)

`kMuteSettleMs` = 60, `kAmpOffDelayMs` = 200, `kAmpWakeMs` = 400, `kAmpUnmuteDelayMs` = 150 — стартові припущення.
Лог (`AMP_DEBUG` = 1): `[AMP] t=<мс> mute on | stby off | stby on | unmute`.
