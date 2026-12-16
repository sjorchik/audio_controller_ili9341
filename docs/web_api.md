# HTTP API пристрою (ESP32-S3 Audio Controller)

Документ-контракт для фронтенду. Опис ПОВНИЙ і самодостатній: C++ читати не треба.
Версія контракту: **P50a + D2b + P4a** (4 входи: Радіо, Computer, Aux, Player; цифровий баланс і EQ по входах, без аудіочіпів;
D2b: код помилки `inputNames` — `expected_array_of_inputs`, `enabledMask` до 15). Історія: Prompt 18 (прошивка
`1.0.0`, див. `GET /api/system`); семантику `station.name` уточнено в Prompt 20b; Prompt 25: поле станції `levelDb`
(§5); Prompt 29: кілька збережених Wi-Fi мереж (§7); Prompt 30: еквалайзер `GET` / `POST /api/eq` (§11);
Prompt 39: відключення входів `GET` / `POST /api/inputs` (§12), причина `409 input_disabled`; P46–P49: профіль входу =
{гучність, пресет EQ, баланс}, EQ і баланс по входах; P48a: аудіочіпи вирізано, 3 логічні входи;
**P50a: з контракту прибрано застарілі поля й заглушки (§14), додано `GET /api/balance` (§13) і `menuContext`
у `GET /api/status` (§2).** V2: чутливість VU по входах — `GET` / `POST /api/vu` (§15) і поле `vuSens` у
`GET /api/status` (§2); профіль входу доповнено чутливістю VU (§1.3). V3 (веб-інтерфейс «Налаштування → Входи», перевірено на залізі 2026-10-22): фронтенд використовує `GET` / `POST /api/vu` (§15); сам контракт не змінювався.
E1–E4: еквалайзер — діапазон ±18 дБ на смугу, 10 смуг, набір частот обирається прапором збірки `EQ_BAND_SET` (§11); довжина масивів `gainsDb` / `freqHz` дорівнює кількості смуг прошивки. Поля й коди помилок `/api/eq` не змінювалися.
**P4a: media-плеєр (вхід Player: SD / USB / Bluetooth) — `GET /api/player` і `POST /api/player/{cmd,source,shuffle,repeat}` (§18).**
**P8a: список файлів SD / USB — `GET /api/player/list`, `GET /api/player/folders`, `POST /api/player/playfile` (§20); у `GET /api/player` нове поле `cur` (§18.1). Пристрій вимагає media-модуль з протоколом UART v5 (прошивка ≥ 1.1.0); зі старішим модулем `link` = `incompatible`** (на момент P8a; чинна вимога — у рядку P8f-b нижче).
**P8f-b: пристрій тепер вимагає протокол UART v6 (прошивка модуля ≥ 1.2.0; v5 більше не підтримується — модуль 1.1.x дає `link` = `incompatible`); `GET /api/player/folders` віддає глибину `d` у кожному записі (§20.2). Інші ендпоінти й поля не змінилися.**
**P16c: мапа IR підтримує два протоколи — RC5 / RC5X і Panasonic (Kaseikyo, 48 біт): нові поля `proto` / `code` у `GET /api/ir/actions`, `GET /api/ir/map` і `POST /api/ir/map/import`; відсутнє `proto` = RC5; формат мапи в NVS має версію 2 (§6). Маршрути, статуси навчання, коди й назви помилок не змінилися.**

## 1. Загальні правила

- **Адреса:** `http://audio.local/` (mDNS) або IP пристрою (`wifi.ip` з `/api/status`). Порт 80. HTTPS немає.
  У режимі точки доступу (AP `AudioCtrl-Setup`, captive portal) порт 80 займає портал налаштування Wi-Fi;
  цей API там **недоступний** (див. §10).
- **Формат:** тіла запитів і відповідей — JSON (UTF-8), крім `import`, `export` та `ota`. Для POST/PUT із JSON
  обовʼязково `Content-Type: application/json`. Кожна JSON-відповідь має `Cache-Control: no-store`.
- **Автентифікації немає.** Будь-хто в мережі може керувати пристроєм.
- **Приклади ілюстративні:** числа в прикладах JSON (обсяги памʼяті, RSSI тощо) — для ілюстрації формату.
  Межі звукових параметрів фіксовані: гучність `0..100`, баланс `−20..+20` дБ, смуга EQ `−18..+18` дБ; межі EQ
  (`minDb`, `maxDb`) віддає `GET /api/eq`, межі балансу — відповідь `400 out_of_range` (`min`, `max`). Чутливість VU
  (не звуковий параметр) — `−20..+20` дБ; її межі й крок віддає `GET /api/vu` (§15).
- **Успіх:** `{"ok":true,...}` (список станцій, `/api/status`, `/api/settings`, `/api/ir/actions`,
  `/api/ir/map`, `/api/ir/learn/status`, `/api/system`, `/api/eq` (GET), `/api/inputs` (GET), `/api/balance` (GET),
  `/api/vu` (GET) — без `ok`, самі дані).
- **Помилка:** `{"ok":false,"error":"<код>"[,"field":"<поле>"][,...]}` + HTTP-код. Код `error` — стабільний
  `snake_case`, його можна мапити на текст у UI. Виняток — `POST /api/settings` (§3.2), який повертає масив `errors`.
- **Невідомий шлях або метод** → `404 {"ok":false,"error":"not_found"}` (у т.ч. видалені маршрути, §14).
- **Невідоме поле в тілі** → `400 unknown_field` (друкарська помилка не вважається успіхом).
- **Ліміти тіла:** JSON-тіла ≤ 1024 байт (`413 body_too_large` інакше); `POST /api/ir/map/import` ≤ 8192 байт;
  `POST /api/stations/import` ≤ розміру файлу сховища (≈ 128 КБ); OTA — розмір вільного OTA-розділу.
- **Опитування стану:** `GET /api/status` дешевий; безпечний період — 1-2 с. Окремих push-каналів (WebSocket/SSE)
  немає. Під час навчання IR опитуйте `/api/ir/learn/status` (≈ 300-500 мс), під час OTA — `/api/status`
  (`mode:"OtaUpdate"`, `otaProgress`).
- **Одночасність:** сервер однозадачний (async_tcp); не відправляйте паралельно багато запитів, особливо запитів,
  які пишуть у flash (станції, імпорти, налаштування).

### 1.1. Коди відповідей, що повторюються

| HTTP | Коли |
|---:|---|
| 200 | успіх |
| 201 | створено (`POST /api/stations`) |
| 400 | помилка клієнта: невалідне значення, поза межами, `no_body`, `invalid_json`, `unknown_field` |
| 404 | немає такого шляху / станції / запису |
| 409 | операція зараз недопустима (стан пристрою, зайнято, список заповнений) |
| 413 | тіло завелике |
| 500 | внутрішня помилка / збій запису |
| 502 | (лише `POST /api/settings`) збій застосування (зарезервовано; зараз не виникає) |
| 503 | зайнято (мʼютекс контролера або іде перезапуск), `busy` |

### 1.2. Коли команди керування недоступні (HTTP 409)

Команди розділів §4, §13, §15 і §18 (`/api/power`, `/api/mute`, `/api/volume`, `/api/input`, `/api/player/*`,
`POST /api/balance` і `POST /api/vu` для активного входу) виконує головний контролер із тими самими правилами, що кнопки й пульт. Причина — у полі `error`:

| `error` | Причина |
|---|---|
| `standby` | пристрій у standby; дозволено лише `POST /api/power` (і зміни профілів неактивних входів, §12–§13, §15) |
| `ota_in_progress` | іде запис прошивки; усе, крім опитування, заборонено |
| `ir_learn_active` | іде навчання IR-кнопки; спершу `POST /api/ir/learn/cancel` |
| `not_radio_input` | команда плеєра/станції, а активний не вхід 0 (Radio) |
| `wifi_setup` | пристрій у режимі `WifiSetup` (потоку немає) |
| `no_stations` | список станцій порожній |
| `input_disabled` | `POST /api/input` на вхід, який вимкнено в налаштуваннях входів (§12) |
| `not_player_input` | команда media-плеєра (§18), а активний не вхід 3 (Player) |
| `link_not_online` | команда media-плеєра (§18), а звʼязок із модулем не `online` (немає модуля, рукостискання, несумісна версія) |

### 1.3. Профілі входів

Пристрій має **4 логічні входи**: `0` = радіо (WiFi Radio), `1` = Computer, `2` = Aux, `3` = Player
(media-модуль: SD / USB / Bluetooth, §18; налаштування — §19). Налаштування звуку
зберігаються в NVS **окремо для кожного входу**: профіль входу = `{гучність, пресет EQ (підсилення кожної смуги, §11), баланс, чутливість VU}`.
Бас / дискант / gain / loudness не існують (див. §14). Мʼют (`mute`) глобальний і в профіль не входить.
Чутливість VU (V2, §15) впливає лише на показ індикатора рівня, не на звук.

- `POST /api/volume` і `POST /api/balance` (без `input` або з `input` = поточний) працюють з профілем **поточного**
  входу: значення застосовується одразу й запамʼятовується для цього входу (запис у NVS — з дебаунсом).
- `/api/eq`, `/api/balance` і `POST /api/vu` приймають необовʼязковий `input` (0..3) (`GET /api/vu` віддає всі 4 входи одразу): тоді читається / змінюється профіль цього входу
  (для неактивного входу — лише запис у профіль, звук не змінюється; застосується при перемиканні на вхід).
- При перемиканні входу (`POST /api/input`, `POST /api/player/station` із `switchInput`, кнопки, пульт) і при виході зі
  standby пристрій під мʼютом застосовує профіль нового входу (гучність, EQ, баланс, чутливість VU), після чого розмʼючує звук;
  `GET /api/status` одразу показує `volume`, `balance` і `vuSens` нового входу.
- Гучність неактивних входів через API не читається й не змінюється (окремого ендпоїнта немає); EQ, баланс і чутливість
  VU — так (`input`).

---

## 2. Стан: `GET /api/status`

Повний знімок для Головної сторінки. Усі поля присутні завжди.

```json
{
  "mode": "Radio",
  "menuContext": "None",
  "standby": false,
  "input": 0,
  "inputName": "WiFi Radio",
  "inputs": [
    {"index": 0, "name": "WiFi Radio", "available": true},
    {"index": 1, "name": "Computer",   "available": true},
    {"index": 2, "name": "Aux",        "available": true},
    {"index": 3, "name": "Player",     "available": true}
  ],
  "volume": 35, "balance": 0, "vuSens": 0,
  "mute": false,
  "playing": true,
  "streamStatus": "Playing",
  "station": {"index": 4, "name": "Radio Station", "count": 23, "max": 100},
  "track": "Artist - Title",
  "wifi": {"connected": true, "apMode": false, "ssid": "Home", "ip": "192.168.1.50", "rssi": -58},
  "brightness": 80, "displayFlipped": false,
  "otaProgress": 0,
  "heap": 180000, "psramFree": 7000000, "uptimeMs": 123456
}
```

Примітки до полів:

- `mode`: `Standby | Radio | ExternalInput | Menu | IrLearn | WifiSetup | OtaUpdate`. `Menu` = на пристрої відкрито
  екран меню (список станцій або «EQ + баланс»; який саме — у `menuContext`). `standby` = `mode == "Standby"`
  (зручніший булевий). Після **ввімкнення живлення** (холодний старт) пристрій завжди в `Standby`; після програмного
  перезапуску (`POST /api/system/reboot`, OTA, «тихий» перезапуск утриманням POWER) — як раніше, у робочому режимі.
- **`menuContext`** (P50a) — підрежим меню: `"None" | "StationList" | "EqBalance"`. Поза `mode == "Menu"` завжди
  `"None"`. `mode` лишається `"Menu"` для будь-якого контексту, тож щоб відрізнити список станцій від екрана EQ,
  дивіться `menuContext`. Невідоме майбутнє значення клієнт має трактувати як `"None"`.
- `inputName` — назва поточного входу (користувацька з налаштувань, інакше типова). `inputs[]` — усі **3** логічні
  входи з назвами; `available` — апаратна доступність (зараз завжди `true`); чи вхід **дозволено користувачем**
  (вимкнено в налаштуваннях), віддає `GET /api/inputs` (§12).
- `volume` — **цільова** гучність поточного входу, шкала **0..100** (під час плавного підйому після розмʼюту
  фактичний рівень може бути тихіше). `volume`, `balance` і `vuSens` — значення **профілю поточного входу** (§1.3); після
  перемикання входу вони одразу змінюються на значення нового.
- `balance` — баланс **активного входу**, дБ, ціле `−20..+20`; «+» = вправо (лівий канал послаблено), `0` = без
  змін. Окремо прочитати баланс будь-якого входу: `GET /api/balance` (§13).
- `vuSens` (V2) — чутливість VU **активного входу**, дБ, ціле `−20..+20` (`0` = нейтрально). Зсув рівня показу
  індикатора VU на дисплеї; на звук не впливає. Після перемикання входу одразу змінюється на значення нового. Окремо
  прочитати чутливість усіх входів і межі: `GET /api/vu` (§15).
- `mute` — мʼют, який зробив користувач (standby/переходи в нього не входять).
- `playing` — потік активний (Playing або Buffering).
- `streamStatus`: `Idle | Connecting | Buffering | Playing | Error | Reconnecting`. Оновлюється періодично
  (≈ раз на сотні мс), тож відразу після команди може відставати на кадр.
- `station.index` — **позиційний індекс** поточної станції; `station.name` — назва станції **зі списку станцій** для
  `station.index` (та сама, що в `GET /api/stations` і на дисплеї; після перейменування/переміщення/видалення у
  списку оновлюється за ≈ сотні мс без перемикання станції). Лише якщо назви у списку немає (порожній список, індекс
  поза межами), підставляється ICY-назва потоку, а за її відсутності — порожній рядок; `station.count` — кількість
  станцій; `station.max` — ємність списку. `track` — ICY-заголовок треку (UTF-8); порожній рядок, якщо немає.
  Поза входом Radio `station.name`/`track` порожні.
- `wifi.rssi` — дБм (0, якщо STA не підключена). Якщо звʼязок з роутером тимчасово пропав, відповідь все ще
  приходить (якщо ви в одній мережі), але `wifi.connected` буде `false`.
- `otaProgress` — 0..100; осмислений лише коли `mode == "OtaUpdate"`.
- `heap`, `psramFree` — вільні байти; `uptimeMs` — мс від старту.
- **Видалено в P50a:** обʼєкт `processor` (`type`, `ready`, `i2cErrors`, `capabilities.*`) і поля `bass`, `treble`,
  `gain`, `loudness` (§14). Шкала гучності фіксована: `0..100`; кількість входів — 3.

---

## 3. Налаштування

### 3.1. `GET /api/settings`

Збережені в NVS значення (можуть відрізнятися від поточного стану: `lastVolume` — що відновиться після
увімкнення; це гучність збереженого профілю входу `lastInput`, §1.3).

```json
{
  "inputNames": ["WiFi Radio", "Computer", "Aux", "Player"],
  "brightness": 80, "displayFlipped": false,
  "lastInput": 0, "lastStation": 4, "lastVolume": 35, "lastMute": false
}
```

Баланс і EQ профілів — не тут: `GET /api/balance` (§13) і `GET /api/eq` (§11).

### 3.2. `POST /api/settings`

Часткове оновлення: передайте лише потрібні поля (≥ 1). **Атомарно:** будь-яка помилка валідації → нічого не
застосовано.

| Поле | Тип / межі | Примітка |
|---|---|---|
| `brightness` | ціле 0..100 | застосовується одразу |
| `displayFlipped` | bool | застосовується одразу |
| `inputNames` | масив з **рівно 3** елементів | елемент `null` = не змінювати; рядок 1..31 байт UTF-8 без керувальних символів |

Будь-який інший ключ, зокрема колишні `processorType`, `bass`, `treble`, `balance`, `loudness`, відхиляється як
невідомий: `400`, `errors:[{"field":"bass","code":"unknown_field"}]` (§14).

Запит:

```json
{"brightness": 60, "inputNames": [null, "TV", null]}
```

Успіх `200`:

```json
{"ok": true,
 "results": {"brightness": {"applied": true}, "inputNames": {"applied": true}},
 "requiresRestart": []}
```

`requiresRestart` — зарезервований масив (зараз завжди порожній; лишено для сумісності форми відповіді).

Помилка валідації `400`:

```json
{"ok": false,
 "errors": [
   {"field": "brightness", "code": "out_of_range", "min": 0, "max": 100},
   {"field": "inputNames", "code": "invalid_name", "index": 1, "maxBytes": 31},
   {"field": "bass", "code": "unknown_field"}
 ]}
```

Коди `errors[].code`: `invalid_value` (не той тип / не ціле), `out_of_range` (+`min`,`max`), `unknown_field`,
`expected_array_of_inputs` (`inputNames` не масив або довжина ≠ кількості входів, зараз 4; D2b: замість `expected_array_of_3`), `invalid_name` (+`index`, `maxBytes`), `empty_request`.
Інші помилки тіла: `400 no_body | invalid_json`, `413 body_too_large`.

> Гучність, мʼют, вхід, баланс, standby — **не** тут, див. §4 і §13.

---

## 4. Керування (Prompt 18)

Усі команди — `POST`, відповідь `200`:

```json
{"ok": true,
 "state": {"mode": "Radio", "standby": false, "input": 0, "volume": 40, "mute": false, "stationIndex": 4}}
```

`state` — знімок **після** виконання команди. Поточний `streamStatus`/назву треку беріть з `GET /api/status`.
Усі команди ідемпотентні там, де це можливо (повторна «ввімкнути мʼют» нічого не ламає). Недопустимий стан →
`409` з кодом із §1.2. Контролер зайнятий → `503 busy` (повторіть). Баланс має власний формат відповіді (§13).

### 4.1. `POST /api/power`

`{"state":"on"|"off"|"toggle"}` — `on` = вийти зі standby, `off` = у standby. Вихід відновлює останній
вхід/станцію з плавним підйомом гучності; вхід у standby зупиняє потік і мʼютить. Працює в усіх режимах,
крім OTA/навчання IR. Помилки: `400 invalid_value` (`field:"state"`). Після холодного старту (подача живлення)
пристрій у standby: `on` виводить його звідти й відновлює останній вхід/станцію (якщо останній вхід вимкнено в §12 —
вмикається радіо).

### 4.2. `POST /api/mute`

`{"mute":true|false|"toggle"}` — цифровий мʼют (як клік енкодера). Помилки: `400 invalid_value`.

### 4.3. `POST /api/volume`

Рівно одне з полів:

- `{"value":N}` — абсолютна гучність `0..100` (для повзунка);
- `{"step":N}` — відносна зміна в одиницях цієї ж шкали, `-100..100`; результат обрізається до меж (не помилка).

Помилки: `400 out_of_range` (`field`,`min`,`max`), `400 invalid_value`, `400 conflicting_fields`,
`400 missing_field`. Значення стосується **поточного входу** і зберігається в його профілі (§1.3) з дебаунсом.
У мʼюті гучність змінюється, але лишається тиша.

### 4.4. (ВИДАЛЕНО в P50a) `POST /api/gain`

Маршрут більше не існує: `POST /api/gain` → `404 not_found`. Підсилення входу зникло разом з аудіочіпом (§14).
Номер розділу збережено для сталості посилань.

### 4.5. `POST /api/input`

`{"index":N}` — вибір входу `0..3` (0 радіо, 1 Computer, 2 Aux, 3 Player). Індекс поза `0..3` → `400 out_of_range`
(`min:0`,`max:2`). Вхід, вимкнений у налаштуваннях (§12), → `409 input_disabled` (радіо, вхід 0, вимкнути не можна).
Зміна входу з/на Radio зупиняє/запускає потік; мʼют і плавний підйом — як на пристрої. Під мʼютом застосовується
профіль нового входу (гучність, EQ, баланс; §1.3), тож `GET /api/status` одразу показує його `volume` і `balance`.
Якщо на пристрої відкрито список станцій або екран «EQ + баланс», він закривається. `409 standby` у standby.

### 4.6. `POST /api/player/{play|pause|stop|toggle|next|prev}`

Без тіла. Лише на вході Radio (інакше `409 not_radio_input`), не в `WifiSetup` (`409 wifi_setup`).

| Шлях | Дія |
|---|---|
| `/api/player/play` | запустити потік поточної станції (вже грає → нічого не робить, `ok`) |
| `/api/player/pause`, `/api/player/stop` | зупинити потік і скасувати перепідключення (це одне й те саме: у радіопотоку немає позиції) |
| `/api/player/toggle` | грає/зупинено — перемкнути (як коротке OK) |
| `/api/player/next` | наступна станція (по колу; як кнопка RIGHT) |
| `/api/player/prev` | попередня станція (по колу; як кнопка LEFT) |

`409 no_stations` для `play`/`toggle`-у-play/`next`/`prev`, якщо список порожній. `404 not_found` — невідомий
підшлях. «Грає чи ні» дивіться в `playing`/`streamStatus` (`Idle` = зупинено).

### 4.7. `POST /api/player/station`

`{"index":N}` — зіграти станцію за **позиційним** індексом (`0..station.count-1`).
Додатково `"switchInput":true`: якщо зараз активний не вхід Radio — перейти на Radio і зіграти станцію (без
прапорця → `409 not_radio_input`). Та сама станція вже грає → нічого не робить; зупинена → запускає.
Помилки: `400 index_out_of_range` (`field:"index"`), `400 invalid_value`, `409 no_stations`, `409 wifi_setup`.

---

## 5. Станції (`/api/stations*`)

Станція = `{"name": "...", "url": "http(s)://...", "levelDb": -20}`. Обмеження (за розміром буферів `Station`): `name`
1..63 байт UTF-8 без керувальних символів і не лише з пробілів; `url` ≤ 191 байт, починається з `http://` або
`https://` (m3u/pls-плейлисти розбирає плеєр). Максимум станцій — `station.max` у `/api/status`.

**`levelDb` (Prompt 25)** — рівень виходу декодера цієї станції: **ціле, дБ, лише послаблення, `-24..0`, крок 1 дБ**;
`0` = без послаблення. Дефолт — **`-20`**: нова станція без поля, станції зі старого збереженого списку,
імпорт M3U / PLS. Це цифрове послаблення сигналу радіо до ЦАП; застосовується, коли станція починає грати (будь-яким
шляхом), і **наживо** (плавно, без перепідключення), якщо змінити `levelDb` станції, що зараз грає (зміна
підхоплюється за період синхронізації контролера, ≈ до секунди). Зовнішні входи (Computer / Aux / Player) не змінюються.
Окремого глобального налаштування й `levelDb` у `/api/status` немає.

> **Індекс станції ПОЗИЦІЙНИЙ.** Стабільного `id` немає. Додавання зберігає індекси попередніх; видалення,
> переміщення й імпорт **зсувають** індекси. Після будь-якої зміни списку перечитайте `GET /api/stations`.
> Поточна станція в `/api/status` (`station.index`) теж позиційна: після видалення/переміщення станцій перед
> нею індекс може вказувати вже на іншу станцію (потік, що грає, при цьому не переривається).

### 5.1. `GET /api/stations`

```json
[{"index": 0, "name": "Radio One", "url": "http://example.com/stream", "levelDb": -20},
 {"index": 1, "name": "...", "url": "...", "levelDb": -10}]
```

Кожен елемент завжди містить `levelDb` (ціле `-24..0`).

### 5.2. `POST /api/stations` — додати в кінець

Тіло `{"name":"...","url":"...","levelDb":-10}`: `name` і `url` обовʼязкові, **`levelDb` необовʼязкове** (немає або
`null` → `-20`), інших ключів нема. `201 {"ok":true,"index":N}`.
Помилки `400` з `field`: `unknown_field`, `name_required`, `name_too_long`, `name_invalid`, `url_required`,
`url_too_long`, `url_invalid`, `url_invalid_scheme`, **`level_invalid`** (`field:"levelDb"`: не ціле число —
рядок, дріб, булеве) і **`level_out_of_range`** (`field:"levelDb"`, поза `-24..0`; відповідь містить `min:-24`,
`max:0`); `409 list_full`; `500 storage_error`.

Приклад помилки: `POST /api/stations {"name":"X","url":"http://x","levelDb":-30}` →
`400 {"ok":false,"error":"level_out_of_range","field":"levelDb","min":-24,"max":0}`.

### 5.3. `PUT /api/stations/{index}` — повна заміна

Тіло як у 5.2 (`name` і `url` обовʼязкові, **`levelDb` необовʼязкове: відсутнє або `null` = рівень станції лишається
без змін**; явне значення замінює його). `200 {"ok":true,"index":N}`; `400 invalid_index` (не число);
`404 not_found`; помилки валідації як у 5.2 (включно з `level_invalid` / `level_out_of_range`). Якщо
змінюється рівень станції, що зараз грає (її URL збігається з URL потоку), нове значення діє наживо; якщо ж
станція з цим індексом — не та, що грає (після переміщення/видалення індекс позиційний), рівень потоку, що грає, не
змінюється до наступного запуску станції.

### 5.4. `DELETE /api/stations/{index}`

`200 {"ok":true}`; `400 invalid_index`; `404 not_found`; `500 storage_error`.

### 5.5. `POST /api/stations/move`

`{"from":N,"to":M}` — станція стає на позицію `to`, решта зсувається. `200 {"ok":true}`; `400 invalid_value |
index_out_of_range | unknown_field` (з `field`).

### 5.6. `POST /api/stations/import?format=m3u|pls|json`

Тіло — **сирий вміст файлу** (не multipart), ≤ розміру файлу сховища (≈ 128 КБ). Формат: `?format=` (головне) або `Content-Type`
(`application/json`, `audio/x-mpegurl`, `audio/x-scpls`); інакше `400 unknown_format`.
**Повністю замінює** список; при помилці старий список лишається.

Успіх: `200 {"ok":true,"format":"m3u","count":23,"replaced":true}`.
Помилка: `{"ok":false,"error":"import_failed","reason":"<код>","format":"m3u"}` з `400` (вміст), `500`
(`out_of_memory`, `io_error`, `storage_write_failed`, `file_not_found`) або `503` (`busy`).
Значення `reason`: `busy`, `out_of_memory`, `file_not_found`, `empty`, `too_big`, `version_mismatch`,
`parse_error`, `too_many_stations`, `io_error`, `storage_write_failed`, **`level_out_of_range`** (лише JSON: `levelDb`
у доданій станції не ціле або поза `-24..0`; список не змінюється, `400`).

Рівень станції при імпорті: **JSON** — поле `levelDb` читається, якщо є (немає → `-20`); **M3U / PLS** — завжди `-20`
(у цих форматах поля немає).
Інші: `400 no_body | unknown_format`, `409 import_busy` (одночасний імпорт), `413 body_too_large`, `500 upload_failed`.

### 5.7. `GET /api/stations/export`

Файл `stations.json` (`Content-Disposition: attachment`):
`{"version":1,"stations":[{"name":"..","url":"..","levelDb":-20}]}`. Той самий формат приймає `import?format=json`
(допускається і голий масив `[{"name","url","levelDb"},..]`); файл без `levelDb` (зокрема експорт зі старою прошивкою)
імпортується з рівнем `-20`. `"version"` лишається `1`.

---

## 6. Пульт IR (`/api/ir*`)

Мапа IR підтримує два протоколи: RC5 / RC5X і Panasonic (Kaseikyo, 48 біт). Маршрути, статуси навчання, коди й назви
помилок не змінились.

Імена дій — рядки на кшталт `VOL_UP`, `MUTE`; авторитетний перелік навчальних дій — `GET /api/ir/actions`
(з Prompt 22 `OK` і `BACK` навчаються й входять до цього переліку; дії енкодера `ENC_*` не навчаються —
їх у переліку немає).

Прямий вибір входу (P11a): `INPUT_RADIO` → вхід 0, `INPUT_PC` → 1, `INPUT_AUX` → 2, `INPUT_TV` → 3 (Player; імʼя дії історичне).
Поводиться як кнопка «Source»: вимкнений маскою вхід не вибирається; у standby, під час навчання, OTA, `WifiSetup` і в списку станцій
дія ігнорується; відтворення на Player не стартує. IR-приймач на пристрої поки не підключений, на залізі не перевірено.

### 6.1. `GET /api/ir/actions`

Усі дії, які можна вивчити, зі станом:

```json
[{"action": "VOL_UP", "learned": true, "addr": 0, "cmd": 16}, {"action": "MUTE", "learned": false}]
```

`addr`/`cmd` лише коли `learned:true`.

Дія, привʼязана до коду Panasonic, віддається без полів `addr` / `cmd`; натомість є `proto` і `code`:

```json
{"action": "POWER", "learned": true, "proto": "panasonic", "code": "0xBD3D00802002"}
```

### 6.2. `GET /api/ir/map`

Мапа кодів у форматі імпорту/експорту:

```json
[
  {"action": "VOL_UP", "addr": 0, "cmd": 16, "rc5x": false},
  {"action": "POWER", "proto": "panasonic", "code": "0xBD3D00802002"}
]
```

Масив записів двох видів: RC5 (`addr`, `cmd`, `rc5x`) і Panasonic (`proto`, `code`).

- `proto`: відсутнє, `null` або `"rc5"` означає RC5 (старі файли імпортуються); `"panasonic"` означає Kaseikyo.
- `code`: рівно `0x` і 12 hex-цифр (регістр довільний); це 6 байтів кадру, перший прийнятий байт молодший.
  Контрольна сума `b5 == b2 ^ b3 ^ b4` обовʼязкова.

Експорт = збереження відповіді цього запиту у файл.

### 6.3. `POST /api/ir/map/import`

Тіло — масив у форматі 6.2 (≤ 8192 байт). **Замінює** мапу цілком, атомарно. `200 {"ok":true,"count":N}`;
`400 import_failed` (+`mapSize`) | `invalid_json` | `no_body`; `409 learning_active`; `413 body_too_large`.

Невідомий `proto`, неправильний `code` або дубль коду: імпорт відхиляється цілком (`import_failed`), мапа не змінюється.
Однакові числа в різних протоколах не є дублем.

### 6.4. `DELETE /api/ir/map/{ACTION}`

Очистити код однієї кнопки. `200 {"ok":true,"count":N}`; `400 invalid_action | unknown_action`;
`404 no_code_for_action`; `409 learning_active`.

### 6.5. Навчання

1. `POST /api/ir/learn` `{"action":"VOL_UP"}` → `200 {"ok":true,"status":"Waiting","target":"VOL_UP","conflictWith":null}`.
   Помилки: `400 unknown_action | not_learnable | invalid_value`, `409 already_learning | cannot_start`
   (мапа заповнена, іде OTA, контролер зайнятий).
2. Опитуйте `GET /api/ir/learn/status` → `{"status","target","conflictWith"}`.
   `status`: `Idle | Waiting | Confirm | Success | Timeout | Conflict`. Користувач двічі натискає кнопку пульта
   (`Waiting` → `Confirm` → `Success`). `Success`/`Timeout` **залишаються** у статусі, поки не почнеться нове навчання
   або не буде `cancel` — не пропустите результат. `conflictWith` — дія, до якої вже привʼязаний цей код
   (лише в `Conflict`); `target` = `null` в `Idle`.
3. `Conflict`: `POST /api/ir/learn/confirm-overwrite` (перепризначити; `409 not_in_conflict` інакше) або
   `POST /api/ir/learn/cancel`.
4. `POST /api/ir/learn/cancel` — скасувати (ідемпотентно; поза навчанням скидає останній результат у `Idle`).
   `503 busy`, якщо контролер зайнятий — повторіть.

Під час навчання пристрій лишається в режимі `IrLearn`, а команди керування (§4, `POST /api/balance` активного входу)
відповідають `409 ir_learn_active`.

> Дії `BASS_*`, `TREBLE_*`, `GAIN_*` зарезервовані й **не навчаються** (їх немає в `GET /api/ir/actions`;
> `POST /api/ir/learn` з таким іменем → `400 not_learnable`). Дії `BALANCE_UP` / `BALANCE_DOWN` працюють (±1 дБ балансу).

> NVS: формат мапи IR має версію 2. Blob версії 1 вважається відсутнім (рядок у Serial, без міграції).

---

## 7. Wi-Fi

Пристрій тримає **список до 5 збережених мереж** (SSID + пароль); порядок у списку = пріоритет
(індекс 0 — найвищий). Керувати списком, сканувати ефір і перемикатись між мережами можна з вебу
без точки доступу. Портал AP `AudioCtrl-Setup` лишається для першого налаштування (192.168.4.1) і додає
введену мережу **на перше місце**, не стираючи решту (якщо список повний — випадає остання).

**Вибір мережі (старт і втрата звʼязку).** Раунд: якщо збережено ≥ 2 мереж — скан; кандидати —
збережені мережі, видимі в скані, за пріоритетом (жодної не видно, напр. приховані SSID, — усі збережені
підряд напряму); спроби по черзі. Одна збережена мережа — без скану, пряма спроба. Після старту: 3 невдалих
раунди (або вичерпаний бюджет часу ≈ 60 с) → точка доступу; під час роботи при втраті звʼязку раунди
повторюються без переходу в AP. Поки пристрій підключений, на мережу з вищим пріоритетом він **сам не
перемикається** (щоб не переривати відтворення) — для цього є `POST /api/wifi/connect`.
Якщо після старту список порожній (усе видалено) — пристрій піднімає AP.

**Паролі** зберігаються в NVS у відкритому вигляді й **ніколи не повертаються** API та не пишуться в лог.
WPA2-Enterprise не підтримується; відкриті мережі (порожній пароль) підтримуються. Пароль: порожній або
8…63 символи; SSID 1…32 байти; керівні символи (< 0x20, 0x7F) заборонені.

Індекси мереж **позиційні** (як у станцій): після додавання з позицією, переміщення чи видалення
перечитуйте `GET /api/wifi`.

**Коли недоступно.** `POST` скану й усі зміни списку / `connect`: `409 ota_in_progress` (іде OTA),
`409 ir_learn_active` (навчання IR), `503 busy` (пристрій перезапускається або мʼютекс зайнятий).
`GET` доступні завжди. У режимі AP і в офлайні цей API недоступний (веб-сервер не працює).

### 7.1. `GET /api/wifi`

```json
{
  "connected": true, "state": "Connected", "ssid": "Home", "ip": "192.168.1.50", "rssi": -58, "channel": 6,
  "networks": [
    {"index": 0, "ssid": "Home", "secure": true, "current": true},
    {"index": 1, "ssid": "Office", "secure": true, "current": false}
  ],
  "max": 5, "persisted": true
}
```

`state`: `Connecting | Connected | ApMode | ApClientConnected | Off`. `rssi`, `channel` — 0, якщо не підключено.
`secure` — чи збережено пароль. `current` — це поточна підключена мережа. `persisted: false` — зміни списку ще
не записані у flash (запис робить фонова задача; зазвичай ≤ 1 с).

### 7.2. Скан

`POST /api/wifi/scan` (без тіла) — запускає асинхронний скан, `200 {"ok":true,"state":"running"}`. Приймається,
лише коли пристрій підключений. `409 wifi_scan_busy` (скан уже триває), `409 wifi_busy` (іде підключення).

`GET /api/wifi/scan`:

```json
{
  "state": "done", "ageMs": 4200,
  "networks": [
    {"ssid": "Home", "rssi": -52, "channel": 6, "secure": true, "saved": true},
    {"ssid": "Guest", "rssi": -71, "channel": 11, "secure": false, "saved": false}
  ]
}
```

`state`: `idle | running | done | failed`; `networks` — лише при `done` (за спаданням `rssi`, до 16 записів, без
прихованих мереж; кілька точок з одним SSID зведено до найсильнішої). `saved` — SSID уже є у списку.
Опитуйте раз на 1-2 с, зазвичай скан триває 2-5 с. **Скан у режимі STA на кілька секунд може вплинути на
потік радіо** (радіомодуль переходить по каналах): запускайте за потреби.

### 7.3. `POST /api/wifi/networks`

`{"ssid":"Home","password":"secret123","position":0}` — додати мережу або оновити пароль наявної (той самий SSID,
порівняння точне, з урахуванням регістру).

- `password` необовʼязковий: для нової мережі немає поля = відкрита; для наявної немає поля = пароль без змін
  (`""` — зробити відкритою).
- `position` необовʼязковий: для нової — `0…кількість` (немає = в кінець); для наявної — переміщення на
  `0…кількість-1` (немає = залишити на місці).

Успіх: `201 {"ok":true,"index":N,"updated":false}` (створено) або `200 {"ok":true,"index":N,"updated":true}`.
Помилки: `400 wifi_ssid_invalid` (`field:"ssid"`), `400 wifi_password_invalid` (`field:"password"`),
`400 invalid_value` (`field:"position"`), `400 index_out_of_range` (`field:"position"`), `400 unknown_field`,
`409 wifi_list_full`, а також 409/503 з «Коли недоступно».

### 7.4. `POST /api/wifi/networks/move`

`{"from":N,"to":M}` — мережа стає на позицію `to`, решта зсувається (пріоритет). `200 {"ok":true}`;
`400 invalid_value | index_out_of_range | unknown_field` (з `field`).

### 7.5. `DELETE /api/wifi/networks/{index}`

`200 {"ok":true}`; `400 invalid_index` (не число), `404 not_found` (немає такого індексу). Видалення **поточної**
мережі дозволене: пристрій лишається підключеним, доки зʼєднання не перерветься; після цього вона вже не
використовується.

### 7.6. `POST /api/wifi/connect`

`{"index":N}` — негайно перемкнутись на збережену мережу. Відповідь надсилається **до** перемикання, після чого
зʼєднання браузера обірветься, а IP може змінитись (для mDNS-адреси `audio.local` — перепідключіться до
нової мережі й опитуйте `/api/status`):

```json
{"ok": true, "switching": true, "inMs": 800}
```

Якщо це вже поточна мережа: `200 {"ok":true,"switching":false}`. Невдача підключення: пристрій повертається до
звичайного вибору серед збережених (без AP), тож може повернутись до попередньої мережі. Помилки:
`400 index_out_of_range | invalid_value | unknown_field`, `409 wifi_busy` (іде підключення чи попередній запит
ще не оброблено, режим AP), та 409/503 з «Коли недоступно».

### 7.7. `POST /api/wifi/reset`

Тіло `{"confirm":true}` (обовʼязково; без нього `400 confirm_required`). Стирає **усі** збережені мережі
й перезапускає пристрій; після старту він у режимі AP. Налаштування, станції й мапа IR не чіпаються.

```json
{"ok": true, "restarting": true, "inMs": 1500, "next": "ap_setup"}
```

Після цієї відповіді пристрій зникне з мережі приблизно через `inMs` мс. `409 ota_in_progress | restart_pending`.

Утримання кнопки OK під час старту також стирає всі збережені мережі й піднімає AP.

**Оновлення зі старої прошивки (до P29):** єдина збережена мережа автоматично стає записом №1 списку при
першому запуску; повторно вводити її не потрібно.

---

## 8. Система

### 8.1. `GET /api/system`

```json
{
  "firmware": {"version": "1.0.0", "buildDate": "Oct  4 2026", "buildTime": "17:42:11", "sdk": "v5.5.2"},
  "chip": {"model": "ESP32-S3", "revision": 0, "cores": 2, "cpuMhz": 240},
  "mode": "Radio",
  "uptimeMs": 123456,
  "resetReason": "Software", "resetReasonCode": 3,
  "heap": {"total": 330000, "free": 180000, "min": 150000, "largestBlock": 110000},
  "psram": {"total": 8386308, "free": 7000000},
  "flash": {"sizeBytes": 16777216},
  "fs": {"totalBytes": 5046272, "usedBytes": 200000},
  "ota": {"runningPartition": "app0", "nextPartition": "app1", "maxImageBytes": 5767168},
  "wifi": {"state": "Connected", "mode": "STA", "ssid": "Home", "ip": "192.168.1.50", "rssi": -58},
  "settings": {"dirty": false, "writeCount": 12}
}
```

- `firmware.version` — константа в `config/web_api_config.h`; `buildDate/buildTime` — час компіляції файлу
  `net/web_api_system.cpp` (не обовʼязково останньої збірки всього проєкту).
- `resetReason`: `PowerOn | External | Software | Panic | IntWatchdog | TaskWatchdog | OtherWatchdog | DeepSleep |
  Brownout | Sdio | Other` (`resetReasonCode` — сирий код ESP-IDF).
- `ota.maxImageBytes` — верхня межа розміру образу для `POST /api/ota`.
- `wifi.state`: `Connecting | Connected | ApMode | ApClientConnected | Off`.
- Запит викликає обхід файлової системи для `fs.usedBytes` — не опитуйте його часто (≥ 5 с).

### 8.2. `POST /api/system/reboot`

Без тіла. Відкладений перезапуск (відповідь надсилається до перезапуску; відкладені налаштування
скидаються у NVS):

```json
{"ok": true, "restarting": true, "inMs": 1500}
```

Далі опитуйте `/api/status`, поки пристрій не повернеться (≈ 5-15 с). `409 ota_in_progress | restart_pending`.

### 8.3. `POST /api/system/factory-reset`

Тіло `{"confirm":true}` (обовʼязково). Відновлює **налаштування** (назви входів, маска входів, яскравість,
орієнтація, **профілі всіх входів** (гучність, пресет EQ — плоский 0 дБ, баланс 0), останній
вхід/станція) до заводських і перезапускає пристрій.
**Не чіпає:** список станцій, мапу IR, збережені мережі Wi-Fi (для них `POST /api/wifi/reset`). Відповідь
як у 8.2.

### 8.4. `POST /api/ota`

Оновлення прошивки: тіло — **сирий** `.bin` (`Content-Type: application/octet-stream`, **не** multipart і не
`application/x-www-form-urlencoded`), обовʼязково з `Content-Length` (chunked не підтримується).

```
curl -X POST --data-binary @firmware.bin -H "Content-Type: application/octet-stream" http://audio.local/api/ota
```

У браузері: `fetch('/api/ota', {method:'POST', headers:{'Content-Type':'application/octet-stream'}, body: file})`
(для прогресу — `XMLHttpRequest.upload.onprogress`; прогрес **запису** на пристрої дивіться в
`/api/status`: `mode:"OtaUpdate"`, `otaProgress`).

Успіх `200`: `{"ok":true,"restarting":true}`; пристрій перезапускається приблизно через 1.5 с і запускає нову
прошивку. Помилка: `{"ok":false,"error":"<код>","reason":"<текст>"}`:

| HTTP | `error` | Значення |
|---:|---|---|
| 400 | `bad_image` (`reason`: `bad_magic` \| `too_small`) | це не образ прошивки ESP32 (перший байт ≠ 0xE9 або < 4096 байт) |
| 400 | `verify_failed` / `incomplete` | образ не пройшов перевірку / тіло обірвалось |
| 400 | `no_body` | порожнє тіло |
| 409 | `ota_busy` / `ota_done_restarting` | інше OTA вже триває / вже записано, чекайте перезапуску |
| 411 | `length_required` | немає `Content-Length` |
| 413 | `image_too_large` | не влізає в OTA-розділ (`ota.maxImageBytes`) |
| 415 | `unsupported_content_type` | форма або multipart замість сирого тіла |
| 500 | `begin_failed` / `write_failed` / `no_ota_partition` | помилка запису |
| 503 | `busy` | іде навчання IR або контролер зайнятий |

На час OTA звук зупиняється, пристрій мʼютиться, екран показує прогрес; на помилці звук і режим
відновлюються. Сторінки веб-інтерфейсу **вбудовані в прошивку** (`webui/` → `tools/build_web.py` →
`src/net/web_assets_gen.cpp`), тому оновлюються разом з нею, зокрема через цей API. Розділ LittleFS цим API
не змінюється: там лише список станцій (`stations.json`, на час імпорту ще тимчасовий файл). `pio run -t uploadfs`
**не використовуйте** — він стирає весь розділ LittleFS разом зі списком станцій, а сторінок там немає.
Автоматичного відкату на попередню прошивку, якщо нова не стартує, немає.

---

## 9. Підсумкова таблиця маршрутів

| Метод | Шлях | Розділ |
|---|---|---|
| GET | `/api/status` | §2 |
| GET / POST | `/api/settings` | §3 |
| POST | `/api/power`, `/api/mute`, `/api/volume`, `/api/input` | §4 |
| GET / POST | `/api/balance` | §13 |
| GET / POST | `/api/vu` | §15 |
| GET / POST | `/api/eq` | §11 |
| GET / POST | `/api/inputs` | §12 |
| POST | `/api/player/{play,pause,stop,toggle,next,prev}`, `/api/player/station` | §4 |
| GET | `/api/player` | §18 |
| POST | `/api/player/cmd`, `/api/player/source`, `/api/player/shuffle`, `/api/player/repeat`, `/api/player/scope` | §18 |
| GET / POST | `/api/player/settings` | §19 |
| POST | `/api/player/bt` | §19 |
| GET | `/api/player/list`, `/api/player/folders` | §20 |
| POST | `/api/player/playfile` | §20 |
| GET / POST | `/api/stations`; PUT / DELETE `/api/stations/{index}`; POST `/api/stations/move`, `/api/stations/import`; GET `/api/stations/export` | §5 |
| GET | `/api/ir/actions`, `/api/ir/map`, `/api/ir/learn/status` | §6 |
| POST | `/api/ir/map/import`, `/api/ir/learn`, `/api/ir/learn/confirm-overwrite`, `/api/ir/learn/cancel` | §6 |
| DELETE | `/api/ir/map/{ACTION}` | §6 |
| GET | `/api/wifi`, `/api/wifi/scan` | §7 |
| POST | `/api/wifi/scan`, `/api/wifi/networks`, `/api/wifi/networks/move`, `/api/wifi/connect`, `/api/wifi/reset` | §7 |
| DELETE | `/api/wifi/networks/{index}` | §7 |
| GET | `/api/system` | §8 |
| POST | `/api/system/reboot`, `/api/system/factory-reset`, `/api/ota` | §8 |

Видалені маршрути (`POST /api/gain`) — §14.

---

## 10. Обмеження, про які треба знати фронтенду

- **Статичні сторінки** віддає сама прошивка з gzip-масивів у flash (`registerStaticRoutes`, `net/web_static.*`,
  дані — згенерований `web_assets_gen.cpp`): `/` → `index.html`, `/x.html` і псевдонім `/x`. LittleFS для сторінок
  не використовується. Після зміни `webui/` потрібна перепрошивка (USB або OTA).
- У режимі AP (портал Wi-Fi) цей API недоступний.
- Автентифікації й HTTPS немає; пароль/токен не передавайте. Це стосується й Wi-Fi: `POST /api/wifi/networks`
  передає пароль роутера відкритим текстом, а пароль зберігається в NVS без шифрування; будь-хто в мережі може
  змінити список мереж.
- Індекси станцій і збережених Wi-Fi мереж позиційні (§5, §7). Гучність — лише поточного входу; EQ і баланс —
  будь-якого входу через `input` (§11, §13). Назву/URL станції редагуйте лише повною заміною (PUT); `levelDb` у PUT
  можна опустити (= без змін).
- `levelDb` станції — не частина профілю входу й не гучність: це послаблення сигналу декодера перед ЦАП (§5), діє лише
  на вході Radio.
- Вимкнені входи (§12): `GET /api/status` → `inputs[].available` їх **не** відображає (лише апаратну доступність);
  вибір вимкненого входу відхиляється (`409 input_disabled`). Для списку «що можна вибрати» використовуйте
  `selectable` з `GET /api/inputs`.
- Чутливість VU (§15) — лише зсув показу індикатора рівня: не змінює гучність, EQ, баланс і вихідний сигнал. На
  пристрої її змінити не можна (кнопок / енкодера / IR немає) — лише через API.
- Екран «EQ + баланс» на пристрої не блокує API: `/api/eq`, `/api/balance`, `/api/vu` працюють, поки він відкрито; `mode` у
  `/api/status` при цьому `"Menu"`, `menuContext` = `"EqBalance"`.
- Для розробки сторінок на ПК у `config/web_api_config.h` є прапорець `WEB_API_DEV_CORS` (за замовчуванням 0): при 1
  кожна відповідь отримує CORS-заголовки, а preflight `OPTIONS /api/*` — `204`. У релізі тримайте 0.

---

## 11. Еквалайзер (Prompt 30; по входах — P46–P47)

Багатосмуговий цифровий графічний еквалайзер (peaking-фільтри другого порядку, Q = 1.0; у поточній прошивці 10 смуг). Пресет **окремий для кожного
входу** і є частиною профілю входу (§1.3): на радіо діє пресет входу 0, на зовнішніх входах (Computer / Aux) —
пресет активного входу. Порядок обробки радіо: еквалайзер → рівень станції (`levelDb`, §5) → гучність → ЦАП.

Кількість смуг (`kBandCount`, у поточній прошивці **10**) задає прошивка, а не клієнт: `gainsDb` і `freqHz` у `GET` / `POST /api/eq`
мають довжину, що дорівнює кількості смуг, а `band` приймає `0…кількість смуг − 1`. Кількість смуг клієнт бере з довжини `freqHz`
у відповіді `GET /api/eq` і не зашиває в код. Центральні частоти залежать від **набору** `EQ_BAND_SET` (1…4; прапор збірки
`-DEQ_BAND_SET=N` у `build_flags` або `#define` у `src/config/eq_config.h`, за замовчуванням 1; інше значення — помилка збірки).
Усі набори мають однакову кількість смуг, тож формат запитів і розкладка NVS від набору не залежать:

| Набір (`EQ_BAND_SET`) | Центри смуг, Гц (`freqHz`; порядок = `band` 0, 1, …) |
|---:|---|
| 1 (за замовчуванням) | 31, 50, 80, 125, 350, 1000, 2800, 5600, 10000, 15000 |
| 2 | 43, 63, 87, 125, 350, 1000, 2800, 5600, 10000, 15000 |
| 3 | 43, 87, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 |
| 4 | 31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 |

Таблиця лише ілюструє; джерело правди — `src/config/eq_config.h` і відповідь `GET /api/eq`. Номер набору зберігається в NVS
(`Settings::eqBandSet`): якщо після оновлення прошивки він відрізняється від збереженого, при першому завантаженні підсилення EQ
**усіх входів скидаються в 0 дБ** (решта налаштувань зберігається), тож клієнт, який кешував `freqHz` або `gainsDb`, має перечитати
`GET /api/eq`.

Підсилення кожної смуги — **ціле, дБ**, `minDb..maxDb` = −18..+18, крок 1 (`stepDb`); 0 = смуга прозора
(усі нулі = звук без змін). Реальні межі й частоти завжди беріть з відповіді (`minDb`, `maxDb`, `freqHz`).
Смуга, центр якої вищий за 0,45 · fs (fs — частота дискретизації потоку радіо; у проході зовнішніх входів fs = 48 кГц), не діє —
у відповіді вона лишається в пресеті, але звук не змінює (наприклад, при fs = 32 кГц у наборі 1 не діє смуга 15 кГц; при 44,1 / 48 кГц
діють усі смуги).

### 11.1. `GET /api/eq[?input=N]`

```json
{"input":0,"gainsDb":[0,0,0,0,0,0,0,0,0,0],"freqHz":[31,50,80,125,350,1000,2800,5600,10000,15000],"minDb":-18,"maxDb":18,"stepDb":1}
```

(без `ok`, як інші `GET`; `gainsDb[i]` — підсилення смуги `i`. Приклад вище — для набору 1: 10 смуг, ±18 дБ; довжина `gainsDb` і `freqHz` завжди дорівнює кількості смуг прошивки.) `input` у запиті — `0..2`, без нього — **поточний**
вхід; у відповіді `input` — вхід, чий пресет віддано. Доступний завжди, також у standby. Помилки: `400 invalid_value`
(`field:"input"`, не число), `400 out_of_range` (`field:"input"`, `min:0`, `max:2`).

### 11.2. `POST /api/eq`

Одна з двох форм (одночасно — `400 conflicting_fields`), плюс необовʼязкове `input` (0..2; без нього — поточний вхід):

| Форма | Тіло | Дія |
|---|---|---|
| Усі смуги | `{"gainsDb":[a,b,…]}` — рівно стільки елементів, скільки смуг у прошивці (довжина `freqHz` з `GET`); елемент `null` = смугу не змінювати | задає кілька смуг за раз (також скидання: усі нулі) |
| Одна смуга | `{"band":N,"gainDb":X}` — обидва поля обовʼязкові | задає лише смугу `N` (`0…кількість смуг − 1`) |

Успіх `200`: `{"ok":true, ...}` + те саме, що віддає `GET` (`input`, `gainsDb`, `freqHz`, `minDb`, `maxDb`, `stepDb`) —
уже **після** зміни. Пресет входу 0 і пресет **поточного** зовнішнього входу застосовуються одразу (за кілька
мілісекунд); пресет неактивного входу лише зберігається в профілі й застосується при перемиканні на нього.
Значення зберігається в NVS (запис із дебаунсом, лише коли пресет справді змінився) і відновлюється після
перезапуску. Повторне надсилання тих самих значень — `200`, без запису.

Помилки (стандартний формат `{"ok":false,"error":"<код>"[,"field":"..."]}`):

| HTTP | `error` | Коли |
|---:|---|---|
| 400 | `no_body` / `invalid_json` / `unknown_field` | порожнє тіло / не JSON-обʼєкт / невідоме поле (дозволені `gainsDb`, `band`, `gainDb`, `input`) |
| 400 | `missing_field` (`field`: `gainsDb` \| `band` \| `gainDb`) | немає потрібного поля |
| 400 | `conflicting_fields` (`field`:`gainsDb`) | `gainsDb` разом із `band` / `gainDb` |
| 400 | `invalid_value` (`field`: `gainsDb` \| `band` \| `gainDb` \| `input`) | не масив / довжина ≠ кількості смуг / не ціле число (в т.ч. `1.5`, рядок) |
| 400 | `out_of_range` (`field`, `min`, `max`) | значення поза `minDb..maxDb`, `band` поза `0…кількість смуг − 1` або `input` поза `0..2` |
| 409 | `ota_in_progress` | іде запис прошивки (§8.4) |
| 413 | `body_too_large` | тіло > 1024 байт |

Приклади:

```
POST /api/eq  {"band":0,"gainDb":6}                 -> 200 {"ok":true,"input":0,"gainsDb":[6,0,0,0,0,0,0,0,0,0],...}
POST /api/eq  {"gainsDb":[null,-3,null,null,null,null,null,null,null,2]}     -> 200 (змінено смуги 1 і 9 поточного входу)
POST /api/eq  {"input":2,"gainsDb":[0,0,0,0,0,0,0,0,0,0]}     -> 200 (плоский пресет входу 2)
POST /api/eq  {"band":2,"gainDb":20}                -> 400 {"ok":false,"error":"out_of_range","field":"gainDb","min":-18,"max":18}
POST /api/eq  {"gainsDb":[0,0,0]}  -> 400 {"ok":false,"error":"invalid_value","field":"gainsDb"}   (довжина ≠ кількості смуг)
```

Приклади — для набору 1 (10 смуг, ±18 дБ); у `gainsDb` має бути стільки елементів, скільки смуг віддає `GET`.

> Підсилення смуги на гучному матеріалі може призвести до обрізання піків. Якщо чути хрипіння — зменште підсилення
> смуги.

---

## 12. Входи: доступність і відключення (Prompt 39)

Входи 1–3 (Computer / Aux / Player) можна **відключити**: вони зникають із перемикання на пристрої
(кнопки UP/DOWN, пульт, енкодер) і не приймаються `POST /api/input`. **Радіо (вхід 0) відключити не можна** — воно
завжди дозволене. Налаштування глобальне і зберігається в NVS (запис із дебаунсом, лише при зміні); за замовчуванням
дозволені всі входи. Керування — лише з вебу. Вхід «вибирається» (`selectable`), коли він і **апаратно є**
(`available`, зараз завжди `true`), і **дозволений** (`enabled`).

### 12.1. `GET /api/inputs`

```json
{
  "inputs": [
    {"index": 0, "name": "WiFi Radio", "available": true, "enabled": true,  "selectable": true,  "canDisable": false},
    {"index": 1, "name": "Computer",   "available": true, "enabled": true,  "selectable": true,  "canDisable": true},
    {"index": 2, "name": "Aux",        "available": true, "enabled": false, "selectable": false, "canDisable": true},
    {"index": 3, "name": "Player",     "available": true, "enabled": true,  "selectable": true,  "canDisable": true}
  ],
  "enabledMask": 11,
  "input": 0
}
```

(без `ok`, як інші `GET`; доступний завжди, також у standby і під час OTA.) Масив завжди має **4** елементи
(логічні входи). `name` — користувацька назва з налаштувань, інакше типова. `enabledMask` — біти дозволених входів
(біт `i` = вхід `i`; біт 0 завжди 1; за замовчуванням `15`). `input` — поточний активний вхід (як `input` у
`GET /api/status`).

### 12.2. `POST /api/inputs`

Одна з двох форм (одночасно — `400 conflicting_fields`):

| Форма | Тіло | Дія |
|---|---|---|
| Усі входи | `{"enabled":[a,b,c]}` — рівно 3 елементи: `true` / `false` / `null` (= не змінювати) | задає кілька входів за раз |
| Один вхід | `{"index":N,"enabled":true\|false}` — обидва поля обовʼязкові, `N` = 0..2 | задає лише вхід `N` |

Правила:

- Елемент / вхід **0 (радіо) ігнорується без помилки**: `false` для нього не діє, радіо лишається дозволеним
  (у відповіді `enabled:true`). Входи 1 і 2 можна вмикати й вимикати незалежно.
- Якщо вимикається **активний** вхід — пристрій сам переходить на радіо тим самим шляхом, що й ручне перемикання
  входу (мʼют → профіль радіо → розмʼют, запуск потоку). У standby вхід лише змінюється в стані, а при виході зі
  standby вмикається радіо.
- Дозволено **й у standby** (на відміну від решти команд керування).
- Повторне надсилання тих самих значень — `200`, без запису в NVS.

Успіх `200`: `{"ok":true, ...}` + те саме, що віддає `GET` (`inputs`, `enabledMask`, `input`) — уже **після** зміни.

Помилки (стандартний формат `{"ok":false,"error":"<код>"[,"field":"..."]}`):

| HTTP | `error` | Коли |
|---:|---|---|
| 400 | `no_body` / `invalid_json` / `unknown_field` | порожнє тіло / не JSON-обʼєкт / невідоме поле (дозволені `enabled`, `index`) |
| 400 | `missing_field` (`field`: `enabled` \| `index`) | немає `enabled`; або `enabled` — bool, але немає `index` |
| 400 | `conflicting_fields` (`field`:`enabled`) | `enabled` — масив разом із `index` |
| 400 | `invalid_value` (`field`: `enabled` \| `index`) | `enabled` — не масив і не bool; масив не з 3 елементів; елемент не `true`/`false`/`null`; `index` не ціле |
| 400 | `out_of_range` (`field`:`index`, `min`:0, `max`:2) | `index` поза 0..2 |
| 409 | `ota_in_progress` | іде запис прошивки (§8.4) |
| 409 | `ir_learn_active` | іде навчання IR-кнопки (спершу `POST /api/ir/learn/cancel`) |
| 413 | `body_too_large` | тіло > 1024 байт |
| 503 | `busy` | контролер зайнятий або іде перезапуск — повторіть |

Приклади:

```
POST /api/inputs  {"index":2,"enabled":false}           -> 200 {"ok":true,"inputs":[...],"enabledMask":11,"input":0}
POST /api/inputs  {"enabled":[null,false,true,true]}    -> 200 (вхід 1 вимкнено, входи 2 і 3 увімкнено)
POST /api/inputs  {"index":0,"enabled":false}           -> 200 (радіо лишається дозволеним, enabledMask без змін)
POST /api/inputs  {"enabled":[true,true]}               -> 400 {"ok":false,"error":"invalid_value","field":"enabled"}
POST /api/input   {"index":2}  (вхід 2 вимкнено)        -> 409 {"ok":false,"error":"input_disabled"}
```

### 12.3. Що ще змінюється через маску входів

- `POST /api/input` на вимкнений вхід → `409 input_disabled`; `POST /api/player/station` із `switchInput` не залежить
  від маски (радіо завжди дозволене).
- Після перезапуску й при виході зі standby пристрій відновлює останній вхід лише якщо він дозволений; інакше
  вмикається радіо.
- Офлайн-режим (кнопка OK на екрані налаштування Wi-Fi) не запускається, якщо **жодного** зовнішнього входу не
  дозволено (радіо в офлайні недоступне, звуку не було б).

---

## 13. Баланс (P48b; `GET` і `menuContext` — P50a)

Цифровий баланс L/R, **окремий для кожного входу** (частина профілю, §1.3). Діапазон — ціле `−20..+20` дБ, крок 1;
**додатне = вправо** (лівий канал послаблюється), відʼємне = вліво, `0` = без змін. Лише послаблення одного каналу
(підсилення немає). Баланс активного входу також видно в `GET /api/status` (`balance`).

### 13.1. `GET /api/balance[?input=N]`

```json
{"input": 1, "balance": -3}
```

(без `ok`, як інші `GET`.) Без `input` — **активний** вхід (значення збігається з `status.balance`); з `input` =
`0..2` — баланс профілю цього входу. Нічого не змінює й не обчислює. Доступний завжди, також у standby й під час OTA.

| HTTP | `error` | Коли |
|---:|---|---|
| 400 | `invalid_value` (`field`:`input`) | `input` — не число (`?input=x`, порожній) |
| 400 | `out_of_range` (`field`:`input`, `min`:0, `max`:2) | `input` поза `0..2` |

### 13.2. `POST /api/balance`

Тіло `{"value":V}` або `{"value":V,"input":N}`; `value` — ціле `−20..+20` (обовʼязкове), `input` — `0..2`
(необовʼязкове; без нього — поточний вхід, як у `/api/eq`).

- **Активний вхід** (без `input` або `input` = поточний): виконує контролер — баланс застосовується одразу (DSP) і
  зберігається в профілі (NVS з дебаунсом). Правила доступності як у `/api/volume` (§1.2): `409 standby |
  ota_in_progress | ir_learn_active`, `503 busy`.
- **Неактивний вхід:** лише запис у профіль (звук не змінюється, застосується при перемиканні на вхід). Дозволено й у
  standby; під час OTA — `409 ota_in_progress`.

Успіх `200`: `{"ok":true,"input":N,"balance":V}` — `input` це вхід, до якого застосовано значення (поточний, якщо
`input` не передано).

| HTTP | `error` | Коли |
|---:|---|---|
| 400 | `no_body` / `invalid_json` / `unknown_field` | порожнє тіло / не JSON-обʼєкт / невідоме поле (дозволені `value`, `input`) |
| 400 | `missing_field` (`field`:`value`) | немає `value` |
| 400 | `invalid_value` (`field`: `value` \| `input`) | не ціле число (в т.ч. `1.5`, рядок) |
| 400 | `out_of_range` (`field`: `value` \| `input`, `min`, `max`) | `value` поза `−20..20` або `input` поза `0..2` |
| 409 | `standby` / `ota_in_progress` / `ir_learn_active` | див. вище |
| 413 | `body_too_large` | тіло > 1024 байт |
| 503 | `busy` | контролер зайнятий або іде перезапуск — повторіть |

Приклади:

```
GET  /api/balance                           -> 200 {"input":0,"balance":0}
GET  /api/balance?input=2                   -> 200 {"input":2,"balance":4}
GET  /api/balance?input=3                   -> 400 {"ok":false,"error":"out_of_range","field":"input","min":0,"max":2}
POST /api/balance {"value":5}               -> 200 {"ok":true,"input":0,"balance":5}      (поточний вхід)
POST /api/balance {"value":-3,"input":2}    -> 200 {"ok":true,"input":2,"balance":-3}     (профіль входу 2)
POST /api/balance {"value":21}              -> 400 {"ok":false,"error":"out_of_range","field":"value","min":-20,"max":20}
```

---

## 14. ВИДАЛЕНО в P50a (довідка для міграції фронтенду)

Колишній чип-залежний контракт більше не існує. Клієнт, що ще на нього спирається (до P51), побачить:

| Було | Тепер |
|---|---|
| `GET /api/status` → обʼєкт `processor` (`type`, `ready`, `i2cErrors`, `capabilities.*`) | немає; шкала гучності `0..100`, входів 3 — константи |
| `GET /api/status` → `bass`, `treble`, `gain`, `loudness` | немає |
| `GET /api/settings` → `processorType`, `bass`, `treble`, `balance` (завжди 0), `loudness` | немає; баланс — `GET /api/balance` |
| `POST /api/settings` з `processorType` / `bass` / `treble` / `balance` / `loudness` | `400`, `errors[].code = "unknown_field"` |
| `POST /api/gain` | `404 not_found` (маршруту немає) |
| помилки `not_supported`, `audio_unavailable` | більше не повертаються |
| `expected_array_of_4` (`inputNames`), 4/5 входів у `/api/inputs`, `/api/status.inputs` | `expected_array_of_3`, рівно 3 елементи |
| `status.mode = "Menu"` без уточнення | `mode = "Menu"` + `menuContext` (`StationList` \| `EqBalance`) |

Дії IR `BASS_*`, `TREBLE_*`, `GAIN_*` зарезервовані й не навчаються (§6.5).

---

## 15. Чутливість VU (V2; UI — V3)

Чутливість індикатора рівня (VU-метра) на дисплеї, **окрема для кожного входу** (частина профілю, §1.3). Це зсув
рівня показу в дБ, який додається до виміряного рівня перед відображенням: додатне значення — VU реагує сильніше
(показ піднімається), відʼємне — слабше, `0` — без зсуву. Діапазон — ціле `−20..+20` дБ, крок 1, за замовчуванням `0`.
**На звук не впливає:** гучність, EQ, баланс, мʼют і вихідний сигнал не змінюються. Чутливість активного входу також
видно в `GET /api/status` (`vuSens`, §2). Змінити її на самому пристрої не можна — лише через API.

### 15.1. `GET /api/vu`

```json
{
  "input": 0,
  "minDb": -20, "maxDb": 20, "stepDb": 1,
  "inputs": [
    {"index": 0, "sensitivityDb": 0},
    {"index": 1, "sensitivityDb": -10},
    {"index": 2, "sensitivityDb": 3}
  ]
}
```

(без `ok`, як інші `GET`.) `input` — **активний** вхід; `inputs[]` — завжди рівно 3 елементи (`index` 0..2) із
чутливістю з профілю кожного входу; для активного входу `sensitivityDb` збігається зі `status.vuSens`. Межі (`minDb`,
`maxDb`) і крок (`stepDb`) віддає прошивка — не зашивайте їх у сторінку. Параметрів запиту немає. Нічого не змінює й не
обчислює. Доступний завжди, також у standby й під час OTA.

### 15.2. `POST /api/vu`

Тіло `{"value":V}` або `{"value":V,"input":N}`; `value` — ціле `−20..+20` (обовʼязкове), `input` — `0..2`
(необовʼязкове; без нього — поточний вхід, як у `/api/balance`).

- **Активний вхід** (без `input` або `input` = поточний): виконує контролер — VU реагує **одразу** й значення
  зберігається в профілі (NVS з дебаунсом). Правила доступності як у `/api/volume` і `POST /api/balance` (§1.2):
  `409 standby | ota_in_progress | ir_learn_active`, `503 busy`.
- **Неактивний вхід:** лише запис у профіль; VU не змінюється, поки не перемкнуться на цей вхід (тоді застосується
  значення профілю). Дозволено й у standby; під час OTA — `409 ota_in_progress`.

Успіх `200`: `{"ok":true,"input":N,"sensitivityDb":V}` — `input` це вхід, до якого застосовано значення (поточний, якщо
`input` не передано).

| HTTP | `error` | Коли |
|---:|---|---|
| 400 | `no_body` / `invalid_json` / `unknown_field` | порожнє тіло / не JSON-обʼєкт / невідоме поле (дозволені `value`, `input`) |
| 400 | `missing_field` (`field`:`value`) | немає `value` |
| 400 | `invalid_value` (`field`: `value` \| `input`) | не ціле число (в т.ч. `1.5`, рядок) |
| 400 | `out_of_range` (`field`: `value` \| `input`, `min`, `max`) | `value` поза `−20..20` або `input` поза `0..2` |
| 409 | `standby` / `ota_in_progress` / `ir_learn_active` | див. вище |
| 413 | `body_too_large` | тіло > 1024 байт |
| 503 | `busy` | контролер зайнятий або іде перезапуск — повторіть |

Приклади:

```
GET  /api/vu                              -> 200 {"input":0,"minDb":-20,"maxDb":20,"stepDb":1,"inputs":[{"index":0,"sensitivityDb":0},{"index":1,"sensitivityDb":0},{"index":2,"sensitivityDb":0}]}
POST /api/vu {"value":8}                  -> 200 {"ok":true,"input":0,"sensitivityDb":8}     (поточний вхід; VU сильніше)
POST /api/vu {"value":-10,"input":1}      -> 200 {"ok":true,"input":1,"sensitivityDb":-10}   (профіль входу 1)
POST /api/vu {"value":25}                 -> 400 {"ok":false,"error":"out_of_range","field":"value","min":-20,"max":20}
POST /api/vu {"value":0,"input":3}        -> 400 {"ok":false,"error":"out_of_range","field":"input","min":0,"max":2}
POST /api/vu {"value":1,"x":2}            -> 400 {"ok":false,"error":"unknown_field","field":"unknown"}
```

Примітка: код `vu_sens_out_of_range` (відмова контролера) на практиці не виникає — межі `value` перевіряються ще до
команди, тож клієнт бачить `400 out_of_range` із `min` / `max`.

## 16. Час: `GET /api/time` (S2a)

Локальний час пристрою (Київ). Джерело — SNTP, запускається після підключення до Wi-Fi (STA). Без запису в NVS.
Час **дійсний** лише після першої успішної синхронізації в поточному запуску: після перезапуску `valid` = `false`
до нової синхронізації, навіть якщо системний час у чіпі зберігся.

```json
{"valid": true, "epoch": 1796039700, "local": "14:35:00", "date": "2026-11-26",
 "tz": "EET/EEST", "msSinceSync": 12345}
```

| Поле | Тип | Примітка |
|---|---|---|
| `valid` | bool | час синхронізовано |
| `epoch` | ціле \| `null` | секунди від 1970-01-01 UTC; `null`, якщо `valid` = `false` |
| `local` | рядок \| `null` | `HH:MM:SS`, локальний час (EET / EEST); `null`, якщо недійсний |
| `date` | рядок \| `null` | `YYYY-MM-DD`, локальна дата; `null`, якщо недійсний |
| `tz` | рядок | завжди `"EET/EEST"` (літній час — за правилами ЄС) |
| `msSinceSync` | ціле \| `null` | мс від останньої синхронізації; `null`, якщо `valid` = `false` |

Помилок немає (завжди `200`); `Cache-Control: no-store`.

---

## 17. Погода й місто: `/api/weather*` (S2b, S2b2)

Погода — Open-Meteo (без ключа), місто шукається через geocoding Open-Meteo. Місце зберігається в NVS окремо від
налаштувань (namespace `wx`), тож **не стирається** разом із `Settings`; відсутність запису = «місто не задано».
Мережеві запити виконує окрема фонова задача: обробники лише читають / змінюють стан і відповідають одразу.
Запити стартують, лише коли Wi-Fi підключено, час синхронізовано (`/api/time`, `valid`) і вистачає вільної пам'яті.

Транспорт (S2b2): прогноз і пошук міста йдуть по звичайному HTTP (порт 80, без TLS; дані публічні, ключів немає),
тому працюють на будь-якому вході — радіо, Computer, Aux, Player — і в standby, а не лише в standby, як було з
HTTPS. HTTPS лишено як опцію прошивки (`weather_cfg::kUseHttps`). Якщо сервер відповів перенаправленням
(301 / 302 / 307 / 308), пристрій автоматично на нього не переходить: помилка `redirect`; за наявності вільної RAM
він один раз пробує той самий запит по HTTPS (`weather_cfg::kHttpsFallback`).
Дані оновлюються раз на 15 хв; після помилки — повтори через 30 с, 60 с, далі кожні 5 хв. Старі дані при помилці
**не скидаються** (`valid` лишається `true`, `ageMs` росте, `error` показує причину).

### 17.1. `GET /api/weather`

Усі поля присутні завжди; невідомі значення — `null`.

```json
{"configured": true, "city": "Київ", "lat": 50.4547, "lon": 30.5238,
 "valid": true, "tempC": 3.4, "code": 3, "isDay": true, "windMs": 2.1, "humidity": 81,
 "pressureHpa": 1015, "windDirDeg": 250,
 "condition": "cloudy", "ageMs": 120000, "error": null}
```

| Поле | Тип | Примітка |
|---|---|---|
| `configured` | bool | місто задано |
| `city`, `lat`, `lon` | рядок / число \| `null` | вибране місце (назва до 31 байта UTF-8) |
| `valid` | bool | є успішна відповідь для ЦЬОГО міста (після зміни / очищення міста скидається до першого успіху) |
| `tempC` | число \| `null` | °C, 1 знак |
| `code` | ціле \| `null` | код погоди WMO |
| `isDay` | bool \| `null` | день / ніч у місці |
| `windMs` | число \| `null` | швидкість вітру, м/с, 1 знак |
| `humidity` | ціле \| `null` | відносна вологість, % |
| `pressureHpa` | ціле \| `null` | [S2b3] атмосферний тиск, приведений до рівня моря (`pressure_msl`), гПа; `null` також, якщо джерело не віддало значення (при цьому `valid` лишається `true`) |
| `windDirDeg` | ціле \| `null` | [S2b3] напрямок вітру «звідки» (метеорологічний), градуси 0…359 (0 = північний; вітер дме в протилежний бік); `null`, якщо джерело не віддало значення |
| `condition` | рядок \| `null` | `clear`, `partly_cloudy`, `cloudy`, `fog`, `drizzle`, `rain`, `snow`, `thunder`, `unknown` |
| `ageMs` | ціле \| `null` | мс від останнього успішного отримання |
| `error` | рядок \| `null` | код ОСТАННЬОЇ помилки оновлення; скидається успіхом або зміною міста |

Коди `error`: `no_wifi` (немає Wi-Fi), `no_time` (час ще не синхронізовано), `low_memory` (мало вільної RAM, запит
відкладено), `timeout`, `tls` (збій TLS / перевірки сертифіката; лише якщо ввімкнено HTTPS), `redirect` (сервер відповів перенаправленням
301 / 302 / 307 / 308), `net` (немає зв'язку / DNS), `http_<код>` (відповідь
сервера, напр. `http_503`), `parse` (некоректна або завелика відповідь).

`condition` за кодом WMO: 0–1 → `clear`; 2 → `partly_cloudy`; 3 → `cloudy`; 45, 48 → `fog`; 51–57 → `drizzle`;
61–67, 80–82 → `rain`; 71–77, 85–86 → `snow`; 95–99 → `thunder`; решта → `unknown`.

### 17.2. Пошук міста

`POST /api/weather/search`, тіло `{"query": "Київ"}` — запит 1..64 байти UTF-8 (пробіли по краях відкидаються).
Відповідь `202 {"ok": true}`: пошук іде у фоні, результат — через `GET`.

- `400`: `no_body`, `invalid_json`, `unknown_field`, `missing_field` (`field`: `query`), `invalid_value` (`field`:
  `query` — не рядок, порожній, керувальні символи або некоректний UTF-8), `out_of_range` (`field`: `query`,
  `min`: 1, `max`: 64 — завеликий запит); `413 body_too_large`.
- `409 busy` — попередній пошук ще триває. `503 busy` — сервіс не готовий.

`GET /api/weather/search`:

```json
{"state": "done", "query": "Київ",
 "results": [{"index": 0, "name": "Київ", "admin1": "Київ", "country": "Україна", "lat": 50.4547, "lon": 30.5238}],
 "error": null}
```

`state`: `idle` (пошуку не було, `query` = `null`), `searching`, `done` (`results` непорожній, до 5 елементів),
`not_found` (нічого не знайдено), `error` (`error` = `no_wifi` / `no_time` / `low_memory` / `timeout` / `tls` / `redirect` / `net` /
`http_<код>` / `parse`). `results` — лише при `done`, інакше порожній масив. `admin1` і `country` можуть бути `null`.
Назва кандидата вже обрізана до 31 байта (так вона й збережеться).

### 17.3. Вибір і очищення міста

`POST /api/weather/location` — рівно один із двох варіантів тіла:

- `{"index": N}` — кандидат останнього пошуку (`index` = `results[].index`);
- `{"name": "Київ", "lat": 50.45, "lon": 30.52}` — пряме задання (`name` 1..31 байт UTF-8 без керувальних
  символів, `lat` −90..90, `lon` −180..180).

Успіх `200 {"ok": true, "city": "Київ"}`: місце запамʼятовується й зберігається в NVS, дані скидаються, перше
оновлення — за кілька секунд (за наявності Wi-Fi і часу).

- `400`: `no_body`, `invalid_json`, `unknown_field` (`field` = ім'я зайвого ключа), `conflicting_fields` (`index`
  разом з `name` / `lat` / `lon`), `missing_field` (`field`: `name` / `lat` / `lon`), `invalid_value` (`field`:
  `index` — не ціле; `name` — не рядок, порожній, довший за 31 байт, керувальні символи або некоректний UTF-8;
  `lat` / `lon` — не число), `out_of_range` (`field`: `index` з `min` 0 і `max` = кількість результатів − 1;
  `lat` з `min` −90, `max` 90; `lon` з `min` −180, `max` 180); `413 body_too_large`.
- `409 busy` — режим `index`, поки пошук ще триває; `409 no_results` — режим `index`, а останній пошук не дав
  результатів (не було пошуку, `not_found`, `error`).

`DELETE /api/weather/location` → `200 {"ok": true}`: місце й дані очищено, запис з NVS видалено (ідемпотентно).
Результат останнього пошуку не чіпається.

---

## 18. Media-плеєр (вхід Player): `/api/player` (P4a)

Вхід **Player** (індекс 3) грає з окремого media-модуля: SD-картка, USB-накопичувач або Bluetooth. Цей розділ — стан і
керування модулем. **Не плутати з §4.6:** `POST /api/player/{play,pause,stop,toggle,next,prev}` керують **радіо**
(вхід 0), а `POST /api/player/cmd` (§18.2) — **media-модулем** (вхід 3). Це різні маршрути й різні правила 409.

Перемкнути пристрій на вхід Player — `POST /api/input {"index":3}` (§4.5).

### 18.1. `GET /api/player`

Стан для опитування (≈ раз на секунду). **Завжди `200`** — у standby, на інших входах і без модуля теж; помилок 409 немає.
Відповідь має сталу форму (усі ключі є завжди), `Cache-Control: no-store`.

```json
{"active": true, "link": "online", "source": "sd", "state": "play", "shuffle": false, "repeat": "off", "scope": "all",
 "sd": true, "usb": false, "bt": "disconnected", "track": 3, "total": 12, "posMs": 61000, "durMs": 200000,
 "ageMs": 420, "errCount": 0, "btName": "", "artist": "Artist", "title": "Title", "album": "Album",
 "errCode": "", "fw": "1.2.3", "cur": 2}
```

| Поле | Тип | Значення |
|---|---|---|
| `active` | bool | активний вхід Player і пристрій не в standby |
| `link` | string | звʼязок із модулем: `offline` / `handshake` / `online` / `incompatible` (модуль не з протоколом v6, тобто прошивка < 1.2.0; P8f-b: було v5 / 1.1.0) |
| `source` | string | `none` / `sd` / `usb` / `bt` |
| `state` | string | `idle` / `scan` / `play` / `pause` / `stop` |
| `shuffle` | bool | випадковий порядок |
| `repeat` | string | `off` / `one` (повтор треку) / `all` (повтор усього) |
| `scope` | string \| null | (P4c-a) режим відтворення модуля: `all` — навігація по всьому носію, `folder` — лише в межах папки поточного треку; `null` — невідомо (модуль ще не звітував) або немає даних. Джерело — дзеркало модуля, §18.3 |
| `sd`, `usb` | bool | носій вставлено й змонтовано |
| `bt` | string | `disconnected` / `connected` / `pairing` |
| `track`, `total` | int | номер треку й кількість треків (як їх звітує модуль); 0 — невідомо |
| `posMs`, `durMs` | int | позиція й тривалість у мілісекундах (модуль звітує секундами → кратні 1000); 0 — невідомо |
| `ageMs` | int | скільки мс минуло від останнього повідомлення модуля про позицію; 0, якщо його ще не було |
| `errCount` | int | лічильник помилок модуля |
| `btName` | string | імʼя Bluetooth-пристрою; лише при `bt` = `connected`, інакше `""` |
| `artist`, `title`, `album` | string | теги треку (UTF-8; довгі обрізані на межі символу), `""` якщо немає |
| `errCode` | string | код останньої помилки модуля, `""` якщо немає |
| `fw` | string | версія прошивки модуля |
| `cur` | int | (P8a) 0-базний індекс поточного треку у списку §20 (`GET /api/player/list`); `-1` — невідомо (список не готовий, не SD / USB, не Player, SCOPE «папка» без однозначного збігу папки). Є завжди |

Правила:

- **Нулі, коли немає даних.** Усі поля, крім `active` і `link`, значущі лише при `active` = `true` **і** `link` =
  `"online"`. Інакше: `source` = `none`, `state` = `idle`, булеві `false`, `repeat` = `off`, `scope` = `null`, `bt` = `disconnected`,
  числа 0, рядки `""`. Тобто на радіо чи в standby `link` показує, чи модуль взагалі живий, решта порожня.
- **Позиція між оновленнями.** Модуль надсилає позицію рідко. Поточну позицію клієнт екстраполює сам:
  `pos = posMs + ageMs` при `state` = `"play"` (інакше `pos = posMs`), обмежуючи зверху `durMs`, якщо він > 0.
- Числа не перевищують `2^53`, тож безпечні для `Number` у JavaScript.

### 18.2. Керування: `POST /api/player/{cmd,source,shuffle,repeat,scope}`

Усі п’ять — JSON-тіло (рекомендовано `Content-Type: application/json`), **рівно один** ключ, без зайвих полів.
Відповідь успіху — `200 {"ok": true}`. Це означає лише «команду прийнято в чергу відправки модулю»: модуль команду **не
підтверджує**, результат видно в наступному `GET /api/player`.

| Маршрут | Тіло | Дія |
|---|---|---|
| `POST /api/player/cmd` | `{"cmd":"prev"}` / `{"cmd":"next"}` / `{"cmd":"toggle"}` | попередній / наступний трек / пауза-грати |
| `POST /api/player/source` | `{"source":"sd"}` / `"usb"` / `"bt"` | вибрати джерело напряму |
| `POST /api/player/shuffle` | `{"value":true}` / `{"value":false}` | випадковий порядок |
| `POST /api/player/repeat` | `{"value":"off"}` / `"one"` / `"all"` | режим повтору |
| `POST /api/player/scope` | `{"value":"all"}` / `{"value":"folder"}` | (P4c-a) режим відтворення: весь носій / лише папка (SCOPE 0 / 1), §18.3 |

`source` не приймає `"none"` (вимкнути джерело з веб-API не можна). Значення чутливі до регістру. Рядкові значення
розбираються після декодування JSON-escape (`"ne\u0078t"` = `"next"`).

Помилки (формат §1.1):

- `400`: `no_body`; `invalid_json` (синтаксис, **дублікат ключа**, сміття після обʼєкта, надто глибока вкладеність у
  зайвому полі); `unknown_field` (`field` = `"unknown"`; перевіряється раніше за `missing_field` / `invalid_value`);
  `missing_field` (`field` = `cmd` / `source` / `value`); `invalid_value` (`field` = той самий ключ: не рядок / не bool або
  слово не зі списку). `413 body_too_large`.
- `409` (§1.2): `standby`, `ota_in_progress`, `ir_learn_active`, `wifi_setup`, **`not_player_input`** (активний не вхід 3),
  **`link_not_online`** (`link` у `GET /api/player` не `online`).
- `503 busy`: контролер зайнятий або черга команд до модуля заповнена; повторіть запит.

Приклади:

```
POST /api/player/cmd      {"cmd":"next"}            -> 200 {"ok":true}
POST /api/player/repeat   {"value":"all"}           -> 200 {"ok":true}
POST /api/player/scope    {"value":"folder"}        -> 200 {"ok":true}
POST /api/player/scope    {"value":"none"}          -> 400 {"ok":false,"error":"invalid_value","field":"value"}
POST /api/player/source   {"source":"none"}         -> 400 {"ok":false,"error":"invalid_value","field":"source"}
POST /api/player/shuffle  {"value":1}               -> 400 {"ok":false,"error":"invalid_value","field":"value"}
POST /api/player/cmd      {"cmd":"next"}  (радіо)   -> 409 {"ok":false,"error":"not_player_input"}
POST /api/player/cmd      {"cmd":"next"}  (без модуля) -> 409 {"ok":false,"error":"link_not_online"}
```

Те саме, що роблять кнопки пристрою на вході Player (ті самі виклики до модуля); різниця — веб-запит повертає причину
відмови, а кнопка лише пише її в лог.

### 18.3. Режим відтворення `scope` (P4c-a)

Модуль має два режими навігації (`SCOPE,0|1`, UART-контракт розд. 4 і 6):

| `scope` | SCOPE | що грає / що лічить |
|---|---|---|
| `all` | 0 | весь носій: NEXT / PREV, shuffle, repeat і `track` / `total` рахуються по всьому списку |
| `folder` | 1 | лише папка поточного треку; `track` / `total` — номер у папці та кількість треків папки |

- **Джерело істини — модуль.** Модуль сам зберігає SCOPE у своєму NVS (за замовчуванням `all`). Прошивка
  пристрою її **не зберігає** і **не надсилає після `HELLO`** (на відміну від `AUTOSTART` і `LVL`, §19); `scope` у `GET /api/player` —
  дзеркало повідомлень модуля (подія `SCOPE` при зміні, повний стан після `HELLO` / `GET`). Тому після перезапуску
  пристрою або модуля режим лишається таким, який мав модуль.
- **`null`** — режим ще невідомий (модуль не звітував) або даних немає (не Player, standby, `link` не `online`).
- **Відповідь `200 {"ok":true}`** означає лише «команду прийнято в чергу»: нове значення `scope` і нова пара
  `track` / `total` з’являться в наступному `GET /api/player` (модуль відповідає подією `SCOPE` лише при зміні значення; на активному sd / usb за нею одразу йде новий `TRACK`).
  Ця команда не перериває поточний трек; у стані `scan` модуль лише запам’ятовує значення; для
  джерела `bt` режим зберігається й звітується, але на відтворення не впливає.
- **Помилки** — ті самі, що у `shuffle` / `repeat` (§18.2): `400` (`no_body`, `invalid_json`, `unknown_field`, `missing_field`,
  `invalid_value`, `field` = `value`), `413`, `409` (`standby`, `ota_in_progress`, `ir_learn_active`, `wifi_setup`,
  `not_player_input`, `link_not_online`), `503 busy`. Зміна режиму без зв’язку з модулем не відкладається й не
  зберігається — відповідь `409 link_not_online`.
- **`cur` і `scope`.** При `all` індекс `cur` = `track` − 1 (однозначно). При `folder` `track` — номер у папці, тому `cur`
  визначається лише за ЄДИНИМ збігом (ім’я папки + кількість файлів), інакше `-1`: клієнт не має
  показувати помилку, але підсвітка поточного файлу в режимі «папка» може зникати (папки з однаковим
  ім’ям і кількістю файлів).
- **Веб-клієнт (P4c-b).** Перемикач «Усі файли» / «За папками» в блоці «Файли» на «Головній» (web_ui.md §10) визначає `scope`: початковий режим береться з `GET /api/player` (`null` → «Усі файли»),
  клік шле ОДИН `POST /api/player/scope` (`all` / `folder`), зміну `scope` іншим клієнтом веб підхоплює опитуванням картки плеєра; окремих запитів немає.

## 19. Налаштування media-плеєра і Bluetooth: `/api/player/settings`, `/api/player/bt` (P5a)

Налаштування, які пристрій **зберігає сам** (окремий простір NVS `mp`). Рівні `lvl` пристрій **відправляє модулю після кожного
рукостискання** (`HELLO` → `READY`), бо модуль їх не зберігає (після його перезавантаження всі `lvl` = 0 дБ). `autostart`
(при `FEATURE_MODULE_SLEEP` = 1, релізне значення) модулю **не пересилається**: це налаштування самого пристрою («що робити при
вході на Player», §19.1), а модулю після кожного `HELLO` шлеться `AUTOSTART,0` (`docs/module_sleep.md`). Значення `null` =
«не встановлено»: для `lvl` пристрій нічого не шле й модуль лишається зі своїм значенням, `autostart` = `null` діє як `true`.
Налаштування зберігаються **на всіх входах і в standby**: вхід Player не потрібен. Shuffle / repeat / scope тут не зберігаються.

### 19.1. `GET /api/player/settings`

Завжди `200`, `Cache-Control: no-store`:

```json
{"autostart":true,"lvl":{"sd":-6,"usb":null,"bt":-10},"lvlMin":-40,"lvlMax":0}
```

| Поле | Тип | Значення |
|---|---|---|
| `autostart` | bool \| null | (P13a, `FEATURE_MODULE_SLEEP` = 1) `true` / `null` — при вході на Player S3 будить модуль (`SRC,<останнє>`), і той відновлює трек та грає; `false` — те саме, але S3 одразу після старту відтворення шле `PAUSE`. Сам модуль завжди має `AUTOSTART` = 0 (S3 шле це після кожного `HELLO`). При `FEATURE_MODULE_SLEEP` = 0 — як раніше: `true` — модуль після завантаження сам відновлює останнє джерело й трек; `false` — стартує з `src=off` |
| `lvl.sd` / `lvl.usb` / `lvl.bt` | ціле \| null | цифрове послаблення виходу модуля для джерела, дБ, `lvlMin..lvlMax`, крок 1; діє, коли це джерело активне |
| `lvlMin` / `lvlMax` | ціле | межі (зараз `-40` / `0`); верхню межу може бути знижено в прошивці без зміни API |

**Рівень.** Верхня межа `0` не обмежена програмно (рішення власника). Прямий вихід PCM5102 на вхід PCM1808 без дільника
ще не проходив ступінчастий тест рівня: починайте з низьких значень (−30…−20) і піднімайте обережно.

### 19.2. `POST /api/player/settings`

Часткове оновлення: хоча б одне з полів; невказані поля не змінюються. `null` очищає значення.

```json
{"autostart":false}
{"lvl":{"sd":-12}}
{"autostart":true,"lvl":{"usb":-6,"bt":null}}
```

Відповідь успіху — `200 {"ok":true}`. Значення **завжди** зберігається (NVS пишеться з дебаунсом ≈ 1,5 с). Якщо `link` у
`GET /api/player` = `online`, змінені значення одразу йдуть модулю (`LVL,<джерело>,<N>`; `AUTOSTART,<0|1>` — лише при `FEATURE_MODULE_SLEEP` = 0, інакше значення лишається на S3); інакше їх буде
відправлено після наступного рукостискання — відповідь однаково `ok`. Модуль команди не підтверджує.

Помилки (формат §1.1; розбір суворий, перша знайдена помилка за порядком у тілі):

- `400`: `no_body`; `invalid_json` (синтаксис, **дублікат ключа** на будь-якому рівні, сміття після обʼєкта);
  `unknown_field` (`field` = `"unknown"`: будь-який ключ, крім `autostart` і `lvl`, а всередині `lvl` — крім `sd` / `usb` / `bt`);
  `missing_field` (порожній обʼєкт `{}` або `"lvl":{}`); `invalid_value` (`field` = `autostart` / `lvl` / `lvl.sd` …:
  не bool, не ціле — рядок, дріб, експонента, масив); `out_of_range` (`field` = `lvl.sd` …: ціле поза `lvlMin..lvlMax`).
- `413 body_too_large`.
- `409`: `ota_in_progress`, `ir_learn_active`. **`standby` не повертається.**

### 19.3. `POST /api/player/bt`

Тіло `{"action":"pair"}` або `{"action":"forget"}` (рівно один ключ). Відповідь `200 {"ok":true}` означає лише «команду
поставлено в чергу» (`BTPAIR` / `BTFORGET`); результат — у `bt` наступного `GET /api/player` (`pairing` / `connected` /
`disconnected`). Вхід Player **не потрібен**, але лінк має бути `online`.

Модуль помилку `ERR bad_state` надсилає асинхронно, тому пристрій перевіряє умови **заздалегідь за дзеркалом модуля**:

- `409 link_not_online` — `link` не `online` (обидві дії);
- `409 not_bt_source` — `pair`, коли активне джерело модуля не `bt` (контракт: `BTPAIR` діє лише при `src=bt`);
- `409 bt_busy` — `pair`, коли телефон уже підключений (спершу `forget`).

`forget` діє в будь-якому стані модуля (стирає збережений телефон і ключі зв'язку).
Помилки тіла — як у §19.2 (`field` = `action`). `503 busy` — черга команд до модуля заповнена.

### 19.4. Пауза після холодного старту

Коли лінк модуля стає `online` (старт S3 або перезапуск модуля), а активний вхід **не Player** або пристрій у standby,
і модуль **грає** (`play` / `scan`), пристрій шле `PAUSE` один раз (протягом 3 с після появи лінку, чекаючи на перший
стан модуля). Якщо активний вхід — Player, нічого не робиться (автостарт за налаштуванням). У `idle` / `pause` / `stop`
`PAUSE` не шлеться (інакше `ERR bad_state`).

При `FEATURE_MODULE_SLEEP` = 1 поза входом Player і в standby пристрій додатково вимикає джерело модуля (`SRC,off`: у standby
одразу, на іншому вході через 5 с), а при вході на Player будить його — див. `docs/module_sleep.md`.

Приклади (`curl`):

```
curl -s http://192.168.0.108/api/player/settings
curl -s -X POST http://192.168.0.108/api/player/settings -H "Content-Type: application/json" -d '{"autostart":false,"lvl":{"sd":-12}}'
curl -s -X POST http://192.168.0.108/api/player/settings -d '{"lvl":{"sd":-41}}'
   -> 400 {"ok":false,"error":"out_of_range","field":"lvl.sd"}
curl -s -X POST http://192.168.0.108/api/player/bt -d '{"action":"pair"}'
   -> 409 {"ok":false,"error":"not_bt_source"}   (активне джерело модуля не bt)
```

## 20. Список файлів і запуск файлу: `/api/player/list`, `/api/player/folders`, `/api/player/playfile` (P8a)

Media-модуль (протокол UART v6, прошивка модуля ≥ 1.2.0; P8f-b: було v5 / 1.1.0) віддає список файлів активного носія (SD або USB). Пристрій сам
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

Завжди `200`. Запис = папка зі своїм суцільним діапазоном власних файлів (піддерева в діапазон батька не входять). З протоколом v6
(P8f-b) список — це ДЕРЕВО: у ньому є корінь `/` (завжди першим, якщо є хоч один файл — навіть із `count` = 0) і проміжні папки
лише з підпапками (`count` = 0). Порожніх гілок (без файлів) немає. Діапазони не перекриваються й покривають `0..total-1`; сума
`count` усіх записів = кількість треків (`total` у §20.1 при `ready` = `true` і без `truncated`).

```json
{"id": 3, "ready": true, "total": 3, "offset": 0,
 "folders": [{"i": 0, "n": "/", "from": 0, "count": 12, "d": 0}, {"i": 1, "n": "Music", "from": 12, "count": 0, "d": 1},
               {"i": 2, "n": "Rock", "from": 12, "count": 40, "d": 2}]}
```

`n` — остання компонента шляху (`"/"` для кореня, до 48 Б), `from` — індекс першого ВЛАСНОГО файлу (для запису з `count` = 0 — індекс
першого файлу наступного запису), `count` — кількість власних файлів.

**`d` (P8f-b) — глибина папки в дереві, є в КОЖНОМУ записі:** ціле `0..15`, `0` — корінь `/`. Прошивка модуля сканує до 5 рівнів,
глибші каталоги модуль ігнорує. Записи йдуть у порядку pre-order (батько, потім його піддерево); батько запису з глибиною `d` — найближчий
ПОПЕРЕДНІЙ запис із глибиною `d − 1`, тому дві папки з однаковим іменем у різних гілках відрізняються батьком. Перший запис завжди має
`d` = 0, кожен наступний — `1..(попередня + 1)`: прошивка інакше відкидає сторінку списку. Дерево будує клієнт стеком за `d`. Папка
з `count` = 0 — корінь без власних файлів або папка лише з підпапками. `i` — номер запису в цьому списку (не обовʼязково збігається з
номером «папки» в інших місцях), `f` у §20.1 — той самий `i`. Запасний режим клієнта: веб-інтерфейс показує дерево, лише якщо `d` є в
КОЖНОМУ записі; якщо його немає хоча б в одному (стара прошивка пристрою без P8f-b — модуль proto 5) — плоский список, як раніше (для
прошивки з P8f-b це не трапляється). Клієнт терпить
некоректні дані: перший запис із `d` ≠ 0 → віртуальний корінь; стрибок глибини більше ніж на 1 → дитина найближчого предка;
піддерева без жодного файлу не показуються; файли поза діапазонами папок — вузол «Без папки».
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
