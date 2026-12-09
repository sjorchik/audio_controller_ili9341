// core/media_link_core.cpp [P1]: автомат зв'язку з media-модулем, дзеркало стану, черга команд.
// Чистий код (без Arduino); час і ввід-вивід приходять ззовні — див. core/media_link_core.h.

#include "core/media_link_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace cfg = media_link_cfg;
using namespace media_proto;

const char* linkStateName(LinkState s) {
    switch (s) {
        case LinkState::Offline: return "Offline";
        case LinkState::Handshake: return "Handshake";
        case LinkState::Online: return "Online";
        case LinkState::Incompatible: return "Incompatible";
    }
    return "?";
}

namespace {

// Копія нуль-термінованого тексту події в поле дзеркала (з обрізанням по межі UTF-8-символу).
void putStr(char* dst, size_t cap, const char* src) {
    copyUtf8Sanitized(dst, cap, src, strlen(src));
}

bool isHbBody(const char* body) {
    return body[0] == 'H' && body[1] == 'B' && (body[2] == ',' || body[2] == '\0');
}

// [P8a] Кадри списку: запит / сторінка LIST, FLIST (НЕ LISTID). У лог перших кадрів їх не пишемо (засмітили б його).
bool isListPageBody(const char* body) {
    return (body[0] == 'L' && body[1] == 'I' && body[2] == 'S' && body[3] == 'T' && body[4] == ',') ||
           (body[0] == 'F' && body[1] == 'L' && body[2] == 'I' && body[3] == 'S' && body[4] == 'T' && body[5] == ',');
}

}  // namespace

void MediaLinkCore::memset_() {
    io_ = Io();
    parser_.reset();
    st_ = MediaState();
    stats_ = Stats();
    for (uint8_t i = 0; i < cfg::kCmdQueueLen; ++i) q_[i] = cmd(CmdType::Get);
    qHead_ = 0;
    qCount_ = 0;
    begun_ = false;
    hbSent_ = false;
    helloEver_ = false;
    rxEver_ = false;
    stateSeen_ = false;
    pendingReplies_ = 0;
    getAttempts_ = 0;
    hbSeq_ = 0;
    lastHbMs_ = 0;
    lastHelloMs_ = 0;
    lastRxMs_ = 0;
    hsEnterMs_ = 0;
    onlineEnterMs_ = 0;
    lastGetMs_ = 0;
    lastBadLogMs_ = 0;
    badLogged_ = 0;
    dbgFrames_ = 0;
    initFn_ = nullptr;
    initCtx_ = nullptr;
    listLoader_.reset();  // [P8a] пам'ять кешу (attachListMemory) зберігається
    listLoader_.resetStats();
    lastPlayFileMs_ = 0;
    playFileEver_ = false;
}

void MediaLinkCore::logf(const char* fmt, ...) {
    if (io_.log == nullptr) return;
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    io_.log(io_.ctx, buf);
}

// ---------------------------------------------------------------------------------------------
// Передача
// ---------------------------------------------------------------------------------------------
bool MediaLinkCore::txFrame(const char* frame, size_t len) {
    if (io_.write == nullptr || len == 0) return false;
    if (io_.space != nullptr && io_.space(io_.ctx) < len) {
        ++stats_.txDrops;
        return false;
    }
    const size_t w = io_.write(io_.ctx, reinterpret_cast<const uint8_t*>(frame), len);
    if (w != len) {
        ++stats_.txDrops;
        return false;
    }
    ++stats_.txFrames;
    if (len >= 4 && !isHbBody(frame + 1) && !isListPageBody(frame + 1) && dbgFrames_ < cfg::kDebugFrameLogCount) {
        ++dbgFrames_;
        logf("tx %.*s", static_cast<int>(len - 1), frame);  // без завершального LF
    }
    return true;
}

bool MediaLinkCore::txCommand(const Command& c) {
    char buf[cfg::kCmdFrameMax];
    const size_t n = encodeCommand(c, buf, sizeof(buf));
    return n != 0 && txFrame(buf, n);
}

bool MediaLinkCore::sendRawBody(const char* body) {
    if (body == nullptr) return false;
    char buf[cfg::kMaxFrameBytes + 1];
    const size_t n = encodeFrame(body, strlen(body), buf, sizeof(buf));
    return n != 0 && txFrame(buf, n);
}

bool MediaLinkCore::sendRawFrame(const char* frame) {
    if (frame == nullptr) return false;
    char buf[320];
    size_t n = strlen(frame);
    if (n + 2 > sizeof(buf)) return false;
    memcpy(buf, frame, n);
    if (n == 0 || buf[n - 1] != '\n') buf[n++] = '\n';
    buf[n] = '\0';
    return txFrame(buf, n);
}

bool MediaLinkCore::push(const Command& c) {
    if (qCount_ >= cfg::kCmdQueueLen) return false;
    q_[(qHead_ + qCount_) % cfg::kCmdQueueLen] = c;
    ++qCount_;
    return true;
}

void MediaLinkCore::flushQueue() {
    while (qCount_ > 0) {
        char buf[cfg::kCmdFrameMax];
        const size_t n = encodeCommand(q_[qHead_], buf, sizeof(buf));
        if (n != 0) {
            if (io_.space != nullptr && io_.space(io_.ctx) < n) break;  // чекаємо місця; команда лишається
            if (!txFrame(buf, n)) break;
        }  // n == 0: некоректна команда — відкидаємо
        qHead_ = static_cast<uint8_t>((qHead_ + 1) % cfg::kCmdQueueLen);
        --qCount_;
    }
}

bool MediaLinkCore::send(const Command& c) {
    if (st_.link != LinkState::Online) return false;
    if (!validateCommand(c)) return false;
    return push(c);
}

// ---------------------------------------------------------------------------------------------
// Стани
// ---------------------------------------------------------------------------------------------
void MediaLinkCore::setLink(LinkState s, const char* why) {
    if (st_.link == s) return;
    logf("link %s -> %s (%s)", linkStateName(st_.link), linkStateName(s), why);
    st_.link = s;
    ++st_.rev;
}

void MediaLinkCore::resetModuleFields() {
    listLoader_.reset();  // [P8a] модуль втрачено / перезапущено: список недійсний
    const LinkState l = st_.link;
    const uint32_t rev = st_.rev + 1;
    const uint32_t lrx = st_.lastRxMs;
    st_ = MediaState();
    st_.link = l;
    st_.rev = rev;
    st_.lastRxMs = lrx;
}

void MediaLinkCore::clearTrackInfo() {
    st_.trackNo = 0;
    st_.trackTotal = 0;
    st_.folderName[0] = '\0';
    st_.folderTracks = 0;
    st_.artist[0] = '\0';
    st_.title[0] = '\0';
    st_.album[0] = '\0';
    st_.posSec = 0;
    st_.durSec = 0;
    st_.timeRxMs = 0;
}

void MediaLinkCore::enterHandshake(uint32_t now, const char* why) {
    listLoader_.reset();  // [P8a]
    qHead_ = 0;
    qCount_ = 0;
    stateSeen_ = false;
    pendingReplies_ = 0;
    hsEnterMs_ = now;
    setLink(LinkState::Handshake, why);
}

void MediaLinkCore::goOffline(uint32_t now) {
    (void)now;
    if (st_.link == LinkState::Online || st_.link == LinkState::Incompatible) ++stats_.linkLosses;
    qHead_ = 0;
    qCount_ = 0;
    pendingReplies_ = 0;
    stateSeen_ = false;
    resetModuleFields();
    setLink(LinkState::Offline, "silence");
}

void MediaLinkCore::sendHello(uint32_t now) {
    if (!txCommand(cmdArg(CmdType::Hello, cfg::kProtoVer))) return;
    lastHelloMs_ = now;
    helloEver_ = true;
    if (pendingReplies_ < 255) ++pendingReplies_;
    ++stats_.helloSent;
}

void MediaLinkCore::sendHelloIfStale(uint32_t now) {
    if (helloEver_ && (now - lastHelloMs_) < cfg::kHelloMinGapMs) return;
    sendHello(now);
}

void MediaLinkCore::enterOnline(uint32_t now) {
    qHead_ = 0;
    qCount_ = 0;
    onlineEnterMs_ = now;
    stateSeen_ = false;
    getAttempts_ = 0;
    setLink(LinkState::Online, "ready");

    // Початкові значення (розд. 3): SHUF, REP, SCOPE, AUTOSTART, потім LVL bt, sd, usb.
    InitialValues iv;
    memset(&iv, 0, sizeof(iv));
    if (initFn_ == nullptr || !initFn_(iv, initCtx_)) return;
    const Command set[] = {
        cmdArg(CmdType::Shuf, iv.shuffle ? 1 : 0),
        cmdArg(CmdType::Rep, iv.repeat),
        cmdArg(CmdType::Scope, iv.scopeFolder ? 1 : 0),
        cmdArg(CmdType::Autostart, iv.autostart ? 1 : 0),
        cmdLvl(LvlSlot::Bt, iv.lvlBtDb),
        cmdLvl(LvlSlot::Sd, iv.lvlSdDb),
        cmdLvl(LvlSlot::Usb, iv.lvlUsbDb),
    };
    // [P5a] skip: біт i = не слати i-ту команду набору (порядок як у set[]).
    for (size_t i = 0; i < sizeof(set) / sizeof(set[0]); ++i) {
        if ((iv.skip & (1u << i)) != 0) continue;
        const Command& c = set[i];
        if (!validateCommand(c) || !push(c)) logf("initial value rejected (type %d)", static_cast<int>(c.type));
    }
}

void MediaLinkCore::restartHandshake(uint32_t now) {
    resetModuleFields();
    enterHandshake(now, "manual");
    sendHello(now);
}

void MediaLinkCore::begin(const Io& io, uint32_t now) {
    // Провайдер початкових значень може бути встановлений ДО begin() — не скидаємо його.
    const InitialValuesFn keepFn = initFn_;
    void* const keepCtx = initCtx_;
    memset_();
    initFn_ = keepFn;
    initCtx_ = keepCtx;
    io_ = io;
    begun_ = true;
    lastBadLogMs_ = now - cfg::kBadLogPeriodMs;  // перше зведення помилок — без затримки
    enterHandshake(now, "start");
    sendHello(now);
}

// ---------------------------------------------------------------------------------------------
// Прийом
// ---------------------------------------------------------------------------------------------
void MediaLinkCore::onBytes(const uint8_t* data, size_t len, uint32_t now) {
    if (!begun_) return;
    for (size_t i = 0; i < len; ++i) {
        if (parser_.feed(data[i], rxFrame_)) handleFrame(rxFrame_, now);
    }
}

void MediaLinkCore::handleFrame(const Frame& f, uint32_t now) {
    ++stats_.rxFrames;
    lastRxMs_ = now;
    rxEver_ = true;
    st_.lastRxMs = now;

    const bool listPage = isListPageBody(f.body);  // [P8a]
    if (!isHbBody(f.body) && !listPage && dbgFrames_ < cfg::kDebugFrameLogCount) {
        ++dbgFrames_;
        logf("rx $%s", f.body);
    }

    const bool wasOffline = (st_.link == LinkState::Offline);
    if (wasOffline) enterHandshake(now, "frame while offline");

    if (listPage) {
        // [P8a] Сторінки LIST / FLIST мають до 3 + 32·3 полів — більше за Message::kMaxArgs, тому розбираються потоково
        // просто з BODY. Поза Online ігноруються (список без рукостискання недійсний).
        if (st_.link == LinkState::Online) handleListFrame(f, now);
    } else if (!splitFrame(f, msg_)) {
        ++stats_.rxMalformed;
    } else {
        switch (parseEvent(msg_, evt_)) {
            case ParseStatus::Ok: dispatch(evt_, now); break;
            case ParseStatus::BadArgs: ++stats_.rxBadArgs; break;
            case ParseStatus::Unknown: ++stats_.rxUnknown; break;
        }
    }

    if (wasOffline) sendHelloIfStale(now);
}

void MediaLinkCore::dispatch(const Event& e, uint32_t now) {
    if (e.type == EventType::Hb) return;  // лише ознака життя (уже зараховано)
    if (e.type == EventType::Ready) {
        onReady(e, now);
        return;
    }
    if (st_.link != LinkState::Online) return;  // у Handshake / Incompatible інші події ігноруємо
    apply(e, now);
}

void MediaLinkCore::onReady(const Event& e, uint32_t now) {
    const bool protoOk = (e.proto == cfg::kProtoVer);
    bool solicited = pendingReplies_ > 0 && (now - lastHelloMs_) <= cfg::kHelloReplyWindowMs;
    if (solicited) --pendingReplies_;

    switch (st_.link) {
        case LinkState::Handshake:
            if (!solicited) {  // модуль щойно завантажився: просимо рукостискання зараз
                sendHelloIfStale(now);
                return;
            }
            st_.protoVer = e.proto;
            putStr(st_.fwVersion, cfg::kFwTextMax, e.s0);
            if (!protoOk) {
                logf("incompatible module: proto %u (need %u), fw %s", static_cast<unsigned>(e.proto),
                     static_cast<unsigned>(cfg::kProtoVer), st_.fwVersion);
                setLink(LinkState::Incompatible, "proto mismatch");
                return;
            }
            logf("module ready: fw %s, proto %u", st_.fwVersion, static_cast<unsigned>(e.proto));
            enterOnline(now);
            return;

        case LinkState::Online:
            if (solicited) return;  // дубль відповіді на повторений HELLO
            ++stats_.restarts;
            resetModuleFields();
            enterHandshake(now, "module restarted");
            sendHello(now);
            return;

        case LinkState::Incompatible:
            st_.protoVer = e.proto;
            putStr(st_.fwVersion, cfg::kFwTextMax, e.s0);
            ++st_.rev;
            if (protoOk) {
                enterHandshake(now, "module proto ok");
                sendHello(now);
            }
            return;

        case LinkState::Offline:
            return;
    }
}

void MediaLinkCore::apply(const Event& e, uint32_t now) {
    ++st_.rev;
    switch (e.type) {
        case EventType::State:
            if (e.src != st_.source) {
                clearTrackInfo();  // нове джерело: старі метадані недійсні
                listLoader_.invalidate();  // [P8a] і список (LISTID,0 від модуля надійде ще й сам)
                logListNote();
            } else if (e.play == PlayState::Scan) {
                listLoader_.invalidate();  // [P8a] початок скану: старий список недійсний
                logListNote();
            }
            st_.source = e.src;
            st_.play = e.play;
            st_.shuffle = e.shuffle;
            st_.repeat = e.repeat;
            stateSeen_ = true;
            break;
        case EventType::Media:
            st_.mediaKnown = true;
            st_.sdMounted = e.sd;
            st_.usbPresent = e.usb;
            break;
        case EventType::Bt:
            st_.bt = e.bt;
            putStr(st_.btName, cfg::kBtNameMax, e.s0);
            break;
        case EventType::Meta:
            putStr(st_.artist, cfg::kArtistMax, e.s0);
            putStr(st_.title, cfg::kTitleMax, e.s1);
            putStr(st_.album, cfg::kAlbumMax, e.s2);
            break;
        case EventType::Scope:
            st_.scopeKnown = true;
            st_.scopeFolder = e.flag;
            break;
        case EventType::Autostart:
            st_.autostartKnown = true;
            st_.autostart = e.flag;
            break;
        case EventType::Track:
            st_.trackNo = e.track;
            st_.trackTotal = e.total;
            break;
        case EventType::Folder:
            putStr(st_.folderName, cfg::kFolderMax, e.s0);
            st_.folderTracks = e.total;
            break;
        case EventType::Time:
            st_.posSec = e.posSec;
            st_.durSec = e.durSec;
            st_.timeRxMs = now;
            break;
        case EventType::Err:
            ++st_.errCount;
            st_.lastErrMs = (now == 0) ? 1 : now;
            putStr(st_.lastErrCode, cfg::kErrCodeMax, e.s0);
            putStr(st_.lastErrDetail, cfg::kErrDetailMax, e.s1);
            logf("module error: %s%s%s", st_.lastErrCode, st_.lastErrDetail[0] != '\0' ? " / " : "",
                 st_.lastErrDetail);
            listLoader_.onModuleError(e.s0, e.s1, now);  // [P8a] stale_list / помилки LIST, FLIST
            logListNote();
            break;
        case EventType::ListId:  // [P8a]
            listLoader_.onListId(e.listId, e.listTracks, e.listFolders, e.listTrunc, now);
            logListNote();
            break;
        default: break;  // Hb / Ready / Unknown сюди не доходять
    }
}

// ---------------------------------------------------------------------------------------------
// Таймери
// ---------------------------------------------------------------------------------------------
void MediaLinkCore::tick(uint32_t now) {
    if (!begun_) return;

    // 1. HB щосекунди в усіх станах (розд. 3).
    if (!hbSent_ || (now - lastHbMs_) >= cfg::kHbPeriodMs) {
        if (txCommand(cmdArg(CmdType::Hb, hbSeq_))) {
            hbSent_ = true;
            lastHbMs_ = now;
            hbSeq_ = static_cast<uint16_t>((hbSeq_ + 1) & 0xFFFF);
        }
    }

    // 2. Тиша -> Offline.
    if (st_.link != LinkState::Offline) {
        uint32_t base = lastRxMs_;
        if (st_.link == LinkState::Handshake &&
            !(rxEver_ && static_cast<int32_t>(lastRxMs_ - hsEnterMs_) > 0)) {
            base = hsEnterMs_;  // у Handshake тишу відлічуємо від входу в стан, якщо кадрів ще не було
        }
        if ((now - base) >= cfg::kLinkTimeoutMs) goOffline(now);
    }

    // 3. Повтор HELLO у Handshake.
    if (st_.link == LinkState::Handshake && (now - lastHelloMs_) >= cfg::kHelloRetryMs) sendHello(now);

    // 4. Запасний GET: після READY жодного STATE (наприклад, HELLO загубився, а READY був власний).
    if (st_.link == LinkState::Online && !stateSeen_ && getAttempts_ < cfg::kGetMaxAttempts) {
        const uint32_t since = (getAttempts_ == 0) ? (now - onlineEnterMs_) : (now - lastGetMs_);
        const uint32_t need = (getAttempts_ == 0) ? cfg::kStateWaitMs : cfg::kGetRetryMs;
        if (since >= need && txCommand(cmd(CmdType::Get))) {
            ++getAttempts_;
            lastGetMs_ = now;
        }
    }

    // 5. Черга команд.
    if (st_.link == LinkState::Online) flushQueue();

    // 5b. [P8a] Запити списку (нижчий пріоритет за команди: лише коли черга порожня й є місце в TX).
    if (st_.link == LinkState::Online) serviceList(now);

    // 6. Зведення відкинутих кадрів — не частіше за kBadLogPeriodMs (сміття на лінії не засмічує консоль).
    const ParserCounters& pc = parser_.counters();
    const uint32_t bad = pc.badChecksum + pc.overflow + pc.malformed + stats_.rxBadArgs + stats_.rxMalformed;
    if (bad != badLogged_ && (now - lastBadLogMs_) >= cfg::kBadLogPeriodMs) {
        logf("rx errors: checksum %lu, oversize %lu, malformed %lu, bad args %lu",
             static_cast<unsigned long>(pc.badChecksum), static_cast<unsigned long>(pc.overflow),
             static_cast<unsigned long>(pc.malformed + stats_.rxMalformed),
             static_cast<unsigned long>(stats_.rxBadArgs));
        badLogged_ = bad;
        lastBadLogMs_ = now;
    }
}

// ---------------------------------------------------------------------------------------------
// [P8a] Список файлів
// ---------------------------------------------------------------------------------------------
void MediaLinkCore::handleListFrame(const Frame& f, uint32_t now) {
    if (f.body[0] == 'F') listLoader_.onFolderFrame(f.body, f.len, now);
    else listLoader_.onListFrame(f.body, f.len, now);
    logListNote();
}

void MediaLinkCore::logListNote() {
    switch (listLoader_.takeNote()) {
        case media_list::Note::None: break;
        case media_list::Note::Started:
            logf("list: new id %u (%u tracks, %u folders%s)", static_cast<unsigned>(listLoader_.currentId()),
                 static_cast<unsigned>(listLoader_.cache().moduleTracks()),
                 static_cast<unsigned>(listLoader_.cache().moduleFolders()),
                 listLoader_.cache().moduleTruncated() ? ", module truncated" : "");
            break;
        case media_list::Note::Ready:
        case media_list::Note::Overflow:
            logf("list: ready id %u, %u tracks, %u folders, %lu ms%s", static_cast<unsigned>(listLoader_.currentId()),
                 static_cast<unsigned>(listLoader_.cache().trackCount()),
                 static_cast<unsigned>(listLoader_.cache().folderCount()),
                 static_cast<unsigned long>(listLoader_.stats().lastLoadMs),
                 listLoader_.cache().truncated() ? " (truncated)" : "");
            break;
        case media_list::Note::Failed: logf("list: load failed, restart in %lu ms", static_cast<unsigned long>(media_list_cfg::kFailRestartMs)); break;
        case media_list::Note::GaveUp: logf("list: load failed, giving up until a new list id"); break;
        case media_list::Note::Cleared: logf("list: cleared"); break;
    }
}

void MediaLinkCore::serviceList(uint32_t now) {
    if (listLoader_.takeResync(now)) {
        if (!txCommand(cmd(CmdType::Get))) listLoader_.requestResync();  // TX зайнятий: повторимо (не частіше kResyncMinGapMs)
    }
    media_list::Request r;
    const bool txFree = (qCount_ == 0);
    if (listLoader_.tick(now, txFree, r)) {
        const Command c = r.folders ? cmdFList(r.first, r.count) : cmdList(r.first, r.count);
        char buf[cfg::kCmdFrameMax];
        const size_t n = encodeCommand(c, buf, sizeof(buf));
        if (n != 0 && (io_.space == nullptr || io_.space(io_.ctx) >= n) && txFrame(buf, n)) {
            listLoader_.requestSent(now);
        }
    }
    logListNote();
}

media_list::PlayFileResult MediaLinkCore::playFile(uint16_t index0, uint16_t id, bool hasId, uint32_t nowMs) {
    using media_list::PlayFileResult;
    if (st_.link != LinkState::Online) return PlayFileResult::NotOnline;
    if (!listCache_.ready()) return PlayFileResult::NotReady;
    if (hasId && id != listCache_.id()) return PlayFileResult::Stale;
    if (index0 >= listCache_.trackCount()) return PlayFileResult::OutOfRange;
    if (playFileEver_ && static_cast<uint32_t>(nowMs - lastPlayFileMs_) < media_list_cfg::kPlayFileMinGapMs) {
        return PlayFileResult::TooFast;  // розд. 6: кожен старт треку пише резюме в NVS модуля
    }
    // id кешу шлемо завжди (навіть якщо клієнт його не передав): модуль сам відхилить застарілий список (ERR,stale_list).
    const Command c = cmdPlayFile(static_cast<uint16_t>(index0 + 1), listCache_.id());
    if (!validateCommand(c) || !push(c)) return PlayFileResult::QueueFull;
    lastPlayFileMs_ = nowMs;
    playFileEver_ = true;
    return PlayFileResult::Ok;
}

int32_t MediaLinkCore::currentListIndex() const {
    if (st_.link != LinkState::Online || !listCache_.ready()) return -1;
    if (st_.source != Source::Sd && st_.source != Source::Usb) return -1;
    if (st_.trackNo == 0 || !st_.scopeKnown) return -1;
    if (!st_.scopeFolder) {
        // SCOPE = 0: TRACK = номер у всьому списку, «всього» = LISTID.треків.
        if (st_.trackTotal != listCache_.moduleTracks() || st_.trackNo > listCache_.trackCount()) return -1;
        return static_cast<int32_t>(st_.trackNo) - 1;
    }
    // SCOPE = 1: TRACK = номер у папці, FOLDER = її ім'я й кількість; глобальний індекс — лише за ЄДИНИМ збігом (ім'я + кількість).
    int32_t found = -1;
    int matches = 0;
    for (uint16_t k = 0; k < listCache_.folderCount(); ++k) {
        uint16_t first = 0;
        uint16_t count = 0;
        const char* name = "";
        if (!listCache_.folder(k, first, count, name)) break;
        if (count == st_.folderTracks && strcmp(name, st_.folderName) == 0) {
            ++matches;
            found = static_cast<int32_t>(first) + static_cast<int32_t>(st_.trackNo) - 1;
        }
    }
    if (matches != 1 || st_.trackNo > st_.folderTracks) return -1;
    return found;
}

void MediaLinkCore::snapshot(MediaState& out) const {
    out = st_;
    out.rxFrames = stats_.rxFrames;
    const ParserCounters& pc = parser_.counters();
    out.badFrames = pc.badChecksum + pc.overflow + pc.malformed + stats_.rxMalformed;
}

