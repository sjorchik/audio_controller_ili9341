#!/usr/bin/env python3
"""P8b: точкові правки існуючих файлів. Запуск з кореня репозиторію: python patch_p8b.py
Кожна заміна перевіряється assert text.count(old) == 1; нічого не пишеться, поки всі перевірки не пройшли.
Кінці рядків файлу (CRLF / LF) зберігаються."""
import os

def read(path):
    with open(path, 'rb') as f:
        return f.read().decode('utf-8')

def write(path, text):
    with open(path, 'wb') as f:
        f.write(text.encode('utf-8'))

def eol_at(text, pos):
    """Закінчення рядка, що містить позицію pos (рядки одного файлу можуть мати різні кінці — не нормалізуємо)."""
    i = text.find('\n', pos)
    return '\r\n' if i > 0 and text[i - 1] == '\r' else '\n'

def insert_after_line(text, anchor, new_lines, what):
    """Однорядковий anchor (без кінця рядка): new_lines (список) вставляються рядками одразу ПІСЛЯ рядка з anchor."""
    assert text.count(anchor) == 1, 'anchor not unique or missing: ' + what
    pos = text.index(anchor)
    eol = eol_at(text, pos)
    cut = text.index('\n', pos) + 1
    return text[:cut] + ''.join(l + eol for l in new_lines) + text[cut:]

def insert_before_line(text, anchor, new_line, what):
    """new_line вставляється окремим рядком ПЕРЕД рядком, що починається з anchor."""
    assert text.count(anchor) == 1, 'anchor not unique or missing: ' + what
    pos = text.index(anchor)
    assert pos == 0 or text[pos - 1] == '\n', 'anchor must start a line: ' + what
    return text[:pos] + new_line + eol_at(text, pos) + text[pos:]

def append(text, block):
    """Додає блок у кінець файлу з тими самими кінцями рядків, що й в останньому рядку файлу."""
    tail = text.rstrip('\r\n')
    eol = eol_at(text, len(tail)) if len(tail) < len(text) else '\n'
    return tail + eol + eol.join([''] + block.strip('\n').split('\n')) + eol

# ---------------------------------------------------------------- js/nav.js
NAV_ANCHOR = "  { id: 'stations', href: '/stations.html',   title: 'Станції',      enabled: true },"
NAV_NEW = ["  { id: 'files',    href: '/files.html',      title: 'Файли',        enabled: true },"]

# ---------------------------------------------------------------- js/common.js (лише нові причини в REASONS)
REASONS_ANCHOR = "  restart_pending: 'Пристрій уже перезапускається.',"
REASONS_NEW = [
    "  // Список файлів плеєра (P8b; web_api.md §20)",
    "  not_player_input: 'Файли запускаються лише на вході Player.',",
    "  link_not_online: 'Модуль плеєра не відповідає.',",
    "  list_not_ready: 'Список файлів ще завантажується.',",
    "  stale_list: 'Список змінився. Оновіть список.',",
]

# ---------------------------------------------------------------- css/app.css (лише додавання в кінець)
CSS = r"""
/* --- «Файли» (P8b): список файлів плеєра. Лише додавання; токени W1. --- */
.files-warn{color:var(--warn);font-size:var(--fs-s)}
.files-bar{display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:var(--sp-3)}
.files-bar .seg{margin-top:0;flex:1 1 220px}
.seg.files-src{flex-wrap:nowrap}
.seg.files-src button{flex:none;min-height:36px;padding:0 var(--sp-3);pointer-events:none}
.rows>.station.file{padding:0}
.file-btn{display:flex;align-items:center;gap:var(--sp-3);width:100%;min-height:var(--tap);padding:var(--sp-2) var(--sp-4);
  background:none;border:0;color:inherit;text-align:left;cursor:pointer;-webkit-tap-highlight-color:transparent;touch-action:manipulation}
.file-btn:hover{background:var(--surface-2)}
.file-btn .idx{width:3em;flex:none;text-align:right;color:var(--muted);font-size:var(--fs-s)}
.file-mark{flex:none;width:1em;color:var(--accent);font-size:var(--fs-s);visibility:hidden}
.file-name{flex:1;min-width:0;overflow-wrap:anywhere}
.station[aria-current="true"] .file-mark{visibility:visible}
.station[aria-current="true"] .file-name{color:var(--accent);font-weight:600}
.rows>.folder{border-top:1px solid var(--line)}
.rows>.folder:first-child{border-top:0}
.folder-btn{display:flex;align-items:center;gap:var(--sp-3);width:100%;min-height:var(--tap);padding:var(--sp-2) var(--sp-4);
  background:none;border:0;color:inherit;text-align:left;cursor:pointer;-webkit-tap-highlight-color:transparent;touch-action:manipulation}
.folder-btn:hover{background:var(--surface-2)}
.folder-ico{flex:none;width:1em;color:var(--muted)}
.folder-name{flex:1;min-width:0;font-weight:600;overflow-wrap:anywhere}
.folder>.rows{border-top:1px solid var(--line)}
.folder>.card-pad{border-top:1px solid var(--line)}
.folder .file-btn{padding-left:var(--sp-5)}
.card-pad>.btn[data-more]{width:100%}
"""

# ---------------------------------------------------------------- docs/web_ui.md
DOC_ROW_ANCHOR = "| `favicon.svg` | іконка вкладки |"
DOC_ROW_NEW = ("| `files.html`, `js/files.js` | сторінка «Файли» (P8b, `/files`): список файлів плеєра (SD / USB) із `GET /api/player/list` і "
               "`/folders`, запуск файлу `POST /api/player/playfile`; докладніше — §10 |")
DOC_CSS_ANCHOR = "| `.note`, `.card-hint` |"
DOC_CSS_NEW = ("| `.files-src`, `.files-bar`, `.files-warn`, `li.station.file` > `.file-btn` (`.idx`, `.file-mark`, `.file-name`), "
               "`li.folder` > `.folder-btn` (`.folder-ico`, `.folder-name`) | сторінка «Файли» (P8b): чипи-індикатор джерела, рядок «вигляд + підпис», "
               "попередження `truncated`, рядок файлу (на всю ширину — кнопка), заголовок папки; поточний файл — `aria-current=\"true\"` |")
DOC_SECTION = """
## 10. Сторінка «Файли» (P8b)

`files.html` + `js/files.js` (+ рядок у `NAV_PAGES`, чотири причини в `REASONS`, блок «Файли» в кінці `app.css`). Лише читає список і запускає файл;
нових ендпоінтів немає (контракт — web_api.md §18.1, §20).

- **Опитування.** Один пулер `createPoller` (3 с): `GET /api/player` лише заради `cur` (підсвічений рядок), `link`, `source`, `active`, `state`.
  `cur` береться ТІЛЬКИ з цієї відповіді; після `playfile` рядок не підсвічується локально — чекаємо наступний GET (≈ 0,4 с + період).
  Поки список не `ready`, на тому ж тіку повторюється `GET /api/player/list?offset=0&limit=50` (період = 3 с); коли `ready` — повтори припиняються.
  На прихованій вкладці опитування стоїть (пулер).
- **Запити.** Не більше одного запиту до `/api/player*` у польоті (одна черга `api.*` + послідовні `await`): перша сторінка списку → усі папки
  (`/folders`, сторінками по 50) → решта лише за кліком «Показати ще 50». «Завантажити все одразу» немає; у DOM до 2048 рядків, порціями по 50.
- **Режими.** «Усі файли» (сторінки по 50) і «За папками»: папка розгортається, її файли читаються `list?offset=from&limit=min(50, залишок)`;
  файли після останньої покритої папки — група «Без папки».
- **Версія списку.** `id` береться з першої сторінки. Інший `id` у будь-якій відповіді, `ready` = `false` посеред перегляду або `409 stale_list`
  від `playfile` → список скидається й читається з початку, показується «Список змінився, оновлено.». Додатково дешева звірка `list?limit=1`
  після зміни `source`, виходу зі стану `scan` і повернення зв'язку з модулем.
- **Стани.** Модуль не `online` — повідомлення про зв'язок; `source` = `bt` на вході Player — «Для Bluetooth списку файлів немає.»;
  `ready` = `false` — «Список ще завантажується.»; `ready` і `total` = 0 — «На носії немає файлів.»; `truncated` — попередження `--warn`.
- **Чипи SD / USB / BT** — індикатор (джерело береться з `GET /api/player`, лише коли активний вхід Player). Вибір джерела — на «Головній»
  (`POST /api/player/source`, §18.2).
- **Безпека.** Імена файлів і папок — лише `el()` / `textContent` (атрибут `title` — через `setAttribute`).
- **Обмеження.** Зміну носія на інший вхід (радіо) сторінка помічає лише при наступній дії (`stale_list`) або після повернення на Player;
  Wi-Fi-індикатор у шапці немає (сторінка не опитує `/api/status`).
"""

MARKERS = {                                    # ознака, що файл уже пропатчено (повторний запуск нічого не псує)
    'webui/js/nav.js': "id: 'files'",
    'webui/js/common.js': 'not_player_input',
    'webui/css/app.css': '«Файли» (P8b)',
    'docs/web_ui.md': '## 10. Сторінка «Файли»',
}

def main():
    edits = [
        ('webui/js/nav.js', lambda t: insert_after_line(t, NAV_ANCHOR, NAV_NEW, 'nav.js stations row')),
        ('webui/js/common.js', lambda t: insert_after_line(t, REASONS_ANCHOR, REASONS_NEW, 'common.js restart_pending')),
        ('webui/css/app.css', lambda t: append(t, CSS)),
        ('docs/web_ui.md', lambda t: append(insert_before_line(insert_before_line(t, DOC_ROW_ANCHOR, DOC_ROW_NEW, 'web_ui.md favicon row'),
                                                               DOC_CSS_ANCHOR, DOC_CSS_NEW, 'web_ui.md css row'), DOC_SECTION)),
    ]
    out = []
    for path, fn in edits:                       # спершу все перевіряємо в пам'яті
        assert os.path.isfile(path), 'missing: ' + path
        text = read(path)
        assert MARKERS[path] not in text, 'already patched: ' + path
        out.append((path, fn(text)))
    for path, text in out:
        write(path, text)
        print('patched', path)

main()
