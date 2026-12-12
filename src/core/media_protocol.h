#pragma once

// [P1] Протокол S3 <-> media-модуль (WROOM), proto_ver = 6 [P8f-b; було 5 у P8a, 4 у P1]: розбір кадрів, розбір подій, серіалізація команд.
// [P8a] ДОДАНО: подія LISTID (EventType::ListId), команди LIST / FLIST / PLAYFILE (CmdType::List / FList / PlayFile).
// Самі кадри LIST / FLIST (сторінки списку) тут НЕ розбираються: вони містять до 3 + 32·3 полів, а Message тримає лише
// kMaxArgs = 8; їх потоково розбирає core/media_list.* просто з Frame::body.
// ЧИСТИЙ модуль: без Arduino / FreeRTOS, лише стандартна бібліотека — тестується на ПК (g++ -std=c++17).
// Джерело істини — docs/UART_CONTRACT.md (репозиторій media_esp32); «розд. N» = розділ контракту.
//
// Кадр: $<BODY>*<XX>\n, XX = XOR байтів BODY (2 великі hex-цифри), CR ігнорується, максимум 255 байтів
// на кадр разом зі службовими. Символ '$' усередині розбору перезапускає розбір (розд. 2).

#include <stddef.h>
#include <stdint.h>

#include "config/media_link_config.h"

namespace media_proto {

// ---------------------------------------------------------------------------------------------
// Перелічення (розд. 5, 6)
// ---------------------------------------------------------------------------------------------
enum class Source : uint8_t { Off = 0, Bt, Sd, Usb };
enum class PlayState : uint8_t { Idle = 0, Scan, Play, Pause, Stop };
enum class BtStatus : uint8_t { Disconnected = 0, Connected, Pairing };
enum class LvlSlot : uint8_t { Bt = 0, Sd, Usb };

const char* sourceName(Source s);      // "off" | "bt" | "sd" | "usb"
const char* playStateName(PlayState s);
const char* btStatusName(BtStatus s);
const char* lvlSlotName(LvlSlot s);

bool sourceFromName(const char* s, Source& out);
bool lvlSlotFromName(const char* s, LvlSlot& out);

// XOR усіх байтів (контрольна сума кадру).
uint8_t xorChecksum(const char* data, size_t len);

// ---------------------------------------------------------------------------------------------
// Приймач кадрів: байти -> валідні кадри
// ---------------------------------------------------------------------------------------------
struct Frame {
    char body[media_link_cfg::kMaxBodyBytes + 1];  // BODY без '$', '*XX', LF; завжди з '\0'
    uint16_t len;                                  // довжина BODY
};

struct ParserCounters {
    uint32_t frames;       // валідні кадри
    uint32_t badChecksum;  // кадр цілий, але сума не збіглась
    uint32_t overflow;     // кадр довший за 255 байтів
    uint32_t malformed;    // обірваний кадр / погана hex-цифра / LF посеред тіла / відсутній LF
    uint32_t resync;       // '$' посеред розбору (перезапуск)
    uint32_t noise;        // байти поза кадром (крім CR / LF)
};

class FrameParser {
public:
    FrameParser() { reset(); }
    void reset();

    // Подає один байт. true — завершено валідний кадр (out заповнено). Стійкий до сміття:
    // поганий кадр мовчки відкидається (лише лічильники), розбір продовжується.
    bool feed(uint8_t b, Frame& out);

    const ParserCounters& counters() const { return c_; }

private:
    enum class St : uint8_t { Idle, Body, Cs1, Cs2, Lf, Discard };
    St st_;
    char body_[media_link_cfg::kMaxBodyBytes + 1];
    uint16_t len_;
    uint8_t xor_;
    uint8_t hi_;
    bool csOk_;
    ParserCounters c_;
};

// ---------------------------------------------------------------------------------------------
// Розбір BODY на ім'я й поля (з декодуванням %XX)
// ---------------------------------------------------------------------------------------------
struct Message {
    char name[media_link_cfg::kMaxNameBytes + 1];
    bool nameTooLong;  // ім'я довше за kMaxNameBytes -> завжди невідома команда / подія
    uint8_t argc;
    uint16_t off[media_link_cfg::kMaxArgs];
    uint16_t len[media_link_cfg::kMaxArgs];  // довжина поля в байтах (поле може містити %00 -> '\0' всередині)
    char data[media_link_cfg::kMaxBodyBytes + media_link_cfg::kMaxArgs + 1];  // декодовані поля, кожне з '\0'

    const char* arg(uint8_t i) const { return data + off[i]; }
};

// false — порожнє ім'я або забагато полів. Некоректне «%» (не hex) лишається як є.
bool splitFrame(const Frame& f, Message& out);

// ---------------------------------------------------------------------------------------------
// Типізовані події WROOM -> S3 (розд. 5)
// ---------------------------------------------------------------------------------------------
enum class EventType : uint8_t { Unknown, Hb, Ready, State, Media, Bt, Meta, Scope, Autostart, Track, Folder, Time, Err, ListId };
enum class ParseStatus : uint8_t { Ok, BadArgs, Unknown };

struct Event {
    EventType type;
    // HB
    uint16_t hbSeq;
    // READY
    uint16_t proto;
    // STATE
    Source src;
    PlayState play;
    bool shuffle;
    uint8_t repeat;
    // MEDIA
    bool sd;
    bool usb;
    // BT
    BtStatus bt;
    // SCOPE / AUTOSTART
    bool flag;
    // TRACK / FOLDER
    uint16_t track;
    uint16_t total;   // TRACK: усього; FOLDER: треків у папці
    // TIME
    uint32_t posSec;
    uint32_t durSec;
    // [P8a] LISTID,<id>,<треків>,<папок>,<обрізано> (id = 0: списку немає, решта поля 0)
    uint16_t listId;
    uint16_t listTracks;
    uint16_t listFolders;
    bool listTrunc;
    // Тексти (UTF-8, санітизовані й обрізані по межі символу):
    //   READY: s0 = fw;  BT: s0 = ім'я пристрою;  META: s0 = виконавець, s1 = назва, s2 = альбом;
    //   FOLDER: s0 = назва папки;  ERR: s0 = код, s1 = деталь
    char s0[media_link_cfg::kEventTextMax];
    char s1[media_link_cfg::kEventTextMax];
    char s2[media_link_cfg::kEventTextMax];
};

// Unknown — невідома подія (type = Unknown); BadArgs — відома, але аргументи некоректні
// (не те число полів, не число, поза діапазоном, невідоме значення).
ParseStatus parseEvent(const Message& m, Event& out);

// Сувора десяткова: лише цифри, непорожньо, без знака / пробілів / префікса, значення <= maxVal.
bool parseUnsigned(const char* s, uint32_t maxVal, uint32_t& out);

// Копіює UTF-8 у dst (cap байтів разом з '\0'): керувальні символи (< 0x20, 0x7F) -> пробіл,
// некоректні послідовності -> '?', обрізання лише по межі символу. Повертає довжину запису.
size_t copyUtf8Sanitized(char* dst, size_t cap, const char* src, size_t srcLen);

// ---------------------------------------------------------------------------------------------
// Команди S3 -> WROOM (розд. 4) і кодування кадрів
// ---------------------------------------------------------------------------------------------
enum class CmdType : uint8_t {
    Hello, Hb, Get,
    Src, Play, Pause, Toggle, Stop,
    Next, Prev, FNext, FPrev,
    Shuf, Rep, Scope, Autostart,
    Lvl, BtPair, BtForget,
    List, FList, PlayFile,  // [P8a] ДОДАНО лише в кінець
};

struct Command {
    CmdType type;
    int32_t a;  // Hello: proto; Hb: seq; Src: Source; Shuf/Scope/Autostart: 0|1; Rep: 0..2; Lvl: дБ;
                // List/FList: перший (з 1); PlayFile: номер треку n (глобальний, з 1)
    int32_t b;  // Lvl: LvlSlot; List/FList: кількість 1..32; PlayFile: id списку 0..65535 або -1 = без id
};

// Зручні конструктори.
Command cmd(CmdType t);
Command cmdArg(CmdType t, int a);
Command cmdSrc(Source s);
Command cmdLvl(LvlSlot slot, int db);
Command cmdList(uint16_t first, uint16_t count);    // [P8a] LIST,<перший>,<кількість>
Command cmdFList(uint16_t first, uint16_t count);   // [P8a] FLIST,<перший>,<кількість>
Command cmdPlayFile(uint16_t n, int listId);        // [P8a] PLAYFILE,<n>[,<id>]; listId < 0 = без id

// Аргументи у межах контракту (Src: Off..Usb, Shuf/Scope/Autostart: 0|1, Rep: 0..2, Lvl: -40..0, слот 0..2;
// [P8a] List/FList: перший 1..65535, кількість 1..32; PlayFile: n 1..65535, id -1 або 0..65535).
bool validateCommand(const Command& c);

// Складає кадр "$BODY*XX\n" з готового BODY. Повертає довжину (з LF, без '\0'; '\0' дописується, якщо
// є місце) або 0, якщо кадр не вміщається в cap або перевищує kMaxFrameBytes.
size_t encodeFrame(const char* body, size_t bodyLen, char* out, size_t cap);

// Команда -> кадр. 0 — некоректні аргументи або не вмістилось.
size_t encodeCommand(const Command& c, char* out, size_t cap);

}  // namespace media_proto


