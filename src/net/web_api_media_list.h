#pragma once

// [P8a] HTTP-маршрути списку файлів media-плеєра (вхід Player, носії SD / USB). Реєструються одним викликом із
// web_server.cpp (registerPlayerFamilyRoutes) ПЕРЕД registerMediaPlayerRoutes() і registerPlayerRoutes():
//   GET  /api/player/list?offset=N&limit=M — сторінка імен треків з кешу (завжди 200)
//   GET  /api/player/folders[?offset&limit] — папки (діапазони треків) з кешу (завжди 200)
//   POST /api/player/playfile {"index":N[,"id":M]} — запустити файл (PLAYFILE)
// УВАГА: НЕ /api/player/play — цей маршрут уже належить РАДІО (docs/web_api.md §4.6). Порядок реєстрації обов'язковий:
// маршрут без "*" збігається і з підшляхами, перший збіг за методом виграє (GET "/api/player" перехопив би /list).
// Обробники не блокують (async_tcp): GET лише читає кеш під коротким м'ютексом лінка; POST іде через
// AppController::runWebCommand() (WebCmdType::MediaPlayFile). Контракт — docs/web_api.md §20.

#include <ESPAsyncWebServer.h>

void registerMediaListRoutes(AsyncWebServer& server);
