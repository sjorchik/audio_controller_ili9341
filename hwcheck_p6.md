# hwcheck_p6 — звук Player: вхід 3 через line_path, реле GPIO2 (HIGH = Player)

Усе нижче НЕ перевірено чатом (немає заліза й PlatformIO). Результати вимірів надсилайте назад як є, без округлень.

## 0. Застосувати файли (корінь проєкту audio_controller_ili9341; однакові відносні шляхи)
Скопіюйте з outputs: `src/config/pins.h`, `src/config/inputs_config.h`, `src/config/input_selector_config.h`,
`src/audio/input_selector.{h,cpp}`, `src/core/input_route.{h,cpp}`, `test/input_route_test.cpp`,
`test/stubs/config/defaults.h` (ЛИШЕ для ПК-тесту), `tools/apply_p6.py`.

## 1. Тести на ПК, збірка, старт (PowerShell)
```
python tools\apply_p6.py
g++ -std=c++17 -Wall -Wextra -I test\stubs -I src test\input_route_test.cpp src\core\input_route.cpp -o irt.exe ; .\irt.exe
pio run
pio run -t upload
pio device monitor
```
Очікуєте: `patched src/core/app_controller.cpp (6 edits)`; `OK: 136 checks`; збірка без нових попереджень; старт без перезавантажень.
`anchor count != 1` — файл НЕ змінено; надішліть текст помилки й рядки навколо `routeInput()` / `lineReleaseDone()`.
У лозі на старті: `[SEL] relay pins=1/2 activeHigh=1/1 -> Computer`.
Перевірте регресію: Radio / Computer / Aux працюють як раніше (звук, EQ, мют, VU).

## 2. Піни без реле (мультиметр відносно GND)
Виберіть по черзі входи та дивіться лог і напругу:
| вхід | лог `[SEL]` | GPIO1 | GPIO2 |
|---|---|---|---|
| Computer (1) | `input=1 relay=off player=off` | ≈ 0 В | ≈ 0 В |
| Aux (2) | `input=2 relay=on player=off` | ≈ 3,3 В | ≈ 0 В |
| Player (3) після Computer | `input=3 relay=off player=on` | ≈ 0 В (не чіпається) | ≈ 3,3 В |
| Player (3) після Aux | `input=3 relay=on player=on` | ≈ 3,3 В (не чіпається) | ≈ 3,3 В |
| Radio (0) | рядка `[SEL]` немає | як було | як було |
Надішліть заповнену таблицю з виміряними напругами.

## 3. Player при працюючому модулі, `LVL` мінімальний
Дані модуля: `docs/UART_CONTRACT.md` (команда `LVL,<bt|sd|usb>,<−40..0>`). `LINE_PATH_TEST` і `MEDIA_LINK_TEST` не вмикайте
разом (обидва читають Serial). Щоб виставити `LVL`: консоль самого модуля (media_esp32) або тимчасово `MEDIA_LINK_TEST 1`,
`LINE_PATH_TEST 0` у `features.h` / `line_path_config.h` з повторною прошивкою (потім поверніть).
1. Модуль на мінімальному `LVL` (−40 для вибраного джерела), увімкніть відтворення.
2. Виберіть Player: у лозі `[APP] line: Off -> Starting`, `... -> Active`, `[SEL] input=3 ...`; звук є.
3. Перевірте: гучність входу 3 (енкодер), EQ (довге утримання енкодера), баланс, мют (клік енкодера); VU — як є на екрані
   (екран Player змінюється в P3; зараз може показувати «Немає зв'язку» — це очікувано).
4. Надішліть лог від вибору Player до звуку.

## 4. Підйом `LVL` ступенями з контролем рівня
Для кожного ступеня (наприклад −40, −30, −20, −10, 0) на вході Player знімайте `lp.stat` (потрібен `LINE_PATH_TEST 1`):
`peakLeftDbfs` / `peakRightDbfs` (пік входу) і `clipCount`. Якщо `clipCount` росте або пік входу близький до 0 дБFS на
помірному `LVL` — ЗУПИНІТЬСЯ й не піднімайте далі: потрібен дільник перед розділовим конденсатором (прохід програмно не
послаблюється). Номінали дільника без схеми не пропонуються — надішліть схему входу PCM1808 й опір виходу модуля.
Надішліть таблицю `LVL -> peakIn L/R, clipCount`.

## 5. Перемикання й standby
Послідовність: Radio -> Player -> Computer -> Aux -> Player -> Radio, потім POWER на Player і вихід зі standby.
Дивіться лог `[APP] line: ...`, `[SEL] ...`, відсутність `FAILED` / `Stalled`. Клацання на реле — спостереження за слухом,
НЕ гарантія. При Player -> Computer / Aux є одне перемикання реле 2 під мютом; опишіть, що чули.

## 6. Модуль вимкнений / `Offline`
Виберіть Player без модуля: у лозі немає `line: FAILED` і `Stalled`, немає спаму (рядки `[PLAYER] ... ignored: link Offline` —
не частіше за 5 с). Звук — тиша або шум АЦП (це очікувано). Надішліть лог 30 с.

## 7. Виміри на вході Player (≥ 30 с після вибору; Wi-Fi + лінк + погода)
1. Вільна внутрішня RAM: рядок `[WX] free before` (і `lp.heap`, якщо є).
2. Мінімум вільного стека задач: таблиця `[TASK]` (`WEB_TRACE`), особливо задачі UI / web (після P2 `snapshot()` +268 Б).
3. `lp.stat`: `maxProcess` (мкс) за 10 смуг EQ на Player (бюджет ≈ 670 мкс; на 10 смугах ще не вимірювалось), `clipCount`, піки входу.

## 8. Тривалість
10+ хв відтворення на Player: без `Stalled` / `FAILED`, без дрейфу `maxProcess`.

## Що надіслати назад
Таблицю п. 2, лог п. 3 і п. 6, таблицю п. 4, виміри п. 7, спостереження п. 5 і 8, виводи `pio run` (RAM / Flash).
