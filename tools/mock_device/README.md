# Mock пристрою для блоку «Файли» (P8f-c)

`node tools/mock_device/server.js [порт]` → http://localhost:8080/ (без залежностей; віддає `webui/` і мок `/api/status`, `/api/inputs`, `/api/player*`).

- `FLAT=1` — `/folders` без поля `d` (запасний плоский режим).
- `DELAY=80` — затримка відповідей, мс.
- `--scope=all|folder|null` — початковий `scope` у `GET /api/player` (за замовчуванням `folder`); `POST /api/player/scope` міняє його й перераховує «N / M» (`track` / `total`).
- `--fail-scope=<код>` — `POST /api/player/scope` завжди відповідає цим кодом (`link_not_online`, `standby`, `ota_in_progress`, `ir_learn_active`, `wifi_setup`, `not_player_input` → 409; `busy` → 503; решта → 400).
  Приклад (PowerShell): `node server.js 8080 --scope=all --fail-scope=link_not_online`.
- `GET /api/mock/bump` — змінює `id` списку: наступний `playfile` дасть `409 stale_list`.
- Дерево містить: порожні папки-контейнери, дві «Нова папка», 8 рівнів, папку на 130 файлів, спецсимволи, дуже довгу назву.
