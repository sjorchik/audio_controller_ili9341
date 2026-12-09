// net/web_api_media_list.cpp [P8a]: GET /api/player/list, GET /api/player/folders, POST /api/player/playfile.
// JSON збирає й тіло розбирає чистий модуль net/media_list_json (тести: test/media_list_native). Тут лише HTTP.
//
// Коди: 400 no_body | invalid_json | unknown_field | missing_field | invalid_value | out_of_range; 413 body_too_large;
//       409 standby | ota_in_progress | ir_learn_active | wifi_setup | not_player_input | link_not_online |
//           list_not_ready | stale_list;
//       503 busy. Відповідь {"ok":true} = «PLAYFILE прийнято в чергу відправки модулю»; підтвердження немає (контракт UART).

#include "net/web_api_media_list.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <string.h>

#include "config/media_list_config.h"
#include "core/app_controller.h"
#include "core/media_link.h"
#include "net/media_list_json.h"
#include "net/web_api_common.h"

namespace {

using namespace web_api;
namespace cfg = media_list_cfg;

struct PageCtx {
    char* buf;
    size_t cap;
    uint32_t offset;
    uint32_t limit;
    bool folders;
    size_t len;
};

// Викликається під м'ютексом лінка: лише збірка JSON, без блокувань.
void fillPage(const media_list::MediaListCache& cache, void* vctx) {
    PageCtx* c = static_cast<PageCtx*>(vctx);
    c->len = c->folders ? media_list_json::buildFolders(c->buf, c->cap, cache, c->offset, c->limit)
                        : media_list_json::buildList(c->buf, c->cap, cache, c->offset, c->limit);
}

void handlePage(AsyncWebServerRequest* req, bool folders) {
    if (!exactUrl(req, folders ? "/api/player/folders" : "/api/player/list")) return;

    const char* offStr = req->hasParam("offset") ? req->getParam("offset")->value().c_str() : nullptr;
    const char* limStr = req->hasParam("limit") ? req->getParam("limit")->value().c_str() : nullptr;
    uint32_t offset = 0;
    uint32_t limit = 0;
    const media_list_json::QueryErr qe = media_list_json::parseQuery(offStr, limStr, offset, limit);
    if (qe != media_list_json::QueryErr::Ok) {
        sendFieldError(req, 400, "invalid_value", qe == media_list_json::QueryErr::OffsetInvalid ? "offset" : "limit");
        return;
    }

    char buf[cfg::kWebJsonBufBytes];  // ≈ 4 КБ на стеку async_tcp на час запиту (мінімум вільного 15524 Б до P8a)
    PageCtx ctx = {buf, sizeof(buf), offset, limit, folders, 0};
    if (!MediaLink::listRead(fillPage, &ctx)) {
        sendError(req, 503, "busy");
        return;
    }
    if (ctx.len == 0) {
        sendError(req, 500, "internal");
        return;
    }
    AsyncResponseStream* r = req->beginResponseStream("application/json");
    if (r == nullptr) {
        req->send(503);
        return;
    }
    r->setCode(200);
    r->addHeader("Cache-Control", "no-store");
    r->write(reinterpret_cast<const uint8_t*>(buf), ctx.len);
    req->send(r);
}

void handleListGet(AsyncWebServerRequest* req) { handlePage(req, false); }
void handleFoldersGet(AsyncWebServerRequest* req) { handlePage(req, true); }

void sendOk(AsyncWebServerRequest* req) {
    JsonDocument doc;
    doc["ok"] = true;
    sendJson(req, 200, doc);
}

void handlePlayFile(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/playfile")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    if (req->contentLength() > web_cfg::kMaxBodyBytes) {
        sendError(req, 413, "body_too_large");
        return;
    }
    const char* body = static_cast<const char*>(req->_tempObject);
    const size_t len = (body == nullptr) ? 0 : req->contentLength();

    uint16_t index = 0;
    uint16_t id = 0;
    bool hasId = false;
    const media_list_json::PlayParse pr = media_list_json::parsePlay(body, len, index, id, hasId);
    if (pr.err != media_list_json::ParseErr::Ok) {
        sendFieldError(req, 400, media_list_json::errorCode(pr.err), pr.field);
        return;
    }
    // value = id << 16 | index; flag = id задано (контракт: WebCommand має лише одне число й прапорець).
    const int32_t packed = static_cast<int32_t>((static_cast<uint32_t>(id) << 16) | index);
    const char* why = nullptr;
    const WebCmdResult r = AppController::runWebCommand({WebCmdType::MediaPlayFile, packed, hasId}, &why);
    WEB_API_LOG("media playfile %u -> result %d (%s)", static_cast<unsigned>(index), static_cast<int>(r),
                why != nullptr ? why : "-");
    switch (r) {
        case WebCmdResult::Ok: sendOk(req); return;
        case WebCmdResult::Busy: sendError(req, 503, "busy"); return;
        case WebCmdResult::NotAllowed: sendError(req, 409, why != nullptr ? why : "not_allowed"); return;
        case WebCmdResult::OutOfRange:
            sendFieldError(req, 400, why != nullptr ? why : "out_of_range", "index");
            return;
    }
    sendError(req, 500, "internal");
}

}  // namespace

void registerMediaListRoutes(AsyncWebServer& server) {
    // Усі шляхи точні. Реєструвати ДО registerMediaPlayerRoutes() і registerPlayerRoutes() (див. шапку .h).
    server.on("/api/player/playfile", HTTP_POST, handlePlayFile, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/list", HTTP_GET, handleListGet);
    server.on("/api/player/folders", HTTP_GET, handleFoldersGet);
}
