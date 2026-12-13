#pragma once

// [P2] Дзеркало стану Player (media-модуль) в AppState. POD без Arduino — тестується на ПК.
// Заповнює AppController (core/player_bridge) з MediaLink::getState(). Читають екран (P3) і веб (P4).
// Нулі = «немає даних»: link = Offline, source = Off, play = Idle. Текстові поля — UTF-8, з '\0', хвіст
// обнулено (однакові дані дають однакові байти для memcmp), обрізані по межі символу.
// Заповнено лише коли активний вхід = Player; на інших входах осмислене лише `link`.

#include <stdint.h>

#include "config/player_config.h"
#include "core/media_state.h"

struct PlayerInfo {
    LinkState link;                 // Offline / Handshake / Online / Incompatible
    media_proto::Source source;     // Off (none) / Bt / Sd / Usb
    media_proto::PlayState play;    // Idle / Scan / Play / Pause / Stop
    bool shuffle;
    uint8_t repeat;                 // 0 = вимк, 1 = трек, 2 = усе
    bool scopeKnown;                // [P4c-a] SCOPE модуля відомий (прийшов подією / у повному стані)
    bool scopeFolder;               // true = навігація лише в межах папки, false = весь носій (значущий при scopeKnown)
    bool sdMounted;
    bool usbPresent;
    media_proto::BtStatus bt;       // Disconnected / Connected / Pairing
    uint16_t trackNo;               // з 1; 0 = невідомо (sd / usb)
    uint16_t trackTotal;
    uint32_t posSec;                // позиція на момент timeRxMs (екстраполяція — на боці UI)
    uint32_t durSec;                // 0 = невідома
    uint32_t timeRxMs;              // millis() отримання останнього TIME
    uint32_t errCount;              // лічильник ERR модуля (зміна = нова помилка)
    char errCode[pstate_cfg::kErrCodeMax];  // код останньої ERR ("" — не було)
    char artist[pstate_cfg::kArtistMax];
    char title[pstate_cfg::kTitleMax];
    char album[pstate_cfg::kAlbumMax];
    char btName[pstate_cfg::kBtNameMax];    // лише при bt == Connected
    char fwVersion[pstate_cfg::kFwMax];
};
