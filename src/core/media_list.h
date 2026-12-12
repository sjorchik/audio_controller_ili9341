#pragma once

// [P8a] Клієнт списку файлів media-модуля (UART-контракт v6, розд. 4–6; глибина папок — P8f-b): кеш списку в PSRAM + автомат завантаження.
// ЧИСТИЙ код (без Arduino / FreeRTOS): час подається параметром, пам'ять кешу — ззовні (MediaListCache::attach), тож
// усе тестується на ПК (test/media_list_native). НЕ потокобезпечний: зовнішній код (core/media_link.*) викликає його
// лише під м'ютексом лінка (так само, як MediaLinkCore).
//
// Потік (розд. 6 «Потік списку»): модуль шле список ЛИШЕ на запит, по одному кадру (≤ 255 Б); S3 тримає не більше ОДНОГО
// запиту LIST / FLIST у польоті, таймаут 500 мс, до 2 повторів. Запити ідемпотентні. Сторінка з id ≠ чинного недійсна.
//
//   LISTID,<id≠0>,<треків>,<папок>,<обрізано> --> Wait (kStartDelayMs) --> Tracks (LIST,<перший>,<кількість> ...)
//        --> Folders (FLIST ...) --> Ready.   LISTID,0 / зміна src / скан / втрата лінку --> Idle (кеш порожній).
//   Вичерпано повтори --> Failed --> (kFailRestartMs) повний перезапуск збору, до kMaxRestarts разів для одного id.
//
// Індекси в кеші 0-базні (трек 0 = «трек 1» контракту); у кадрах UART — 1-базні (як TRACK).

#include <stddef.h>
#include <stdint.h>

#include "config/media_list_config.h"

namespace media_list {

// ---------------------------------------------------------------------------------------------
// Кеш: імена треків, папки (діапазони), прапорці. Живе в одному блоці пам'яті (ps_malloc), який дає викликач.
// ---------------------------------------------------------------------------------------------
struct FolderRec {
    uint16_t first;    // перший трек папки (0-базний)
    uint16_t count;    // кількість власних треків
    uint16_t nameOff;  // зсув імені в пулі
};

class MediaListCache {
public:
    static constexpr uint16_t kNoFolder = 0xFFFF;

    MediaListCache();

    // Розкладає блок: таблиця зсувів імен треків, записи папок, пул імен. false — блок замалий. Повторний виклик
    // замінює блок (вміст губиться).
    bool attach(void* mem, size_t bytes);
    bool attached() const { return pool_ != nullptr; }
    size_t poolBytes() const { return poolCap_; }
    size_t poolUsed() const { return poolUsed_; }

    // id = 0, порожньо, ready = false. Пам'ять не обнуляється.
    void clear();
    // Починає новий збір для id (id ≠ 0): лічильники 0, ready = false; поля модуля запам'ятовуються.
    void begin(uint16_t id, uint16_t moduleTracks, uint16_t moduleFolders, bool moduleTruncated);
    // Стирає завантажене (імена, папки), лишає id й поля модуля; ready = false.
    void dropData();
    // Додає ім'я треку (сире, UTF-8; санітизується й обрізається до kTrackNameMax по межі символу). false — немає місця
    // (таблиця або пул): тоді кеш не змінюється.
    bool addTrack(const char* raw, size_t rawLen);
    // Додає запис папки: first / count — 0-базний перший трек і кількість (count = 0 — корінь без файлів або проміжна папка);
    // depth — глибина 0..kMaxFolderDepth (більші затискаються); ім'я до kFolderNameMax. false — немає місця.
    bool addFolder(uint16_t first, uint16_t count, uint8_t depth, const char* raw, size_t rawLen);
    // Збір завершено. localOverflow = пам'ять кешу не вмістила все, що віддав модуль.
    void finish(bool localOverflow);

    uint16_t id() const { return id_; }
    bool ready() const { return ready_; }
    // true, якщо модуль обрізав список (LISTID.обрізано) АБО кеш не вмістив усього.
    bool truncated() const { return moduleTrunc_ || localOverflow_; }
    bool moduleTruncated() const { return moduleTrunc_; }
    bool localOverflow() const { return localOverflow_; }
    uint16_t moduleTracks() const { return moduleTracks_; }
    uint16_t moduleFolders() const { return moduleFolders_; }
    uint16_t trackCount() const { return nTracks_; }
    uint16_t folderCount() const { return nFolders_; }

    // Ім'я треку (NUL-термінований рядок у пулі) або "" для індексу поза межами.
    const char* trackName(uint16_t idx) const;
    // Папка за номером запису k (0-базним). false — поза межами.
    bool folder(uint16_t k, uint16_t& first, uint16_t& count, const char*& name) const;
    // [P8f-b] Глибина запису k (0 = корінь); 0 для k поза межами.
    uint8_t folderDepth(uint16_t k) const;
    // Номер запису папки, що містить трек idx, або kNoFolder (записи з count = 0 ніколи не повертаються).
    uint16_t folderOfTrack(uint16_t idx) const;

private:
    uint16_t* trackOff_;
    FolderRec* folders_;
    uint8_t* depths_;  // [P8f-b] глибина запису папки, паралельно folders_
    char* pool_;
    size_t poolCap_;
    size_t poolUsed_;
    uint16_t id_;
    uint16_t moduleTracks_;
    uint16_t moduleFolders_;
    uint16_t nTracks_;
    uint16_t nFolders_;
    bool moduleTrunc_;
    bool localOverflow_;
    bool ready_;
};

// ---------------------------------------------------------------------------------------------
// Автомат завантаження
// ---------------------------------------------------------------------------------------------
struct Request {
    bool folders;    // false = LIST, true = FLIST
    uint16_t first;  // 1-базний (як у кадрі UART)
    uint16_t count;  // 1..kMaxCount
};

struct Stats {
    uint32_t loads;       // збір розпочато (новий LISTID)
    uint32_t ready;       // збір завершено успішно
    uint32_t pagesOk;     // прийнято сторінок (LIST + FLIST)
    uint32_t pagesDup;    // дублікати / запізнілі сторінки (ігноруються)
    uint32_t pagesBad;    // сторінка не за контрактом (відкинута)
    uint32_t pagesStale;  // сторінка з чужим id (відкинута, запитано пересинхронізацію)
    uint32_t timeouts;    // спливло 500 мс без відповіді
    uint32_t retries;     // повторно відправлено запитів
    uint32_t failures;    // вичерпано повтори / неузгоджені дані
    uint32_t restarts;    // автоматичних перезапусків збору
    uint32_t resyncs;     // відправлено GET для пересинхронізації id
    uint32_t moduleErrors;// ERR від модуля, що стосується списку
    uint32_t lastLoadMs;  // тривалість останнього успішного збору (від LISTID до Ready), мс
};

// Що сталося важливого (для логу ядра): читається й скидається takeNote().
enum class Note : uint8_t { None, Started, Ready, Failed, GaveUp, Cleared, Overflow };

enum class PlayFileResult : uint8_t { Ok, NotOnline, NotReady, Stale, OutOfRange, TooFast, QueueFull };

class MediaListLoader {
public:
    enum class State : uint8_t { Idle, Wait, Tracks, Folders, Ready, Failed };

    explicit MediaListLoader(MediaListCache& cache);

    // Скидає автомат і кеш (Idle). Лічильники не чіпає.
    void reset();
    void resetStats();
    // Список перестав бути чинним (зміна src, початок скану): як reset(), плюс нотатка для логу, якщо щось було.
    void invalidate();

    // Події модуля. now — millis().
    void onListId(uint16_t id, uint16_t tracks, uint16_t folders, bool truncated, uint32_t now);
    // body — BODY кадру (без '$', '*XX', LF), що починається з "LIST," або "FLIST,".
    void onListFrame(const char* body, size_t len, uint32_t now);
    void onFolderFrame(const char* body, size_t len, uint32_t now);
    // ERR,<код>,<деталь> від модуля.
    void onModuleError(const char* code, const char* detail, uint32_t now);

    // Викликати часто. true — треба відправити запит out і після успішного запису викликати requestSent(now).
    // txFree = канал вільний (черга команд порожня й у TX-буфері є місце): списковий трафік має нижчий пріоритет.
    bool tick(uint32_t now, bool txFree, Request& out);
    void requestSent(uint32_t now);

    // true — треба відправити GET (повний стан), щоб дізнатись актуальний LISTID; не частіше kResyncMinGapMs.
    bool takeResync(uint32_t now);
    void requestResync() { resyncWanted_ = true; }

    Note takeNote() {
        const Note n = note_;
        note_ = Note::None;
        return n;
    }

    State state() const { return state_; }
    bool awaiting() const { return awaiting_; }
    uint16_t currentId() const { return id_; }
    const Stats& stats() const { return stats_; }
    const MediaListCache& cache() const { return cache_; }

private:
    void beginLoad(uint32_t startAt);
    bool nextRequest(uint32_t now, bool txFree, Request& out);
    void endTracks(uint32_t now);
    void finishLoad(uint32_t now);
    void failLoad(uint32_t now);
    void pageDone(uint32_t now);

    MediaListCache& cache_;
    State state_;
    Note note_;
    Stats stats_;

    uint16_t id_;
    uint16_t moduleTracks_;
    uint16_t moduleFolders_;
    bool moduleTrunc_;
    uint16_t trackTarget_;   // скільки треків реально збираємо: min(moduleTracks_, kMaxTracks)
    uint16_t nextTrack_;     // 1-базний наступний трек для запиту
    uint16_t nextFolder_;    // 1-базний наступна папка для запиту
    uint32_t expectTrack_;   // перший трек, з якого має починатись наступна папка (контракт: діапазони суцільні)
    uint8_t prevDepth_;      // [P8f-b] глибина останнього прийнятого запису FLIST (для перевірки структури дерева)
    bool localOverflow_;

    Request req_;
    bool awaiting_;
    uint8_t attempt_;        // скільки разів відправлено поточний запит (1..1 + kMaxRetries)
    uint8_t timeoutMarked_;
    uint32_t sentAt_;
    uint32_t startAt_;
    uint32_t notBefore_;
    uint32_t loadStartMs_;
    uint32_t restartAt_;
    bool restartPending_;
    uint8_t restarts_;

    bool resyncWanted_;
    bool resyncEver_;
    uint32_t lastResyncMs_;

    char rawName_[media_list_cfg::kRawNameBytes];  // робочий буфер декодування (не на стеку задачі лінка)
};

}  // namespace media_list

