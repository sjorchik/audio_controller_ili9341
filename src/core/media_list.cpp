// core/media_list.cpp [P8a]: кеш списку файлів media-модуля й автомат завантаження (див. core/media_list.h).
// Чистий код без Arduino. Сторінки LIST / FLIST розбираються ПОТОКОВО просто з BODY кадру: у стеку лише кілька змінних,
// ім'я декодується в робочий буфер-член (ядро лінка лежить у PSRAM) — стек задачі media_link (3072 Б) не росте.

#include "core/media_list.h"

#include <string.h>

#include "core/media_protocol.h"

namespace media_list {

namespace cfg = media_list_cfg;

namespace {

inline bool reached(uint32_t now, uint32_t t) {
    return static_cast<int32_t>(now - t) >= 0;
}

int hexAny(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Курсор по полях BODY, розділених комами. Після останнього поля p = e + 1.
struct Cursor {
    const char* p;
    const char* e;
};

bool nextField(Cursor& c, const char*& f, size_t& n) {
    if (c.p > c.e) return false;
    f = c.p;
    const char* q = c.p;
    while (q < c.e && *q != ',') ++q;
    n = static_cast<size_t>(q - c.p);
    c.p = (q < c.e) ? q + 1 : c.e + 1;
    return true;
}

// Сувора десяткова без знака: лише цифри, непорожньо, значення <= maxVal (розд. 2: «+», пробіли, 0x не допускаються).
bool parseNum(const char* f, size_t n, uint32_t maxVal, uint32_t& out) {
    if (n == 0) return false;
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) {
        if (f[i] < '0' || f[i] > '9') return false;
        v = v * 10 + static_cast<uint64_t>(f[i] - '0');
        if (v > maxVal) return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
}

// Відсоткове декодування (%XX -> байт) в out (cap байт разом з '\0'). Зайве відкидається. Повертає довжину запису.
size_t decodeField(const char* f, size_t n, char* out, size_t cap) {
    size_t w = 0;
    size_t i = 0;
    while (i < n) {
        char c = f[i];
        size_t adv = 1;
        if (c == '%' && i + 2 < n) {
            const int h = hexAny(f[i + 1]);
            const int l = hexAny(f[i + 2]);
            if (h >= 0 && l >= 0) {
                c = static_cast<char>((h << 4) | l);
                adv = 3;
            }
        }
        if (w + 1 < cap) out[w++] = c;
        i += adv;
    }
    out[w] = '\0';
    return w;
}

}  // namespace

// =============================================================================================
// MediaListCache
// =============================================================================================
MediaListCache::MediaListCache()
    : trackOff_(nullptr), folders_(nullptr), depths_(nullptr), pool_(nullptr), poolCap_(0), poolUsed_(0), id_(0), moduleTracks_(0),
      moduleFolders_(0), nTracks_(0), nFolders_(0), moduleTrunc_(false), localOverflow_(false), ready_(false) {}

bool MediaListCache::attach(void* mem, size_t bytes) {
    trackOff_ = nullptr;
    folders_ = nullptr;
    depths_ = nullptr;
    pool_ = nullptr;
    poolCap_ = 0;
    clear();
    if (mem == nullptr) return false;
    // Вирівнювання до 2 Б (uint16_t / FolderRec).
    uintptr_t a = reinterpret_cast<uintptr_t>(mem);
    const uintptr_t aligned = (a + 1u) & ~static_cast<uintptr_t>(1u);
    const size_t lost = static_cast<size_t>(aligned - a);
    if (bytes < lost) return false;
    bytes -= lost;
    const size_t tables = static_cast<size_t>(cfg::kMaxTracks) * sizeof(uint16_t) +
                          static_cast<size_t>(cfg::kMaxFolders) * (sizeof(FolderRec) + sizeof(uint8_t));  // [P8f-b] + глибини
    if (bytes < tables + 256) return false;
    uint8_t* base = reinterpret_cast<uint8_t*>(aligned);
    trackOff_ = reinterpret_cast<uint16_t*>(base);
    folders_ = reinterpret_cast<FolderRec*>(base + static_cast<size_t>(cfg::kMaxTracks) * sizeof(uint16_t));
    depths_ = base + static_cast<size_t>(cfg::kMaxTracks) * sizeof(uint16_t) + static_cast<size_t>(cfg::kMaxFolders) * sizeof(FolderRec);
    pool_ = reinterpret_cast<char*>(base + tables);
    poolCap_ = bytes - tables;
    if (poolCap_ > 65535) poolCap_ = 65535;  // зсуви імен — uint16_t
    return true;
}

void MediaListCache::clear() {
    id_ = 0;
    moduleTracks_ = 0;
    moduleFolders_ = 0;
    nTracks_ = 0;
    nFolders_ = 0;
    poolUsed_ = 0;
    moduleTrunc_ = false;
    localOverflow_ = false;
    ready_ = false;
}

void MediaListCache::begin(uint16_t id, uint16_t moduleTracks, uint16_t moduleFolders, bool moduleTruncated) {
    clear();
    id_ = id;
    moduleTracks_ = moduleTracks;
    moduleFolders_ = moduleFolders;
    moduleTrunc_ = moduleTruncated;
}

void MediaListCache::dropData() {
    nTracks_ = 0;
    nFolders_ = 0;
    poolUsed_ = 0;
    localOverflow_ = false;
    ready_ = false;
}

bool MediaListCache::addTrack(const char* raw, size_t rawLen) {
    if (pool_ == nullptr || nTracks_ >= cfg::kMaxTracks) return false;
    const size_t take = rawLen < cfg::kTrackNameMax ? rawLen : cfg::kTrackNameMax;
    if (poolUsed_ + take + 1 > poolCap_) return false;
    // Санітизація не збільшує довжину (керувальні -> пробіл, некоректні байти -> '?'), тож take + 1 вистачає.
    const size_t w = media_proto::copyUtf8Sanitized(pool_ + poolUsed_, take + 1, raw, rawLen);
    trackOff_[nTracks_] = static_cast<uint16_t>(poolUsed_);
    poolUsed_ += w + 1;
    ++nTracks_;
    return true;
}

bool MediaListCache::addFolder(uint16_t first, uint16_t count, uint8_t depth, const char* raw, size_t rawLen) {
    if (pool_ == nullptr || nFolders_ >= cfg::kMaxFolders) return false;
    const size_t take = rawLen < cfg::kFolderNameMax ? rawLen : cfg::kFolderNameMax;
    if (poolUsed_ + take + 1 > poolCap_) return false;
    const size_t w = media_proto::copyUtf8Sanitized(pool_ + poolUsed_, take + 1, raw, rawLen);
    FolderRec& r = folders_[nFolders_];
    r.first = first;
    r.count = count;
    r.nameOff = static_cast<uint16_t>(poolUsed_);
    depths_[nFolders_] = depth > cfg::kMaxFolderDepth ? cfg::kMaxFolderDepth : depth;
    poolUsed_ += w + 1;
    ++nFolders_;
    return true;
}

void MediaListCache::finish(bool localOverflow) {
    localOverflow_ = localOverflow;
    ready_ = true;
}

const char* MediaListCache::trackName(uint16_t idx) const {
    if (pool_ == nullptr || idx >= nTracks_) return "";
    return pool_ + trackOff_[idx];
}

bool MediaListCache::folder(uint16_t k, uint16_t& first, uint16_t& count, const char*& name) const {
    if (pool_ == nullptr || k >= nFolders_) return false;
    const FolderRec& r = folders_[k];
    first = r.first;
    count = r.count;
    name = pool_ + r.nameOff;
    return true;
}

uint8_t MediaListCache::folderDepth(uint16_t k) const {
    if (pool_ == nullptr || k >= nFolders_) return 0;
    return depths_[k];
}

uint16_t MediaListCache::folderOfTrack(uint16_t idx) const {
    if (pool_ == nullptr || nFolders_ == 0) return kNoFolder;
    // Папки відсортовані за first (діапазони суцільні й не перекриваються): шукаємо останню з first <= idx.
    // [P8f-b] Записи з count = 0 (корінь без файлів, проміжні) мають first наступного запису, тож серед рівних first ОСТАННІЙ
    // запис завжди має count > 0 (хвостових порожніх записів завантажувач не приймає) — пошук лишається вірним.
    uint32_t lo = 0;
    uint32_t hi = nFolders_;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        if (folders_[mid].first <= idx) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return kNoFolder;
    const FolderRec& r = folders_[lo - 1];
    if (static_cast<uint32_t>(idx) < static_cast<uint32_t>(r.first) + r.count) return static_cast<uint16_t>(lo - 1);
    return kNoFolder;
}

// =============================================================================================
// MediaListLoader
// =============================================================================================
MediaListLoader::MediaListLoader(MediaListCache& cache) : cache_(cache) {
    memset(&stats_, 0, sizeof(stats_));
    memset(&req_, 0, sizeof(req_));
    rawName_[0] = '\0';
    state_ = State::Idle;
    note_ = Note::None;
    reset();
}

void MediaListLoader::resetStats() {
    memset(&stats_, 0, sizeof(stats_));
}

void MediaListLoader::reset() {
    cache_.clear();
    state_ = State::Idle;
    id_ = 0;
    moduleTracks_ = 0;
    moduleFolders_ = 0;
    moduleTrunc_ = false;
    trackTarget_ = 0;
    nextTrack_ = 1;
    nextFolder_ = 1;
    expectTrack_ = 1;
    prevDepth_ = 0;
    localOverflow_ = false;
    memset(&req_, 0, sizeof(req_));
    awaiting_ = false;
    attempt_ = 0;
    timeoutMarked_ = 0;
    sentAt_ = 0;
    startAt_ = 0;
    notBefore_ = 0;
    loadStartMs_ = 0;
    restartAt_ = 0;
    restartPending_ = false;
    restarts_ = 0;
    resyncWanted_ = false;
    resyncEver_ = false;
    lastResyncMs_ = 0;
}

void MediaListLoader::invalidate() {
    if (state_ != State::Idle) note_ = Note::Cleared;
    reset();
}

void MediaListLoader::beginLoad(uint32_t startAt) {
    cache_.begin(id_, moduleTracks_, moduleFolders_, moduleTrunc_);
    trackTarget_ = moduleTracks_ < cfg::kMaxTracks ? moduleTracks_ : cfg::kMaxTracks;
    localOverflow_ = moduleTracks_ > cfg::kMaxTracks;
    nextTrack_ = 1;
    nextFolder_ = 1;
    expectTrack_ = 1;
    prevDepth_ = 0;
    awaiting_ = false;
    attempt_ = 0;
    timeoutMarked_ = 0;
    notBefore_ = startAt;  // не 0: порівняння через знакову різницю ламається після ≈ 24,8 діб роботи
    startAt_ = startAt;
    state_ = State::Wait;
}

void MediaListLoader::onListId(uint16_t id, uint16_t tracks, uint16_t folders, bool truncated, uint32_t now) {
    if (id == 0) {  // списку немає
        if (state_ != State::Idle) note_ = Note::Cleared;
        reset();
        return;
    }
    // Той самий id (наприклад, відповідь на наш GET): список не змінився — нічого не перезапускаємо.
    if (id == id_ && state_ != State::Idle) return;

    cache_.clear();
    ++stats_.loads;
    id_ = id;
    moduleTracks_ = tracks;
    moduleFolders_ = folders;
    moduleTrunc_ = truncated;
    restarts_ = 0;
    restartPending_ = false;
    loadStartMs_ = now;
    if (!cache_.attached()) {  // немає пам'яті для кешу: клієнт вимкнено
        state_ = State::Idle;
        id_ = 0;
        return;
    }
    note_ = Note::Started;
    beginLoad(now + cfg::kStartDelayMs);
    if (tracks == 0) finishLoad(now);  // захисно: id ≠ 0 і порожній список -> готово, порожньо
}

// ---------------------------------------------------------------------------------------------
// Запити
// ---------------------------------------------------------------------------------------------
bool MediaListLoader::nextRequest(uint32_t now, bool txFree, Request& out) {
    if (awaiting_) {
        if (static_cast<uint32_t>(now - sentAt_) < cfg::kReqTimeoutMs) return false;
        if (timeoutMarked_ != attempt_) {
            timeoutMarked_ = attempt_;
            ++stats_.timeouts;
        }
        if (attempt_ >= 1 + cfg::kMaxRetries) {  // розд. 6: таймаут 500 мс, до 2 повторів
            failLoad(now);
            return false;
        }
        if (!txFree) return false;
        out = req_;  // повтор того самого запиту (ідемпотентний)
        return true;
    }
    if (!txFree) return false;
    if (!reached(now, notBefore_)) return false;
    if (state_ == State::Tracks) {
        const uint32_t remaining = static_cast<uint32_t>(trackTarget_) - nextTrack_ + 1;
        req_.folders = false;
        req_.first = nextTrack_;
        req_.count = static_cast<uint16_t>(remaining < cfg::kMaxCount ? remaining : cfg::kMaxCount);
    } else {
        const uint32_t remaining = static_cast<uint32_t>(moduleFolders_) - nextFolder_ + 1;
        req_.folders = true;
        req_.first = nextFolder_;
        req_.count = static_cast<uint16_t>(remaining < cfg::kMaxCount ? remaining : cfg::kMaxCount);
    }
    attempt_ = 0;
    timeoutMarked_ = 0;
    out = req_;
    return true;
}

bool MediaListLoader::tick(uint32_t now, bool txFree, Request& out) {
    if (state_ == State::Wait) {
        if (!reached(now, startAt_)) return false;
        state_ = State::Tracks;
    }
    if (state_ == State::Tracks || state_ == State::Folders) return nextRequest(now, txFree, out);
    if (state_ == State::Failed) {
        if (restartPending_ && reached(now, restartAt_)) {
            restartPending_ = false;
            ++restarts_;
            ++stats_.restarts;
            loadStartMs_ = now;
            beginLoad(now);
        }
    }
    return false;
}

void MediaListLoader::requestSent(uint32_t now) {
    if (awaiting_) ++stats_.retries;
    awaiting_ = true;
    ++attempt_;
    sentAt_ = now;
}

bool MediaListLoader::takeResync(uint32_t now) {
    if (!resyncWanted_) return false;
    if (resyncEver_ && static_cast<uint32_t>(now - lastResyncMs_) < cfg::kResyncMinGapMs) return false;
    resyncWanted_ = false;
    resyncEver_ = true;
    lastResyncMs_ = now;
    ++stats_.resyncs;
    return true;
}

void MediaListLoader::onModuleError(const char* code, const char* detail, uint32_t now) {
    (void)now;
    if (code == nullptr || detail == nullptr) return;
    const bool listOp = (strcmp(detail, "LIST") == 0 || strcmp(detail, "FLIST") == 0);
    if (listOp) {
        ++stats_.moduleErrors;
        if (strcmp(code, "bad_state") == 0 || strcmp(code, "no_media") == 0) {
            // Модуль каже «списку зараз немає»: LISTID,0 уже надіслано (або надійде); чекаємо нового LISTID.
            if (state_ != State::Idle) note_ = Note::Cleared;
            reset();
        } else {
            // bad_arg та ін.: список змінився під нами — питаємо актуальний id.
            resyncWanted_ = true;
        }
    } else if (strcmp(detail, "PLAYFILE") == 0 && strcmp(code, "stale_list") == 0) {
        ++stats_.moduleErrors;
        resyncWanted_ = true;
    }
}

// ---------------------------------------------------------------------------------------------
// Завершення / збій
// ---------------------------------------------------------------------------------------------
void MediaListLoader::finishLoad(uint32_t now) {
    cache_.finish(localOverflow_);
    state_ = State::Ready;
    awaiting_ = false;
    attempt_ = 0;
    restartPending_ = false;
    ++stats_.ready;
    stats_.lastLoadMs = static_cast<uint32_t>(now - loadStartMs_);
    note_ = localOverflow_ ? Note::Overflow : Note::Ready;
}

void MediaListLoader::failLoad(uint32_t now) {
    ++stats_.failures;
    awaiting_ = false;
    attempt_ = 0;
    cache_.dropData();
    state_ = State::Failed;
    if (restarts_ < cfg::kMaxRestarts) {
        restartPending_ = true;
        restartAt_ = now + cfg::kFailRestartMs;
        note_ = Note::Failed;
    } else {
        restartPending_ = false;  // тиша до наступного LISTID з новим id
        note_ = Note::GaveUp;
    }
}

void MediaListLoader::pageDone(uint32_t now) {
    awaiting_ = false;
    attempt_ = 0;
    timeoutMarked_ = 0;
    notBefore_ = now + cfg::kPageGapMs;
    ++stats_.pagesOk;
}

void MediaListLoader::endTracks(uint32_t now) {
    if (moduleFolders_ == 0) {
        finishLoad(now);
        return;
    }
    state_ = State::Folders;
    nextFolder_ = 1;
    expectTrack_ = 1;
    prevDepth_ = 0;
    awaiting_ = false;
    attempt_ = 0;
}

// ---------------------------------------------------------------------------------------------
// Сторінки
// ---------------------------------------------------------------------------------------------
// LIST,<id>,<перший>,<n>,<ім'я1>,…,<ім'яn>
void MediaListLoader::onListFrame(const char* body, size_t len, uint32_t now) {
    Cursor c = {body, body + len};
    const char* f = nullptr;
    size_t n = 0;
    uint32_t id = 0;
    uint32_t first = 0;
    uint32_t cnt = 0;
    if (!nextField(c, f, n)) return;  // "LIST"
    if (!nextField(c, f, n) || !parseNum(f, n, 65535, id) || !nextField(c, f, n) || !parseNum(f, n, 65535, first) ||
        !nextField(c, f, n) || !parseNum(f, n, 65535, cnt)) {
        ++stats_.pagesBad;
        return;
    }
    if (state_ == State::Idle) {  // списку немає: сторінка нікому не потрібна
        ++stats_.pagesDup;
        return;
    }
    if (id != id_) {  // розд. 6: сторінка з чужим id недійсна -> відкинути й дізнатись актуальний id
        ++stats_.pagesStale;
        resyncWanted_ = true;
        return;
    }
    if (state_ != State::Tracks) {  // запізніла сторінка (збір уже не на цьому етапі)
        ++stats_.pagesDup;
        return;
    }
    if (first < nextTrack_) {  // дублікат (відповідь на повтор після таймауту)
        ++stats_.pagesDup;
        return;
    }
    const uint32_t remaining = static_cast<uint32_t>(trackTarget_) - nextTrack_ + 1;
    if (first != nextTrack_ || cnt < 1 || cnt > cfg::kMaxCount || cnt > remaining) {
        ++stats_.pagesBad;
        return;
    }
    // Перший прохід: рівно cnt імен, жодного зайвого поля (інакше кадр відкидається цілком, кеш не змінюється).
    {
        Cursor c2 = c;
        uint32_t fields = 0;
        while (nextField(c2, f, n)) ++fields;
        if (fields != cnt) {
            ++stats_.pagesBad;
            return;
        }
    }
    uint32_t added = 0;
    bool full = false;
    for (uint32_t k = 0; k < cnt; ++k) {
        nextField(c, f, n);
        const size_t w = decodeField(f, n, rawName_, sizeof(rawName_));
        if (!cache_.addTrack(rawName_, w)) {  // немає місця в кеші: далі не збираємо
            localOverflow_ = true;
            full = true;
            break;
        }
        ++added;
    }
    nextTrack_ = static_cast<uint16_t>(nextTrack_ + added);
    pageDone(now);
    // localOverflow_ може бути виставлено ще в beginLoad (список довший за kMaxTracks) — це не привід зупинятись.
    if (full || nextTrack_ > trackTarget_) endTracks(now);
}

// FLIST,<id>,<перший>,<n>,<глибина1>,<трек1>,<кількість1>,<ім'я1>,<глибина2>,…  (контракт v6, розд. 4)
void MediaListLoader::onFolderFrame(const char* body, size_t len, uint32_t now) {
    Cursor c = {body, body + len};
    const char* f = nullptr;
    size_t n = 0;
    uint32_t id = 0;
    uint32_t first = 0;
    uint32_t cnt = 0;
    if (!nextField(c, f, n)) return;  // "FLIST"
    if (!nextField(c, f, n) || !parseNum(f, n, 65535, id) || !nextField(c, f, n) || !parseNum(f, n, 65535, first) ||
        !nextField(c, f, n) || !parseNum(f, n, 65535, cnt)) {
        ++stats_.pagesBad;
        return;
    }
    if (state_ == State::Idle) {
        ++stats_.pagesDup;
        return;
    }
    if (id != id_) {
        ++stats_.pagesStale;
        resyncWanted_ = true;
        return;
    }
    if (state_ != State::Folders) {
        ++stats_.pagesDup;
        return;
    }
    if (first < nextFolder_) {
        ++stats_.pagesDup;
        return;
    }
    const uint32_t remaining = static_cast<uint32_t>(moduleFolders_) - nextFolder_ + 1;
    if (first != nextFolder_ || cnt < 1 || cnt > cfg::kMaxCount || cnt > remaining) {
        ++stats_.pagesBad;
        return;
    }
    // Перший прохід: рівно 4·cnt полів `глибина,трек,кількість,ім'я`; кожне число — за контрактом (глибина 0..kMaxFolderDepth;
    // «-1», «16», не число -> bad). Діапазони суцільні (трек запису = кінець попереднього). count = 0 допустимий (корінь без
    // файлів, проміжна папка), але тоді трек мусить указувати на існуючий наступний трек. Структура дерева (pre-order):
    // перший запис списку має глибину 0, кожен наступний — 1..(попередня + 1), тож батько (найближчий попередній із d − 1)
    // завжди існує. Будь-яка вада -> вся сторінка відкинута, кеш не змінюється.
    uint32_t expect = expectTrack_;
    uint32_t prevD = prevDepth_;
    {
        Cursor c2 = c;
        for (uint32_t k = 0; k < cnt; ++k) {
            uint32_t d = 0;
            uint32_t t = 0;
            uint32_t cc = 0;
            if (!nextField(c2, f, n) || !parseNum(f, n, cfg::kMaxFolderDepth, d)) {
                ++stats_.pagesBad;
                return;
            }
            if (!nextField(c2, f, n) || !parseNum(f, n, 65535, t)) {
                ++stats_.pagesBad;
                return;
            }
            if (!nextField(c2, f, n) || !parseNum(f, n, 65535, cc)) {
                ++stats_.pagesBad;
                return;
            }
            if (!nextField(c2, f, n)) {  // ім'я (може бути порожнім, але поле мусить бути)
                ++stats_.pagesBad;
                return;
            }
            const bool isRoot = (static_cast<uint32_t>(nextFolder_) + k == 1);
            const bool depthOk = isRoot ? (d == 0) : (d >= 1 && d <= prevD + 1);
            const bool rangeOk = (t == expect) && (cc == 0 ? t <= moduleTracks_ : expect + cc - 1 <= moduleTracks_);
            if (!depthOk || !rangeOk) {
                ++stats_.pagesBad;
                return;
            }
            expect += cc;
            prevD = d;
        }
        if (nextField(c2, f, n)) {  // зайві поля
            ++stats_.pagesBad;
            return;
        }
    }
    // Другий прохід: застосувати. Записи, що не вміщаються в кеш (його треки обрізано) — пропускаємо / обрізаємо діапазон.
    // Пропущені записи завжди хвіст pre-order, тож кеш лишається коректним префіксом дерева.
    for (uint32_t k = 0; k < cnt; ++k) {
        uint32_t d = 0;
        uint32_t t = 0;
        uint32_t cc = 0;
        nextField(c, f, n);
        parseNum(f, n, cfg::kMaxFolderDepth, d);
        nextField(c, f, n);
        parseNum(f, n, 65535, t);
        nextField(c, f, n);
        parseNum(f, n, 65535, cc);
        nextField(c, f, n);
        const uint32_t first0 = t - 1;
        const uint32_t have = cache_.trackCount();
        if (first0 >= have) continue;  // запис цілком поза завантаженими треками
        if (first0 + cc > have) cc = have - first0;
        const size_t w = decodeField(f, n, rawName_, sizeof(rawName_));
        if (!cache_.addFolder(static_cast<uint16_t>(first0), static_cast<uint16_t>(cc), static_cast<uint8_t>(d), rawName_, w)) {
            localOverflow_ = true;  // таблиця папок / пул повні
            break;
        }
    }
    nextFolder_ = static_cast<uint16_t>(nextFolder_ + cnt);
    expectTrack_ = expect;
    prevDepth_ = static_cast<uint8_t>(prevD);
    pageDone(now);

    if (nextFolder_ > moduleFolders_) {
        // Усі записи отримано. Без локального переповнення сума кількостей мусить дорівнювати кількості треків (розд. 5).
        if (!localOverflow_ && expectTrack_ != static_cast<uint32_t>(moduleTracks_) + 1) {
            failLoad(now);
            return;
        }
        finishLoad(now);
    } else if (localOverflow_ && expectTrack_ > cache_.trackCount()) {
        finishLoad(now);  // решта записів поза завантаженими треками — збирати не потрібно
    }
}

}  // namespace media_list


