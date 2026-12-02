#pragma once

// [P1] Дзеркало стану media-модуля (ESP32-WROOM) на стороні S3. POD без залежностей від Arduino.
// Копіюється неблокуючим MediaLink::getState(). Усі текстові поля — UTF-8, завжди з '\0', без
// керувальних символів (безпечні для textContent / екрана), довші значення обрізані по межі символу.
// Поля, що походять від модуля, скидаються при втраті зв'язку й при перезапуску модуля.

#include <stdint.h>

#include "config/media_link_config.h"
#include "core/media_protocol.h"

enum class LinkState : uint8_t {
    Offline,       // немає живих кадрів (модуль вимкнений / не підключений)
    Handshake,     // кадри є (або йде старт), шлемо HELLO, чекаємо READY
    Online,        // READY з підтримуваною proto_ver отримано; команди дозволені
    Incompatible,  // READY.proto_ver != kProtoVer; команди не шлються
};

const char* linkStateName(LinkState s);

struct MediaState {
    // --- Зв'язок ---
    LinkState link;
    uint32_t rev;          // збільшується при будь-якій зміні дзеркала (для UI: «перемалювати»)
    uint32_t lastRxMs;     // millis() останнього валідного кадру (0 — не було)
    uint32_t rxFrames;     // валідні кадри (всього з початку роботи)
    uint32_t badFrames;    // відкинуті кадри (погана сума / завеликий / обірваний)
    uint16_t protoVer;     // з READY (0 — невідома)
    char fwVersion[media_link_cfg::kFwTextMax];

    // --- Відтворення (STATE) ---
    media_proto::Source source;
    media_proto::PlayState play;
    bool shuffle;
    uint8_t repeat;        // 0 = вимк, 1 = трек, 2 = усе

    // --- Носії й Bluetooth (MEDIA, BT) ---
    bool mediaKnown;       // MEDIA хоча б раз приходила
    bool sdMounted;
    bool usbPresent;
    media_proto::BtStatus bt;
    char btName[media_link_cfg::kBtNameMax];

    // --- Налаштування модуля (SCOPE, AUTOSTART) ---
    bool scopeKnown;
    bool scopeFolder;      // 1 = навігація лише в межах папки
    bool autostartKnown;
    bool autostart;

    // --- Трек (TRACK, FOLDER, META, TIME); осмислені для sd / usb, META — і для bt ---
    uint16_t trackNo;      // з 1; 0 = невідомо
    uint16_t trackTotal;
    char folderName[media_link_cfg::kFolderMax];
    uint16_t folderTracks;
    char artist[media_link_cfg::kArtistMax];
    char title[media_link_cfg::kTitleMax];
    char album[media_link_cfg::kAlbumMax];
    uint32_t posSec;
    uint32_t durSec;       // 0 = невідома
    uint32_t timeRxMs;     // millis() отримання останнього TIME (для екстраполяції позиції в UI)

    // --- Помилки модуля (ERR,<код>[,<деталь>]) ---
    uint32_t errCount;
    uint32_t lastErrMs;    // millis() останньої ERR (0 — не було)
    char lastErrCode[media_link_cfg::kErrCodeMax];
    char lastErrDetail[media_link_cfg::kErrDetailMax];
};
