# -*- coding: utf-8 -*-
"""P10b: одна мапа помилок (REASONS у common.js) + reasonText; прибрати PL_ERR / HTTP_ERR_TEXT і мертвий .param-actions.
Запуск з кореня репозиторію:  python tools\apply_p10b.py   (повторний запуск впаде на assert — це нормально)."""
import re, sys, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
if len(sys.argv) > 1:
    ROOT = pathlib.Path(sys.argv[1]).resolve()

def load(p):
    raw = (ROOT / p).read_bytes().decode('utf-8')
    return raw, ('\r\n' if '\r\n' in raw else '\n')

def save(p, text):
    (ROOT / p).write_bytes(text.encode('utf-8'))

def rep(text, eol, old, new):
    old = old.replace('\n', eol); new = new.replace('\n', eol)
    assert text.count(old) == 1, 'не знайдено рівно 1 раз: ' + old[:60]
    return text.replace(old, new)

def cut(text, eol, pattern):
    # pattern працює по тексту з \n; нормалізуємо, вирізаємо, повертаємо EOL
    t = text.replace('\r\n', '\n')
    t, n = re.subn(pattern, '', t, flags=re.S)
    assert n == 1, 'вирізання: збігів ' + str(n) + ' для ' + pattern[:40]
    return t.replace('\n', eol)

# ---- common.js ----
p = 'webui/js/common.js'; t, e = load(p)
t = rep(t, e, "  not_player_input: 'Файли запускаються лише на вході Player.',\n",
              "  not_player_input: 'Доступно лише на вході Player.',\n")
t = rep(t, e, "  stale_list: 'Список змінився. Оновіть список.',\n",
              "  stale_list: 'Список змінився. Оновіть список.',\n"
              "  not_bt_source: 'Спершу виберіть джерело BT на Головній.',\n"
              "  bt_busy: 'Телефон уже підключений або BT зайнятий.',\n")
t = rep(t, e, "/* ---------- Утиліти DOM ---------- */\n",
"""/* Текст за кодом з ЄДИНОЇ мапи REASONS (P10b). Порядок пошуку: code, потім reason; немає — `fallback`
   (його передає викликач). Приймає й не-ApiError обʼєкти з полями code / reason. */
function reasonText(e, fallback) {
  for (const k of [e && e.code, e && e.reason]) {
    if (typeof k === 'string' && Object.prototype.hasOwnProperty.call(REASONS, k)) return REASONS[k];
  }
  return fallback;
}

/* ---------- Утиліти DOM ---------- */
""")
save(p, t)

# ---- settings.js (маркери P5B-PURE-BEGIN/END лишаються на місці) ----
p = 'webui/js/settings.js'; t, e = load(p)
t = cut(t, e, r"  const PL_ERR = \{.*?\n  \};\n")
t = rep(t, e, "  function plErrText(e) {\n    const t = PL_ERR[e && (e.code || e.reason)];\n    return typeof t === 'string' ? t : 'Помилка';\n  }\n",
              "  function plErrText(e) { return reasonText(e, 'Помилка'); }   // P10b: тонка обгортка над єдиною мапою REASONS\n")
save(p, t)

# ---- player.js ----
p = 'webui/js/player.js'; t, e = load(p)
t = cut(t, e, r"  const HTTP_ERR_TEXT = \{.*?\n  \};\n")
t = rep(t, e, "  function cmdErrorText(e) {\n    if (e instanceof ApiError) {\n      const k = e.code || e.reason;\n"
              "      if (typeof k === 'string' && has(HTTP_ERR_TEXT, k)) return HTTP_ERR_TEXT[k];\n    }\n    return HTTP_ERR_FALLBACK;\n  }\n",
              "  function cmdErrorText(e) { return reasonText(e, HTTP_ERR_FALLBACK); }   // P10b: єдина мапа REASONS у common.js\n")
t = rep(t, e, "setIcon, toast, ApiError.", "setIcon, toast, ApiError, reasonText.")
save(p, t)

# ---- app.css ----
p = 'webui/css/app.css'; t, e = load(p)
t = rep(t, e, ".param-actions{margin-top:var(--sp-4)}\n", "")
save(p, t)

# ---- docs/web_ui.md ----
p = 'docs/web_ui.md'; t, e = load(p)
t = rep(t, e, "## 6. Шаблон опитування\n",
"""### 5.13. Тексти помилок (P10b)

Єдина мапа кодів помилок API — `REASONS` у `webui/js/common.js`. `errorText(e)` дає текст або «Помилка: код»;
`reasonText(e, fallback)` дає текст з тієї ж мапи або `fallback`, який передає викликач. Локальних словників помилок
HTTP у сторінках немає (виняток — доменні: `WEATHER_ERRORS_UK`, `wxApiError`, `ERR_CODE_TEXT` у `player.js` для кодів UART-модуля).

## 6. Шаблон опитування
""")
save(p, t)
print('P10b: ok')
