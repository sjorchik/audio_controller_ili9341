// core/media_link.cpp [P1]: лінк з media-модулем — UART1, задача `media_link`, м'ютекс, консоль (MEDIA_LINK_TEST).
// Уся логіка протоколу й автомата — у чистому core/media_link_core.* (тестується на ПК); тут лише залізо.

#include "core/media_link.h"

#include "config/features.h"

#if MEDIA_LINK

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <freertos/task.h>

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config/media_link_config.h"
#include "config/media_list_config.h"
#include "config/pins.h"

namespace cfg = media_link_cfg;
using namespace media_proto;

namespace {

MediaLinkCore* s_core = nullptr;       // у PSRAM, якщо є (правило 8), інакше у внутрішній купі
SemaphoreHandle_t s_mutex = nullptr;
volatile bool s_running = false;
MediaLinkCore::InitialValuesFn s_pendingFn = nullptr;  // провайдер, встановлений до begin()
void* s_pendingCtx = nullptr;

// Рядки логу ядра збираємо під м'ютексом, друкуємо вже поза ним (Serial може блокувати).
char (*s_logQ)[cfg::kLogLineMax] = nullptr;  // у PSRAM (або у купі, якщо PSRAM немає)
uint8_t s_logHead = 0;
uint8_t s_logCount = 0;
uint32_t s_logDropped = 0;

// Вільна ВНУТРІШНЯ RAM (для виміру ціни лінка в begin()).
uint32_t heapInternal() {
    return static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

bool lockFor(uint32_t ms) {
    return s_mutex != nullptr && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(ms)) == pdTRUE;
}
void unlock() {
    xSemaphoreGive(s_mutex);
}

// --- Io для ядра ---
size_t ioWrite(void*, const uint8_t* data, size_t len) {
    return Serial1.write(data, len);
}
size_t ioSpace(void*) {
    const int n = Serial1.availableForWrite();
    return n > 0 ? static_cast<size_t>(n) : 0;
}
void ioLog(void*, const char* msg) {
#if MEDIA_LINK_DEBUG
    if (s_logQ == nullptr) return;
    if (s_logCount >= cfg::kLogQueueLen) {
        ++s_logDropped;
        return;
    }
    char* slot = s_logQ[(s_logHead + s_logCount) % cfg::kLogQueueLen];
    strncpy(slot, msg, cfg::kLogLineMax - 1);
    slot[cfg::kLogLineMax - 1] = '\0';
    ++s_logCount;
#else
    (void)msg;
#endif
}

// Друк накопичених рядків логу (поза м'ютексом ядра; брати його лише на мить для вилучення рядка).
void drainLogs() {
#if MEDIA_LINK_DEBUG
    for (;;) {
        char line[cfg::kLogLineMax];
        if (!lockFor(cfg::kTaskLockMs)) return;
        if (s_logCount == 0) {
            unlock();
            return;
        }
        memcpy(line, s_logQ[s_logHead], sizeof(line));
        s_logHead = static_cast<uint8_t>((s_logHead + 1) % cfg::kLogQueueLen);
        --s_logCount;
        unlock();
        Serial.print("[MEDIA] ");
        Serial.println(line);
    }
#endif
}

bool sendCmd(const Command& c) {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return false;
    const bool ok = s_core->send(c);
    unlock();
    return ok;
}

// ---------------------------------------------------------------------------------------------
// Консоль MEDIA_LINK_TEST (рядки `media.*` у Serial; решта рядків ігнорується). Читає Serial у задачі
// media_link, тому не вмикати разом з іншими Serial-тестами (SETTINGS_TEST, STATION_STORE_TEST,
// AUDIO_PLAYER_TEST, XSMT_TRACE...) — вони теж читають Serial.
// ---------------------------------------------------------------------------------------------
#if MEDIA_LINK_TEST

bool s_testInit = false;  // media.init on|off: тестовий провайдер початкових значень

bool testProvider(MediaLinkCore::InitialValues& iv, void*) {
    if (!s_testInit) return false;
    iv.shuffle = false;
    iv.repeat = 0;
    iv.scopeFolder = false;
    iv.autostart = true;
    iv.lvlBtDb = -6;
    iv.lvlSdDb = -4;
    iv.lvlUsbDb = -2;
    return true;
}

void printState() {
    static MediaState m;  // не на стеку (≈ 750 Б); викликається лише з задачі media_link
    if (!MediaLink::getState(m)) {
        Serial.println("[MEDIA] state: unavailable");
        return;
    }
    Serial.printf("[MEDIA] link=%s proto=%u fw=\"%s\" rx=%lu bad=%lu lastRx=%lu ms ago\n", linkStateName(m.link),
                  static_cast<unsigned>(m.protoVer), m.fwVersion, static_cast<unsigned long>(m.rxFrames),
                  static_cast<unsigned long>(m.badFrames),
                  m.lastRxMs ? static_cast<unsigned long>(millis() - m.lastRxMs) : 0UL);
    Serial.printf("[MEDIA] src=%s play=%s shuf=%d rep=%u scope=%s autostart=%s\n", sourceName(m.source),
                  playStateName(m.play), m.shuffle ? 1 : 0, static_cast<unsigned>(m.repeat),
                  m.scopeKnown ? (m.scopeFolder ? "folder" : "all") : "?",
                  m.autostartKnown ? (m.autostart ? "1" : "0") : "?");
    Serial.printf("[MEDIA] media: sd=%s usb=%s | bt=%s \"%s\"\n", m.mediaKnown ? (m.sdMounted ? "1" : "0") : "?",
                  m.mediaKnown ? (m.usbPresent ? "1" : "0") : "?", btStatusName(m.bt), m.btName);
    Serial.printf("[MEDIA] track %u/%u | folder \"%s\" (%u)\n", static_cast<unsigned>(m.trackNo),
                  static_cast<unsigned>(m.trackTotal), m.folderName, static_cast<unsigned>(m.folderTracks));
    Serial.printf("[MEDIA] artist \"%s\" | title \"%s\" | album \"%s\"\n", m.artist, m.title, m.album);
    Serial.printf("[MEDIA] time %lu / %lu s | errors %lu, last \"%s\" \"%s\"\n", static_cast<unsigned long>(m.posSec),
                  static_cast<unsigned long>(m.durSec), static_cast<unsigned long>(m.errCount), m.lastErrCode,
                  m.lastErrDetail);
}

void printStats() {
    if (!lockFor(cfg::kLockTimeoutMs)) {
        Serial.println("[MEDIA] stats: busy");
        return;
    }
    const MediaLinkCore::Stats st = s_core->stats();
    const ParserCounters pc = s_core->parserCounters();
    unlock();
    Serial.printf("[MEDIA] rx frames %lu, bad checksum %lu, oversize %lu, malformed %lu, noise bytes %lu, "
                  "bad args %lu, unknown %lu\n",
                  static_cast<unsigned long>(st.rxFrames), static_cast<unsigned long>(pc.badChecksum),
                  static_cast<unsigned long>(pc.overflow), static_cast<unsigned long>(pc.malformed + st.rxMalformed),
                  static_cast<unsigned long>(pc.noise), static_cast<unsigned long>(st.rxBadArgs),
                  static_cast<unsigned long>(st.rxUnknown));
    Serial.printf("[MEDIA] tx frames %lu, tx drops %lu, hello %lu, link losses %lu, module restarts %lu\n",
                  static_cast<unsigned long>(st.txFrames), static_cast<unsigned long>(st.txDrops),
                  static_cast<unsigned long>(st.helloSent), static_cast<unsigned long>(st.linkLosses),
                  static_cast<unsigned long>(st.restarts));
    Serial.printf("[MEDIA] stack high-water %u of %u bytes, free heap %u, min free heap %u, log drops %lu\n",
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
                  static_cast<unsigned>(cfg::kTaskStackBytes), static_cast<unsigned>(ESP.getFreeHeap()),
                  static_cast<unsigned>(ESP.getMinFreeHeap()), static_cast<unsigned long>(s_logDropped));
}

void printList() {
    media_list::Stats st;
    media_list::MediaListLoader::State ls;
    if (!MediaLink::listStats(st, ls)) {
        Serial.println("[MEDIA] list: unavailable");
        return;
    }
    Serial.printf("[MEDIA] list: state=%d loads=%lu ready=%lu pages ok/dup/bad/stale=%lu/%lu/%lu/%lu timeouts=%lu retries=%lu "
                  "failures=%lu restarts=%lu resyncs=%lu modErr=%lu lastLoad=%lu ms\n",
                  static_cast<int>(ls), static_cast<unsigned long>(st.loads), static_cast<unsigned long>(st.ready),
                  static_cast<unsigned long>(st.pagesOk), static_cast<unsigned long>(st.pagesDup), static_cast<unsigned long>(st.pagesBad),
                  static_cast<unsigned long>(st.pagesStale), static_cast<unsigned long>(st.timeouts), static_cast<unsigned long>(st.retries),
                  static_cast<unsigned long>(st.failures), static_cast<unsigned long>(st.restarts), static_cast<unsigned long>(st.resyncs),
                  static_cast<unsigned long>(st.moduleErrors), static_cast<unsigned long>(st.lastLoadMs));
    Serial.printf("[MEDIA] list: free PSRAM %u, free internal %u, media_link stack high-water %u\n",
                  static_cast<unsigned>(ESP.getFreePsram()), static_cast<unsigned>(heapInternal()),
                  static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));
}

void printHelp() {
    Serial.println("[MEDIA] commands (prefix media.):");
    Serial.println("  state | stats | hello | get | init on|off");
    Serial.println("  raw <BODY>      - send $BODY*XX (checksum added), e.g. media.raw SRC,sd");
    Serial.println("  rawf <FRAME>    - send the line as is, e.g. media.rawf $PLAY*FF (bad checksum test)");
    Serial.println("  src bt|sd|usb|off | play | pause | toggle | stop | next | prev | fnext | fprev");
    Serial.println("  shuf 0|1 | rep 0|1|2 | scope 0|1 | autostart 0|1 | lvl bt|sd|usb <-40..0>");
    Serial.println("  btpair | btforget");
    Serial.println("  list            - [P8a] file list cache status + free PSRAM");
    Serial.println("  playfile <index> [id] - [P8a] PLAYFILE by 0-based index (id = list id)");
}

void report(const char* what, bool ok) {
    Serial.printf("[MEDIA] %s: %s\n", what, ok ? "queued" : "rejected (not Online, bad argument or queue full)");
}

bool parseInt(const char* s, int& out) {
    if (s == nullptr || *s == '\0') return false;
    char* end = nullptr;
    const long v = strtol(s, &end, 10);
    if (end == s || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

void handleLine(char* line) {
    if (strncmp(line, "media.", 6) != 0) return;

    // raw / rawf: увесь залишок рядка — це кадр як є (у ньому можуть бути пробіли), тому розбираємо ДО strtok.
    const bool isRawf = strncmp(line + 6, "rawf ", 5) == 0;
    if (isRawf || strncmp(line + 6, "raw ", 4) == 0) {
        const char* rest = line + 6 + (isRawf ? 5 : 4);
        if (*rest == '\0') {
            Serial.println("[MEDIA] raw: empty");
            return;
        }
        bool ok = false;
        if (lockFor(cfg::kLockTimeoutMs)) {
            ok = isRawf ? s_core->sendRawFrame(rest) : s_core->sendRawBody(rest);
            unlock();
        }
        report(isRawf ? "rawf" : "raw", ok);
        return;
    }

    char* save = nullptr;
    char* verb = strtok_r(line + 6, " ", &save);
    char* a1 = strtok_r(nullptr, " ", &save);
    char* a2 = strtok_r(nullptr, " ", &save);
    if (verb == nullptr) return;
    int v = 0;

    if (!strcmp(verb, "help")) printHelp();
    else if (!strcmp(verb, "state")) printState();
    else if (!strcmp(verb, "stats")) printStats();
    else if (!strcmp(verb, "hello")) report("hello", MediaLink::restartHandshake());
    else if (!strcmp(verb, "get")) report("get", MediaLink::requestFullState());
    else if (!strcmp(verb, "init")) {
        s_testInit = (a1 != nullptr && !strcmp(a1, "on"));
        Serial.printf("[MEDIA] test initial values: %s (sent on every transition to Online)\n", s_testInit ? "ON" : "off");
    } else if (!strcmp(verb, "src")) {
        Source s;
        if (a1 != nullptr && sourceFromName(a1, s)) report("src", MediaLink::selectSource(s));
        else Serial.println("[MEDIA] usage: media.src bt|sd|usb|off");
    } else if (!strcmp(verb, "play")) report("play", MediaLink::play());
    else if (!strcmp(verb, "pause")) report("pause", MediaLink::pause());
    else if (!strcmp(verb, "toggle")) report("toggle", MediaLink::togglePlayPause());
    else if (!strcmp(verb, "stop")) report("stop", MediaLink::stop());
    else if (!strcmp(verb, "next")) report("next", MediaLink::next());
    else if (!strcmp(verb, "prev")) report("prev", MediaLink::prev());
    else if (!strcmp(verb, "fnext")) report("fnext", MediaLink::nextFolder());
    else if (!strcmp(verb, "fprev")) report("fprev", MediaLink::prevFolder());
    else if (!strcmp(verb, "btpair")) report("btpair", MediaLink::btPair());
    else if (!strcmp(verb, "btforget")) report("btforget", MediaLink::btForget());
    else if (!strcmp(verb, "list")) printList();
    else if (!strcmp(verb, "playfile")) {
        int id = 0;
        if (parseInt(a1, v) && v >= 0 && v <= 65535) {
            const bool hasId = parseInt(a2, id) && id >= 0 && id <= 65535;
            const media_list::PlayFileResult r = MediaLink::playFile(static_cast<uint16_t>(v), static_cast<uint16_t>(id), hasId);
            Serial.printf("[MEDIA] playfile %d -> result %d (0 ok, 1 not online, 2 not ready, 3 stale, 4 range, 5 too fast, 6 queue)\n", v, static_cast<int>(r));
        } else Serial.println("[MEDIA] usage: media.playfile <index> [id]");
    }
    else if (!strcmp(verb, "shuf")) {
        if (parseInt(a1, v) && (v == 0 || v == 1)) report("shuf", MediaLink::setShuffle(v == 1));
        else Serial.println("[MEDIA] usage: media.shuf 0|1");
    } else if (!strcmp(verb, "rep")) {
        if (parseInt(a1, v) && v >= 0 && v <= cfg::kRepeatMax) report("rep", MediaLink::setRepeat(static_cast<uint8_t>(v)));
        else Serial.println("[MEDIA] usage: media.rep 0|1|2");
    } else if (!strcmp(verb, "scope")) {
        if (parseInt(a1, v) && (v == 0 || v == 1)) report("scope", MediaLink::setScopeFolder(v == 1));
        else Serial.println("[MEDIA] usage: media.scope 0|1");
    } else if (!strcmp(verb, "autostart")) {
        if (parseInt(a1, v) && (v == 0 || v == 1)) report("autostart", MediaLink::setAutostart(v == 1));
        else Serial.println("[MEDIA] usage: media.autostart 0|1");
    } else if (!strcmp(verb, "lvl")) {
        LvlSlot slot;
        if (a1 != nullptr && lvlSlotFromName(a1, slot) && parseInt(a2, v)) report("lvl", MediaLink::setLevelDb(slot, v));
        else Serial.println("[MEDIA] usage: media.lvl bt|sd|usb <-40..0>");
    } else {
        Serial.println("[MEDIA] unknown command (media.help)");
    }
}

void pollConsole() {
    static char line[cfg::kTestConsoleLineMax];
    static size_t len = 0;
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c < 0) break;
        if (c == '\r') continue;
        if (c == '\n') {
            line[len] = '\0';
            len = 0;
            handleLine(line);
            continue;
        }
        if (len + 1 < sizeof(line)) line[len++] = static_cast<char>(c);  // надлишок обрізаємо
    }
}

#endif  // MEDIA_LINK_TEST

// ---------------------------------------------------------------------------------------------
// Задача
// ---------------------------------------------------------------------------------------------
void taskMain(void*) {
    uint8_t buf[cfg::kRxChunk];
    for (;;) {
        // 1. Прийом: шматками, щоб м'ютекс брався на мікросекунди (до 16 шматків за період).
        for (int i = 0; i < 16; ++i) {
            const int avail = Serial1.available();
            if (avail <= 0) break;
            const size_t n = Serial1.readBytes(buf, avail > static_cast<int>(sizeof(buf)) ? sizeof(buf) : avail);
            if (n == 0) break;
            if (lockFor(cfg::kTaskLockMs)) {
                s_core->onBytes(buf, n, millis());
                unlock();
            }
        }

        // 2. Таймери автомата, відправка черги.
        if (lockFor(cfg::kTaskLockMs)) {
            s_core->tick(millis());
            unlock();
        }

        // 3. Лог і консоль — поза м'ютексом.
        drainLogs();
#if MEDIA_LINK_TEST
        pollConsole();
#endif
        vTaskDelay(pdMS_TO_TICKS(cfg::kTaskPeriodMs));
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Публічний інтерфейс
// ---------------------------------------------------------------------------------------------
bool MediaLink::begin() {
    if (s_running) return true;
    const uint32_t hStart = heapInternal();

    void* mem = psramFound() ? ps_malloc(sizeof(MediaLinkCore)) : nullptr;
    if (mem == nullptr) mem = malloc(sizeof(MediaLinkCore));
    if (mem == nullptr) {
        Serial.println("[MEDIA] ERROR: no memory for link core");
        return false;
    }
    s_core = new (mem) MediaLinkCore();
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == nullptr) {
        Serial.println("[MEDIA] ERROR: mutex create failed");
        return false;
    }
#if MEDIA_LINK_DEBUG
    {
        const size_t bytes = static_cast<size_t>(cfg::kLogQueueLen) * cfg::kLogLineMax;
        void* q = psramFound() ? ps_malloc(bytes) : nullptr;
        if (q == nullptr) q = malloc(bytes);
        s_logQ = static_cast<char(*)[cfg::kLogLineMax]>(q);
    }
#endif
    // [P8a] Кеш списку файлів — один блок у PSRAM (не у внутрішній RAM). Без PSRAM список вимкнено.
    {
        void* lm = psramFound() ? ps_malloc(media_list_cfg::kMaxCacheBytes) : nullptr;
        if (lm != nullptr && s_core->attachListMemory(lm, media_list_cfg::kMaxCacheBytes)) {
            Serial.printf("[MEDIA] file list cache: %u bytes PSRAM\n", static_cast<unsigned>(media_list_cfg::kMaxCacheBytes));
        } else {
            Serial.println("[MEDIA] WARNING: no PSRAM for the file list cache, list disabled");
        }
    }
    const uint32_t hAfterCore = heapInternal();
    s_core->setInitialValuesProvider(s_pendingFn, s_pendingCtx);
#if MEDIA_LINK_TEST
    if (s_pendingFn == nullptr) s_core->setInitialValuesProvider(testProvider, nullptr);
#endif

    // Буфери задаємо ДО begin(); 8N1, без flow control (розд. 1 контракту).
    Serial1.setRxBufferSize(cfg::kRxBufferBytes);
    Serial1.setTxBufferSize(cfg::kTxBufferBytes);
    Serial1.begin(cfg::kBaud, SERIAL_8N1, pins::kUart1Rx, pins::kUart1Tx);
    while (Serial1.available() > 0) Serial1.read();  // залишки з часів завантаження
    const uint32_t hAfterUart = heapInternal();

    MediaLinkCore::Io io;
    io.write = ioWrite;
    io.space = ioSpace;
    io.log = ioLog;
    io.ctx = nullptr;
    if (lockFor(cfg::kTaskLockMs)) {
        s_core->begin(io, millis());
        unlock();
    }

    if (xTaskCreatePinnedToCore(taskMain, cfg::kTaskName, cfg::kTaskStackBytes, nullptr, cfg::kTaskPriority, nullptr,
                                cfg::kTaskCore) != pdPASS) {
        Serial.println("[MEDIA] ERROR: task create failed");
        Serial1.end();
        return false;
    }
    s_running = true;
#if MEDIA_LINK_DEBUG
    // Розкладка ціни лінка у внутрішній RAM (байти): ядро+м'ютекс / драйвер UART1 / задача (стек+TCB).
    const uint32_t hEnd = heapInternal();
    Serial.printf("[MEDIA] heap cost: core+mutex=%ld uart1=%ld task=%ld total=%ld (internal free now %lu, largest %lu)\n",
                  static_cast<long>(hStart) - static_cast<long>(hAfterCore),
                  static_cast<long>(hAfterCore) - static_cast<long>(hAfterUart),
                  static_cast<long>(hAfterUart) - static_cast<long>(hEnd), static_cast<long>(hStart) - static_cast<long>(hEnd),
                  static_cast<unsigned long>(hEnd),
                  static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
#else
    (void)hStart;
    (void)hAfterCore;
    (void)hAfterUart;
#endif
    Serial.printf("[MEDIA] started: UART1 TX=GPIO%d RX=GPIO%d, %lu baud, proto %u, core %d, prio %u\n", pins::kUart1Tx,
                  pins::kUart1Rx, static_cast<unsigned long>(cfg::kBaud), static_cast<unsigned>(cfg::kProtoVer),
                  cfg::kTaskCore, static_cast<unsigned>(cfg::kTaskPriority));
#if MEDIA_LINK_TEST
    Serial.println("[MEDIA] test console ON (media.help); it reads Serial: do not enable other Serial tests");
#endif
    return true;
}

bool MediaLink::getState(MediaState& out) {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return false;
    s_core->snapshot(out);
    unlock();
    return true;
}

LinkState MediaLink::linkState() {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return LinkState::Offline;
    const LinkState l = s_core->link();
    unlock();
    return l;
}

bool MediaLink::selectSource(Source src) { return sendCmd(cmdSrc(src)); }
bool MediaLink::play() { return sendCmd(cmd(CmdType::Play)); }
bool MediaLink::pause() { return sendCmd(cmd(CmdType::Pause)); }
bool MediaLink::togglePlayPause() { return sendCmd(cmd(CmdType::Toggle)); }
bool MediaLink::stop() { return sendCmd(cmd(CmdType::Stop)); }
bool MediaLink::next() { return sendCmd(cmd(CmdType::Next)); }
bool MediaLink::prev() { return sendCmd(cmd(CmdType::Prev)); }
bool MediaLink::nextFolder() { return sendCmd(cmd(CmdType::FNext)); }
bool MediaLink::prevFolder() { return sendCmd(cmd(CmdType::FPrev)); }
bool MediaLink::setShuffle(bool on) { return sendCmd(cmdArg(CmdType::Shuf, on ? 1 : 0)); }
bool MediaLink::setRepeat(uint8_t mode) { return sendCmd(cmdArg(CmdType::Rep, mode)); }
bool MediaLink::setScopeFolder(bool folderOnly) { return sendCmd(cmdArg(CmdType::Scope, folderOnly ? 1 : 0)); }
bool MediaLink::setAutostart(bool on) { return sendCmd(cmdArg(CmdType::Autostart, on ? 1 : 0)); }
bool MediaLink::setLevelDb(LvlSlot slot, int db) { return sendCmd(cmdLvl(slot, db)); }
bool MediaLink::btPair() { return sendCmd(cmd(CmdType::BtPair)); }
bool MediaLink::btForget() { return sendCmd(cmd(CmdType::BtForget)); }
bool MediaLink::requestFullState() { return sendCmd(cmd(CmdType::Get)); }

void MediaLink::setInitialValuesProvider(MediaLinkCore::InitialValuesFn fn, void* ctx) {
    s_pendingFn = fn;
    s_pendingCtx = ctx;
    if (s_running && lockFor(cfg::kLockTimeoutMs)) {
        s_core->setInitialValuesProvider(fn, ctx);
        unlock();
    }
}

bool MediaLink::restartHandshake() {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return false;
    s_core->restartHandshake(millis());
    unlock();
    return true;
}

// --- [P8a] Список файлів ---
bool MediaLink::listRead(ListReadFn fn, void* ctx) {
    if (fn == nullptr) return false;
    if (!s_running) {
        static const media_list::MediaListCache kEmpty;  // лінк не запущено: порожній кеш
        fn(kEmpty, ctx);
        return true;
    }
    if (!lockFor(media_list_cfg::kReadLockMs)) return false;
    fn(s_core->listCache(), ctx);
    unlock();
    return true;
}

media_list::PlayFileResult MediaLink::playFile(uint16_t index, uint16_t id, bool hasId) {
    if (!s_running) return media_list::PlayFileResult::NotOnline;
    if (!lockFor(cfg::kLockTimeoutMs)) return media_list::PlayFileResult::QueueFull;  // зайнято -> веб віддасть 503 busy
    const media_list::PlayFileResult r = s_core->playFile(index, id, hasId, millis());
    unlock();
    return r;
}

int32_t MediaLink::currentListIndex() {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return -1;
    const int32_t v = s_core->currentListIndex();
    unlock();
    return v;
}

bool MediaLink::listStats(media_list::Stats& out, media_list::MediaListLoader::State& state) {
    if (!s_running || !lockFor(cfg::kLockTimeoutMs)) return false;
    out = s_core->listLoader().stats();
    state = s_core->listLoader().state();
    unlock();
    return true;
}

#else  // !MEDIA_LINK: заглушки, UART1 не чіпається

bool MediaLink::begin() { return true; }
bool MediaLink::getState(MediaState&) { return false; }
LinkState MediaLink::linkState() { return LinkState::Offline; }
bool MediaLink::selectSource(media_proto::Source) { return false; }
bool MediaLink::play() { return false; }
bool MediaLink::pause() { return false; }
bool MediaLink::togglePlayPause() { return false; }
bool MediaLink::stop() { return false; }
bool MediaLink::next() { return false; }
bool MediaLink::prev() { return false; }
bool MediaLink::nextFolder() { return false; }
bool MediaLink::prevFolder() { return false; }
bool MediaLink::setShuffle(bool) { return false; }
bool MediaLink::setRepeat(uint8_t) { return false; }
bool MediaLink::setScopeFolder(bool) { return false; }
bool MediaLink::setAutostart(bool) { return false; }
bool MediaLink::setLevelDb(media_proto::LvlSlot, int) { return false; }
bool MediaLink::btPair() { return false; }
bool MediaLink::btForget() { return false; }
bool MediaLink::requestFullState() { return false; }
void MediaLink::setInitialValuesProvider(MediaLinkCore::InitialValuesFn, void*) {}
bool MediaLink::restartHandshake() { return false; }
bool MediaLink::listRead(ListReadFn fn, void* ctx) {
    if (fn == nullptr) return false;
    static const media_list::MediaListCache kEmpty;
    fn(kEmpty, ctx);
    return true;
}
media_list::PlayFileResult MediaLink::playFile(uint16_t, uint16_t, bool) { return media_list::PlayFileResult::NotOnline; }
int32_t MediaLink::currentListIndex() { return -1; }
bool MediaLink::listStats(media_list::Stats&, media_list::MediaListLoader::State&) { return false; }

#endif  // MEDIA_LINK

