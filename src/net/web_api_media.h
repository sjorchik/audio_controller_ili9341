#pragma once

// [P4a] HTTP-маршрути media-плеєра (модуль SD / USB / BT на ESP32-WROOM, вхід Player). Реєструються одним
// викликом із web_server.cpp ПЕРЕД registerPlayerRoutes():
//   GET  /api/player          — стан для опитування (≈ 1 Гц); завжди 200
//   POST /api/player/cmd      — {"cmd":"prev"|"next"|"toggle"}
//   POST /api/player/source   — {"source":"sd"|"usb"|"bt"}
//   POST /api/player/shuffle  — {"value":true|false}
//   POST /api/player/repeat   — {"value":"off"|"one"|"all"}
//   POST /api/player/scope    — {"value":"all"|"folder"}   (P4c-a: SCOPE 0 = весь носій, 1 = лише папка)
// ВАЖЛИВО (порядок): радіо-маршрут POST "/api/player/*" (net/web_api_player.cpp) збігається з будь-яким
// "/api/player/<x>", а перший збіг за методом виграє, тому ці маршрути мають бути зареєстровані РАНІШЕ.
// Не плутати з радіо-ендпоінтами /api/player/{play,pause,stop,toggle,next,prev,station} (docs/web_api.md §4.6).
// Обробники не блокують (виконуються в задачі async_tcp): GET читає AppState::snapshot(); POST кладе дію в
// AppController::runWebCommand() (ті самі функції й правила відхилення, що в кнопок Player). Контракт — §18.

#include <ESPAsyncWebServer.h>

void registerMediaPlayerRoutes(AsyncWebServer& server);
