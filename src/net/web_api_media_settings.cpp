// net/web_api_media_settings.cpp [P5a]: GET / POST /api/player/settings, POST /api/player/bt.
//
// Розбір тіл і збірку JSON веде чистий core/player_settings_logic (тести: test/player_settings_test.cpp).
// Коди: 400 no_body | invalid_json | unknown_field | missing_field | invalid_value | out_of_range; 413 body_too_large;
//       409 ota_in_progress | ir_learn_active | link_not_online | not_bt_source | bt_busy; 503 busy (черга лінку повна).
// Налаштування дозволені й у standby, і поза входом Player; значення завжди зберігається, у модуль іде одразу лише при
// link = online (інакше — після наступного HELLO -> READY). Відповідь {"ok":true}.

#include "net/web_api_media_settings.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <string.h>

#include "config/web_media_config.h"
#include "core/app_state.h"
#include "core/media_link.h"
#include "core/player_settings.h"
#include "core/player_settings_logic.h"
#include "net/web_api_common.h"

namespace {

using namespace web_api;
namespace ps = player_settings;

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

bool parseOk(AsyncWebServerRequest* req, const ps::ParseResult& r) {
    if (r.err == ps::ParseErr::Ok) return true;
    const int code = 400;
    sendFieldError(req, code, ps::errorCode(r.err), r.field);
    return false;
}

void sendOk(AsyncWebServerRequest* req) {
    JsonDocument doc;
    doc["ok"] = true;
    sendJson(req, 200, doc);
}

// 409 ota_in_progress / ir_learn_active — як в інших мутуючих маршрутах. true — можна продовжувати.
bool modeAllows(AsyncWebServerRequest* req) {
    const AppStateData st = AppState::snapshot();  // знімок у стеку async_tcp, як у GET /api/player
    if (st.mode == Mode::OtaUpdate) {
        sendError(req, 409, "ota_in_progress");
        return false;
    }
    if (st.mode == Mode::IrLearn) {
        sendError(req, 409, "ir_learn_active");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// GET /api/player/settings
// ---------------------------------------------------------------------------
void handleGet(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/settings")) return;
    char buf[160];
    const size_t n = ps::buildSettingsJson(buf, sizeof(buf), PlayerSettings::get());
    if (n == 0) {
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
    r->write(reinterpret_cast<const uint8_t*>(buf), n);
    req->send(r);
}

// ---------------------------------------------------------------------------
// POST /api/player/settings
// ---------------------------------------------------------------------------
void handlePost(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/settings")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    ps::Partial p;
    if (!parseOk(req, ps::parseSettings(body, len, p))) return;
    if (!modeAllows(req)) return;

    // 1) зберегти (атомік + прапорець запису; NVS пише AppController з дебаунсом)
    PlayerSettings::apply(p);

    // 2) якщо лінк Online — одразу відправити змінені поля. Невдача черги не скасовує збереження: значення піде після HELLO.
    bool queueFull = false;
    if (MediaLink::linkState() == LinkState::Online) {
#if !FEATURE_MODULE_SLEEP  // [P13a] AUTOSTART модуля завжди 0: користувацьке значення живе лише на S3
        if (p.hasAutostart && (p.autostart == 0 || p.autostart == 1)) {
            if (!MediaLink::setAutostart(p.autostart == 1)) queueFull = true;
        }
#endif
        for (int i = 0; i < ps::kSlotCount; ++i) {
            if (p.hasLvl[i] && p.lvl[i] != player_settings_cfg::kUnsetLvl) {
                if (!MediaLink::setLevelDb(ps::slotToProto(static_cast<ps::Slot>(i)), p.lvl[i])) queueFull = true;
            }
        }
    }
    if (queueFull) WEB_API_LOG("player settings: saved, link queue full (will resend after HELLO)");
    sendOk(req);
}

// ---------------------------------------------------------------------------
// POST /api/player/bt {"action":"pair"|"forget"}
// ---------------------------------------------------------------------------
void handleBt(AsyncWebServerRequest* req) {
    if (!exactUrl(req, "/api/player/bt")) return;
    WEB_API_LOG("%s %s", req->methodToString(), req->url().c_str());
    const char* body;
    size_t len;
    if (!takeBody(req, body, len)) return;
    ps::BtAction act = ps::BtAction::Pair;
    if (!parseOk(req, ps::parseBt(body, len, act))) return;
    if (!modeAllows(req)) return;

    MediaState ms;  // [P10a] локальна копія на стеку async_tcp (≈ 600 Б; мінімум вільного 15524 Б), без .bss
    if (!MediaLink::getState(ms)) {
        sendError(req, 503, "busy");
        return;
    }
    const ps::BtVerdict v = ps::checkBtAction(act, ms.link == LinkState::Online, ms.source, ms.bt);
    if (v != ps::BtVerdict::Ok) {
        sendError(req, 409, ps::btVerdictCode(v));
        return;
    }
    const bool queued = (act == ps::BtAction::Pair) ? MediaLink::btPair() : MediaLink::btForget();
    if (!queued) {
        sendError(req, 503, "busy");
        return;
    }
    sendOk(req);
}

}  // namespace

void registerMediaSettingsRoutes(AsyncWebServer& server) {
    // Точні шляхи; жоден не є префіксом іншого. Реєструвати ДО registerPlayerRoutes() (див. шапку .h).
    server.on("/api/player/settings", HTTP_POST, handlePost, nullptr, web_api::jsonBodyCallback);
    server.on("/api/player/settings", HTTP_GET, handleGet);
    server.on("/api/player/bt", HTTP_POST, handleBt, nullptr, web_api::jsonBodyCallback);
}
