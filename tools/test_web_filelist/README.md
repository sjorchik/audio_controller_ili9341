# test_web_filelist (P8c)

jsdom-тест блоку «Файли» на Головній. Завантажує реальні `webui/index.html`, `js/common.js`, `js/player.js`, `js/filelist.js` і мок пристрою
(`fetch`); `home.js` не потрібен. Лише ПК, у прошивку не входить.

```powershell
cd tools\test_web_filelist
npm install      # потрібен Node ≥ 18 і мережа (встановлює jsdom)
npm test         # очікується «Результат: 171 ok, 0 FAIL»
```
Тест НОВИЙ: тест P8b у репозиторії не залишився, колишні «28 PASS» відтворити не вдалося.
P4c-b: сценарії 29–40 — режим списку ↔ `scope` плеєра (мок пристрою тримає `dev.scope`, приймає `POST /api/player/scope`; `dev.scopeError` — відповідь з помилкою).
Таймери ≤ 1 с у вікні jsdom прискорено ×100 (опитування картки 1 с → 10 мс); `Date.now()` не підмінюється, тому перевірка «не раніше 3 с» чекає реальні ≈ 3 с.
