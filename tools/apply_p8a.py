#!/usr/bin/env python3
"""P8a: правки великих існуючих файлів (запускати з кореня репозиторію audio_controller_ili9341).

  python tools/apply_p8a.py            # застосувати
  python tools/apply_p8a.py --check    # лише перевірити, що всі фрагменти знайдено рівно по 1 разу

Змінює: src/core/app_controller.h, src/core/app_controller.cpp, src/net/web_server.cpp, docs/web_api.md.
Кожна правка — assert text.count(old) == 1. Закінчення рядків (CRLF / LF) файлу зберігаються. Повторний запуск
(вже застосовано) нічого не ламає: такі правки пропускаються з повідомленням.
"""
import sys

CHECK = '--check' in sys.argv


def patch(path, pairs, append=None):
    raw = open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    for name, old, new in pairs:
        if new in text:
            print(f'  [skip] {path}: {name} (вже застосовано)')
            continue
        n = text.count(old)
        assert n == 1, f'{path}: {name}: знайдено {n} збігів замість 1'
        text = text.replace(old, new)
        print(f'  [ok]   {path}: {name}')
    if append is not None:
        marker = append[0]
        if marker in text:
            print(f'  [skip] {path}: додавання розділу (вже є)')
        else:
            if not text.endswith('\n'):
                text += '\n'
            text += append[1]
            print(f'  [ok]   {path}: додано розділ')
    if not CHECK:
        out = text.replace('\n', '\r\n') if crlf else text
        open(path, 'w', encoding='utf-8', newline='').write(out)


# ---------------------------------------------------------------------------------------------
# app_controller.h: WebCmdType::MediaPlayFile (лише в кінець enum)
# ---------------------------------------------------------------------------------------------
patch('src/core/app_controller.h', [
    ('enum MediaPlayFile',
     "    MediaRepeat,       // value = 0 вимк | 1 трек | 2 усе (REP)\n};",
     "    MediaRepeat,       // value = 0 вимк | 1 трек | 2 усе (REP)\n"
     "    // [P8a] Запуск файлу зі списку (PLAYFILE). value = (id списку << 16) | індекс (0-базний, 0..65534);\n"
     "    // flag = id задано (інакше біти id ігноруються). Причини відмови (reasonOut): standby, ir_learn_active, wifi_setup,\n"
     "    // not_player_input, link_not_online, list_not_ready, stale_list (NotAllowed), out_of_range (OutOfRange), busy.\n"
     "    MediaPlayFile,\n};"),
])

# ---------------------------------------------------------------------------------------------
# app_controller.cpp: нова гілка у execWebCommandLocked (перед радіо-блоком PlayerPlay / PlayerPause / PlayerToggle)
# ---------------------------------------------------------------------------------------------
NEW_CASE = '''        case WebCmdType::MediaPlayFile: {  // [P8a] запуск файлу зі списку media-модуля (вхід Player)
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
            PLAYER_LOG("web playfile %u sent\\n", static_cast<unsigned>(fileIndex));
            break;
        }

'''
ANCHOR = ("        case WebCmdType::PlayerPlay:\n"
          "        case WebCmdType::PlayerPause:\n"
          "        case WebCmdType::PlayerToggle: {\n"
          "            if (!webRadioGate(why)) return WebCmdResult::NotAllowed;\n")
patch('src/core/app_controller.cpp', [
    ('case MediaPlayFile', ANCHOR, NEW_CASE + ANCHOR),
])

# ---------------------------------------------------------------------------------------------
# web_server.cpp: include + реєстрація (settings -> СПИСОК -> media -> radio)
# ---------------------------------------------------------------------------------------------
patch('src/net/web_server.cpp', [
    ('include web_api_media_list.h',
     '#include "net/web_api_media.h"    // [P4a] registerMediaPlayerRoutes()\n',
     '#include "net/web_api_media.h"    // [P4a] registerMediaPlayerRoutes()\n'
     '#include "net/web_api_media_list.h"  // [P8a] registerMediaListRoutes()\n'),
    ('registerMediaListRoutes у групі',
     "    registerMediaSettingsRoutes(server);  // [P5a]\n"
     "    registerMediaPlayerRoutes(server);    // [P4a]\n",
     "    registerMediaSettingsRoutes(server);  // [P5a]\n"
     "    registerMediaListRoutes(server);      // [P8a] GET /api/player/{list,folders}, POST /api/player/playfile — ПЕРЕД media\n"
     "    registerMediaPlayerRoutes(server);    // [P4a]\n"),
    ('коментар порядку',
     "//  2) media: GET /api/player, POST /api/player/{cmd,source,shuffle,repeat} — ПЕРЕД радіо;\n",
     "//  1б) [P8a] список файлів: GET /api/player/{list,folders}, POST /api/player/playfile — теж ПЕРЕД media (GET \"/api/player\"\n"
     "//     перехопив би /list); НЕ /api/player/play: цей маршрут належить радіо (§4.6);\n"
     "//  2) media: GET /api/player, POST /api/player/{cmd,source,shuffle,repeat} — ПЕРЕД радіо;\n"),
])

# ---------------------------------------------------------------------------------------------
# docs/web_api.md
# ---------------------------------------------------------------------------------------------

SECTION20 = r'''
## 20. Список файлів і запуск файлу: `/api/player/list`, `/api/player/folders`, `/api/player/playfile` (P8a)

Media-модуль (протокол UART v5, прошивка модуля ≥ 1.1.0) віддає список файлів активного носія (SD або USB). Пристрій сам
завантажує його у фоні (кеш у PSRAM) щойно модуль повідомив про новий список — **вхід Player для цього не потрібен** — і
віддає веб-клієнту сторінками. Завантаження не блокує запити: поки воно триває, `ready` = `false`.

**Увага (відхилення від початкового плану):** запуск файлу — `POST /api/player/playfile`, а **не** `/api/player/play`:
`POST /api/player/play` уже керує **радіо** (§4.6) і зайнятий.

**Індекси скрізь 0-базні** (перший файл = 0). `GET /api/player` має `track` 1-базний («3 / 12»): поточний файл у списку —
`cur` (§18.1), `cur + 1 == track` (при SCOPE «усі файли»). Порядок файлів — порядок скану модуля (як «наступний» при вимкненому
shuffle).

### 20.1. `GET /api/player/list?offset=N&limit=M`

Завжди `200`, `Cache-Control: no-store`; не залежить від активного входу, standby й OTA.

```json
{"id": 3, "ready": true, "truncated": false, "total": 1235, "offset": 0,
 "items": [{"i": 0, "n": "Intro", "f": 0}, {"i": 1, "n": "Song, one", "f": 0}]}
```

| Поле | Тип | Значення |
|---|---|---|
| `id` | int | версія списку (`LISTID` модуля, 1..65535; 0 — списку немає). Змінилась → список перечитати |
| `ready` | bool | `true`, коли список завантажено цілком. Поки `false` — `total` = 0, `items` порожній |
| `truncated` | bool | список неповний: модуль обрізав його (замала арена списку, ≈ 380 треків при іменах по 40 Б) або кеш пристрою не вмістив усього. `total` — скільки треків є в кеші |
| `total` | int | кількість треків у кеші (при `ready` = `false` — 0) |
| `offset` | int | відступ запиту (як передано) |
| `items[].i` | int | індекс треку (0-базний) — його приймає `playfile` |
| `items[].n` | string | ім'я файлу без `.mp3` (UTF-8, до 96 Б, JSON-екрановане; керувальні символи замінено пробілом) |
| `items[].f` | int | індекс папки зі `GET /api/player/folders`; поля немає, якщо папку не визначено |

- `limit`: `1..50`, за замовчуванням `50`. **Записів може бути менше за `limit`** (великі імена не вміщаються в буфер ≈ 4 КБ):
  продовжуйте з `offset + items.length`. `offset` поза межами → порожній `items` (200).
- Помилки: `400 invalid_value` (`field` = `offset` або `limit`: не число, мінус, `limit` = 0 або > 50); `503 busy` (м'ютекс лінка
  зайнятий довше 20 мс — повторіть).
- Лінк не `online`, модуль без списку, SD / USB не вибрано або іде скан → `ready` = `false`, порожньо.

### 20.2. `GET /api/player/folders?offset=N&limit=M`

Завжди `200`. Папка = суцільний діапазон власних файлів (піддерева в діапазон батька не входять; папки без власних файлів
немає). Діапазони не перекриваються й покривають `0..total-1`.

```json
{"id": 3, "ready": true, "total": 3, "offset": 0,
 "folders": [{"i": 0, "n": "/", "from": 0, "count": 12}, {"i": 1, "n": "Rock", "from": 12, "count": 40}]}
```

`n` — остання компонента шляху (`"/"` для кореня, до 48 Б), `from` — індекс першого файлу, `count` — кількість файлів.
`offset` / `limit` — як у §20.1 (доповнення до початкового плану: обмежений буфер; зазвичай усі папки в одній сторінці).
Помилки — ті самі.

### 20.3. `POST /api/player/playfile`

Тіло: `{"index":N}` або `{"index":N,"id":M}`; `N` — `i` з `list` (0..65534); `M` — `id` зі `list` (рекомендовано: тоді застарілий
список розпізнається). Відповідь `200 {"ok":true}` = «PLAYFILE прийнято в чергу відправки модулю»; підтвердження немає, результат
видно в наступному `GET /api/player` (`track`, `title`, `state`). Не частіше одного запиту на 300 мс.

Помилки (формат §1.1):

- `400`: `no_body`; `invalid_json` (синтаксис, дублікат ключа); `unknown_field` (`field` = `"unknown"`); `missing_field`
  (`field` = `index`); `invalid_value` (`field` = `index` або `id`: не ціле без знака, `id` = 0 або > 65535);
  `out_of_range` (`field` = `index`: `index` ≥ `total` кешу або > 65534). `413 body_too_large`.
- `409` (§1.2): `standby`, `ota_in_progress`, `ir_learn_active`, `wifi_setup`, `not_player_input` (активний не вхід 3),
  `link_not_online`, **`list_not_ready`** (список ще не завантажено), **`stale_list`** (`id` ≠ чинному `id` кешу: список змінився —
  перечитайте `list`).
- `503 busy`: контролер зайнятий, черга команд до модуля повна або `playfile` частіше ніж раз на 300 мс.

**Обмеження `stale_list`.** Підтвердження від модуля немає, тому `409 stale_list` повертається лише тоді, коли пристрій **уже знає**
про зміну (`id` кешу інший). Якщо список змінився, а пристрій ще не отримав новий `LISTID`, `playfile` піде модулю з `id` кешу, модуль
відповість `ERR stale_list`: у `GET /api/player` зросте `errCount`, `errCode` = `"stale_list"`, а пристрій сам перезапитає
список — `id` у `GET /api/player/list` зміниться, `ready` на час завантаження стане `false`.

Приклади:

```
curl -s "http://192.168.0.108/api/player/list?offset=0&limit=20"
curl -s http://192.168.0.108/api/player/folders
curl -s -X POST http://192.168.0.108/api/player/playfile -H "Content-Type: application/json" -d '{"index":27,"id":3}'
   -> 200 {"ok":true}
curl -s "http://192.168.0.108/api/player/list?limit=51"
   -> 400 {"ok":false,"error":"invalid_value","field":"limit"}
curl -s -X POST http://192.168.0.108/api/player/playfile -d '{"index":5000}'
   -> 400 {"ok":false,"error":"out_of_range","field":"index"}   (при завантаженому списку коротшому за 5001)
curl -s -X POST http://192.168.0.108/api/player/playfile -d '{"index":1}'   (радіо)
   -> 409 {"ok":false,"error":"not_player_input"}
```
'''

patch('docs/web_api.md', [
    ('шапка P8a',
     "**P4a: media-плеєр (вхід Player: SD / USB / Bluetooth) — `GET /api/player` і `POST /api/player/{cmd,source,shuffle,repeat}` (§18).**\n",
     "**P4a: media-плеєр (вхід Player: SD / USB / Bluetooth) — `GET /api/player` і `POST /api/player/{cmd,source,shuffle,repeat}` (§18).**\n"
     "**P8a: список файлів SD / USB — `GET /api/player/list`, `GET /api/player/folders`, `POST /api/player/playfile` (§20); у `GET /api/player` нове поле `cur` (§18.1). Пристрій вимагає media-модуль з протоколом UART v5 (прошивка ≥ 1.1.0); зі старішим модулем `link` = `incompatible`.**\n"),
    ('таблиця маршрутів',
     "| POST | `/api/player/bt` | §19 |\n",
     "| POST | `/api/player/bt` | §19 |\n"
     "| GET | `/api/player/list`, `/api/player/folders` | §20 |\n"
     "| POST | `/api/player/playfile` | §20 |\n"),
    ('link incompatible',
     "| `link` | string | звʼязок із модулем: `offline` / `handshake` / `online` / `incompatible` |",
     "| `link` | string | звʼязок із модулем: `offline` / `handshake` / `online` / `incompatible` (модуль не з протоколом v5, тобто прошивка < 1.1.0) |"),
    ('приклад cur',
     ' "errCode": "", "fw": "1.2.3"}',
     ' "errCode": "", "fw": "1.2.3", "cur": 2}'),
    ('рядок cur',
     "| `fw` | string | версія прошивки модуля |\n",
     "| `fw` | string | версія прошивки модуля |\n"
     "| `cur` | int | (P8a) 0-базний індекс поточного треку у списку §20 (`GET /api/player/list`); `-1` — невідомо (список не готовий, не SD / USB, не Player, SCOPE «папка» без однозначного збігу папки). Є завжди |\n"),
], append=("## 20. Список файлів і запуск файлу", SECTION20))
