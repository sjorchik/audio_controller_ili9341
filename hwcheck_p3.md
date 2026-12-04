# hwcheck_p3 — перевірка екрана Player на залізі

Репозиторій: `C:\Users\HOME\Desktop\audio_controller_ili9341`. Команди — PowerShell з кореня репозиторію.
Не вмикайте `MEDIA_LINK_TEST` і `LINE_PATH_TEST` одночасно. Після перевірки поверніть тимчасові прапорці в 0.

## 0. Застосувати правки
```
python tools/apply_p3.py --check
python tools/apply_p3.py
```
Очікується: `OK` для 4 файлів, потім `PATCH` для 4 файлів, `DONE`. Нові файли (скопіювати в репозиторій):
`src/config/player_screen_config.h`, `src/ui/player_view.h`, `src/ui/player_view.cpp`, `test/player_view_test.cpp`, `tools/apply_p3.py`.

## 1. Тести на ПК, збірка, старт
```
g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I src test/player_view_test.cpp src/ui/player_view.cpp -o player_view_test
./player_view_test
```
(якщо MinGW без sanitizer — приберіть `-fsanitize=...`). Очікується `OK: 1802 checks` (після ескізів піктограм).
```
pio run
pio run -t upload
pio device monitor
```
Збірка має пройти. ЯКЩО помилка про `LinkState::` / `media_proto::Source::…` / `PlayState::…` / `BtStatus::Connected` —
надішліть `core/media_state.h` і `core/media_protocol.h`: виправляються дві функції `pvSrc` / `pvPhase` та умова в `drawPlayerOnline`.
Старт: радіо, Computer, Aux — екрани такі ж, як раніше (VU на місці).

## 2. Player, модуль вимкнений
Вхід Player (DOWN / енкодер). Очікується: тег «Вхід», «Player», бурштиновий «Немає зв'язку», VU-смуг НЕМАЄ.
Увімкніть модуль: за ≈1–3 с екран переходить на плеєр. У Serial: `[PLAYER] ui link=… online=…`.

## 3. Модуль грає з SD
Очікується: тег `SD`, праворуч піктограми shuffle / repeat / ▶ і «n / N»; назва треку великим, виконавець нижче меншим;
смуга прогресу й «мм:сс … мм:сс» рухаються раз на секунду, без миготіння решти екрана.

## 4. Довга назва / виконавець
Трек із довгою назвою і виконавцем: обидва рядки прокручуються (marquee), на кінцях без розривів UTF-8; символи поза шрифтом — `?`.

## 5. Пауза
Коротке OK: піктограма ❚❚, смуга й час приглушені, час НЕ біжить; ще раз OK — біжить далі.

## 6. Джерела
Довге утримання OK: SD → USB → BT → SD. Тег змінюється. BT з телефоном: `BT <імʼя>`; без телефона — лише `BT`.
Під час скану: «Сканування...» на місці смуги.

## 7. Помилка модуля
Оберіть USB без флешки: на ≈3 с на місці виконавця бурштиново «Немає носія», потім виконавець повертається.
Вхід на Player зі старою помилкою в модулі НЕ повинен показувати банер.

## 8. Shuffle / repeat
Змініть з консолі `media.*` (`MEDIA_LINK_TEST` = 1; точні команди — з вашого hwcheck_p1.md; у контракті це `SHUF,<0|1>`, `REP,<0|1|2>`).
Очікується: shuffle світліє / тьмяніє; repeat 0 тьмяний, 1 — зі «1», 2 — звичайний світлий.

## 9. Виміри
Тимчасово: `DISPLAY_PERF` = 1 (`src/config/display_config.h`), `WEB_TRACE` = 1 (`src/config/web_server_config.h`). Зберіть, прошийте.
Зніміть ≈ 60 с на радіо і ≈ 60 с на Player, що грає. Надішліть: рядки DISPLAY_PERF (avg / max малювання й push, «перевищень періоду»);
рядки `[TASK] … internal heap free=… min=… largest=…` і таблицю `[TASK]` (кожні 30 с; потрібен мінімум вільного стека
`display` і `PeriodicTask`) на вході Player.

## 10. 10+ хвилин
Player грає 10+ хв: збоїв, перезапусків, `Stalled`, ростучих лічильників помилок немає; прогрес не «стрибає» назад.

## Що надіслати назад
Результат кожного кроку (OK / що не так), фото екрана для кроків 3, 4, 6, 7 (колір на фото спотворюється), лог із кроку 9,
вивід `player_view_test`. Після перевірки: `DISPLAY_PERF` = 0, `WEB_TRACE` = 0.
