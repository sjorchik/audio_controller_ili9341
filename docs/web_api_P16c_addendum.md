# [P16c] Доповнення до docs/web_api.md (розділ про /api/ir*)

Мапа IR підтримує два протоколи: RC5 / RC5X і Panasonic (Kaseikyo, 48 біт).
Маршрути, статуси навчання, коди й назви помилок не змінились.

## GET /api/ir/actions
RC5 (як раніше):
`{"action":"VOL_UP","learned":true,"addr":0,"cmd":16}`

Panasonic (полів `addr` / `cmd` немає):
`{"action":"POWER","learned":true,"proto":"panasonic","code":"0xBD3D00802002"}`

## GET /api/ir/map, POST /api/ir/map/import
Масив записів двох видів:

```json
[
  {"action":"VOL_UP","addr":0,"cmd":16,"rc5x":false},
  {"action":"POWER","proto":"panasonic","code":"0xBD3D00802002"}
]
```

- `proto`: відсутнє, `null` або `"rc5"` означає RC5 (старі файли імпортуються); `"panasonic"` означає Kaseikyo.
- `code`: рівно `0x` і 12 hex-цифр (регістр довільний); це 6 байтів кадру, перший прийнятий байт молодший.
  Контрольна сума `b5 == b2 ^ b3 ^ b4` обов'язкова.
- Невідомий `proto`, неправильний `code` або дубль коду: імпорт відхиляється цілком (`import_failed`), мапа не змінюється.
- Однакові числа в різних протоколах не є дублем.

## NVS
Формат мапи має версію 2. Blob версії 1 вважається відсутнім (рядок у Serial, без міграції).
