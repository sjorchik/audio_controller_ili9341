# Веб-інтерфейс: каркас фронтенду (Prompt 19, доповнено Prompt 20, 21, 22, 23, 24, 25b, 29b, 39b, 51a, 51b, V3, H2, W1, W2, W3, W4a, W4b і W4c)

Документ для наступних промптів (P25+). Нові сторінки додаються **лише змінами в `webui/`** — без правок C++.
Контракт API — `docs/web_api.md`.

## 1. Як це працює

```
webui/**  --tools/build_web.py-->  src/net/web_assets_gen.cpp  --компіляція-->  gzip-масиви у flash прошивки
```

- Вихідники — `webui/` (читабельні, у git). Згенерований `src/net/web_assets_gen.cpp` у `.gitignore`.
- `platformio.ini`: `extra_scripts = pre:tools/build_web.py` — скрипт виконується перед КОЖНОЮ збіркою. Вручну: `python tools/build_web.py` (друкує таблицю «файл / сирий / gzip»). Файл переписується лише якщо вміст змінився.
- Для кожного `x.html` автоматично є псевдонім `/x`; `/` = `/index.html`. Нові `.html/.css/.js/.svg/.json/.ico/.png/.txt/.webmanifest` у `webui/` підхоплюються самі (інше розширення = помилка збірки).
- Сторінки НЕ в LittleFS: `uploadfs` їх не чіпає, і вони оновлюються з прошивкою (у т.ч. через OTA). Після зміни `webui/` потрібна перепрошивка.
- Режим AP (captive portal) має власний сервер у `wifi_manager.cpp`; вбудовані сторінки віддає лише сервер STA.

## 2. Структура `webui/`

| Файл | Призначення |
|---|---|
| `index.html` | сторінка «Головна» (W1: вхід, гучність (з P8d годинник і погода — у шапці, §5.12); радіо й станції — на вході WiFi Radio, картка «Плеєр» і блок «Файли» — на вході Player, §5.10, §10, §11) |
| `css/app.css` | усі спільні стилі й токени |
| `js/common.js` | спільний код (підключати ПЕРШИМ) |
| `js/nav.js` | список сторінок + `renderNav()` (підключати ДРУГИМ) |
| `js/home.js` | логіка Головної (з P8d без годинника й погоди — вони в шапці, `common.js`) |
| `stations.html`, `js/stations.js` | сторінка «Станції» (P20): список, форма, переміщення, імпорт / експорт; рівень станції `levelDb` — поле форми, «Застосувати», бейдж у списку (P25b); з W4a список — рядки в одній картці (`section.card.card-flush` > `ul.station-list.rows`), поточна станція підсвічена, картка без рядків ховається |
| `audio.html`, `js/audio.js` | сторінка «Аудіо» (P51b, переписана): EQ (кількість смуг і частоти — з `GET /api/eq`; у прошивці зараз 10 смуг) і баланс ДЛЯ КОЖНОГО входу (4 входи, D2b) — вкладки входів, повзунки, скидання параметра й «Скинути вхід»; гучність / мʼют / перемикання входу — на «Головній» (див. §5.2, §5.7) |
| `ir.html`, `js/ir.js` | сторінка «Пульт» (P22, `/ir`; P51b: лише навчальні дії, українські підписи, «Вхід: <назва>»): мапа дій по групах (код кнопки — RC5 «адр. · ком.» або Panasonic «0x…», P16d), навчання, очищення, імпорт / експорт; зразок довгої операції з опитуванням статусу; з W4b кожна група — картка-список (`section.card.card-flush` > `.card-pad` із шапкою + `ul.station-list.rows`), `fieldset#grp` — `group-bare` |
| `settings.html`, `js/settings.js` | сторінка «Налаштування» (P23, `/settings`; з P50a / P51a — без типу процесора; D2b — 4 входи): назви входів; блок «Входи» (V3): у кожному з 4 входів галочка активації (вхід 0 завжди активний) і повзунок чутливості VU (`/api/vu`); яскравість і орієнтація дисплея, короткий підсумок Wi-Fi з посиланням на `/wifi.html`; кожне поле зберігається окремим `POST /api/settings`. З W3: окрема картка `section#city` «Погода й місто» (власний `fieldset#wx-grp`): поточне місто й стан погоди, пошук міста, вибір, видалення (§5.11); решта сторінки в картках W1 без змін функціональності |
| `wifi.html`, `js/wifi.js` | сторінка «Wi-Fi» (P29b, `/wifi`): поточне зʼєднання, збережені мережі (пріоритет, зміна пароля, видалення, «Підключитись»), скан і додавання; зразок «скан + форма» і очікування після зміни мережі (§5.6); з W4a стан зʼєднання — бейдж у шапці картки, списки мереж — рядки в картках (`.card-flush` + `.card-pad` + `ul.station-list.rows`). Сторінку віддає лише сервер STA; у режимі AP порт 80 займає портал зі своєю вбудованою сторінкою (`wifi_manager.cpp`), `wifi.html` і `app.css` там недоступні |
| `system.html`, `js/system.js` | сторінка «Система» (P23, `/system`): інформація з `/api/system` (за кнопкою), картка «Оновлення прошивки» (OTA, P24), сервісні дії з підтвердженням; з W4b — дві колонки ≥ 900 px (`.home-grid` > `.col`: ліворуч «Інформація», праворуч OTA і «Сервісні дії»), «Інформація» і «Сервісні дії» — `.card-flush`, «Перезапустити» — `.btn-danger-outline`, обидва скидання — `.btn-danger`, fieldset-и — `group-bare` |
| `js/filelist.js` | блок «Файли» на «Головній» (P8c): список файлів плеєра (SD / USB) із `GET /api/player/list` і `/folders`, запуск файлу `POST /api/player/playfile`; докладніше — §10 |
| `favicon.svg` | іконка вкладки |
| `apple-touch-icon.png` (180×180), `icon-192.png`, `icon-512.png`, `manifest.webmanifest` | іконки й маніфест ярлика на головному екрані Android / iOS (H2, §5.9) |

Скрипти — класичні (`<script src>`, не модулі): `const`/функції верхнього рівня `common.js` і `nav.js` видимі в решті скриптів.

## 3. Як додати сторінку

1. Створіть `webui/<id>.html` за шаблоном:

```html
<!doctype html>
<html lang="uk">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="color-scheme" content="dark light">
<title>Станції</title>
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<link rel="icon" type="image/png" sizes="192x192" href="/icon-192.png">
<link rel="icon" type="image/png" sizes="512x512" href="/icon-512.png">
<link rel="manifest" href="/manifest.webmanifest">
<meta name="theme-color" content="#14171c">
<link rel="stylesheet" href="/css/app.css">
</head>
<body>
<header class="topbar">
  <div class="topbar-row">
    <h1 class="brand" id="brand"></h1>
    <span id="wifi" class="wifi" role="img"></span>
    <button id="btn-power" class="btn btn-icon" type="button" aria-pressed="false" aria-label="Живлення" data-icon="power"></button>
  </div>
  <nav id="nav" class="nav" aria-label="Розділи"></nav>
</header>
<main class="page">
  <div id="banners" class="banners"></div>
  <!-- вміст сторінки -->
</main>
<script src="/js/common.js"></script>
<script src="/js/nav.js"></script>
<script src="/js/stations.js"></script>
</body>
</html>
```

   Кнопка живлення й індикатор Wi-Fi в шапці — частина каркаса; їх поведінку зараз реалізує `home.js`. Для інших сторінок або винесіть цю логіку в `common.js`, або не показуйте елементи. Сторінка «Станції» лишає лише `#brand`, `#nav` і `#wifi` (індикатор малює `renderWifi(node, st.wifi)` зі `status`); кнопки живлення там немає.
2. Створіть `webui/js/<id>.js`; на початку викличте `initShell('<id>')`.
3. У `nav.js` переведіть `enabled: false` → `true` для цієї сторінки. `href` має збігатися з файлом (`/stations.html`).
4. `python tools/build_web.py` → збірка → прошивка.

## 4. CSS-компоненти (`app.css`)

Токени — CSS-змінні в `:root`. З W1 тема ОДНА — темна, з кольорами екрана пристрою (`color-scheme: dark`; світлої теми немає): фон `--bg` #0f1115, шапка `--header` #14171c, картка `--surface` #1a1d23, неактивний елемент `--surface-2` #232830, межа `--line` #2a2f38, текст `--text` #f2f4f7, вторинний `--muted` #9aa3ad, приглушений `--dim` #6b7480 (лише для декоративного), акцент `--accent` #2fb8a0 (текст на акценті `--accent-ink` #0f1115), виділений рядок `--selected` #16332f; стани `--warn` #e0a030 (бурштиновий; попередження — НЕ акцент), `--ok` #4cc26a, `--err` #d85050, `--info` (= акцент); відступи `--sp-1..--sp-6` (4/8/12/16/24/32 px); радіуси `--r-s --r-m --r-l`; `--tap` (44 px); шрифт системний `--font`, шкала `--fs-xs … --fs-xl`. Кольорів у компонентах не хардкодьте.

| Клас | Призначення |
|---|---|
| `.page` | контейнер вмісту (max 960 px) |
| `.home-grid` + `.col` | одна колонка на телефоні, дві ≥ 900 px |
| `.card`, `.card-head`, `.card-title` | картка, її шапка, заголовок |
| `fieldset.group` | група елементів; `disabled` на fieldset вимикає всі контролі всередині |
| `.btn` | кнопка (≥ 44×44) |
| `.btn-primary` / `.btn-ghost` / `.btn-danger` | варіанти |
| `.btn-icon` / `.btn-lg` / `.btn-xl` | квадратна / велика / кругла велика; `aria-pressed="true"` підсвічує кнопку |
| `.slider` | `<input type="range">` |
| `.badge` + `.badge-ok/.badge-warn/.badge-err` | бейдж статусу (без модифікатора — нейтральний) |
| `.banner` + `.banner-warn/.banner-error`, `.progress` | банер (створюйте через `setBanner`) |
| `.toast`, `.toasts` | створюються через `toast()` |
| `.dialog` | створюється через `confirmDialog()` |
| `.list`, `.row` (`.idx`, `.name`, `aria-current="true"`) | прокручуваний список кнопок |
| `.seg` (кнопки з `role="radio"`, `aria-checked`) | сегментований перемикач; `data-active="true"` на кнопці додає крапку «активний» (P51b: вкладка входу, що зараз грає на пристрої) |
| `.form`, `.field` (`<label>` + `.input`/`.select`), `.field-error`, `.switch` | форми |
| `.table-wrap` + `.table` | таблиця (обгортка дає горизонтальну прокрутку) |
| `.marquee` (> `<span>`) | біжучий рядок; керується `home.js: setMarquee` |
| `.toolbar` | ряд кнопок, що переноситься (кнопки розтягуються) |
| `.param` > `.param-head` (назва + `output.param-val`) + `.param-row` (−, `.slider`, +, `.btn-zero`) | рядок параметра з повзунком (P21); `.slider-c` додає позначку центру. P51b: `.bal-wrap` (повзунок + `.bal-scale` «Л · 0 · П» під ним) замінює `.slider` у `.param-row` балансу; `.in-panel` — набір повзунків одного входу (ховається атрибутом `hidden`); `fieldset.group-bare` — `fieldset` без рамки й відступів (обгортка без вигляду картки) |
| `.in-row` (+ `.param`) | рядок входу на «Налаштуваннях» (V3): `label.switch` (галочка + назва) зверху, `.param-row` (`.slider`, `output.param-val`, `.btn-zero`) знизу; рядки розділяє лінія; на вузьких екранах складання не потрібне (структура вже в два ряди) |
| `.station-list` > `li.station` | список-картки станцій: `.station-main` (`.idx`, `.station-text` > `.station-name` + `.station-url`), `.station-actions`; `aria-current="true"` = поточна |
| `.dialog.dialog-form` | діалог із формою (`h2`, `.form` > `.field`, `.dialog-actions`) |
| `.badge.station-level` | приглушений бейдж рівня в `.station-main` (P25b); без крапки, ховається < 480 px |
| `.level-val` | підпис значення («−20 дБ») праворуч від повзунка у `.param-row` форми станції (P25b) |
| `fieldset.group.is-busy` | разом із `disabled`: «зайнято» без сильного затемнення (на час запиту) |
| `.ir-learn`, `.ir-target` | панель навчання кнопки пульта (P22): рамка акценту, велика назва цілі; кнопки — `.dialog-actions`. Рядки дій на сторінці «Пульт» — це `ul.station-list.rows` / `li.station` (див. вище), групи — `section.card.card-flush` (W4b) |
| `.card-flush`, `.card-pad`, `ul.station-list.rows` | W4a: картка без внутрішніх відступів із рядками-списком (`.rows` робить із `li.station` плоскі рядки з лініями, поточний — `aria-current="true"`, кнопки-іконки без рамки); `.card-pad` — відступи для шапки / підказок / панелі кнопок такої картки; порожній `.rows` і порожній `.hint` ховаються |
| `.lock` | значок замка (`icon('lock')`) поруч із SSID захищеної мережі (P29b); списки мереж — це `ul.station-list` / `li.station`, смужки сигналу — `.wifi` усередині `.station-main` |
| `.kv` | таблиця «параметр — значення» (`table.table.kv`): перша колонка приглушена, значення переносяться по символах |
| `.danger-zone` | картка з небезпечними діями (рамка `--err`); дії — `ul.station-list.rows` / `li.station` (W4b) + `.btn-danger` для незворотних; на < 600 px кнопки дій на всю ширину |
| `.btn-danger-outline` | W4b: контурна «небезпечна» кнопка (рамка й текст `--err`) для оборотної, але переривчастої дії («Перезапустити»); незворотні лишаються `.btn-danger` |
| `.card-flush .kv` | W4b: таблиця «параметр — значення» на всю ширину картки (відступи першої / останньої колонки `--sp-4`, лінія над таблицею) |
| `.ota-file`, `.ota-name`, `.ota-pick`, `.ota-prog` | картка OTA (P24): рядок вибору файлу, блок передачі з `.progress` (12 px) і кнопкою «Скасувати» (поза `fieldset`) |
| `.wait`, `.wait-box`, `.spinner` | екран очікування перезапуску (створює `waitScreen`); `p` у ньому зберігає переноси рядків |
| `.stack`, `.row-flex`, `.spacer`, `.muted`, `.hint`, `.num`, `.visually-hidden` | службові |
| `.seg.chips` | чіпи входів на Головній (W1): кнопки-таблетки в рядок із переносом, активний — акцент |
| `.hdr-wx` (`.hdr-time`, `.hdr-info` > `.hdr-now` (`.hdr-temp`, `.hdr-cond`) + `.hdr-city`), `.wx-credit`, `.page-credit` | шапка: блок «час + погода» (P8d; `is-stale` приглушує погоду; ≤ 520 px ховається місто, ≤ 420 px — стан) і рядок атрибуції Open-Meteo; картки `.wx-card` більше немає |
| `.files-mode`, `.files-scroll`, `.files-warn`, `.files-count`, `li.station.file` > `.file-btn` (`.idx`, `.file-mark`, `.file-name`), `li.folder` > `.folder-btn` (`.folder-ico`, `.folder-name`) | блок «Файли» (P8c): перемикач вигляду, прокручуваний список (≈ 260 px), попередження `truncated`, підпис «N файлів, M папок», рядок файлу (на всю ширину — кнопка), заголовок папки; поточний файл — `aria-current="true"` |
| `.note`, `.card-hint` | рядок-примітка й картка-підказка з акцентною смужкою ліворуч (W1) |
| `.btn-mute` | кнопка «Без звуку» на всю ширину картки гучності (W1) |
| `label.switch` > `input[type="checkbox"]` | перемикач-тумблер (W1: лише CSS, розмітка та сама) |
| `#city`, `.wx-set-now` (`.wx-set-city`, `.wx-set-stat` + `.is-err`), `.wx-msg`, `.wx-cand`, `.wx-del`, `.wx-note`, `.spinner-s` | картка «Погода й місто» на «Налаштуваннях» (W3): якір `#city` (`scroll-margin-top` під шапку, `:target` — рамка акценту), рядки стану, повідомлення пошуку, список кандидатів (це `ul.station-list` / `li.station`), кнопка «Видалити місто», дрібні рядки; `.spinner-s` — малий індикатор «Шукаю…». Сусідні `fieldset.group` на `.page` розділяє відступ |

Правила: цілі натискання ≥ 44 px; фокус видно через `:focus-visible`; `[hidden]` завжди ховає елемент.

## 5. Публічні функції `common.js`

Усі глобальні. Єдиний об'єкт налаштувань — `CONFIG` на початку файлу (інтервали, тайм-аути, пороги; додавайте нові ключі туди, а не «магічні» числа в код сторінок).

| Сигнатура | Опис |
|---|---|
| `api.get(path, timeoutMs?) → Promise<json>` | GET; JSON-відповідь |
| `api.post(path, body?, timeoutMs?) → Promise<json>` | POST із JSON (`{}` за замовчуванням) |
| `api.getVu(timeoutMs?) → Promise<json>` | `GET /api/vu` (V3): `{input, minDb, maxDb, stepDb, inputs:[{index, sensitivityDb}×N]}  (N = `CONFIG.inputCount`, зараз 4)` |
| `api.setVu(value, input?, timeoutMs?) → Promise<json>` | `POST /api/vu` (V3): `input` передавайте явно (як у `setBalance`); відповідь `{ok, input, sensitivityDb}` |
| `api.base() → string` | базова адреса (порожня в продакшені) |
| `class ApiError { status, code, reason, data }` | кидається при будь-якій помилці. `code` = `error` з тіла (або `network`/`timeout`/`bad_response`), `reason` = `reason` з тіла, `data` — все тіло (`field`, `min`, `max`…) |
| `errorText(e) → string` | українське повідомлення; пошук у `REASONS` за `reason`, потім за `code` |
| `REASONS` | словник код → текст. Нові коди додавайте сюди |
| `toast(text, kind?)` | `kind`: `'ok'` / `'error'` / інше = info; `aria-live` |
| `confirmDialog(text, {okText, cancelText, danger}?) → Promise<boolean>` | модальний діалог (`<dialog>`) |
| `setBanner(id, text\|null, kind?, {progress}?)` | показати/оновити/прибрати банер у `#banners`; `kind`: `'info'`/`'warn'`/`'error'`; `progress` 0..100 малює смугу |
| `createPoller(fn, {intervalMs}?) → {start, stop, now}` | опитування (див. §6) |
| `connection.offline`, `onConnectionChange(fn(offline))`, `setOffline(bool)` | стан звʼязку; банер «Немає звʼязку» керується пулером |
| `el(tag, attrs?, ...children) → Element` | будівник DOM. Рядки-діти — ЗАВЖДИ текст; `onclick: fn` додає слухач; `false/null` пропускаються |
| `$(sel, root?)` | `querySelector` |
| `clamp(v, lo, hi)`, `setText(node, text)`, `setAttr(node, name, value)` | `setText`/`setAttr` пишуть лише при зміні |
| `icon(name) → SVGElement`, `setIcon(node, name)`, `hydrateIcons(root?)` | іконки: `power play pause stop prev next volume mute minus plus refresh search edit trash arrow-up arrow-down move upload download check close reset lock`; `hydrateIcons` обробляє `[data-icon]` |
| `api.put(path, body?, timeoutMs?)`, `api.del(path, timeoutMs?)` | PUT із JSON / DELETE без тіла (P20) |
| `api.send(method, path, body, contentType, timeoutMs?) → Promise<json>` | СИРЕ тіло (`File`/`Blob`/рядок) із заданим `Content-Type`; відповідь — JSON. Для імпорту |
| `api.blob(path, timeoutMs?) → Promise<Blob>` | GET файлу (експорт). Помилки — як у решти `api.*` (`ApiError`) |
| `downloadBlob(blob, name)`, `fileStamp() → 'YYYY-MM-DD'` | зберегти Blob як файл; дата для імені файлу |
| `byteLength(s)`, `formatBytes(n)`, `debounce(fn, ms)` | довжина в байтах UTF-8 (сервер рахує байти); «12.3 КБ» / «7.0 МБ» (не число → «—»); відкладений виклик |
| `formatUptime(ms)` | «3 діб 4 год 5 хв»; менше хвилини — «42 с» |
| `waitScreen(title, text, spin)` → `{set(title, text, spin, button?)}` | повноекранне очікування (`.wait`); сторінка під ним стає `inert`. Закрити не можна — лише `location.reload()` |
| `waitForDevice({delayMs, timeoutMs, intervalMs, onTick})` → `Promise<bool>` | опитує `/api/status`, поки пристрій не відповість після перезапуску: була недоступність **або** `uptimeMs` менший за час очікування (швидкий reboot) |
| `rebootAndWait(path, body, before)` | POST (`body === undefined` → без тіла) → `waitScreen` → `waitForDevice` → `location.reload()`; таймаут → кнопка «Оновити сторінку». Помилку запиту кидає (toast — у викликача); `before()` зупиняє опитування сторінки |
| `rssiToBars(rssi) → 0..4`, `renderWifi(node, status.wifi)` | індикатор Wi-Fi |
| `createSlider(input, {send, onInput, onFail}) → {held, hold, release, send}` | повзунок з тротлінгом і утриманням (P21), див. §5.2 |
| `fmtSigned(v) → string` | `+3` / `0` / `−3` (P21) |
| `formatEta(sec) → string` | залишок часу: «8 с», «1 хв 5 с»; не число → «—» (P24) |
| `initShell(activeId)` | заголовок, іконки, навігація, dev-банер |

Нова в P22: `CONFIG.irLearnPollMs` (400), `irStatusPollMs` (2000), `irImportMaxBytes` (8192); у `REASONS` — `not_learnable`, `unknown_action`, `invalid_action`, `no_code_for_action`, `not_in_conflict`. Нових іконок і функцій немає.

Нова в P23: `CONFIG.settingsPollMs` (2000), `savedMs` (1800), `inputNameMaxBytes` (31), `processorInputs` (`Tda7318`: 4, `Pt2313l`: 3), `rebootPollMs` (1500), `rebootPingMs` (2500), `rebootTimeoutMs` (60000), `apSsid`, `apAddress`, `mdnsHost`; у `REASONS` — `invalid_name`, `expected_array_of_4`, `empty_request`. `errorText` бере `min` / `max` з `errors[0]` для `POST /api/settings`.

Нова в P24: `CONFIG.otaMinBytes` (262144), `otaMaxBytes` (5767168, запасний ліміт), `otaMagic` (0xE9), `otaUploadTimeoutMs` (300000), `otaRebootDelayMs` (1500), `otaRebootTimeoutMs` (90000); у `REASONS` — `incomplete`, `begin_failed`, `write_failed`, `no_ota_partition`, `ota_done_restarting`; `formatEta`. Іконок нових немає.

Нова в P25b: `CONFIG.stationLevelMinDb` (−24), `stationLevelMaxDb` (0), `stationLevelDefaultDb` (−20; P25c: було −6); у `REASONS` — `level_invalid`, `level_out_of_range`; `errorText` додає межі `min…max` до `level_out_of_range` так само, як до `out_of_range`. Нових іконок і функцій немає.

Нова в P29b: `CONFIG.wifiPollMs` (3000), `wifiWriteTimeoutMs` (10000), `wifiScanPollMs` (1500), `wifiScanTimeoutMs` (20000), `wifiSwitchTimeoutMs` (60000), `wifiSsidMaxBytes` (32), `wifiPassMin` (8), `wifiPassMax` (63); у `REASONS` — `wifi_ssid_invalid`, `wifi_password_invalid`, `wifi_list_full`, `wifi_scan_busy`, `wifi_busy`; іконка `lock`. Коди `index_out_of_range` / `invalid_index` у `REASONS` написані для станцій, тому `wifi.js` підміняє їх (і `not_found`) своїм текстом про мережі через локальний `errText`.

Нова в P51a (за поточним `common.js`): `CONFIG.inputCount` (4 — ЄДИНА константа кількості входів; у P51a було 3, `inputDefaultNames` = WiFi Radio / Computer / Aux / Player), `volumeMin` / `volumeMax` (0 / 100), `balanceMinDb` / `balanceMaxDb` / `balanceStepDb` / `balanceNeutralDb` (−20 / 20 / 1 / 0); `api.getBalance(input?)`, `api.setBalance(value, input?)`, `api.getEq(input?)`, `api.setEq(body, input?)` (`input` — ціле 0..`inputCount`-1; не задано = активний вхід); у `REASONS` — `expected_array_of_3` (замість `expected_array_of_4`); з D2b — `expected_array_of_inputs` (замість `expected_array_of_3`: код без числа). Прибрано: `CONFIG.processorInputs`, `audioNeutral`, `gainStepDb`.

Нова в P51b: `CONFIG.audioPollMs` (3000) — період опитування сторінки «Аудіо»; `inputName(index, statusInputs?) → string` — назва входу: кеш `GET /api/inputs` → `status.inputs[]` → `CONFIG.inputDefaultNames`. `CONFIG.eqRadioInput` ЗАСТАРІЛЕ (його читав лише старий `audio.js`), лишено до підтвердження, що жодна інша сторінка його не вживає; `eqMinDb` / `eqMaxDb` (±18) / `eqStepDb` / `eqRetryMs` — лише запасні значення (сторінка «Аудіо» бере межі й частоти з відповіді `GET /api/eq`, кількість смуг — з довжини `freqHz`). `CONFIG.eqBandFreqHz` прибрано (E2c): частоти залежать від набору `EQ_BAND_SET` збірки, тож запасного списку частот немає. Нових `REASONS` і іконок немає.

Нова в V3 (чутливість VU по входах; перевірено на залізі 2026-10-22): `CONFIG.vuSensMinDb` (−20), `vuSensMaxDb` (20), `vuSensStepDb` (1) — лише запасні значення до першої відповіді `GET /api/vu` (реальні межі віддає прошивка); `api.getVu`, `api.setVu` (див. таблицю вище). Нових `REASONS` і іконок немає: `out_of_range` з `min` / `max` уже обробляється `errorText`.

Нова в W3: `CONFIG.weatherQueryMaxBytes` (64), `weatherSearchPollMs` (700), `weatherSearchTimeoutMs` (12000); `weatherErrorUk(code) → string` і таблиця `WEATHER_ERRORS_UK` — коди помилок погоди (`no_wifi`, `no_time`, `low_memory`, `timeout`, `tls`, `redirect`, `net`, `parse`, `http_<код>`) українською; невідомий код повертається як є, порожнє значення → `''`. Окрема таблиця, бо `timeout` / `busy` у `REASONS` означають звʼязок із пристроєм, а не з сервісом погоди. Нових іконок немає (`refresh`, `trash` вже були).

**Безпека:** усе, що походить від пристрою або потоку (назви станцій, ICY-заголовок, ssid), вставляйте ТІЛЬКИ через `textContent` / `el()` / `setText`. `innerHTML` не використовується ніде і не повинен.

Приклад:

```js
try {
  const r = await api.post('/api/volume', { step: 5 });
  toast('Гучність: ' + r.state.volume, 'ok');
} catch (e) {
  toast(errorText(e), 'error');      // напр. «Пристрій у режимі очікування.»
}
if (await confirmDialog('Перезапустити пристрій?', { okText: 'Перезапустити', danger: true })) { /* … */ }
```

`nav.js`: `NAV_PAGES` (`{id, href, title, enabled}`), `pageById(id)`, `renderNav(activeId)`.

### 5.1. Форми, діалоги, імпорт / експорт (P20)

Зразок — `js/stations.js`.

- **Діалог із формою.** `<dialog class="dialog dialog-form">` > `<form novalidate>`: `h2`, `div.form` > `div.field` (`label` + `input.input` + `div.field-error[role=alert][hidden]`), `div.dialog-actions` (Скасувати + `submit`). Відкривати `showModal()`, у `close` — `dlg.remove()`. На час запиту вимикайте кнопки й блокуйте `cancel` (Esc). `openForm({title, submit, fields, validate, save, level?})` у `stations.js` — готова обгортка (поки локальна; винесіть у `common.js`, коли знадобиться другій сторінці).
- **Помилки полів.** Сервер повертає `field` у тілі (`name`, `url`…) → `ApiError.data.field`; показуйте `errorText(e)` у `.field-error` цього поля, решту — `toast`. Клієнтська валідація дзеркалить серверну, а числа — у `CONFIG` (`stationNameMaxBytes`, `stationUrlMaxBytes`). Довжини — **у байтах** (`byteLength`): кирилична літера = 2 байти.
- **Позиційні списки.** Індекси зсуваються після видалення / переміщення / імпорту: після КОЖНОЇ зміни (навіть невдалої) перечитайте і список, і `/api/status` (`write()` у `stations.js`).
- **Імпорт.** Файл → `api.send('POST', '/api/stations/import?format=json|m3u|pls', file, contentType, CONFIG.importTimeoutMs)`. Формат — за розширенням (`.m3u8` → `m3u`). Перевірте розмір (`CONFIG.importMaxBytes`) до відправки. Імпорт ЗАМІНЯЄ весь список — спершу `confirmDialog`. Режиму «додати» контракт не має. Результат — `{count, replaced}`; помилка — `ApiError` із `reason` (= `lastImportError`).
- **Експорт.** `const b = await api.blob('/api/stations/export'); downloadBlob(b, 'stations-' + fileStamp() + '.json')` — працює і в dev-режимі (`?device=`), бо запит іде через `api`, а не посиланням.
- **Блокування.** `<fieldset disabled>` навколо всього інтерактивного вмісту + `is-busy`, поки триває запит; у режимах OTA / IR / WifiSetup / офлайн — той самий `disabled` і банер.
- **Рівень станції (P25b).** `openForm(..., level: {value, apply?})` додає після текстових полів блок «Рівень, дБ»: `.field` > `label` + `.param-row` (−, `.slider` `min`/`max`/`step=1` з `CONFIG.stationLevel*`, +, `output.level-val` зі `fmtSigned` і «дБ») + `.hint` + `.field-error`. Значення йде в `vals.levelDb` (число) і з `POST` / `PUT` відправляється ЗАВЖДИ; для нової станції — `stationLevelDefaultDb`, для редагування — `levelDb` рядка (немає в старій відповіді → дефолт). Помилка з `field: "levelDb"` потрапляє під повзунок тим самим механізмом, що й `name` / `url`.
- **«Застосувати» (P25b, лише редагування).** `level.apply(db)` шле `PUT /api/stations/{index}` з ЗБЕРЕЖЕНИМИ `name` / `url` рядка (контракт вимагає обидва; значення форми не беруться, щоб правка URL не розʼїхалась зі станцією, що грає, і не зберігалась непомітно) та `levelDb` форми. Діалог не закривається; на час запиту «Зберегти», «Скасувати» й Esc вимкнені; успіх → бейдж `.badge-ok` «Застосовано» на `CONFIG.savedMs` (ховається при русі повзунка), список перечитується у тлі (`reload()` без `guarded`). Помилка — під повзунком. «Застосувати» вже записало рівень: «Скасувати» його не відкочує. Рівень звучить наживо, лише якщо станція з цим індексом зараз грає.
- **Список (P25b).** `GET /api/stations` → `levelDb` → `.badge.station-level` («−20 дБ»); поле відсутнє — бейджа немає.

### 5.2. Повзунки параметрів і баланс по входах (P21, P51b)

Зразок — `js/audio.js`. Контракт — `web_api.md` §13 (`GET` / `POST /api/balance`), §1.3 (профілі входів).

- `createSlider(input, {send, onInput, onFail})`: відправка не частіше `CONFIG.volumeSendMinMs`, остаточне значення на `change`, утримання `CONFIG.volumeHoldMs` після відпускання. `send(v)` — `async`, кидає `ApiError`; при відмові toast + `onFail()` (перемалюйте з кешу). Поки `ctl.held()`, опитування не перезаписує повзунок. Кнопки −/+/«0»: виставте `input.value`, оновіть підпис, викличте `ctl.send(v)`. Межі (`min` / `max` / `step`) ставте ПЕРЕД `value`.
- **Баланс.** Межі фіксовані: `CONFIG.balanceMinDb` / `balanceMaxDb` / `balanceStepDb` / `balanceNeutralDb` (−20…+20, крок 1, 0); `GET /api/balance` меж не віддає. Підпис значення — `fmtSigned(v) + ' дБ'` (`+3`, `−5`, `0`); «+» = вправо (лівий канал послаблюється); під повзунком позначки «Л · 0 · П» (`.bal-scale`).
- **Запис.** `api.setBalance(value, input)` (`POST /api/balance {value, input}`) — `input` передавайте ЗАВЖДИ явно: так повзунок, привʼязаний до входу, ніколи не потрапить у профіль іншого. Відповідь `{ok, input, balance}` кладіть у кеш профілю.
- **Гейти.** OTA → `409 ota_in_progress` для будь-якого входу (сторінка `disabled`). Баланс АКТИВНОГО входу, крім того, відповідає `409 standby` / `ir_learn_active`, `503 busy`: рядок балансу `disabled` + пояснення (`#bal-note`); баланс неактивного входу (запис у профіль) дозволено і в standby, і під час навчання. EQ гейтиться лише OTA (див. §5.7).
- Оптимістичні значення тримає сам `createSlider` (`held()`); окремих «оптимістичних» полів сторінка не має.

### 5.3. Довга операція з опитуванням статусу (P22)

Зразок — `js/ir.js` (навчання кнопки пульта).

- **Два пулери.** Загальний `/api/status` (`CONFIG.irStatusPollMs`) працює завжди; пулер операції (`/api/ir/learn/status`, `CONFIG.irLearnPollMs`) запускається лише поки операція триває (`session` — запущена з цієї сторінки, або `mode === 'IrLearn'` — запущена на пристрої) і зупинюється в `render()`, коли потреба зникла.
- **Панель операції ПОЗА `fieldset.group`.** Решта сторінки під час навчання `disabled` (пристрій відповідає `409 learning_active` / `ir_learn_active`), а «Скасувати» лишається доступною.
- **Результат Success / Timeout лишається в статусі** до `cancel` або нового навчання, тому його обробляють один раз (прапорець `finalDone`) і не скидають зайвим `cancel` — пристрій сам показує результат ~1.5 с і повертає режим. Стан `Idle` без сесії = навчання завершено.
- **Навчання з пристрою.** `mode === 'IrLearn'` без локальної сесії: банер + та сама панель (із «Скасувати» і, при `Conflict`, «Перезаписати»). Стару `Success` / `Idle` при цьому не показуємо.
- **Таймаут.** Пристрій сам завершує навчання статусом `Timeout`, тому при закритті сторінки скасування не надсилається.
- **Групи за словником.** Назви / групи — словник `NAMES` у `ir.js` (ключ — імʼя дії з API); невідома дія → група «Інше» із сирим імʼям. P51b: група «Баланс» (`BALANCE_UP` / `BALANCE_DOWN` → «Баланс вправо / вліво (±1 дБ)»); підписи `INPUT_RADIO` / `INPUT_PC` / `INPUT_AUX` / `INPUT_TV` (входи 0 / 1 / 2 / 3; P11a) будуються як «Вхід: <назва>» через `inputName()` (сторінка викликає `syncInputs(st.input)` і перебудовує список по `onInputsChange`).
- **Нелернабельні дії (P51b).** `loadMap()` відкидає дії, які не навчаються: поле `learnable === false` (якщо пристрій його віддає) АБО шаблон `/^(ENC_|BASS_|TREBLE_|GAIN_)/`. Контракт (`web_api.md` §6.1) поля `learnable` зараз НЕ містить — такі дії просто відсутні у `GET /api/ir/actions`; шаблон лише страхує. Лічильник «навчено N з M» рахує тільки показані дії.
- **Протоколи коду (P16d).** Мапа тримає RC5 і Panasonic (Kaseikyo). `GET /api/ir/actions`: RC5 — `addr` + `cmd` (поля `proto` немає, `null` або `"rc5"`), Panasonic — `proto: "panasonic"` + `code` (`0x` і 12 hex), без `addr` / `cmd`. Підпис кодового рядка будує одна чиста функція `formatCode(a)` у `ir.js` (між маркерами `P16D-PURE-BEGIN` / `P16D-PURE-END`): RC5 — «адр. N · ком. M» як раніше; Panasonic — «Panasonic » + `<code>0x…</code>` (моноширинний, без розбору байтів); невідомий `proto` — його назва + `code` як є; відсутнє значення — «—», ніколи не `undefined`. «Навчено» визначає поле `learned` відповіді. Імпорт / експорт — той самий JSON-масив (формат записів — `docs/web_api_P16c_addendum.md`); сторінка перевіряє лише розмір і що це масив, сам вміст перевіряє пристрій. Тест: `tools/test_web_ir/` (`node run.js`, без jsdom).
- **Імпорт мапи.** `api.send('POST', '/api/ir/map/import', текст файлу, 'application/json', …)`; перед відправкою — розмір ≤ `CONFIG.irImportMaxBytes`, JSON-масив, `confirmDialog`. Експорт — `api.blob('/api/ir/map')` → `ir-map-YYYY-MM-DD.json`.

### 5.4. Налаштування та сервісні дії (P23)

- **Автозбереження.** Кожен елемент (select, перемикач, повзунок) шле власний `POST /api/settings` з одним полем і показує бейдж `.badge-ok` «Збережено» на `CONFIG.savedMs`. Помилка → toast і відкат елемента.
- **Назви входів.** Масив завжди з `CONFIG.inputCount` (4) елементів: `null` = не змінювати. Клієнтська перевірка дзеркалить сервер (1…31 байт UTF-8, без керівних символів, `byteLength`); помилка сервера з `errors[i].index` показується під відповідним полем. Кількість полів фіксована (`CONFIG.inputCount` = 4).
- **Деструктивні дії.** `confirmDialog` (що саме зміниться / не зміниться) → кнопки блокуються (`busy`) → запит. Перезапуск і скидання налаштувань — `rebootAndWait`; скидання Wi-Fi — `waitScreen` з інструкцією без очікування відповіді (мережа зміниться).
- **Важкий ендпоінт.** `/api/system` не опитується: читається при відкритті та за кнопкою «Оновити».
- **Блокування.** Лише `offline` / ще немає даних; режими `OtaUpdate` / `IrLearn` / `WifiSetup` на «Налаштуваннях» дають попередження без блокування (контракт їх не забороняє). На «Системі» під час OTA (з пристрою чи іншого клієнта) вимкнені сервісні дії та старт нового оновлення (див. §5.5).

### 5.5. OTA-оновлення прошивки (P24)

Зразок — картка «Оновлення прошивки» в `system.html` / `js/system.js`. Контракт — `web_api.md` §8.4.

- **Запит.** Сире тіло `.bin`, `Content-Type: application/octet-stream`, без multipart; `Content-Length` ставить браузер (chunked пристрій не підтримує). Використовується `XMLHttpRequest` (`xhr.upload.onprogress` дає прогрес передачі; `fetch` — ні). URL — `api.base() + '/api/ota'`, тож працює і в dev-режимі. Запит **поза чергою `api.*`**, тайм-аут `CONFIG.otaUploadTimeoutMs`.
- **Підготовка до старту.** `confirmDialog` (danger) → `uploading = true` → `poller.stop()` → `await api.get('/api/status')`: цей запит стає в чергу ПІСЛЯ вже відправлених, тож черга спорожніла; заодно режим перевіряється свіжим статусом (`OtaUpdate` / `IrLearn` / `WifiSetup` → відмова, `blockReason`).
- **Блокування.** Поки `uploading`: усі `fieldset` сторінки `disabled`, кнопки «Оновити» (інформація) і вибору файлу вимкнені, опитувань немає, `beforeunload` просить підтвердити закриття / перехід. Блок прогресу стоїть ПОЗА `fieldset`, щоб «Скасувати» лишалась доступною (як панель навчання в §5.3).
- **Перевірки файлу ДО відправки** (`checkImage`): розширення `.bin`; розмір > 0, ≥ `otaMinBytes` (відсікає `bootloader.bin`, `partitions.bin`), ≤ `ota.maxImageBytes` зі `/api/system` (запасно `otaMaxBytes`); перший байт = `otaMagic` (`file.slice(0, 1)`). Перевірка повторюється перед діалогом.
- **Прогрес.** Смуга + «N% · відправлено з усього · швидкість (середня) · залишок». Коли `upload.onload` спрацював (`sent`) — смуга 100 %, текст «пристрій перевіряє образ…», «Скасувати» ховається (після повної передачі пристрій уже верифікує й перезапускається). Прогрес ЗАПИСУ на пристрої не опитується (опитування зупинені); показує лише передачу.
- **Скасування.** `xhr.abort()` → пристрій бачить розрив зʼєднання й повертає режим і звук (за контрактом: «на помилці звук і режим відновлюються»); активний слот не змінюється, бо перемикання слота відбувається лише після успішної перевірки. Після скасування й після помилки опитування `/api/status` відновлюється.
- **Помилки.** Відповідь із `ok:false` → `ApiError(status, data, data.error)` → `errorText` (спершу `reason`, потім `error`); результат — банер `ota-result` (error / info). Обрив `network` / `timeout` ДО кінця передачі → «стан пристрою невідомий». Обрив `network` ПІСЛЯ `upload.onload` (відповідь могла загубитись при перезапуску) → та сама гілка очікування, що й після успіху.
- **Після успіху** (`200 {ok, restarting}`): `waitScreen` → `waitForDevice({delayMs: otaRebootDelayMs, timeoutMs: otaRebootTimeoutMs})` → `GET /api/system` → підсумок на екрані очікування: «Було» (останній `/api/system` до оновлення) / «Стало», час роботи, причина скидання; кнопка «Оновити сторінку». Висновку «успіх / невдача» за версією немає: `buildDate` — час компіляції окремого файлу і може не змінюватись. `restarting:false` → прохання перезапустити живленням (`/api/system/reboot` відхиляється, доки OTA не завершено). Таймаут → «Пристрій не відповідає… можливо, потрібна перепрошивка по USB».
- **Безпека.** Імʼя файлу, версія, дата збірки — лише через `setText` / `textContent`.

### 5.6. Wi-Fi: скан, додавання, зміна мережі (P29b)

Зразок — `js/wifi.js`. Контракт — `web_api.md` §7.

- **Позиційні індекси.** Рядки зі `GET /api/wifi` мають `index`; будь-яка дія (`act()`: `busy` → запит → завжди `GET /api/wifi`) блокує `fieldset`, а після неї, навіть невдалої, список перечитується. Перемальовування списків — лише якщо дані змінились (ключ `JSON.stringify`), щоб опитування не збивало фокус.
- **Опитування.** `GET /api/status` (режими) + `GET /api/wifi` кожні `wifiPollMs`; поки триває дія чи скан, список не опитується.
- **Скан.** `POST /api/wifi/scan` йде через `api.send('POST', …)` без тіла (контракт: «без тіла»); далі `GET /api/wifi/scan` кожні `wifiScanPollMs` до `done` / `failed` або `wifiScanTimeoutMs`. `409 wifi_scan_busy` не помилка: просто чекаємо результат. Перед першим скануванням у сесії — `confirmDialog` про можливу просадку звуку. Статус «збережена» у результатах рахується порівнянням SSID зі свіжим списком, а не з прапорця `saved` зі скану.
- **Форма мережі.** `openNetForm({title, submit, ssid, fixed, mode, save})` (локальна у `wifi.js`): `mode` = `required` (захищена зі скану), `none` (відкрита зі скану, поля пароля немає), `optional` (вручну; порожній = відкрита), `edit` (зміна пароля наявної; порожній пароль не дозволений, відкритою мережу робить окремий перемикач). Пароль — `type=password` + «Показати пароль», `autocomplete="new-password"`; після відправки (успіх чи ні) поле очищається, значення ніде не зберігається й не логується. Помилки сервера з `field` (`ssid`, `password`) показуються під полем, решта — `toast`.
- **Валідація.** SSID — 1…32 БАЙТИ UTF-8 (`byteLength`), пароль — порожній або 8…63 символи, без керівних символів. Нову мережу додає `POST /api/wifi/networks` без `position` (у кінець); наявний SSID — оновлення пароля (дозволене й при заповненому списку).
- **Після зміни мережі (`connect`).** `confirmDialog` → `POST /api/wifi/connect {index}` (відповідь надходить ДО перемикання) → якщо `switching:false` — повідомлення «вже поточна»; інакше `poller.stop()` → `waitScreen` → `waitForDevice({delayMs: inMs, timeoutMs: wifiSwitchTimeoutMs})` → `location.reload()`. Якщо пристрій не відповів за тією ж адресою (IP міг змінитись) — екран з інструкцією (`audio.local` / адреса на екрані пристрою) і кнопкою «Оновити сторінку». Відповідь `waitForDevice` «true» вимагає, щоб було помічено розрив зʼєднання; дуже швидке перемикання без розриву дасть таймаут.
- **Гейти.** `OtaUpdate` / `IrLearn` / `WifiSetup` / офлайн → банер і `fieldset disabled`; `409 ota_in_progress`, `ir_learn_active`, `503 busy` показуються через `errorText`.

### 5.7. Сторінка «Аудіо»: EQ і баланс по входах (P30b → P51b → W2)

Зразок — `js/audio.js`. Контракт — `web_api.md` §11 (`GET` / `POST /api/eq`), §13 (баланс), §12 (вимкнені входи).

- **Вигляд (W2).** Три картки: вхід (чіпи `#tabs.seg.chips`, підпис `#scope`, «Скинути вхід»), «Еквалайзер · <вхід>» (10 вертикальних повзунків у ряд, вміщуються на 360 px без прокрутки; над смугою значення дБ — приглушене на 0, акцентне й жирне, поки смугу тягнуть або вона у фокусі з клавіатури (`.is-active` / `:focus-visible`); під смугою частота; лінія «0 дБ» — `.eqv-track::before`, позицію задає `--z` на `.eqv`, її виставляє `updateScale`) і «Баланс · <вхід>» (значення в шапці, ряд −/повзунок/+, під ним «По центру»). Нові класи: `.audio-actions`, `.bal-val`, `.bal-actions`, `.eqv-col.is-active`, `.eqv.no-zero`. `<meta name="theme-color">` цієї сторінки — `#14171c` (решта сторінок і манифест — W4). Функціональність і API без змін.
- **Вкладки входів.** `#tabs` (`.seg.chips`, `role="radiogroup"`): по одній кнопці на ВИДИМИЙ вхід; назви — `inputName(i, st.inputs)` (кеш `/api/inputs`), вимкнені входи (`isInputEnabled`) ховаються, як на «Головній». При відкритті обирається активний вхід (`status.input`); пізніші зміни активного входу на пристрої вибір НЕ переносять (лише якщо вибраний вхід зник зі списку). Активний вхід пристрою позначає `data-active="true"` (крапка) і `aria-label` «…, зараз грає». Клік по вкладці НІКОЛИ не шле `POST /api/input` — це лише вибір профілю для редагування; підпис `#scope` пояснює, що для неактивного входу звук не зміниться до перемикання на нього.
- **Набір повзунків на кожен вхід.** `buildPanel(i)` створює для кожного входу власні повзунки EQ (по одному на смугу; кількість смуг — з довжини `freqHz` у відповіді `GET /api/eq`, у прошивці зараз 10) + повзунок балансу (окремі `createSlider`, `.in-panel`, невибрані — `hidden`). Відкладена відправка повзунка ніколи не втрапить у профіль іншого входу після перемикання вкладки, а `held()` працює незалежно по входах. Усі `send` привʼязані до `i`: `api.setEq({band, gainDb}, i)`, `api.setBalance(v, i)`.
- **Кеш профілів.** `prof[i] = {eq: {gainsDb, freqHz, minDb, maxDb, stepDb} | null, bal: число | null}`. Частоти (підписи формуються з `freqHz`: «31 Гц», «1 кГц», «2,8 кГц», «16 кГц» …; набір частот залежить від `EQ_BAND_SET` збірки, тож у сторінці їх не зашито), межі й крок беруться з відповіді `GET /api/eq?input=i` (до першої відповіді рядки `disabled` з підписами «Смуга N»). Відповідь з чужим `input` ігнорується.
- **Опитування.** `createPoller(refresh, {intervalMs: CONFIG.audioPollMs})` (3 с; пауза в прихованій вкладці): `GET /api/status` → `syncInputs(st.input)` → `GET /api/eq?input=sel` + `GET /api/balance?input=sel` ВИБРАНОГО входу (зміни з екрана EQ на пристрої підтягуються). Повзунок, який тримають (`held()`), не перезаписується. Після кліку по вкладці — `poller.now()`. Помилки читання профілю (4xx) показуються під картками (`#eq-err`, `#bal-err`), збої звʼязку (`network` / `timeout`) віддаються пулеру (банер «Немає звʼязку»).
- **Запис EQ.** Один повзунок → `POST /api/eq {band, gainDb, input}`; відповідь містить весь пресет → кеш → перемальовуються всі повзунки, крім тих, що тримають.
- **Скидання.** Біля кожного повзунка «0» (лише цей параметр). «Скинути вхід» — `confirmDialog`, потім `POST /api/eq {gainsDb:[0,…,0], input}` (нулів стільки, скільки смуг у `freqHz`) і `POST /api/balance {value:0, input}` (два незалежні запити; якщо один відмовив — toast із причиною, інший виконується). Гучність не чіпається.
- **Гейти.** `#grp` (`fieldset`) `disabled` лише при офлайні й OTA. Баланс активного входу додатково — у standby / `IrLearn` (див. §5.2). Банери: OTA, навчання пульта.
- **Підпис.** Усе, що надходить від пристрою (назви входів), — лише через `textContent` (`el()` / `setText`).

### 5.8. Відключення зовнішніх входів (P39b)

Зразки — `js/settings.js` (блок «Входи»), `js/home.js` і `js/audio.js` (`visibleInputs` / `renderTabs`). Контракт — `web_api.md` §12 (`GET` / `POST /api/inputs`, `409 input_disabled` для `POST /api/input`).

- **Спільний кеш у `common.js`.** `GET /api/status.inputs[]` не містить `enabled`, тому список вимкнених входів читається окремо й живе в одному кеші на сторінку: `getInputs()` (дані або `null`), `isInputEnabled(index)` (невідомо → `true`; радіо → завжди `true`), `loadInputs()` (злиті паралельні виклики, кидає `ApiError`), `syncInputs(currentInput)`, `setInputEnabled(index, enabled)` (`POST /api/inputs`, відповідь одразу в кеш), `onInputsChange(fn)` (виклик лише коли дані реально змінились), `noteInputError(e)`. Нові ключі `CONFIG.inputsRefreshMs` (10000) і `inputsRetryMs` (5000); `REASONS.input_disabled`.
- **Оновлення списку.** Окремого пулера немає: кожна сторінка викликає `syncInputs(st.input)` у своєму `refreshStatus`. Список перечитується при першому виклику, одразу при зміні активного входу (в т.ч. коли пристрій сам перейшов на радіо після вимкнення активного входу) і не рідше ніж раз на `inputsRefreshMs`. Зміна з іншого клієнта видна не пізніше цього інтервалу; у прихованій вкладці опитування (а з ним і оновлення) стоїть. Помилка `GET /api/inputs` не показується (повтор через `inputsRetryMs`), доки список не завантажено, вхід вважається ввімкненим.
- **«Головна» і «Аудіо».** Вимкнені входи ПРИХОВУЮТЬСЯ (не дизейблються): фільтр `available && isInputEnabled(index)`; на «Аудіо» (P51b) це вкладки входів, `index < CONFIG.inputCount`, підпис вкладок (`tabsSig`) лише з видимих входів, `onInputsChange` викликає `render()`. На «Головній» невдала команда входу викликає `noteInputError(e)`: для `input_disabled` показується toast і список перечитується одразу (на «Аудіо» вхід не перемикається). Сторінка «Пульт» (P51b) лише бере назви входів для підписів «Вхід: <назва>».
- **«Налаштування → Входи» (V3).** Кожен з 4 входів — окремий рядок: галочка активації (`POST /api/inputs {index, enabled}`, назва з `GET /api/inputs`) і поруч повзунок чутливості VU (`GET` / `POST /api/vu`, web_api §15). Радіо — галочка завжди ввімкнена й неактивна («Радіо завжди доступне»). Вхід, недоступний апаратно (`available:false`), показується з поясненням. Вимкнені входи на цій сторінці НЕ ховаються (на відміну від «Головної»): рядок лишається, повзунок доступний — чутливість можна налаштувати до ввімкнення. Межі, крок і початкові значення — з `GET /api/vu` (`minDb` / `maxDb` / `stepDb`, `inputs[i].sensitivityDb`), значення підписане зі знаком (`+3 дБ`, `−5 дБ`, `0 дБ`), кнопка «0» скидає вхід у нейтраль. Повзунок змінює значення через `createSlider` (тротлінг, утримання `held()`, опитування його не перезаписує); `send` привʼязаний до входу: `api.setVu(v, i)`. Для активного входу зміна діє на VU одразу; для неактивного — лише запис у профіль, діє після перемикання на цей вхід (пояснення під рядком). Повзунок АКТИВНОГО входу вимкнено в standby (сервер відповідає `409 standby`). Під час запиту галочки заблоковані; помилки (`409 ota_in_progress` / `ir_learn_active` / `standby`, `503 busy`, `400 out_of_range`) — toast через `errorText`, галочка і повзунок повертаються до збереженого стану. Вимкнення активного входу — toast «пристрій перемкнувся на радіо». Секція працює в standby, і під час OTA / IR / WifiSetup (помилка пояснюється сервером); лише offline вимикає весь `fieldset`.
- **Обмеження.** Назви входів у блоці «Входи» оновлюються після «Зберегти назви» та за періодичним оновленням; зовнішня зміна маски з пристрою неможлива (на дисплеї й пульті керування немає).

### 5.9. Іконка ярлика на головному екрані (H2)

Проблема: Android-браузери (Chromium, Opera) для «Додати на головний екран» не беруть SVG і без PNG-іконки малюють літерну плитку.

- **Файли** (кладуться в корінь `webui/`, створює власник, чат їх не змінює): `apple-touch-icon.png` (180×180), `icon-192.png`, `icon-512.png` — повнорозмірний темний квадрат без прозорості, графіка в центральній «безпечній зоні» (для `maskable`); `manifest.webmanifest` (`name` «Аудіоконтролер», `short_name` «Аудіо», `start_url` `/`, `display` `standalone`, іконки 192 / 512 з `purpose: "any maskable"`, `theme_color` / `background_color` `#14171c`).
- **Теги в `<head>` КОЖНОЇ сторінки** (після `favicon.svg`; нову сторінку робити за шаблоном §3): `apple-touch-icon`, два `icon` PNG (192 і 512), `manifest`, `meta theme-color #14171c`.
- **Збірка.** `build_web.py` знає `.webmanifest` (`application/manifest+json`). gzip застосовується лише коли справді зменшує файл; PNG зазвичай лишається сирим (таблиця збірки показує `gzip` / `raw`), для таких ресурсів `kWebAssets[].gzip = false`, і `web_static` не додає `Content-Encoding`. Якщо якогось з чотирьох файлів немає в `webui/`, збірка друкує `WARNING` і триває. `/favicon.ico` автоматично віддає `icon-192.png` (якщо немає власного `webui/favicon.ico`).
- **Як перегенерувати PNG.** Заміни файли в `webui/` (тими самими іменами й розмірами: 180, 192, 512 px), перепрошити. Хеша / версії в URL немає: ресурси віддаються з тим самим `Cache-Control`, що й сторінки (§9), тож після зміни іконки на телефоні треба ВИДАЛИТИ старий ярлик і додати новий.
- **Обмеження.** Сторінка по HTTP, тому «установлення PWA» (WebAPK) недоступне: ярлик — звичайна закладка з іконкою, яку браузер знайшов за `<link>`. Чи візьме Opera саме ці файли, перевіряється лише на пристрої (`hwcheck_h2.md`).

### 5.10. Головна: годинник і погода, плеєр і станції (W1)

Порядок карток (з P8d картки годинника й погоди немає — вона в шапці, §5.12): плеєр media-модуля (`#grp-mplayer`, P8e) → радіо (`#grp-player`, P8e2; перемальована в P8e3) → вхід (`#grp-input`, чіпи) → гучність (`#grp-volume`) → файли (`#grp-files`) → станції (`#grp-stations`); на телефоні — одна колонка в цьому порядку, на комп'ютері (≥ 900 px) ліворуч перші чотири (видима з перших двох завжди лише одна: радіо — на WiFi Radio, плеєр — на решті входів), праворуч решта (`.col.col-side`). **Висоти (P8e3).** Верхня картка («Плеєр» і «Радіо») має ОДНУ висоту на всіх входах: `--top-h` на `.home-grid` (`calc(392px + 2.4 * clamp(1.4rem, 5vw, 1.9rem))` — розрахункова висота «Плеєра» з назвою в 2 рядки) стає `min-height` обох карток; `.mp-meta` резервує місце під 2 рядки назви, тож кнопки «Плеєра» не стрибають від довжини назви; вміст «Радіо» (`.radio-in`) розподіляється по вертикалі (`space-between`). Якщо «Плеєр» виросте вище за `--top-h` (рядки `#mp-msg` / `#mp-err`), радіо лишиться нижчим — змінити константу в ОДНОМУ місці. Права картка (`#grp-files` / `#grp-stations`, клас `.card-fill`) від 900 px абсолютно заповнює `.col-side` (її висоту задає ліва колонка; сама вона в розрахунку рядка сітки не бере участі), усередині `.fill-in` — заголовок, список (`flex: 1 1 0; min-height: 0`, прокрутка всередині) і підвал із лічильником (`#fl-count` / `#st-count`); на телефоні розтягування немає, списки обмежені `max-height: 320px`. Картка-підказка `#card-hint` природної висоти. **Радіо-картка (P8e3).** Зверху вниз: «Радіо» і бейдж стану `#badge`; плашки `#rc-wifi` («Wi-Fi» / «Немає Wi-Fi» за `status.wifi.connected`) і `#rc-count` («N станцій»); назва станції `#station-name` (≈ 20 px), рядок `#track`, підпис `#dial` / `#dial-caption` («Станція N з M»); декоративний еквалайзер `#eq` (28 `<i>`, `aria-hidden`; клас `is-live` ставить `home.js` лише при `streamStatus === 'Playing'`, анімація — чистий CSS `transform: scaleY`, без запитів і таймерів; без `is-live` і при `prefers-reduced-motion` стовпчики статичні й низькі); кнопки `#btn-prev` / `#btn-play` / `#btn-next`. Шкали з рисками й `#input-name` більше немає. На WiFi Radio `#grp-mplayer` прихований: зверху ліворуч радіо, під нею вхід і гучність, праворуч станції (P8e2; розкладка однакова на всіх входах). На Player картка активна. На Computer / Aux вона затемнена (клас `.is-disabled`, `disabled`, `aria-disabled`, підказка `#mp-off`, опитування немає), праворуч — підказка `#card-hint` про станції. Стан задає `home.js`: `MediaPlayerCard.update({ active, idle, idleText, locked, pollPaused })`. VU на Головній немає. Годинник і погода з P8d живуть у шапці (§5.12), `home.js` їх не читає. Хелпери в `common.js` (без DOM): `parseDeviceLocal`, `formatClockHm`, `formatUaDate`, `weatherConditionUk`, `fmtTempC`, `fmtWindMs`, `fmtPressureMm`, `windArrowDeg`. Рядок «Weather data by Open-Meteo.com» із посиланням (вимога джерела даних) — у підвалі Головної.

### 5.11. «Налаштування → Погода й місто» (W3)

Зразок — блок «Погода й місто» в `js/settings.js`. Контракт — `web_api.md` §17. Картка `section#city` стоїть у власному `fieldset#wx-grp` після основної групи (обидва `fieldset` сторінки — `group-bare`, без рамки): вона не залежить від `GET /api/settings` і вимикається лише офлайном або до першого статусу. Якір `#city` — для переходу з посилання на «Головній» (`scroll-margin-top` під липку шапку, `:target` підсвічує картку).

- **Стан.** `GET /api/weather` читається ОДИН раз при відкритті, після вибору чи видалення міста й за кнопкою «Оновити» (іконка в шапці картки); після УСПІШНОГО вибору міста додатково — разове відкладене перечитування (див. «Вибір»); постійного опитування немає (наявне опитування `/api/status` не змінено); з P8d кожна така відповідь `GET /api/weather` заодно оновлює шапку (§5.12). `configured` → «Місто: <city>» + дрібно `lat` / `lon`; інакше «Місто не задано». Рядок статусу: «Температура: 3° · оновлено 5 хв тому» (`tempC`, `ageMs`), «Очікуємо першого оновлення погоди…» (дані ще не прийшли), «Помилка оновлення: …» (`error` через `weatherErrorUk`; старі дані не скидаються, тож температура лишається).
- **Пошук.** Поле з лічильником байтів, обрізання пробілів, 1…64 БАЙТИ UTF-8, без керівних символів (`validateQuery`, `maxLength` = `weatherQueryMaxBytes`). `POST /api/weather/search {query}` (`202`) → `GET /api/weather/search` кожні `weatherSearchPollMs` до `done` / `not_found` / `error` або до `weatherSearchTimeoutMs`. Поки йде пошук: кнопка «Знайти» вимкнена, видно «Шукаю…» (`#wx-busy`), повторна відправка ігнорується.
- **Результат.** `done` — до 5 кандидатів (`li.station`: назва, «область, країна», кнопка «Вибрати»); `not_found` — «Нічого не знайдено.»; `error` — «Пошук не вдався: <текст>» (`low_memory` → «Недостатньо памʼяті, спробуйте ще раз.»).
- **Вибір.** `POST /api/weather/location {index}` → toast «Збережено», список очищується, стан перечитується одразу, а далі (W4c) РАЗОВО приблизно через 6 с (`WX_RETRY1_MS` у `settings.js`) і, якщо дані так і не прийшли (`valid` false і немає `error`), ще раз приблизно через 15 с від вибору (`WX_RETRY2_MS`); більше нічого. Таймери скасовуються при повторному виборі, видаленні міста, прихованій вкладці (`document.hidden`) і виході зі сторінки (`pagehide`). `409 no_results` / `400 out_of_range` (`index`) → «Виконайте пошук ще раз», список очищується.
- **Видалення.** «Видалити місто» (видима лише коли місто задано) → `confirmDialog` (danger) → `DELETE /api/weather/location` → toast «Місто видалено», стан перечитується.
- **Помилки.** `wxApiError`: `409 busy` («Пошук уже триває…»), `409 no_results`, `503 busy`, `400 out_of_range` / `invalid_value` для `query` — власні тексти (загальне `REASONS.busy` звучить про пристрій); решта — `errorText`; `413` — `REASONS.body_too_large`. Помилки пошуку показуються під формою (`#wx-msg`), помилки видалення — toast.
- **Атрибуція.** «Weather data by Open-Meteo.com» із посиланням `https://open-meteo.com/` (`target="_blank"`, `rel="noopener"`) — обовʼязкова.
- **Безпека.** Назви міст, області й країни — лише через `textContent` / `el()`.

### 5.12. Шапка: час, погода, standby на всіх сторінках (P8d)

Зразок — блок «Шапка» в `js/common.js` (`hdr`, `hdrBuild`, `hdrTap`, `hdrTick`, `hdrSync`, `hdrTogglePower`). Шапка одна для всіх сторінок: `initShell(id)` добудовує в `.topbar-row` блок `#hdr-wx` перед індикатором Wi-Fi і, якщо в розмітці немає, кнопку `#btn-power` після нього (на «Головній» кнопка є в `index.html`, нею керує `home.js`). Порядок: назва → розтяжка → час + погода → сигнал Wi-Fi → живлення; сторінки `*.html` не змінювалися (їхні `<header>` без блока й кнопки добудовує JS).

- **Вигляд.** Час `HH:MM` (≈ 20 px, `#hdr-time`) і в два рядки дрібним `--muted`: «−3° хмарно» (`#hdr-temp`, `#hdr-cond`) та місто (`#hdr-city`). Дата, вітер, вологість і тиск — лише в `title` блока (на телефоні підказки немає: це свідоме спрощення). ≤ 520 px місто ховається, ≤ 420 px — ще й стан погоди; лишаються час і температура. `ageMs` > `CONFIG.weatherStaleMs` → `is-stale` (приглушено). Іконки погоди немає (її не було й на картці).
- **Дані.** Без нових опитувачів. Standby береться з відповідей `GET /api/status`, які сторінка й так читає: `api.get` пропускає `/api/status` і `/api/weather` через `hdrTap`. Лише якщо жодна відповідь статусу не приходила довше `CONFIG.headerStatusMaxAgeMs` (10 с), шапка читає статус сама, не частіше за `CONFIG.headerStatusMinGapMs` (5 с). Час і погода: раз на `CONFIG.clockSyncMs` (60 с) `GET /api/time` + `GET /api/weather` (один за одним, через спільну чергу `api`: не більше одного запиту в польоті на вкладку); перша синхронізація — через ≈ 1 с після відкриття. Між синхронізаціями час тікає в браузері щосекунди (без запитів); кожна синхронізація його виправляє. Будь-яка інша відповідь `GET /api/weather` (наприклад, читання на «Налаштування → Погода й місто» після вибору міста) теж одразу оновлює шапку — окремого запиту «негайного ресинку» немає.
- **Пауза й деградація.** Прихована вкладка (`document.hidden`), стан «Немає звʼязку» (`connection.offline`) і OTA (`mode: OtaUpdate`) — запитів немає. У standby синхронізація триває (блок видно завжди). Помилка запиту погоди або `valid: false` → «—» замість температури (стан порожній, місто лишається); невалідний час пристрою не затирає останню валідну точку відліку; до першої валідної — `--:--`. Тостів немає.
- **Живлення.** Кнопка поза «Головною» шле `POST /api/power {"state":"toggle"}`, стан із відповіді (`state.standby`) відображається одразу, помилка — toast (`errorText`). `disabled`: до першого статусу, офлайн, `OtaUpdate`, `IrLearn`, поки йде команда. `aria-pressed` = «пристрій працює»; `title` — «Увімкнути» / «У режим очікування».
- **Безпека.** Усе з пристрою (місто, стан) — лише `textContent` / `el()`. Рядок «Місто не задано» — посилання на `/settings.html#city`.
- **Атрибуція.** «Weather data by Open-Meteo.com» із посиланням — у підвалі «Головної» (`p.page-credit.wx-credit` в кінці `<main>`), «Системи» і (як було) в картці «Погода й місто» на «Налаштуваннях».
- **Тест.** `tools/test_web_header/` (jsdom + фальшиві таймери): `npm.cmd install`, `node run.js`.

### 5.13. Тексти помилок (P10b)

Єдина мапа кодів помилок API — `REASONS` у `webui/js/common.js`. `errorText(e)` дає текст або «Помилка: код»;
`reasonText(e, fallback)` дає текст з тієї ж мапи або `fallback`, який передає викликач. Локальних словників помилок
HTTP у сторінках немає (виняток — доменні: `WEATHER_ERRORS_UK`, `wxApiError`, `ERR_CODE_TEXT` у `player.js` для кодів UART-модуля).

## 6. Шаблон опитування

```js
let st = null;
async function refresh() {
  st = await api.get('/api/status');   // кинути помилку = невдача
  render();
}
const poller = createPoller(refresh, { intervalMs: CONFIG.pollStatusMs });
poller.start();
// після команди: poller.now();
```

- Запити НІКОЛИ не йдуть паралельно: усі `api.*` виконуються однією послідовною чергою, пулер починає наступний цикл лише після завершення попереднього.
- На прихованій вкладці (`document.hidden`) опитування призупиняється й відновлюється одразу при поверненні.
- Помилка → інтервал ×`pollBackoffFactor` (до `pollBackoffMaxMs`); після `offlineAfterFailures` збоїв ЗВʼЯЗКУ (`network`/`timeout`) з'являється банер «Немає звʼязку з пристроєм». Інші помилки (4xx/5xx) банер не вмикають.
- Окремі пулери для `/api/ir/learn/status` (300–500 мс) і `/api/system` (≥ 5 с) створюйте тим самим `createPoller(fn, {intervalMs})`; не запускайте кілька одночасно, якщо в цьому немає потреби.
- Команди керування повертають `{ok, state}` — використайте для миттєвого оновлення UI, потім `poller.now()`.

## 7. Словник `reason`

Повний словник — об'єкт `REASONS` у `common.js` (коди керування: `standby`, `ota_in_progress`, `ir_learn_active`, `not_radio_input`, `wifi_setup`, `no_stations`, `input_disabled` (P39b), `station_out_of_range`, `index_out_of_range`, `volume_out_of_range`, `out_of_range`, `apply_failed`, `busy`, `restart_pending`; а також загальні, станцій/імпорту (з P25b — `level_invalid`, `level_out_of_range`), OTA (`bad_image`, `bad_magic`, `too_small`, `image_too_large`, `verify_failed`, `incomplete`, `begin_failed`, `write_failed`, `no_ota_partition`, `ota_busy`, `ota_done_restarting`, `length_required`, `unsupported_content_type`), IR). Кодів `input_unavailable`, `gain_out_of_range`, `not_supported` більше немає (P50a). Невідомий код → «Помилка: <код>». Для `out_of_range` з `min`/`max` межі додаються до тексту автоматично (баланс і EQ — `400 out_of_range`).

## 8. Розробка на ПК

1. У `config/web_api_config.h` поставте `#define WEB_API_DEV_CORS 1`, перепрошийте (лише для розробки!).
2. `cd webui && python -m http.server 8000`.
3. Відкрийте `http://localhost:8000/?device=192.168.x.x` — адреса пристрою запамʼятається в `sessionStorage` вкладки (скинути: `?device=`). Усі запити підуть на `http://192.168.x.x/api/...`; зверху зʼявиться банер «Режим розробки».
4. Правки HTML/CSS/JS видно після перезавантаження сторінки, без перепрошивки. Для релізу: `WEB_API_DEV_CORS 0`, `python tools/build_web.py`, збірка, прошивка.
5. Змішаний вміст: сторінка з `http://localhost` до `http://IP` дозволена; з `https://` — ні.

## 9. Обмеження

- Усі сторінки й API — HTTP, без автентифікації.
- Кожен файл віддається з `Cache-Control: no-cache` і `ETag`: браузер щоразу перепитує пристрій, а незмінений файл отримує `304` без тіла.
- Список станцій на сторінці «Станції» опитується повільніше за Головну (`CONFIG.stationsPollMs`); якщо `station.count` у статусі не збігається з довжиною списку — список перечитується автоматично (зміна з пристрою / іншого клієнта з тією самою кількістю станцій не помітна — є кнопка «Оновити»).
- «Аудіо» (P51b): за один цикл опитування (3 с) іде 3 запити (`/api/status`, `/api/eq?input=N`, `/api/balance?input=N`) лише для ВИБРАНОГО входу; профілі інших входів читаються при першому виборі вкладки й далі оновлюються лише коли вкладку відкрито. Зміну профілю неактивного входу з іншого клієнта видно, коли вкладку відкрито.
- Сторінка «Пульт» під час навчання опитує статус кожні `irLearnPollMs` (400 мс) паралельно з `/api/status` (послідовно, через чергу `api`); у прихованій вкладці опитування стоїть.
- Після `reboot` / `factory-reset` сторінка чекає до `CONFIG.rebootTimeoutMs` (60 с); після скидання Wi-Fi очікування немає — адреса пристрою зміниться (скидання стирає ВСІ збережені мережі).
- Wi-Fi (P29b): під час скану звук радіо може просісти; після `connect` зʼєднання обривається, IP може змінитись; паролі API не повертає, тож «поточний пароль» показати неможливо; кількість мереж обмежує `max` з `GET /api/wifi`.
- OTA (P24): прогрес — лише передача (XHR), не запис на пристрої; автоматичного відкату й перевірки підпису / хеша немає; образ LittleFS не оновлюється (сторінки вбудовані в прошивку); під час передачі решта сторінки й опитування вимкнені, закриття вкладки перериває оновлення (пристрій відновить режим).
- «Налаштування» (V3): чутливість VU читається `GET /api/vu` при відкритті сторінки (і повторно після першої невдачі); зміну з іншого клієнта або з іншого входу сторінка не підхоплює, доки її не перезавантажено. Значення з відповіді `POST /api/vu` одразу кладуться в стан.
- «Налаштування → Погода й місто» (W3): стан погоди не опитується — після вибору міста перше оновлення приходить із пристрою за кілька секунд, тому одразу після вибору може бути «Очікуємо першого оновлення погоди…» (далі — кнопка «Оновити» або перезавантаження сторінки). Пошук міста зазвичай триває кілька секунд (очікування до `weatherSearchTimeoutMs`); одночасний пошук з іншого клієнта дає `409 busy`. Результати пошуку живуть лише в памʼяті сторінки.
- Іконки ярлика (H2) ≈ 35 КБ у flash (PNG не стискаються); браузер може просити їх при кожному завантаженні сторінки — це додаткове навантаження на AsyncTCP.
- Ресурси збільшують прошивку (розділ app0/app1 — 5 767 168 байт). Перед додаванням великих файлів дивіться таблицю, яку друкує `build_web.py`.

## 10. Блок «Файли» на Головній (P8c)

`index.html` (`fieldset#grp-files`, з P8e — у правій колонці) + `js/filelist.js` (підключається ПІСЛЯ `player.js`, перед `home.js`) +
блок «Файли» в кінці `app.css` і чотири причини в `REASONS` (`common.js`, з P8b). Окремої сторінки й пункту меню немає (скасовано власником).
Читає список, запускає файл і (P4c-b) задає режим відтворення `scope`; нових ендпоінтів немає (контракт — web_api.md §18.1–§18.3, §20). `home.js` не змінювався.

- **Стан плеєра.** Власного опитування `GET /api/player` немає. Картка плеєра (`player.js`) після кожної прийнятої відповіді викликає
  підписників `MediaPlayerCard.onState(fn)` зі `{link, active, source, state, cur}`; `fn(null)` — опитування зупинене (вихід із Player,
  standby, OTA, немає звʼязку). `MediaPlayerCard.refresh()` — позачерговий GET через наявне опитування (після `playfile`).
  Блок показано лише поки `onState` дає не-null (вхід Player активний); на інших входах блок прихований, запитів до `/api/player/list` немає.
- **Лінивість.** При `fn(null)` запити припиняються (запізнілі відповіді відкидаються лічильником покоління), рядки й групи видаляються з DOM;
  при поверненні на Player список читається заново.
- **Запити.** Не більше одного запиту до `/api/player*` у польоті (одна черга `api.*` + послідовні `await`, крок завантаження не стартує,
  поки йде попередній): перша сторінка списку (50) → усі папки (`/folders`, по 50) → решта лише за кліком «Показати ще 50».
  Поки `ready` = `false`, перша сторінка перечитується не частіше ніж раз на 3 с (`CFG.retryMs`; власного таймера немає — крок викликається
  від опитування картки); коли `ready` — повтори припиняються. «Завантажити все одразу» немає; у DOM до 2048 рядків, порціями по 50.
- **Режими.** «Усі файли» (за замовчуванням) і «За папками»: папка розгортається, її файли читаються `list?offset=from&limit=min(50, залишок)`;
  файли після останньої покритої папки — група «Без папки». Підпис внизу: «N файлів, M папок».
- **Режим = `scope` плеєра (P4c-b).** Перемикач ВИЗНАЧАЄ режим відтворення модуля: «Усі файли» → `scope` = `all` (грає весь носій, «N / M» у плеєрі — по носію),
  «За папками» → `scope` = `folder` (лише поточна папка); `title` кнопок: «Грати весь носій» / «Грати лише папку». Окремого перемикача немає, у `localStorage`
  режим НЕ зберігається — джерело правди пристрій. `scope` приходить у `onState` (`{…, cur, scope}`; `player.js` `norm()` пропускає лише `all` / `folder`, інше → `null`).
  Початковий режим: `folder` → «За папками», `all` → «Усі файли», `null` (модуль ще не звітував, не Player, standby, `link` ≠ `online`) → «Усі файли» без запитів;
  щойно прийде відомий `scope` — режим узгоджується з ним. Клік: вигляд перемикається ОДРАЗУ (оптимістично) і йде ОДИН `POST /api/player/scope` `{"value":"all"|"folder"}`;
  якщо пристрій уже звітує такий `scope`, POST пропускається; клік по вже вибраному режиму нічого не робить; поки POST у польоті, кліки ігноруються. Помилка POST (будь-який код) →
  режим повертається до того, що відповідає `scope` пристрою (немає відомого — до попереднього), тост `errorText(e)` із `REASONS`. Слідкування: пристрій повідомив ІНШИЙ `scope`
  і POST не в польоті — режим перемикається за пристроєм без POST. Після успішного POST `scope` модуля змінюється подією з затримкою, тому ≈ 4 с (`CFG.scopeHoldMs`) інший `scope`
  ігнорується, доки не прийде очікуваний. Нових опитувань немає: `GET /api/player` лишається лише в картці плеєра. Вихід із Player (`fn(null)`) скидає режим на «Усі файли».
- **Дерево (P8f-c).** Якщо в КОЖНОМУ записі `/folders` є `d` (web_api.md §20.2), «За папками» — дерево: `#fl-grp` має `class="tree"` і `role="tree"`,
  рядок папки — `li.folder[role=treeitem][aria-expanded]`, її вміст — `ul[role=group]` (спершу підпапки, потім файли). Кореня `/` немає:
  його підпапки й прямі файли — на верхньому рівні. Справа в рядку папки — кількість файлів ПІДДЕРЕВА. Відступ — клас `.t-lN` (`--lv` × 15 px),
  N ≤ 6 (`CFG.maxIndent`); файли без номера. Вузол створюється при розгортанні батька; при згортанні DOM дітей видаляється, а завантажені файли
  й стан відкритості лишаються в памʼяті (повторне розгортання — без запитів). Запити як раніше (≤ 1 у польоті; файли папки — лише при її
  розгортанні й «Показати ще 50»). Перший вхід у режим розгортає ланцюжок предків папки з поточним треком (завантажується лише ця папка
  з її початку, а також файли кореня); предки згорнутих папок із треком мають клас `has-cur` (акцентний значок). Без `d` хоч в одному
  записі — старий плоский режим. Стійкість до дивних даних — у web_api.md §20.2.
- **Поточний файл.** Підсвічується лише за `cur` з наступного `GET /api/player`; після `playfile` локально не вгадується.
- **Версія списку.** `id` береться з першої сторінки. Інший `id` у будь-якій відповіді, `ready` = `false` посеред перегляду або `409 stale_list`
  від `playfile` → список скидається й читається з початку, показується «Список змінився, оновлено.». Додатково дешева звірка `list?limit=1`
  після зміни `source`, виходу зі стану `scan` і повернення звʼязку з модулем.
- **Стани.** Модуль не `online` — повідомлення про звʼязок; `source` = `bt` — «Для Bluetooth списку файлів немає.»; `source` = `none` —
  «Виберіть джерело: SD, USB або BT.» (запитів немає); `ready` = `false` — «Список ще завантажується.»; `ready` і `total` = 0 —
  «На носії немає файлів.»; `truncated` — попередження `--warn` «Показано N файлів. Модуль віддає не всі файли носія.».
- **Значки (P8e).** Лише CSS-маски з вбудованим SVG: `.file-mark` — ♪, у поточного треку ▶ (`--accent`); `.folder-name::before` — папка. `textContent` імен не змінюється.
- **Безпека.** Імена файлів і папок — лише `el()` / `textContent` (атрибут `title` — через `setAttribute`).
- **Обмеження.** Зміну носія, поки активний інший вхід, блок помічає лише після повернення на Player (список тоді читається заново).
  Вибір джерела SD / USB / BT — у картці плеєра, не тут. Перевірка в браузері: `tools/test_web_filelist/` (jsdom, мок пристрою).

## 11. Картка «Плеєр» і налаштування плеєра (P4b, P5b)

### 11.1. Картка «Плеєр» на Головній (`js/player.js`)

`index.html` (`fieldset#grp-mplayer`) + `js/player.js` (підключається ПЕРЕД `filelist.js` і `home.js`). Контракт — web_api.md §18.
`home.js` лише каже, коли картка потрібна: `MediaPlayerCard.update({ active, idle, idleText, locked, pollPaused })` (§5.10).

- **Що показує.** Бейдж стану лінку; чіпи джерела SD / USB / BT (SD і USB недоступні без носія; біля BT — імʼя телефона при
  `connected`); назву, виконавця, «N / M»; смугу прогресу й час (позиція між відповідями екстраполюється лише при `play`, не довше
  10 с без відповіді); помилку модуля (`errCode`, 3 с, за зростанням `errCount`).
- **Керування.** ⏮ ⏯ ⏭ → `POST /api/player/cmd`; чіп джерела → `/source`; Shuffle → `/shuffle`; Repeat (вимкнено → всі → трек)
  → `/repeat`. Модуль команди не підтверджує, тому результат видно з наступного `GET` (позачергового, через 300 мс).
- **Опитування.** `GET /api/player` раз на 1 с, не більше одного запиту в польоті, після помилок 3 → 5 → 10 с; лише коли вхід
  Player активний, вкладка видима, немає OTA й звʼязок із пристроєм є.
- **Для інших блоків.** `MediaPlayerCard.onState(fn)` і `refresh()` — ними користується блок «Файли» (§10), зокрема `scope`.
- **Безпека.** Теги треку й імʼя BT — лише `textContent`.

### 11.2. «Налаштування → Плеєр» (`js/settings.js`)

Картка будується в JS і вставляється перед «Погодою й містом». Контракт — web_api.md §19.

- **Автозапуск при вході на Player** (`autostart`): `null` показується як «не задано (діє як увімкнено)»; поза входом Player
  модуль вимикається (`docs/module_sleep.md`).
- **Рівень (LVL)** для SD / USB / BT у межах `lvlMin..lvlMax` з відповіді; значення вище −20 дБ позначене попередженням.
- **Bluetooth**: «Парувати», «Забути пристрій» (із підтвердженням). Стан BT видно лише на вході Player.

