#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_p3.py — правки P3 (екран Player) для репозиторію audio_controller_ili9341.

Запуск З КОРЕНЯ репозиторію:
    python tools/apply_p3.py --check     # лише перевірити якорі, нічого не писати
    python tools/apply_p3.py             # застосувати (поруч створюється <файл>.bak_p3)

Змінює:
    src/ui/screens.cpp               (основний екран Player, не рахується повним кадром зміна позиції)
    src/config/ua_text_config.h      (тексти Player)
    src/config/web_server_config.h   (web_cfg::kTaskTableEveryMs)
    src/net/web_trace.cpp            (періодична таблиця [TASK] + рядок з RAM)

Правила: кожен фрагмент для заміни має зустрічатись у файлі РІВНО один раз (assert); файл, у якому
правку вже застосовано (маркер [P3]), пропускається (ідемпотентність); стиль переносів рядків (CRLF / LF)
кожного файлу зберігається; запис атомарний (тимчасовий файл + os.replace). Вивід — ASCII.
"""
import os
import sys

CHECK = "--check" in sys.argv
MARK = "[P3]"
ROOT = os.getcwd()


def nl_of(text):
    return "\r\n" if "\r\n" in text else "\n"


def conv(s, nl):
    return s.replace("\r\n", "\n").replace("\n", nl)


def apply_edits(rel, edits):
    path = os.path.join(ROOT, rel)
    if not os.path.isfile(path):
        print("ERROR: no such file: %s (run from the repo root)" % rel)
        return False
    with open(path, "r", encoding="utf-8", newline="") as f:
        text = f.read()
    if MARK in text and "P3_APPLIED" in text:
        print("SKIP  %s (already patched)" % rel)
        return True
    nl = nl_of(text)
    new_text = text
    ok = True
    for i, (old, new) in enumerate(edits, 1):
        o = conv(old, nl)
        n = conv(new, nl)
        cnt = new_text.count(o)
        if cnt != 1:
            print("ERROR %s edit #%d: anchor found %d times (need exactly 1):" % (rel, i, cnt))
            print("      " + o.strip().splitlines()[0][:100].encode("ascii", "replace").decode("ascii"))
            ok = False
            continue
        new_text = new_text.replace(o, n, 1)
    if not ok:
        return False
    if CHECK:
        print("OK    %s (%d edits, anchors unique, newline=%s)" % (rel, len(edits), "CRLF" if nl == "\r\n" else "LF"))
        return True
    with open(path + ".bak_p3", "w", encoding="utf-8", newline="") as f:
        f.write(text)
    tmp = path + ".tmp_p3"
    with open(tmp, "w", encoding="utf-8", newline="") as f:
        f.write(new_text)
    os.replace(tmp, path)
    print("PATCH %s (%d edits)" % (rel, len(edits)))
    return True


# ---------------------------------------------------------------------------------------------
# ua_text_config.h
# ---------------------------------------------------------------------------------------------
UA_OLD = "}  // namespace ua_text\n"
UA_NEW = '''// [P3] Екран Player (P3_APPLIED): тег джерела, тексти станів, помилки модуля (код ERR -> текст).
// Три крапки в «Сканування...» — ASCII: U+2026 у шрифтах немає. Невідомий код ERR — kPlayerErrGeneric.
constexpr const char* kPlayerTagNone = "Player";   // джерело none
constexpr const char* kPlayerTagSd   = "SD";
constexpr const char* kPlayerTagUsb  = "USB";
constexpr const char* kPlayerTagBt   = "BT";       // далі «BT <імʼя>» лише при bt = connected
constexpr const char* kPlayerNoTitle = "-";        // порожня назва треку
constexpr const char* kScanning      = "Сканування...";
constexpr const char* kIncompatible  = "Несумісна версія модуля";   // link == Incompatible (припущення планувальника)
constexpr const char* kPlayerErrGeneric = "Помилка";

struct PlayerErrText {
    const char* code;   // перше поле кадру ERR (UART_CONTRACT.md, розд. 5)
    const char* text;
};
constexpr PlayerErrText kPlayerErr[] = {
    {"no_media",       "Немає носія"},
    {"read_fail",      "Помилка читання"},
    {"decode_fail",    "Помилка декодування"},
    {"too_many_files", "Забагато файлів"},
    {"bad_state",      "Недоступно зараз"},
    {"bt_fail",        "Помилка Bluetooth"},
};
constexpr size_t kPlayerErrCount = sizeof(kPlayerErr) / sizeof(kPlayerErr[0]);

}  // namespace ua_text
'''

# ---------------------------------------------------------------------------------------------
# web_server_config.h
# ---------------------------------------------------------------------------------------------
WS_OLD1 = "constexpr uint32_t kTraceProbeDelayMs   = 5000;  // коли один раз опитати async_tcp / сон Wi-Fi\n"
WS_NEW1 = WS_OLD1 + '''// [P3] P3_APPLIED: повторний друк таблиці [TASK] (стеки задач на вході Player) кожні стільки мс; 0 = лише один раз,
// як раніше. Друкує та сама задача web_trace; при WEB_TRACE = 0 код компілюється геть.
constexpr uint32_t kTaskTableEveryMs  = 30000;
'''
WS_OLD2 = 'static_assert(kTraceTaskStackBytes >= 3072, "trace task stack too small");\n'
WS_NEW2 = WS_OLD2 + 'static_assert(kTaskTableEveryMs == 0 || kTaskTableEveryMs >= 1000, "task table period too short");\n'

# ---------------------------------------------------------------------------------------------
# web_trace.cpp
# ---------------------------------------------------------------------------------------------
WT_OLD1 = "#include <esp_wifi.h>\n"
WT_NEW1 = "#include <esp_heap_caps.h>   // [P3] P3_APPLIED: рядок з вільною внутрішньою RAM у таблиці [TASK]\n#include <esp_wifi.h>\n"
WT_OLD2 = "void dumpTasks() {\n    const UBaseType_t n = uxTaskGetNumberOfTasks();\n"
WT_NEW2 = '''void dumpTasks() {
    // [P3] Заголовок таблиці: вільна внутрішня RAM (для порівняння «до / після» й на вході Player).
    Serial.printf("[TASK] t=%lu internal heap free=%u min=%u largest=%u\\n", static_cast<unsigned long>(millis()),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
    const UBaseType_t n = uxTaskGetNumberOfTasks();
'''
WT_OLD3 = '''    uint32_t underruns = AudioPlayer::bufferUnderrunCount();
    for (;;) {
        // [W1b] 100 мс: і черга рядків, і спостереження за недовантаженням буфера плеєра.
'''
WT_NEW3 = '''    uint32_t underruns = AudioPlayer::bufferUnderrunCount();
    uint32_t lastTable = millis();   // [P3] момент останнього друку таблиці [TASK]
    for (;;) {
        // [P3] Періодична таблиця [TASK] (web_cfg::kTaskTableEveryMs; 0 = лише один раз після старту).
        if (web_cfg::kTaskTableEveryMs > 0 &&
            static_cast<uint32_t>(millis() - lastTable) >= web_cfg::kTaskTableEveryMs) {
            lastTable = millis();
            dumpTasks();
        }
        // [W1b] 100 мс: і черга рядків, і спостереження за недовантаженням буфера плеєра.
'''

# ---------------------------------------------------------------------------------------------
# screens.cpp
# ---------------------------------------------------------------------------------------------
SC_OLD_INC = '''#endif

// [Prompt 11] ВИНЯТОК З ІЗОЛЯЦІЇ: окрім AppState::snapshot(), цей файл читає
'''
SC_NEW_INC = '''#endif

#include "config/player_screen_config.h"   // [P3] P3_APPLIED: розкладка екрана Player
#include "ui/player_view.h"                // [P3] чиста логіка екрана Player

// [Prompt 11] ВИНЯТОК З ІЗОЛЯЦІЇ: окрім AppState::snapshot(), цей файл читає
'''

SC_OLD_MAIN_HDR = "// [S2c1] Основний екран 320×240 (Radio / ExternalInput; Player — заглушка). Порядок шарів: смуга стану,\n"

SC_PLAYER_BLOCK = r'''// ---------------------------------------------------------------------------
// [P3] Екран Player (вхід Player, link == Online). Слоти ті самі, що на екрані радіо: тег джерела (ml::kTagY), назва
// треку (XLarge, marquee s_station), виконавець (Small, marquee s_track), на місці VU — смуга прогресу з часами.
// Чиста логіка — ui/player_view.*; тут адаптер PlayerInfo -> її типи, малювання й візуальний стан (лише display-задача).
// Адаптер нижче використовує імена перелічень із core/media_state.h / media_protocol.h (LinkState::Online /
// Incompatible, media_proto::Source::Sd / Usb / Bt, PlayState::Scan / Play / Pause / Stop, BtStatus::Connected) —
// узято з коментарів player_info.h; при розбіжності виправляти лише ці дві функції.
// ---------------------------------------------------------------------------
namespace pc = player_screen_cfg;

static_assert(player_view::kGlyphW == pc::kGlyphBoxW && player_view::kGlyphH == pc::kGlyphBoxH,
              "glyph size in player_view.h and player_screen_config.h must match");

constexpr uint8_t kPvDirtyTitle    = 1;   // потрібно передати рядки назви
constexpr uint8_t kPvDirtyArtist   = 2;   // ... виконавця / помилки
constexpr uint8_t kPvDirtyProgress = 4;   // ... смуги прогресу (рядки VU)

constexpr player_view::ProgressParams kPvParams = {pc::kMaxExtrapolateMs, pc::kTimeStaleMs, pc::kBackJitterSec};

struct PlayerUi {
    player_view::ErrTracker   err;
    player_view::PosFilter    filter;
    player_view::ProgressView prog;       // що малювалось / малюватиметься цього кадру
    bool                      bannerShown;
    bool                      logLinkValid;   // лог [PLAYER] лише при зміні
    uint8_t                   logLink;
    bool                      logViewValid;
    uint32_t                  logView;
};
PlayerUi s_pv = {};

// Статичні буфери: display-задача єдина, стек екрана не збільшуємо.
char s_pvScratch[sizeof(Marquee::text)];
char s_pvTag[pc::kTagBufBytes];
char s_pvFit[pc::kTagBufBytes + 8];   // fitText: cap >= довжина джерела + 8
char s_pvCount[pc::kCountBufBytes];
char s_pvTime[pc::kTimeBufBytes];

player_view::Src pvSrc(const PlayerInfo& p) {
    switch (p.source) {
        case media_proto::Source::Sd:  return player_view::Src::Sd;
        case media_proto::Source::Usb: return player_view::Src::Usb;
        case media_proto::Source::Bt:  return player_view::Src::Bt;
        default:                       return player_view::Src::None;
    }
}

player_view::Phase pvPhase(const PlayerInfo& p) {
    switch (p.play) {
        case media_proto::PlayState::Scan:  return player_view::Phase::Scan;
        case media_proto::PlayState::Play:  return player_view::Phase::Play;
        case media_proto::PlayState::Pause: return player_view::Phase::Pause;
        case media_proto::PlayState::Stop:  return player_view::Phase::Stop;
        default:                            return player_view::Phase::Idle;
    }
}

// Екран Player закрито (або модуль не Online): наступний показ починається з чистого стану (без старої помилки).
void playerViewIdle() {
    player_view::errReset(s_pv.err);
    player_view::filterReset(s_pv.filter);
    player_view::ProgressView none = {};
    none.permille = -1;
    s_pv.prog         = none;
    s_pv.bannerShown  = false;
    s_pv.logLinkValid = false;
    s_pv.logViewValid = false;
}

// Викликається кожен кадр, поки на екрані основний екран входу Player. Оновлює marquee назви / виконавця й стан
// прогресу; повертає, які рядки екрана змінились (kPvDirty*). Перемальовує екран сам frame().
uint8_t playerViewUpdate(const AppStateData& s, uint32_t now) {
    const PlayerInfo& p = s.player;
#if PLAYER_DEBUG
    if (!s_pv.logLinkValid || s_pv.logLink != static_cast<uint8_t>(p.link)) {
        s_pv.logLinkValid = true;
        s_pv.logLink      = static_cast<uint8_t>(p.link);
        Serial.printf("[PLAYER] ui link=%u online=%d\n", static_cast<unsigned>(s_pv.logLink),
                      p.link == LinkState::Online ? 1 : 0);
    }
#endif
    if (p.link != LinkState::Online) {
        const bool keepLog = s_pv.logLinkValid;
        const uint8_t keepLink = s_pv.logLink;
        playerViewIdle();
        s_pv.logLinkValid = keepLog;   // зміну link логуємо й для Offline
        s_pv.logLink      = keepLink;
        return 0;
    }

    uint8_t dirty = 0;
    const player_view::Src   src = pvSrc(p);
    const player_view::Phase ph  = pvPhase(p);

    // Назва треку; порожня -> прочерк.
    if (player_view::sanitizeText(p.title, s_pvScratch, sizeof(s_pvScratch)) == 0) {
        strlcpy(s_pvScratch, ua_text::kPlayerNoTitle, sizeof(s_pvScratch));
    }
    if (marqueeUpdate(s_station, s_pvScratch, FontSize::XLarge, now)) dirty |= kPvDirtyTitle;

    // Виконавець або короткий показ помилки модуля (реакція лише на зміну errCount).
    const bool banner = player_view::errUpdate(s_pv.err, p.errCount, now, pc::kErrShowMs);
    if (banner) strlcpy(s_pvScratch, player_view::errText(p.errCode), sizeof(s_pvScratch));
    else        player_view::sanitizeText(p.artist, s_pvScratch, sizeof(s_pvScratch));
    if (marqueeUpdate(s_track, s_pvScratch, FontSize::Small, now) || banner != s_pv.bannerShown) {
        dirty |= kPvDirtyArtist;
    }
    s_pv.bannerShown = banner;

    // Смуга прогресу: позицію екстраполює екран (publish робиться лише при зміні дзеркала модуля).
    const uint32_t key = player_view::trackKey(p.trackNo, src, p.title);
    const player_view::ProgressView v =
        player_view::makeProgress(ph, p.posSec, p.durSec, p.timeRxMs, now, s_pv.filter, key, kPvParams);
    if (!player_view::sameProgress(v, s_pv.prog)) dirty |= kPvDirtyProgress;
    s_pv.prog = v;

#if PLAYER_DEBUG
    const uint32_t view = (static_cast<uint32_t>(src) << 8) | (static_cast<uint32_t>(ph) << 4) | (banner ? 1u : 0u);
    if (!s_pv.logViewValid || s_pv.logView != view) {
        s_pv.logViewValid = true;
        s_pv.logView      = view;
        Serial.printf("[PLAYER] ui src=%s phase=%s err=%d\n", player_view::srcName(src), player_view::phaseName(ph),
                      banner ? 1 : 0);
    }
#endif
    return dirty;
}

// Піктограма з ASCII-арту: суцільні відрізки 'X' у рядку -> fillRect висотою 1 px.
void drawGlyph(player_view::Glyph g, int16_t x, int16_t y, uint16_t color) {
    const char* const* rows = player_view::glyphRows(g);
    for (int r = 0; r < player_view::kGlyphH; ++r) {
        const char* row = rows[r];
        int col = 0;
        while (col < player_view::kGlyphW) {
            if (row[col] != 'X') {
                ++col;
                continue;
            }
            const int start = col;
            while (col < player_view::kGlyphW && row[col] == 'X') ++col;
            D::fillRect(static_cast<int16_t>(x + start), static_cast<int16_t>(y + r),
                        static_cast<int16_t>(col - start), 1, color);
        }
    }
}

// Смуга прогресу й часи на місці VU (дані — s_pv.prog, обчислені playerViewUpdate). P3B_APPLIED: доріжка смуги
// малюється ЗАВЖДИ (порожня, поки даних про час немає: BT після підключення, TIME ще не було, Stop / Idle);
// замість невідомого часу — приглушене «--:--».
void drawPlayerProgress() {
    const player_view::ProgressView& v = s_pv.prog;
    if (v.scanning) {
        D::drawText(ua_text::kScanning, pc::kProgX, pc::kScanTextY, FontSize::Small, pc::kColorScan);
        return;
    }
    D::fillRect(pc::kProgX, pc::kProgBarY, pc::kProgW, pc::kProgBarH, pc::kColorBarTrack);
    if (v.hasBar) {
        const int32_t fillW = player_view::progressFillPx(v.permille, pc::kProgW);
        if (fillW > 0) {
            D::fillRect(pc::kProgX, pc::kProgBarY, static_cast<int16_t>(fillW), pc::kProgBarH,
                        v.dim ? pc::kColorBarFillDim : pc::kColorBarFill);
        }
    }
    const uint16_t cTxt = (v.hasTimes && !v.dim) ? pc::kColorTime : pc::kColorTimeDim;
    if (v.hasTimes) player_view::formatTime(v.posSec, s_pvTime, sizeof(s_pvTime));
    else            strlcpy(s_pvTime, pc::kTimeUnknown, sizeof(s_pvTime));
    D::drawText(s_pvTime, pc::kProgX, pc::kProgTimeY, FontSize::Small, cTxt);
    if (v.hasBar) player_view::formatTime(v.durSec, s_pvTime, sizeof(s_pvTime));
    else          strlcpy(s_pvTime, pc::kTimeUnknown, sizeof(s_pvTime));
    const int32_t tw = UiFonts::textWidth(s_pvTime, FontSize::Small);
    D::drawText(s_pvTime, static_cast<int16_t>(pc::kProgRight - tw), pc::kProgTimeY, FontSize::Small, cTxt);
}

// Основний екран Player при link == Online: рядок тега (текст + «n / N» + піктограми), назва, виконавець, прогрес.
void drawPlayerOnline(const AppStateData& s) {
    const PlayerInfo& p = s.player;
    const player_view::Phase ph = pvPhase(p);

    // Піктограми праворуч (слот 0 — мʼют, його малює drawMain): repeat, shuffle, стан.
    player_view::Glyph stateGlyph = player_view::Glyph::Stop;
    uint16_t stateColor           = pc::kColorStateStop;
    switch (ph) {
        case player_view::Phase::Play:  stateGlyph = player_view::Glyph::Play;  stateColor = pc::kColorStatePlay;  break;
        case player_view::Phase::Pause: stateGlyph = player_view::Glyph::Pause; stateColor = pc::kColorStatePause; break;
        case player_view::Phase::Scan:  stateGlyph = player_view::Glyph::Scan;  stateColor = pc::kColorStateScan;  break;
        default:                        break;
    }
    drawGlyph(stateGlyph, pc::glyphX(pc::kSlotState), pc::kIconY, stateColor);
    drawGlyph(player_view::Glyph::Shuffle, pc::glyphX(pc::kSlotShuffle), pc::kIconY,
              p.shuffle ? pc::kColorIconOn : pc::kColorIconOff);
    drawGlyph(p.repeat == 1 ? player_view::Glyph::RepeatOne : player_view::Glyph::Repeat,
              pc::glyphX(pc::kSlotRepeat), pc::kIconY, p.repeat != 0 ? pc::kColorIconOn : pc::kColorIconOff);

    // «n / N» праворуч від тега; тег займає решту ширини до нього.
    int16_t tagRight = pc::kCountRight;
    if (player_view::formatTrackCount(p.trackNo, p.trackTotal, s_pvCount, sizeof(s_pvCount)) > 0) {
        const int32_t cw = UiFonts::textWidth(s_pvCount, FontSize::Tiny);
        const int16_t cx = static_cast<int16_t>(pc::kCountRight - cw);
        D::drawText(s_pvCount, cx, ml::kTagY, FontSize::Tiny, pc::kColorCount);
        tagRight = static_cast<int16_t>(cx - pc::kTagGap);
    }
    player_view::formatTag(pvSrc(p), p.bt == media_proto::BtStatus::Connected, p.btName, s_pvTag, sizeof(s_pvTag));
    fitText(s_pvTag, s_pvFit, sizeof(s_pvFit), FontSize::Tiny, tagRight - ml::kSideMargin);
    D::drawText(s_pvFit, ml::kSideMargin, ml::kTagY, FontSize::Tiny, ml::kColorTag);

    // Назва й виконавець (marquee оновив playerViewUpdate); помилка модуля — бурштиновим на місці виконавця.
    marqueeDraw(s_station, ml::kStationY, FontSize::XLarge, ml::kColorStation);
    marqueeDraw(s_track, ml::kTrackY, FontSize::Small, s_pv.bannerShown ? ml::kColorAmber : c::kColorTrack);
    drawPlayerProgress();
}

'''

SC_NEW_MAIN_HDR = SC_PLAYER_BLOCK + SC_OLD_MAIN_HDR.replace("; Player — заглушка)", "; Player — drawPlayerOnline() [P3])")

SC_OLD_ELSE = '''    } else {
        D::drawText(ua_text::kSourceExternal, ml::kSideMargin, ml::kTagY, FontSize::Tiny, ml::kColorTag);
        fitText(inputName(s), name, sizeof(name), FontSize::XLarge, ml::kContentW);
        const uint16_t color = (s.inputIndex >= 1 && s.inputIndex <= c::kColorInputNameCount)
                                   ? c::kColorInputName[s.inputIndex - 1]
                                   : dc::kColorFg;   // запасний колір, якщо індекс поза таблицею
        D::drawText(name, ml::kSideMargin, ml::kStationY, FontSize::XLarge, color);
        if (player) {
            D::drawText(ua_text::kNoLink, ml::kSideMargin, ml::kTrackY, FontSize::Small, ml::kColorAmber);
        }
    }

    drawVu(vuLitL, vuLitR, peakL, peakR);
'''
SC_NEW_ELSE = '''    } else if (player && s.player.link == LinkState::Online) {
        drawPlayerOnline(s);   // [P3] тег / назва / виконавець / прогрес замість VU
    } else {
        D::drawText(ua_text::kSourceExternal, ml::kSideMargin, ml::kTagY, FontSize::Tiny, ml::kColorTag);
        fitText(inputName(s), name, sizeof(name), FontSize::XLarge, ml::kContentW);
        const uint16_t color = (s.inputIndex >= 1 && s.inputIndex <= c::kColorInputNameCount)
                                   ? c::kColorInputName[s.inputIndex - 1]
                                   : dc::kColorFg;   // запасний колір, якщо індекс поза таблицею
        D::drawText(name, ml::kSideMargin, ml::kStationY, FontSize::XLarge, color);
        if (player) {
            // [P3] Offline / Handshake — «Немає зв'язку»; Incompatible — окремий текст (обидва бурштиновим).
            const char* why = (s.player.link == LinkState::Incompatible) ? ua_text::kIncompatible : ua_text::kNoLink;
            D::drawText(why, ml::kSideMargin, ml::kTrackY, FontSize::Small, ml::kColorAmber);
        }
    }

    if (!player) drawVu(vuLitL, vuLitR, peakL, peakR);   // [P3] на вході Player VU не малюється
'''

SC_OLD_FULL = "    bool full = !s_havePrev || memcmp(&s, &s_prev, sizeof(s)) != 0;\n"
SC_NEW_FULL = '''    // [P3] Позиція / мітка TIME змінюються раз на секунду й самі по собі НЕ мають перемальовувати весь кадр (повний
    // push ~28-37 мс): екран Player екстраполює позицію сам (playerViewUpdate) і позначає лише рядки смуги прогресу.
    // Тому ці два поля в попередньому знімку підміняються поточними перед порівнянням (s_prev далі замінюється на s).
    s_prev.player.posSec   = s.player.posSec;
    s_prev.player.timeRxMs = s.player.timeRxMs;
    bool full = !s_havePrev || memcmp(&s, &s_prev, sizeof(s)) != 0;
'''

SC_OLD_OTA = "    if (otaOnly) markRows(ssc::ota::kProgressBandY, ssc::ota::kProgressBandH);   // [S2c2c]\n"
SC_NEW_OTA = SC_OLD_OTA + '''
    // [P3] Основний екран входу Player: marquee назви / виконавця, помилка модуля й смуга прогресу (раз на секунду
    // позначаються лише рядки VU-смуги; решта кадру ідентична попередньому).
    {
        const bool playerMain = mainScreen && (s.mode == Mode::ExternalInput) && (s.inputIndex == ml::kPlayerInputIndex);
        uint8_t pvDirty = 0;
        if (playerMain) pvDirty = playerViewUpdate(s, now);
        else            playerViewIdle();
        if (pvDirty & kPvDirtyTitle)    markRows(ml::kStationY, dc::kFontXLargePx);
        if (pvDirty & kPvDirtyArtist)   markRows(ml::kTrackY, dc::kFontSmallPx);
        if (pvDirty & kPvDirtyProgress) markRows(ml::kVuLY, ml::kVuBandH);
    }
'''

SCREENS_EDITS = [
    (SC_OLD_INC, SC_NEW_INC),
    (SC_OLD_MAIN_HDR, SC_NEW_MAIN_HDR),
    (SC_OLD_ELSE, SC_NEW_ELSE),
    (SC_OLD_FULL, SC_NEW_FULL),
    (SC_OLD_OTA, SC_NEW_OTA),
]


def main():
    results = [
        apply_edits("src/config/ua_text_config.h", [(UA_OLD, UA_NEW)]),
        apply_edits("src/config/web_server_config.h", [(WS_OLD1, WS_NEW1), (WS_OLD2, WS_NEW2)]),
        apply_edits("src/net/web_trace.cpp", [(WT_OLD1, WT_NEW1), (WT_OLD2, WT_NEW2), (WT_OLD3, WT_NEW3)]),
        apply_edits("src/ui/screens.cpp", SCREENS_EDITS),
    ]
    if not all(results):
        print("FAILED: nothing is half-applied per file (each file is written only if all its anchors matched).")
        sys.exit(1)
    print("DONE" + (" (check only)" if CHECK else ""))


if __name__ == "__main__":
    main()
