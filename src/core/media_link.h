#pragma once

// [P1] Лінк S3 <-> media-модуль (ESP32-WROOM) по UART1 за контрактом docs/UART_CONTRACT.md (proto_ver 5, P8a; було 4).
// Транспорт, автомат зв'язку (Offline / Handshake / Online / Incompatible), дзеркало стану, команди й
// консольна діагностика. Без UI, без впливу на звук, на AppState / Settings / веб (їх підключають P2–P5).
//
// Одна FreeRTOS-задача `media_link` (ядро 0). Усі методи неблокуючі (м'ютекс на мікросекунди; якщо не
// вдалося взяти за kLockTimeoutMs — false) і безпечні з будь-якої задачі, зокрема з обробників
// async_tcp й задачі дисплея. MEDIA_LINK = 0 (config/features.h): UART1 не чіпається, задачі немає,
// усі методи — заглушки (повертають false; getState віддає Offline).

#include <stdint.h>

#include "config/features.h"
#include "core/media_link_core.h"
#include "core/media_list.h"
#include "core/media_protocol.h"
#include "core/media_state.h"

class MediaLink {
public:
    // Піднімає UART1 (піни pins::kUart1Tx / kUart1Rx), м'ютекс і задачу. Повторний виклик безпечний.
    // false — не вдалося (лог [MEDIA]); при MEDIA_LINK = 0 повертає true без дій.
    static bool begin();

    // Копія дзеркала стану. false — лінк вимкнено / не запущено / м'ютекс зайнятий (out не змінюється).
    static bool getState(MediaState& out);

    // Лише стан зв'язку (дешевше за getState). Offline, якщо лінк не запущено.
    static LinkState linkState();

    // --- Команди (розд. 4 контракту). true — прийнято в чергу відправки; false — не Online
    // (Offline / Handshake / Incompatible), некоректний аргумент, черга повна або м'ютекс зайнятий. ---
    static bool selectSource(media_proto::Source src);  // SRC,<bt|sd|usb|off>
    static bool play();
    static bool pause();
    static bool togglePlayPause();
    static bool stop();
    static bool next();
    static bool prev();
    static bool nextFolder();                           // FNEXT
    static bool prevFolder();                           // FPREV
    static bool setShuffle(bool on);                    // SHUF
    static bool setRepeat(uint8_t mode);                // REP: 0 = вимк, 1 = трек, 2 = усе
    static bool setScopeFolder(bool folderOnly);        // SCOPE
    static bool setAutostart(bool on);                  // AUTOSTART
    static bool setLevelDb(media_proto::LvlSlot slot, int db);  // LVL: -40..0
    static bool btPair();                               // BTPAIR (лише при src=bt)
    static bool btForget();                             // BTFORGET
    static bool requestFullState();                     // GET

    // Хук «відправити початкові значення» (P5). Викликається щоразу, коли зв'язок стає Online; повертає
    // значення, які S3 шле в порядку контракту: SHUF, REP, SCOPE, AUTOSTART, LVL bt / sd / usb. Дозволено
    // викликати до begin(). nullptr або false з функції = нічого не слати (так у P1).
    // УВАГА: функція викликається з задачі media_link ПІД м'ютексом лінка — коротко, без блокувань і
    // без викликів MediaLink.
    static void setInitialValuesProvider(MediaLinkCore::InitialValuesFn fn, void* ctx);

    // Перезапуск рукостискання (HELLO зараз). Для діагностики / MEDIA_LINK_TEST.
    static bool restartHandshake();

    // --- [P8a] Список файлів (кеш у PSRAM; наповнює задача media_link за подією LISTID) ---
    typedef void (*ListReadFn)(const media_list::MediaListCache& cache, void* ctx);
    // Викликає fn під м'ютексом лінка (≤ ~0,3 мс: лише збірка JSON; без викликів MediaLink усередині). false — м'ютекс
    // зайнятий довше kReadLockMs. Лінк вимкнено / не запущено — fn отримує порожній кеш (ready = false), результат true.
    static bool listRead(ListReadFn fn, void* ctx);
    // PLAYFILE за 0-базним індексом (див. MediaLinkCore::playFile).
    static media_list::PlayFileResult playFile(uint16_t index, uint16_t id, bool hasId);
    // 0-базний індекс поточного треку у списку або -1 (невідомо / м'ютекс зайнятий).
    static int32_t currentListIndex();
    // Лічильники автомата списку (діагностика). false — лінк не запущено / м'ютекс зайнятий.
    static bool listStats(media_list::Stats& out, media_list::MediaListLoader::State& state);
};

