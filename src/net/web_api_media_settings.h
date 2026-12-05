#pragma once

// [P5a] HTTP-маршрути налаштувань media-плеєра:
//   GET  /api/player/settings — збережені AUTOSTART і LVL (null = не встановлено); завжди 200
//   POST /api/player/settings — часткове оновлення {"autostart":bool|null,"lvl":{"sd":N|null,"usb":..,"bt":..}}
//   POST /api/player/bt       — {"action":"pair"|"forget"}
// ВАЖЛИВО (порядок): радіо-маршрут POST "/api/player/*" (net/web_api_player.cpp) збігається з будь-яким "/api/player/<x>",
// тож реєструвати ПЕРЕД registerPlayerRoutes() (разом із registerMediaPlayerRoutes()). Контракт — docs/web_api.md §19.
// Обробники не блокують (задача async_tcp): значення йдуть у PlayerSettings (атомік) і, якщо лінк Online, у чергу MediaLink.

#include <ESPAsyncWebServer.h>

void registerMediaSettingsRoutes(AsyncWebServer& server);
