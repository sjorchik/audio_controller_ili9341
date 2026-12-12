#pragma once

// [P1] Автомат зв'язку з media-модулем + дзеркало стану + черга команд. ЧИСТИЙ код (без Arduino,
// без FreeRTOS): час подається параметром nowMs, ввід-вивід — через MediaLinkCore::Io. Саме тому
// його можна тестувати на ПК на симуляції часу. НЕ потокобезпечний: зовнішній код (core/media_link.*)
// обгортає виклики м'ютексом.
//
// Стани (розд. 3 контракту):
//   Handshake -- READY(proto_ver == 6) -------------> Online          [P8f-b: було 5; P8a: 4 -> 5]
//   Handshake -- READY(proto_ver != 6) -------------> Incompatible
//   Handshake/Online/Incompatible -- тиша 3000 мс --> Offline
//   Offline -- будь-який валідний кадр -------------> Handshake (одразу HELLO)
//   Online -- READY без нашого HELLO (модуль перезапустився) --> Handshake
//   Incompatible -- READY з proto_ver == 6 ---------> Handshake
// Старт: begin() -> Handshake, HELLO зараз і далі раз на kHelloRetryMs; якщо за kLinkTimeoutMs не прийшло
// жодного валідного кадру — Offline (далі лише HB раз на секунду, без HELLO).
//
// [P8a] Список файлів (контракт v6 з P8f-b; глибина папок у FLIST): подія LISTID і сторінки LIST / FLIST обробляє media_list::MediaListLoader (кеш у PSRAM,
// пам'ять дає MediaLink::begin через attachListMemory). Запити LIST / FLIST йдуть ПОЗА чергою команд: лише коли черга
// порожня й у TX-буфері є місце (команди користувача мають пріоритет), по одному в польоті. PLAYFILE — звичайна команда з черги.

#include <stddef.h>
#include <stdint.h>

#include "config/media_link_config.h"
#include "core/media_list.h"
#include "core/media_protocol.h"
#include "core/media_state.h"

class MediaLinkCore {
public:
    // Ввід-вивід. write — неблокуюче записати до len байтів, повернути скільки записано; space — скільки
    // байтів можна записати зараз без блокування; log — необов'язковий рядок для логу (без тегу й '\n').
    struct Io {
        size_t (*write)(void* ctx, const uint8_t* data, size_t len);
        size_t (*space)(void* ctx);
        void (*log)(void* ctx, const char* msg);
        void* ctx;
    };

    // Початкові значення, які S3 шле після Handshake (розд. 3): SHUF, REP, SCOPE, AUTOSTART, LVL bt/sd/usb.
    // Підключає P5 (значення зі Settings); у P1 провайдера немає -> нічого не шлеться.
    struct InitialValues {
        bool shuffle;
        uint8_t repeat;       // 0..2
        bool scopeFolder;
        bool autostart;
        int8_t lvlBtDb;       // -40..0
        int8_t lvlSdDb;
        int8_t lvlUsbDb;
        // [P5a] Біти «НЕ слати це значення» (null у налаштуваннях). 0 = слати всі сім (поведінка P1).
        uint8_t skip;
        enum Skip : uint8_t {
            kSkipShuf = 1u << 0,
            kSkipRep = 1u << 1,
            kSkipScope = 1u << 2,
            kSkipAutostart = 1u << 3,
            kSkipLvlBt = 1u << 4,
            kSkipLvlSd = 1u << 5,
            kSkipLvlUsb = 1u << 6,
        };
    };
    typedef bool (*InitialValuesFn)(InitialValues& out, void* ctx);  // false = немає що слати

    struct Stats {
        uint32_t rxFrames;
        uint32_t rxBadArgs;     // валідний кадр, але аргументи не за контрактом
        uint32_t rxUnknown;     // валідний кадр невідомої події (життя зараховано)
        uint32_t rxMalformed;   // валідний кадр без імені / з завеликою кількістю полів
        uint32_t txFrames;
        uint32_t txDrops;       // не вистачило місця в TX-буфері
        uint32_t helloSent;
        uint32_t linkLosses;    // Online/Incompatible -> Offline
        uint32_t restarts;      // READY без нашого HELLO (модуль перезапустився)
    };

    MediaLinkCore() : listLoader_(listCache_) { memset_(); }

    // Починає роботу: стан Handshake, перший HELLO одразу.
    void begin(const Io& io, uint32_t nowMs);

    // Подати прийняті байти (будь-якими шматками).
    void onBytes(const uint8_t* data, size_t len, uint32_t nowMs);

    // Таймери: HB, HELLO, тиша -> Offline, запасний GET, відправка черги, зведення помилок. Викликати
    // часто (раз на кілька мс).
    void tick(uint32_t nowMs);

    // Поставити команду в чергу. false — не Online (Offline / Handshake / Incompatible), некоректні
    // аргументи або черга повна.
    bool send(const media_proto::Command& c);

    // Для MEDIA_LINK_TEST: сирий кадр. Body — без '$', '*XX', LF (сума й обрамлення додаються);
    // Frame — рядок як є, LF додається. Обидва пишуть напряму, поза чергою й поза перевіркою стану.
    bool sendRawBody(const char* body);
    bool sendRawFrame(const char* frame);

    // Ручний перезапуск рукостискання (HELLO зараз; стан -> Handshake). Для MEDIA_LINK_TEST.
    void restartHandshake(uint32_t nowMs);

    void setInitialValuesProvider(InitialValuesFn fn, void* ctx) {
        initFn_ = fn;
        initCtx_ = ctx;
    }

    // Копія дзеркала (з актуальними лічильниками кадрів).
    void snapshot(MediaState& out) const;

    // --- [P8a] Список файлів ---
    // Блок пам'яті під кеш (media_list_cfg::kMaxCacheBytes, PSRAM). Викликати ДО begin(); без нього список вимкнено
    // (ready = false завжди). false — блок замалий.
    bool attachListMemory(void* mem, size_t bytes) { return listCache_.attach(mem, bytes); }
    const media_list::MediaListCache& listCache() const { return listCache_; }
    const media_list::MediaListLoader& listLoader() const { return listLoader_; }
    // Запуск файлу: index0 — 0-базний індекс у списку; id / hasId — версія списку від клієнта. Перевіряє (за порядком
    // контракту): лінк Online -> список готовий -> id -> діапазон -> не частіше 1 на kPlayFileMinGapMs; кладе
    // PLAYFILE,<index0 + 1>,<id кешу> у чергу команд.
    media_list::PlayFileResult playFile(uint16_t index0, uint16_t id, bool hasId, uint32_t nowMs);
    // 0-базний індекс поточного треку в списку або -1 (невідомо). SCOPE = 0: TRACK - 1; SCOPE = 1: за єдиним збігом
    // папки (ім'я + кількість) у кеші, інакше -1.
    int32_t currentListIndex() const;

    LinkState link() const { return st_.link; }
    const Stats& stats() const { return stats_; }
    const media_proto::ParserCounters& parserCounters() const { return parser_.counters(); }
    uint8_t queued() const { return qCount_; }

private:
    void memset_();
    void logf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    bool txFrame(const char* frame, size_t len);
    bool txCommand(const media_proto::Command& c);
    bool push(const media_proto::Command& c);
    void flushQueue();

    void handleFrame(const media_proto::Frame& f, uint32_t now);
    void dispatch(const media_proto::Event& e, uint32_t now);
    void onReady(const media_proto::Event& e, uint32_t now);
    void apply(const media_proto::Event& e, uint32_t now);

    void setLink(LinkState s, const char* why);
    void enterHandshake(uint32_t now, const char* why);
    void enterOnline(uint32_t now);
    void goOffline(uint32_t now);
    void sendHello(uint32_t now);
    void sendHelloIfStale(uint32_t now);
    void resetModuleFields();
    void clearTrackInfo();
    void handleListFrame(const media_proto::Frame& f, uint32_t now);  // [P8a]
    void serviceList(uint32_t now);                                    // [P8a]
    void logListNote();                                                // [P8a]

    Io io_;
    media_proto::FrameParser parser_;
    // Робочі буфери розбору — члени (ядро лежить у PSRAM), а не локальні змінні: так стек задачі коротший на ≈ 1 КБ.
    media_proto::Frame rxFrame_;
    media_proto::Message msg_;
    media_proto::Event evt_;
    MediaState st_;
    Stats stats_;

    media_proto::Command q_[media_link_cfg::kCmdQueueLen];
    uint8_t qHead_;
    uint8_t qCount_;

    bool begun_;
    bool hbSent_;
    bool helloEver_;
    bool rxEver_;
    bool stateSeen_;
    uint8_t pendingReplies_;
    uint8_t getAttempts_;
    uint16_t hbSeq_;
    uint32_t lastHbMs_;
    uint32_t lastHelloMs_;
    uint32_t lastRxMs_;
    uint32_t hsEnterMs_;
    uint32_t onlineEnterMs_;
    uint32_t lastGetMs_;
    uint32_t lastBadLogMs_;
    uint32_t badLogged_;
    uint32_t dbgFrames_;

    InitialValuesFn initFn_;
    void* initCtx_;

    // [P8a] Порядок оголошення важливий: listLoader_ тримає посилання на listCache_.
    media_list::MediaListCache listCache_;
    media_list::MediaListLoader listLoader_;
    uint32_t lastPlayFileMs_;
    bool playFileEver_;
};


