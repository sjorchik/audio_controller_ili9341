// net/web_api_media.cpp [P4a]: GET /api/player, POST /api/player/{cmd,source,shuffle,repeat}.
//
// JSON збирає й тіла розбирає чистий модуль net/player_json (тести: test/player_json_test.cpp). Тут лише HTTP:
// читання знімка AppState, виклик AppController::runWebCommand(), мапінг результату на код відповіді в стилі
// решти /api/* (net/web_api_common.h): помилка {"ok":false,"error":"<код>"[,"field":"<поле>"]}, успіх {"ok":true}.
//
// Коди: 400 no_body | invalid_json | unknown_field | missing_field | invalid_value; 413 body_too_large;
//       409 standby | ota_in_progress | ir_learn_active | wifi_setup | not_player_input | link_not_online;
//       503 busy (контролер зайнятий / перезапуск / черга команд лінка повна).
// Відповідь {"ok":true} означає «команду прийнято в чергу відправки модулю»: підтвердження від модуля немає,
// результат видно в наступному GET /api/player (контракт UART, розд. 4).

#include "net/web_api_media.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <string.h>

#include "config/inputs_config.h"
#include "config/web_media_config.h"
#include "core/app_controller.h"
#include "core/app_state.h"
#include "core/media_link.h"
#include "core/media_protocol.h"
#include "net/media_list_json.h"
#include "net/player_json.h"
#include "net/web_api_common.h"

namespace {

using namespace web_api;

// ---------------------------------------------------------------------------
// GET /api/player
// ---------------------------------------------------------------------------
void handlePlayerGet(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player")) return;  // "/api/player/..." (GET) -> 404, як в решти

    // Знімок копіюється в стек async_tcp (мінімум вільного 15524 Б); без блокувань AppController.
    const AppStateData st = AppState::snapshot();
    const bool active = (st.mode != Mode::Standby) && (st.inputIndex == inputs_cfg::kPlayer);

    char buf[web_media_cfg::kJsonBufBytes];  // 1 КБ на стеку на час запиту
    size_t n = player_json::build(buf, sizeof(buf), st.player, active, millis());
    if (n == 0) {
        sendError(req, 500, "internal");
        return;
    }
    // [P8a] ОДНЕ нове поле "cur": 0-базний індекс поточного треку у списку (GET /api/player/list), -1 — невідомо.
    // Дописується після build(): player_json::build і його тести не змінювались. Лише коли Player активний і лінк online.
    {
        const int32_t cur = (active && st.player.link == LinkState::Online) ? MediaLink::currentListIndex() : -1;
        const size_t m = media_list_json::appendCur(buf, sizeof(buf), n, cur);
        if (m != 0) n = m;
    }
    AsyncResponseStream* r = req->beginResponseStream("application/json");
    if (r == nullptr) {
        req->send(503);
        return;
    }
    r->setCode(200);
    r->addHeader("Cache-Control", "no-store");
    r->write(reinterpret_cast<const uint8_t*>(buf), n);
    req->send(r);
}

// ---------------------------------------------------------------------------
// Спільне для POST
// ---------------------------------------------------------------------------
// Тіло збирає web_api::jsonBodyCallback у req->_tempObject. false — відповідь уже надіслано.
bool takeBody(AsyncWebServerRequest* req, const char*& body, size_t& len) {
    if (req->contentLength() > web_cfg::kMaxBodyBytes) {
        sendError(req, 413, "body_too_large");
        return false;
    }
    body = static_cast<const char*>(req->_tempObject);
    len = (body == nullptr) ? 0 : req->contentLength();
    return true;
}

// true — розбір пройшов; інакше відповідь 400 уже надіслано.
bool parseOk(AsyncWebServerRequest* req, const player_json::ParseResult& r) {
    if (r.err == player_json::ParseErr::Ok) return true;
    sendFieldError(req, 400, player_json::errorCode(r.err), r.field);
    return false;
}

void sendOk(AsyncWebServerRequest* req) {
    JsonDocument doc;
    doc["ok"] = true;
    sendJson(req, 200, doc);
}

void runMedia(AsyncWebServerRequest* req, const WebCommand& c) {
    const char* why = nullptr;
    const WebCmdResult r = AppController::runWebCommand(c, &why);
    WEB_API_LOG("media cmd %d -> result %d (%s)", static_cast<int>(c.type), static_cast<int>(r),
                why != nullptr ? why : "-");
    switch (r) {
        case WebCmdResult::Ok:
            sendOk(req);
            return;
        case WebCmdResult::Busy:
            sendError(req, 503, "busy");
            return;
        case WebCmdResult::NotAllowed:
            sendError(req, 409, why != nullptr ? why : "not_allowed");
            return;
        case WebCmdResult::OutOfRange:
            sendError(req, 400, why != nullptr ? why : "invalid_value");
            return;
    }
    sendError(req, 500, "internal");
}

// ---------------------------------------------------------------------------
// POST /api/player/cmd {"cmd":"prev"|"next"|"toggle"}
// ---------------------------------------------------------------------------
void handleCmd(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/cmd")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    player_logic::Cmd cmd = player_logic::Cmd::None;
    if (!parseOk(req, player_json::parseCmd(body, len, cmd))) return;
    runMedia(req, {WebCmdType::MediaCmd, static_cast<int32_t>(cmd), false});
}

// ---------------------------------------------------------------------------
// POST /api/player/source {"source":"sd"|"usb"|"bt"}   (пряма установка, SRC; НЕ цикл довгого OK)
// ---------------------------------------------------------------------------
void handleSource(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/source")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    media_proto::Source src = media_proto::Source::Off;
    if (!parseOk(req, player_json::parseSource(body, len, src))) return;
    runMedia(req, {WebCmdType::MediaSource, static_cast<int32_t>(src), false});
}

// ---------------------------------------------------------------------------
// POST /api/player/shuffle {"value":true|false}
// ---------------------------------------------------------------------------
void handleShuffle(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/shuffle")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    bool on = false;
    if (!parseOk(req, player_json::parseShuffle(body, len, on))) return;
    runMedia(req, {WebCmdType::MediaShuffle, 0, on});
}

// ---------------------------------------------------------------------------
// POST /api/player/repeat {"value":"off"|"one"|"all"}   (REP 0 / 1 / 2)
// ---------------------------------------------------------------------------
void handleRepeat(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/repeat")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    uint8_t mode = 0;
    if (!parseOk(req, player_json::parseRepeat(body, len, mode))) return;
    runMedia(req, {WebCmdType::MediaRepeat, static_cast<int32_t>(mode), false});
}

// ---------------------------------------------------------------------------
// POST /api/player/scope {"value":"all"|"folder"}   (SCOPE 0 = весь носій / 1 = лише папка; P4c-a)
// ---------------------------------------------------------------------------
void handleScope(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/scope")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    bool folder = false;
    if (!parseOk(req, player_json::parseScope(body, len, folder))) return;
    runMedia(req, {WebCmdType::MediaScope, 0, folder});
}

}  // namespace

void registerMediaPlayerRoutes(AsyncWebServer& server) {
    // Усі точні шляхи; порядок між собою неважливий (жоден не є префіксом іншого, крім "/api/player" GET —
    // у нього інший метод). Реєструвати ДО registerPlayerRoutes() (див. шапку web_api_media.h).
    server.on("/api/player/cmd", HTTP_POST, handleCmd, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/source", HTTP_POST, handleSource, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/shuffle", HTTP_POST, handleShuffle, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/repeat", HTTP_POST, handleRepeat, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/scope", HTTP_POST, handleScope, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player", HTTP_GET, handlePlayerGet);
}

