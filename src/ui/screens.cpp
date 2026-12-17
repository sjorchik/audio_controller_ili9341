#include "ui/screens.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include <type_traits>

#include "config/defaults.h"
#include "config/display_config.h"
#include "config/eq_config.h"          // [Prompt 49a] eq_cfg::kBandCount / kBandFreqHz (тимчасовий екран EQ)
#include "config/eq_screen_config.h"   // [Prompt 49a/49b] розкладка екрана EQ + Balance
#include "config/screens_config.h"
#include "config/station_list_config.h"   // [S2c2b] розкладка екрана «Список станцій»
#include "config/service_screens_config.h"   // [S2c2c] розкладка WifiSetup / OtaUpdate / IrLearn
#include "audio/vu_source.h"      // [Prompt 17] рівні VU (читаються напряму); [Prompt 48d] + VuSourceLinePath
#include "config/features.h"
#include "config/line_path_config.h"  // [Prompt 48d] LINE_PATH_ENABLE (раніше приходив через adc_vu.h)
#include "core/action_names.h"  // [Prompt 15] ДОДАНО: імена дій (чисті дані)
#include "core/app_state.h"
#include "ui/display.h"
#include "ui/fonts.h"
#include "stations/station_store.h"  // [Prompt 11] ДОДАНО: чисті дані, не залізо
#include "ui/icons.h"
#include <math.h>
#include "config/ua_text_config.h"   // [S2c1] українські тексти основного екрана
#include "core/time_service.h"       // [S2c1] лише читання (getLocal)
#include "core/weather_codes.h"      // [S2c1]
#include "core/weather_service.h"    // [S2c1] лише читання (getStatus)

#if DISPLAY_DEMO
#warning "DISPLAY_DEMO = 1: постав 0 у config/display_config.h, щоб показувати реальні екрани"
#endif

#include "config/player_screen_config.h"   // [P3] P3_APPLIED: розкладка екрана Player
#include "ui/player_view.h"                // [P3] чиста логіка екрана Player
#include "config/file_list_config.h"        // [P17b] розкладка екрана «Список файлів» Player
#include "core/file_list_view.h"            // [P17b] чиста логіка списку (вікно, обрізання імен, лічильник)
#include "core/folder_view.h"               // [P17c2] режим «за папками»
#include "core/media_link.h"                // [P17b] ЛИШЕ читання кешу списку (listRead) і лінку; команд не шле

// [Prompt 11] ВИНЯТОК З ІЗОЛЯЦІЇ: окрім AppState::snapshot(), цей файл читає
// UiFonts/UiIcons і StationStore::count()/get() (список станцій потрібен одразу
// для кількох сусідніх рядків). StationStore — модуль чистих даних, не залізо,
// тож правило «AppController — єдиний власник заліза» не порушується.
// [Prompt 15] Так само читається core/action_names (таблиця імен без стану); стан навчання
// IR береться з AppState (irLearnStatus/irLearnTarget/irLearnConflictWith), не з IrRc5.
// [Prompt 16] Екран Mode::OtaUpdate читає лише AppState.otaProgress.
// [Prompt 23b] Назва входу (лише ExternalInput; з Radio її прибрано в P33) береться з
// AppState.inputName; Settings екрани не читають. Довга назва обрізається fitText() з "..."
// по межі UTF-8-символу.
// [Prompt 28] AppState.offline: замість Wi-Fi-індикатора у верхній панелі — текст "offline" (Tiny);
// на екрані WifiSetup — підказка "OK: work offline"; AppState.restarting — екран "Restarting...".
// [S2c2b] Спливні вікна гучності / балансу прибрано (рішення власника): гучність видно лише на основному екрані,
// баланс — лише на екрані EQ + Balance. Статус-рядок з ціллю енкодера (drawStatusRow) прибрано.
// [S2c3] Журнал змін P33–P49a (старі екрани Radio / ExternalInput 320×170 з рядком іконок, «Маяк-233», спливні
// цифри, тимчасовий текстовий екран EQ) прибрано: цих екранів у коді більше немає. Актуальні екрани — нижче й у config/.
// Збережено лише те, що досі діє: назва входу береться з AppState.inputName; довгі рядки обрізає fitText() з "..."
// по межі UTF-8-символу; три крапки в статусах — ASCII "..." (U+2026 немає у шрифті).
// [Prompt 49b] Екран «EQ + Balance» — вертикальні стовпчики (смуги EQ + баланс), розкладка в
// config/eq_screen_config.h; читає лише AppState (eqSelected, eqGainsDb, balanceDb, inputName).
// [E4] Екран «EQ + Balance»: 10 смуг (eq_cfg::kBandCount, набір частот EQ_BAND_SET) + баланс = 11 колонок по 27 px. Підписи
// частот формуються з eq_cfg::kBandFreqHz (formatBandLabel); значення підбирають кегль і знак за шириною колонки
// (fitBandValue). Читає лише AppState, як і раніше.
// [Prompt 17] ВИНЯТОК З ІЗОЛЯЦІЇ: рівні VU беруться напряму з VuSourceDecodedPcm::read() (з
// частотою кадру), МИНАЮЧИ AppState; AppStateData.vuLeft/vuRight не використовуються.

// [S2c1] Основний екран (Mode::Radio / Mode::ExternalInput, включно з Computer / Aux / Player) малюється на
// ВСЮ панель 320×240 (screens_cfg::main_layout): смуга стану, годинник і дата (TimeService::getLocal),
// погода (WeatherService::getStatus, раз на секунду, без мережі), тег джерела, назва станції / входу,
// рядок треку, VU L / R і число гучності. Старі drawRadio / drawExternal / верхня смуга іконок / «Маяк-233»
// прибрано. [S2c2c] Усі екрани (включно зі Standby, WifiSetup, OtaUpdate, IrLearn, «Restarting...») — на всю панель
// 320×240; розкладка службових екранів — config/service_screens_config.h.
// Часткова передача: якщо змінились лише VU і / або рядки marquee, на панель іде лише смуга з цими
// рядками (DisplayManager::setPushBand), інакше весь кадр. Мова написів основного екрана — українська
// (рішення власника 2026-11-27); «Restarting...», EQ, список станцій тощо — як раніше.
// [S2c2a] Екран «EQ + Balance» (Mode::Menu + MenuContext::EqBalance) теж виводиться на ВСЮ панель 320×240
// (як усі екрани; [S2c3] 170-рядковий режим DisplayManager прибрано): шапка-смуга з назвою входу, показник вибраної смуги (частота й значення в дБ),
// вищі стовпчики; розкладка й кольори — config/eq_screen_config.h (палітра з main_layout). Поведінку (вибір, діапазон,
// таймаути) не змінено.
// [S2c2b] «Список станцій» (Mode::Menu + MenuContext::StationList) теж на ВСЮ панель 320×240: шапка-смуга «Станції»,
// 8 рядків, виділений рядок, позначка станції, що грає; розкладка — config/station_list_config.h.

namespace {

using D = DisplayManager;
namespace c = screens_cfg;
namespace dc = display_cfg;
namespace ml = screens_cfg::main_layout;
namespace slc = station_list_cfg;           // [S2c2b] список станцій 320×240
namespace ssc = service_screen_cfg;         // [S2c2c] службові екрани 320×240 (WifiSetup / OtaUpdate / IrLearn)

static_assert(std::is_trivially_copyable<AppStateData>::value,
              "AppStateData має бути POD для memcmp");

// ---------------------------------------------------------------------------
// Стан UI (лише візуальний, не частина AppStateData)
// ---------------------------------------------------------------------------
struct Marquee {
    char     text[128];
    int32_t  textW;
    int32_t  offset;
    uint32_t lastStepMs;
    uint32_t holdUntilMs;
    bool     atEnd;
    bool     seeded;
};

Marquee s_station = {};
Marquee s_track   = {};   // [Prompt 33] обʼєднаний рядок «метадані / статус»

// [Prompt 33] Остання побачена станція: зміна індексу скидає s_track на початок, навіть якщо
// текст рядка (напр. статус) лишився тим самим.
bool     s_trackStationKnown = false;
uint16_t s_trackStation      = 0;

// [Prompt 17] VU: джерело (читає лише display-задача) і кількість засвічених сегментів
// минулого кадру (перемальовуємо, лише коли вона змінилась).
// [Prompt 34] + утримання піку по каналах (лише UI) і попередньо обчислені мітки шкали.
VuSourceDecodedPcm s_vu;
VuSourceLinePath s_vuLine;   // [Prompt 48d] VU зовнішніх входів (будь-який логічний вхід >= 1) зі line_path
int s_vuLitL = 0;
int s_vuLitR = 0;
int s_vuPeakDrawnL = 0;   // [Prompt 34] пік, намальований минулого кадру
int s_vuPeakDrawnR = 0;

struct VuPeak {
    int      seg;           // кількість сегментів піку (0 = немає; пік = сегмент з індексом seg-1)
    uint32_t holdUntilMs;   // до цього моменту пік утримується
    uint32_t lastFallMs;    // момент останнього кроку спаду
};
VuPeak s_peakL = {};
VuPeak s_peakR = {};

// [S2c1] Знімки даних основного екрана (лише UI). Порівнюються memcmp, тож структури обнуляються (memset)
// перед заповненням; зміна знімка = потрібен повний вивід кадру.
struct ClockView {
    bool valid;
    char time[8];    // "HH:MM" або "--:--"
    char date[40];   // "пт, 27 листопада" або «Час невідомий»
};
struct WeatherView {
    bool    set;     // місто задано
    bool    valid;   // є дані для цього міста
    bool    stale;   // дані старші за ml::kWeatherStaleMs
    bool    isDay;
    int16_t temp;    // °C, округлено
    int16_t windDm;  // вітер, дм/с (м/с * 10)
    uint8_t humidity;   // %
    uint16_t pressureMm;    // [S2b3] мм рт. ст. (з гПа сервісу); 0 = немає даних
    int16_t  windDirDeg;    // напрямок «звідки», 0..359; -1 = немає даних
    uint8_t cond;    // weather::Condition
    char    city[weather_cfg::kNameBytes];
};
ClockView   s_clock = {};
WeatherView s_wx    = {};
bool     s_clockPolled   = false;
bool     s_weatherPolled = false;
uint32_t s_clockNextMs   = 0;
uint32_t s_weatherNextMs = 0;
int      s_wifiBarsDrawn = -1;   // s_wifiBars, врахований у останньому кадрі

// [Prompt 36] Кількість «рисок» іконки Wi-Fi (0 = не підключено), стан гістерезису лише в UI.
uint8_t s_wifiBars = 0;
constexpr uint8_t kWifiBarsFull = 3;

AppStateData s_prev;            // попередній знімок
bool         s_havePrev = false;
bool         s_modeKnown = false;
Mode         s_prevMode = Mode::Standby;
uint8_t      s_savedBrightness = defaults::kDefaultBrightness;

// ---------------------------------------------------------------------------
// Marquee
// ---------------------------------------------------------------------------
// Повертає true, якщо вигляд змінився (новий текст або зсув) і потрібен кадр.
bool marqueeUpdate(Marquee& m, const char* src, FontSize size, uint32_t now) {
    if (!m.seeded || strcmp(m.text, src) != 0) {
        strlcpy(m.text, src, sizeof(m.text));
        m.textW       = m.text[0] ? UiFonts::textWidth(m.text, size) : 0;
        m.offset      = 0;
        m.lastStepMs  = now;
        m.holdUntilMs = now + c::kMarqueeEdgePauseMs;
        m.atEnd       = false;
        m.seeded      = true;
        return true;
    }
    if (m.textW <= c::kContentW) return false;

    if (static_cast<int32_t>(now - m.holdUntilMs) < 0) {   // пауза
        m.lastStepMs = now;
        return false;
    }
    if (m.atEnd) {                                          // кінець -> початок
        m.offset      = 0;
        m.atEnd       = false;
        m.holdUntilMs = now + c::kMarqueeEdgePauseMs;
        m.lastStepMs  = now;
        return true;
    }
    const uint32_t steps = (now - m.lastStepMs) / c::kMarqueeStepMs;
    if (steps == 0) return false;
    m.lastStepMs += steps * c::kMarqueeStepMs;
    m.offset += static_cast<int32_t>(steps) * c::kMarqueeStepPx;
    const int32_t maxOff = m.textW - c::kContentW;
    if (m.offset >= maxOff) {
        m.offset      = maxOff;
        m.atEnd       = true;
        m.holdUntilMs = now + c::kMarqueeEdgePauseMs;
    }
    return true;
}

// DisplayManager не має clip-прямокутника: текст малюється зі зсувом, а потім
// бічні поля перекриваються кольором фону. Тому рядок marquee має займати
// всю ширину екрана без іншого вмісту.
void marqueeDraw(const Marquee& m, int16_t y, FontSize size, uint16_t color) {
    if (!m.text[0]) return;
    const bool scrolling = m.textW > c::kContentW;
    const int16_t x = static_cast<int16_t>(c::kMargin - (scrolling ? m.offset : 0));
    D::drawText(m.text, x, y, size, color);
    if (scrolling) {
        const int16_t h = static_cast<int16_t>(UiFonts::lineHeight(size));
        D::fillRect(0, y, c::kMargin, h, dc::kColorBg);
        D::fillRect(c::kW - c::kMargin, y, c::kMargin, h, dc::kColorBg);
    }
}

// ---------------------------------------------------------------------------
// Допоміжні малювання
// ---------------------------------------------------------------------------
void drawCentered(const char* text, int16_t y, FontSize size, uint16_t color) {
    int32_t x = (c::kW - UiFonts::textWidth(text, size)) / 2;
    if (x < 0) x = 0;
    D::drawText(text, static_cast<int16_t>(x), y, size, color);
}

// Вписує src у maxW пікселів: за потреби обрізає по межі UTF-8-символу й додає
// "...". out має вміщати кінцевий текст: cap >= sizeof(Station::name) + 8.
void fitText(const char* src, char* out, size_t cap, FontSize size, int32_t maxW) {
    strlcpy(out, src, cap);
    if (UiFonts::textWidth(out, size) <= maxW) return;
    size_t len = strlen(src);
    while (len > 0) {
        --len;
        while (len > 0 && (static_cast<uint8_t>(src[len]) & 0xC0) == 0x80) --len;
        memcpy(out, src, len);
        strcpy(out + len, "...");
        if (UiFonts::textWidth(out, size) <= maxW) return;
    }
}

// [Prompt 23b] Назва входу береться з AppState.inputName (її вирішує AppController: користувацька
// з налаштувань, запасно defaults::kInputNames). Тут лише останній запасний варіант на випадок
// порожнього поля (нульовий AppState до першої публікації): типова назва за індексом або "Input".
// [Prompt 33] Використовується лише екраном ExternalInput.
const char* inputName(const AppStateData& s) {
    if (s.inputName[0] != '\0') return s.inputName;
    return (s.inputIndex < defaults::kInputCount) ? defaults::kInputNames[s.inputIndex] : "Input";
}

// Буфер під fitText для назви входу: cap >= sizeof(inputName) + 8.
constexpr size_t kInputFitCap = kInputNameMax + 8;

// [Prompt 36] Оновлює s_wifiBars за знімком. Без звʼязку — 0. Підключено, але RSSI невідомий —
// лишається попереднє значення (початково повна іконка, як було до P36). Далі гістерезис.
int wifiBarThreshold(uint8_t bars) {
    return bars >= 3 ? c::kWifiRssiBar3Db : c::kWifiRssiBar2Db;   // для bars = 3 і 2
}

void wifiBarsUpdate(const AppStateData& s) {
    if (!s.wifiConnected) {
        s_wifiBars = 0;
        return;
    }
    if (s.wifiRssi >= 0) {   // RSSI ще невідомий
        if (s_wifiBars == 0) s_wifiBars = kWifiBarsFull;
        return;
    }
    const int r = s.wifiRssi;
    if (s_wifiBars == 0) {   // перше значення: без гістерезису
        s_wifiBars = (r >= c::kWifiRssiBar3Db) ? 3 : (r >= c::kWifiRssiBar2Db) ? 2 : 1;
        return;
    }
    const int half = c::kWifiRssiHystDb / 2;
    while (s_wifiBars < 3 && r >= wifiBarThreshold(static_cast<uint8_t>(s_wifiBars + 1)) + half) {
        ++s_wifiBars;
    }
    while (s_wifiBars > 1 && r < wifiBarThreshold(s_wifiBars) - half) {
        --s_wifiBars;
    }
}

// [S2c1] Чи настав час чергового опитування (самосинхронізація: після довгої перерви — одразу).
bool pollDue(bool& polled, uint32_t& nextMs, uint32_t periodMs, uint32_t now) {
    if (polled && static_cast<int32_t>(now - nextMs) < 0) return false;
    polled = true;
    nextMs = now + periodMs;
    return true;
}

// [S2c1] Оновлює s_clock з TimeService (неблокуюче). true — знімок змінився (потрібен кадр).
bool clockUpdate(uint32_t now) {
    if (!pollDue(s_clockPolled, s_clockNextMs, ml::kClockPollMs, now)) return false;
    ClockView v;
    memset(&v, 0, sizeof(v));
    tm lt;
    if (TimeService::getLocal(lt)) {
        v.valid = true;
        snprintf(v.time, sizeof(v.time), "%02u:%02u", static_cast<unsigned>(lt.tm_hour % 24),
                 static_cast<unsigned>(lt.tm_min % 60));
        const int wd = (lt.tm_wday >= 0 && lt.tm_wday < 7) ? lt.tm_wday : 0;
        const int mo = (lt.tm_mon >= 0 && lt.tm_mon < 12) ? lt.tm_mon : 0;
        snprintf(v.date, sizeof(v.date), "%s, %d %s", ua_text::kDayShort[wd], lt.tm_mday,
                 ua_text::kMonthGen[mo]);
    } else {
        strlcpy(v.time, ua_text::kClockUnknown, sizeof(v.time));
        strlcpy(v.date, ua_text::kTimeUnknown, sizeof(v.date));
    }
    if (memcmp(&v, &s_clock, sizeof(v)) == 0) return false;
    s_clock = v;
    return true;
}

// [S2c1] Оновлює s_wx зі знімка WeatherService (м'ютекс на мікросекунди, без мережі). true — змінилось.
bool weatherUpdate(uint32_t now) {
    if (!pollDue(s_weatherPolled, s_weatherNextMs, ml::kWeatherPollMs, now)) return false;
    WeatherService::Status st;
    if (!WeatherService::getStatus(st)) return false;   // м'ютекс зайнятий: лишаємо попередній знімок
    WeatherView v;
    memset(&v, 0, sizeof(v));
    v.set = st.loc.set;
    strlcpy(v.city, st.loc.name, sizeof(v.city));
    v.valid = st.valid;
    if (st.valid) {
        long t = lroundf(st.cur.tempC);
        if (t < -99) t = -99;
        if (t > 99) t = 99;
        v.temp  = static_cast<int16_t>(t);
        long wd = lroundf(st.cur.windMs * 10.0f);
        if (wd < 0) wd = 0;
        if (wd > 999) wd = 999;
        v.windDm    = static_cast<int16_t>(wd);
        v.humidity  = st.cur.humidity > 100 ? 100 : st.cur.humidity;
        // [S2b3] Тиск: сервіс віддає гПа (0 = немає даних), екран показує мм рт. ст.
        v.pressureMm  = (st.cur.pressureHpa > 0)
                            ? static_cast<uint16_t>(lroundf(st.cur.pressureHpa * weather_cfg::kHpaToMmHg))
                            : 0;
        v.windDirDeg  = st.cur.windDirDeg;
        v.isDay = st.cur.isDay;
        v.cond  = static_cast<uint8_t>(weather::category(st.cur.code, st.cur.isDay));
        v.stale = (st.ageMs != WeatherService::kNoAge) && (st.ageMs > ml::kWeatherStaleMs);
    }
    if (memcmp(&v, &s_wx, sizeof(v)) == 0) return false;
    s_wx = v;
    return true;
}

// [S2c1] VU: два рядки L / R (сегменти зелений -> бурштиновий -> червоний), число гучності праворуч.
// Сегмент i світиться, коли i < lit; пік — окремий яскравий сегмент peak-1. Кожен сегмент — окремий
// fillRect (між ними проміжок кольору тла). ENABLE_VU == 0: порожня рамка.
#if ENABLE_VU
int vuToSegments(float level) {
    int n = static_cast<int>(level * ml::kVuSegments + 0.5f);
    if (n < 0) n = 0;
    if (n > ml::kVuSegments) n = ml::kVuSegments;
    return n;
}

// Один крок утримання піку: нове значення >= піку — пік піднімається й утримується; після
// kVuPeakHoldMs спадає на сегмент за kVuPeakFallMs, але не нижче поточного рівня.
void vuPeakUpdate(VuPeak& p, int lit, uint32_t now) {
    if (lit >= p.seg) {
        p.seg         = lit;
        p.holdUntilMs = now + ml::kVuPeakHoldMs;
        p.lastFallMs  = p.holdUntilMs;
        return;
    }
    if (static_cast<int32_t>(now - p.holdUntilMs) < 0) return;   // ще утримується
    const uint32_t steps = (now - p.lastFallMs) / ml::kVuPeakFallMs;
    if (steps == 0) return;
    p.lastFallMs += steps * ml::kVuPeakFallMs;
    p.seg = (steps >= static_cast<uint32_t>(p.seg - lit)) ? lit : p.seg - static_cast<int>(steps);
}

void vuPeakReset(VuPeak& p) {
    p.seg         = 0;
    p.holdUntilMs = 0;
    p.lastFallMs  = 0;
}

void drawVuBar(int16_t y, int lit, int peak) {
    const int peakIdx = peak - 1;   // -1, якщо піку немає
    for (uint8_t i = 0; i < ml::kVuSegments; ++i) {
        const bool on = (i < lit) || (static_cast<int>(i) == peakIdx);
        uint16_t color;
        if (i >= ml::kVuRedSeg)        color = on ? ml::kColorVuRed   : ml::kColorVuRedOff;
        else if (i >= ml::kVuAmberSeg) color = on ? ml::kColorVuAmber : ml::kColorVuAmberOff;
        else                           color = on ? ml::kColorVuGreen : ml::kColorVuGreenOff;
        const int16_t x = static_cast<int16_t>(ml::kVuBarX + i * ml::kVuSegPitch);
        D::fillRect(x, y, ml::kVuSegW, ml::kVuBarH, color);
    }
}
#endif

void drawVu(int litL, int litR, int peakL, int peakR) {
#if ENABLE_VU
    drawVuBar(ml::kVuLY, litL, peakL);
    drawVuBar(ml::kVuRY, litR, peakR);
    const int16_t dy = static_cast<int16_t>((ml::kVuBarH - dc::kFontTinyPx) / 2);
    D::drawText("L", ml::kVuLabelX, static_cast<int16_t>(ml::kVuLY + dy), FontSize::Tiny, ml::kColorVuLabel);
    D::drawText("R", ml::kVuLabelX, static_cast<int16_t>(ml::kVuRY + dy), FontSize::Tiny, ml::kColorVuLabel);
#else
    (void)litL;
    (void)litR;
    (void)peakL;
    (void)peakR;
    D::drawRect(ml::kVuBarX, ml::kVuLY, ml::kVuUsedW, ml::kVuBandH, c::kColorDim);
#endif
}

// [S2c1] Заповнений круг рядками (DisplayManager не має кіл): 2r+1 вузьких fillRect; r <= ~12.
void fillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    for (int16_t dy = -r; dy <= r; ++dy) {
        int16_t dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) ++dx;
        D::fillRect(static_cast<int16_t>(cx - dx), static_cast<int16_t>(cy + dy),
                    static_cast<int16_t>(2 * dx + 1), 1, color);
    }
}

// Лінія завтовшки 2 px (дві сусідні вертикалі).
void drawLine2(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
    D::drawLine(x0, y0, x1, y1, color);
    D::drawLine(static_cast<int16_t>(x0 + 1), y0, static_cast<int16_t>(x1 + 1), y1, color);
}

// Хмарка в рамці 32×20 (x, y — лівий верх): три круги й пласка основа.
void drawCloud(int16_t x, int16_t y, uint16_t color) {
    fillCircle(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 12), 7, color);
    fillCircle(static_cast<int16_t>(x + 17), static_cast<int16_t>(y + 8), 8, color);
    fillCircle(static_cast<int16_t>(x + 25), static_cast<int16_t>(y + 12), 6, color);
    D::fillRect(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 12), 17, 8, color);
}

// Сонце: круг радіуса r і (за потреби) 8 променів.
void drawSun(int16_t cx, int16_t cy, int16_t r, bool rays, uint16_t color) {
    fillCircle(cx, cy, r, color);
    if (!rays) return;
    const int16_t in = static_cast<int16_t>(r + 4);
    const int16_t out = static_cast<int16_t>(r + 8);
    const int16_t din = static_cast<int16_t>(in * 7 / 10);
    const int16_t dout = static_cast<int16_t>(out * 7 / 10);
    D::drawLine(static_cast<int16_t>(cx + in), cy, static_cast<int16_t>(cx + out), cy, color);
    D::drawLine(static_cast<int16_t>(cx - in), cy, static_cast<int16_t>(cx - out), cy, color);
    D::drawLine(cx, static_cast<int16_t>(cy + in), cx, static_cast<int16_t>(cy + out), color);
    D::drawLine(cx, static_cast<int16_t>(cy - in), cx, static_cast<int16_t>(cy - out), color);
    D::drawLine(static_cast<int16_t>(cx + din), static_cast<int16_t>(cy + din),
                static_cast<int16_t>(cx + dout), static_cast<int16_t>(cy + dout), color);
    D::drawLine(static_cast<int16_t>(cx - din), static_cast<int16_t>(cy + din),
                static_cast<int16_t>(cx - dout), static_cast<int16_t>(cy + dout), color);
    D::drawLine(static_cast<int16_t>(cx + din), static_cast<int16_t>(cy - din),
                static_cast<int16_t>(cx + dout), static_cast<int16_t>(cy - dout), color);
    D::drawLine(static_cast<int16_t>(cx - din), static_cast<int16_t>(cy - din),
                static_cast<int16_t>(cx - dout), static_cast<int16_t>(cy - dout), color);
}

// Місяць: круг і зміщений круг кольору тла (серп відкритий угору-вправо).
void drawMoon(int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    fillCircle(cx, cy, r, color);
    fillCircle(static_cast<int16_t>(cx + r / 2 + 1), static_cast<int16_t>(cy - r / 3), static_cast<int16_t>(r - 1),
               ml::kColorBg);
}

// [S2c1] Іконка погоди 36×36 з примітивів (x, y — лівий верх). stale — усе приглушеним кольором.
// isDay впливає на Clear / PartlyCloudy (сонце / місяць).
void drawWeatherIcon(weather::Condition cond, bool isDay, bool stale, int16_t x, int16_t y) {
    const uint16_t sun   = stale ? ml::kColorWxStale : ml::kColorSun;
    const uint16_t moon  = stale ? ml::kColorWxStale : ml::kColorMoon;
    const uint16_t cl    = stale ? ml::kColorWxStale : ml::kColorCloudLight;
    const uint16_t cd    = stale ? ml::kColorWxStale : ml::kColorCloudDark;
    const uint16_t rain  = stale ? ml::kColorWxStale : ml::kColorRain;
    const uint16_t snow  = stale ? ml::kColorWxStale : ml::kColorSnow;
    const uint16_t bolt  = stale ? ml::kColorWxStale : ml::kColorBolt;
    const uint16_t fog   = stale ? ml::kColorWxStale : ml::kColorFog;
    switch (cond) {
        case weather::Condition::Clear:
            if (isDay) drawSun(static_cast<int16_t>(x + 18), static_cast<int16_t>(y + 18), 8, true, sun);
            else       drawMoon(static_cast<int16_t>(x + 18), static_cast<int16_t>(y + 18), 11, moon);
            break;
        case weather::Condition::PartlyCloudy:
            if (isDay) drawSun(static_cast<int16_t>(x + 13), static_cast<int16_t>(y + 12), 6, true, sun);
            else       drawMoon(static_cast<int16_t>(x + 13), static_cast<int16_t>(y + 12), 8, moon);
            drawCloud(static_cast<int16_t>(x + 4), static_cast<int16_t>(y + 14), cl);
            break;
        case weather::Condition::Cloudy:
            drawCloud(static_cast<int16_t>(x + 4), static_cast<int16_t>(y + 4), cd);
            drawCloud(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 14), cl);
            break;
        case weather::Condition::Fog:
            drawCloud(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), cd);
            for (int16_t i = 0; i < 3; ++i) {
                D::fillRect(static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 25 + i * 4), 30, 2, fog);
            }
            break;
        case weather::Condition::Drizzle:
            drawCloud(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 4), cl);
            for (int16_t i = 0; i < 4; ++i) {
                D::fillRect(static_cast<int16_t>(x + 7 + i * 7), static_cast<int16_t>(y + 27 + ((i & 1) ? 4 : 0)),
                            2, 3, rain);
            }
            break;
        case weather::Condition::Rain:
            drawCloud(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), cl);
            for (int16_t i = 0; i < 4; ++i) {
                const int16_t x0 = static_cast<int16_t>(x + 9 + i * 7);
                drawLine2(static_cast<int16_t>(x0 + 3), static_cast<int16_t>(y + 25), x0, static_cast<int16_t>(y + 34), rain);
            }
            break;
        case weather::Condition::Snow:
            drawCloud(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), cl);
            for (int16_t i = 0; i < 3; ++i) {
                const int16_t fx = static_cast<int16_t>(x + 9 + i * 9);
                const int16_t fy = static_cast<int16_t>(y + 30);
                D::drawLine(static_cast<int16_t>(fx - 3), fy, static_cast<int16_t>(fx + 3), fy, snow);
                D::drawLine(fx, static_cast<int16_t>(fy - 3), fx, static_cast<int16_t>(fy + 3), snow);
                D::drawLine(static_cast<int16_t>(fx - 2), static_cast<int16_t>(fy - 2),
                            static_cast<int16_t>(fx + 2), static_cast<int16_t>(fy + 2), snow);
                D::drawLine(static_cast<int16_t>(fx - 2), static_cast<int16_t>(fy + 2),
                            static_cast<int16_t>(fx + 2), static_cast<int16_t>(fy - 2), snow);
            }
            break;
        case weather::Condition::Thunder:
            drawCloud(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), cd);
            drawLine2(static_cast<int16_t>(x + 20), static_cast<int16_t>(y + 21), static_cast<int16_t>(x + 14),
                      static_cast<int16_t>(y + 29), bolt);
            drawLine2(static_cast<int16_t>(x + 14), static_cast<int16_t>(y + 29), static_cast<int16_t>(x + 19),
                      static_cast<int16_t>(y + 29), bolt);
            drawLine2(static_cast<int16_t>(x + 19), static_cast<int16_t>(y + 29), static_cast<int16_t>(x + 15),
                      static_cast<int16_t>(y + 35), bolt);
            break;
        case weather::Condition::Unknown:
        default: {
            const int32_t w = UiFonts::textWidth("?", FontSize::Large);
            D::drawText("?", static_cast<int16_t>(x + (ml::kWeatherIconSize - w) / 2),
                        static_cast<int16_t>(y + (ml::kWeatherIconSize - dc::kFontLargePx) / 2), FontSize::Large,
                        ml::kColorWxState);
            break;
        }
    }
}

// [S2c1] Стрілка напрямку вітру з ліній (дрібна). deg — метеорологічний напрямок «ЗВІДКИ» (0 = північний,
// за годинниковою); стрілка показує, КУДИ дме (deg + 180). deg < 0 (даних немає) — маленька крапка.
void drawWindArrow(int16_t cx, int16_t cy, int16_t r, int16_t deg, uint16_t color) {
    if (deg < 0) {
        fillCircle(cx, cy, 1, color);
        return;
    }
    const float a  = (static_cast<float>(deg) + 180.0f) * 0.01745329f;
    const float dx = sinf(a);     // одиничний вектор «куди» в координатах екрана (y вниз)
    const float dy = -cosf(a);
    const auto px = [&](float k) { return static_cast<int16_t>(cx + lroundf(dx * k)); };
    const auto py = [&](float k) { return static_cast<int16_t>(cy + lroundf(dy * k)); };
    const int16_t tx = px(r);
    const int16_t ty = py(r);
    D::drawLine(px(-r), py(-r), tx, ty, color);
    // Два «крила» наконечника: назад від вістря, повернуті на ±35°.
    const float cs = 0.819f;
    const float sn = 0.574f;
    const float bx = -dx;
    const float by = -dy;
    const float wl = static_cast<float>(r) * 0.7f;
    D::drawLine(tx, ty, static_cast<int16_t>(tx + lroundf((bx * cs - by * sn) * wl)),
                static_cast<int16_t>(ty + lroundf((bx * sn + by * cs) * wl)), color);
    D::drawLine(tx, ty, static_cast<int16_t>(tx + lroundf((bx * cs + by * sn) * wl)),
                static_cast<int16_t>(ty + lroundf((-bx * sn + by * cs) * wl)), color);
}

// [S2c1] Смуга стану: іконка Wi-Fi за RSSI (s_wifiBars) і SSID ліворуч, IP праворуч. Офлайн — «offline»;
// немає звʼязку — червона WifiOff і «Connecting...»; AP на основному екрані без тексту (екран AP — WifiSetup).
// Іконка мʼюту тут НЕ малюється (вона в зоні гучності).
constexpr size_t kStatusFitCap = sizeof(AppStateData::wifiSsid) + 8;   // запас під "..." для fitText

void drawStatusBar(const AppStateData& s) {
    D::fillRect(0, 0, ml::kPanelW, ml::kStatusH, ml::kColorStatusBg);
    if (s.offline) {
        D::drawText("offline", static_cast<int16_t>(ml::kStatusIconX + 2), ml::kStatusTextY, FontSize::Tiny,
                    c::kColorAccent);
        return;
    }
    const IconId icon = s.wifiConnected
                            ? UiIcons::wifiForBars(s_wifiBars ? s_wifiBars : kWifiBarsFull)
                            : IconId::WifiOff;
    D::drawIcon(icon, ml::kStatusIconX, ml::kStatusIconY, s.wifiConnected ? dc::kColorFg : c::kColorBad);
    if (s.wifiApMode) return;
    if (!s.wifiConnected) {
        D::drawText("Connecting...", ml::kStatusTextX, ml::kStatusTextY, FontSize::Tiny, ml::kColorStatusText);
        return;
    }
    int32_t ipW = 0;
    if (s.wifiIp[0] != '\0') {
        ipW = UiFonts::textWidth(s.wifiIp, FontSize::Tiny);
        D::drawText(s.wifiIp, static_cast<int16_t>(ml::kRightX - ipW), ml::kStatusTextY, FontSize::Tiny,
                    ml::kColorStatusText);
    }
    const int32_t ssidMaxW = ml::kRightX - ml::kStatusTextX - (ipW > 0 ? ipW + ml::kStatusGap : 0);
    if (s.wifiSsid[0] != '\0' && ssidMaxW > 0) {
        char line[kStatusFitCap];
        fitText(s.wifiSsid, line, sizeof(line), FontSize::Tiny, ssidMaxW);
        D::drawText(line, ml::kStatusTextX, ml::kStatusTextY, FontSize::Tiny, ml::kColorStatusText);
    }
}

// [S2c1] Годинник (FontSize::Clock, за ВЕРХОМ цифр) і дата під ним. Час недійсний — «--:--» і «Час невідомий».
void drawClockBlock() {
    const bool ok = s_clock.valid;
    // Цифри й дата центруються по осі блоку годинника (ml::kClockCenterX).
    const int32_t tw = UiFonts::textWidth(s_clock.time, FontSize::Clock);
    D::drawText(s_clock.time, static_cast<int16_t>(ml::kClockCenterX - tw / 2), ml::kClockFontY, FontSize::Clock,
                ok ? ml::kColorClock : ml::kColorClockDim);
    char date[sizeof(ClockView::date) + 8];
    fitText(s_clock.date, date, sizeof(date), FontSize::Small, ml::kClockBlockW);
    const int32_t dw = UiFonts::textWidth(date, FontSize::Small);
    D::drawText(date, static_cast<int16_t>(ml::kClockCenterX - dw / 2), ml::kDateY, FontSize::Small,
                ok ? ml::kColorDate : ml::kColorAmber);
}

// [S2c1] Погода: іконка за weather::category, температура (XLarge, праворуч), місто (Small), стан (Tiny).
// Немає міста — «--°» і «Місто не задано»; місто є, даних нема — «--°», назва міста й «Немає даних»;
// дані застаріли — усе приглушеним кольором. Мінус — ASCII '-' (U+2212 у шрифті немає).
constexpr size_t kWxFitCap = 64;

void drawWeatherBlock() {
    const WeatherView& w = s_wx;
    const bool show = w.set && w.valid;
    const bool dim  = !show || w.stale;
    const uint16_t cCity  = dim ? ml::kColorWxStale : ml::kColorWxCity;
    const uint16_t cExtra = dim ? ml::kColorWxStale : ml::kColorWxState;
    char line[kWxFitCap];

    // Верх блоку: місто (або «Місто не задано»).
    if (!w.set) {
        fitText(ua_text::kCityNotSet, line, sizeof(line), FontSize::Small, ml::kWeatherW);
        D::drawText(line, ml::kWeatherX, ml::kCityY, FontSize::Small, ml::kColorWxStale);
    } else {
        fitText(w.city, line, sizeof(line), FontSize::Small, ml::kWeatherW);
        D::drawText(line, ml::kWeatherX, ml::kCityY, FontSize::Small, cCity);
    }

    // Температура (XLarge) праворуч у рядку іконки.
    char temp[16];
    if (show) snprintf(temp, sizeof(temp), "%d%s", static_cast<int>(w.temp), ua_text::kDegree);
    else      snprintf(temp, sizeof(temp), "%s%s", ua_text::kTempUnknown, ua_text::kDegree);
    const int32_t tw = UiFonts::textWidth(temp, FontSize::XLarge);
    const int32_t tempX = ml::kRightX - tw;
    D::drawText(temp, static_cast<int16_t>(tempX), ml::kTempY, FontSize::XLarge,
                dim ? ml::kColorWxStale : ml::kColorTemp);

    const int16_t textX = static_cast<int16_t>(ml::kWeatherX + ml::kWeatherIconSize + 4);
    int32_t regionW = tempX - 4 - textX;   // ширина між іконкою й температурою
    if (regionW < 20) regionW = 20;
    const int16_t rowTop = ml::kWeatherIconY;

    if (!show) {
        // Місто задано, даних немає: підпис у зоні стану (іконки немає).
        if (w.set) {
            fitText(ua_text::kNoWeatherData, line, sizeof(line), FontSize::Tiny, tempX - 4 - ml::kWeatherX);
            D::drawText(line, ml::kWeatherX, static_cast<int16_t>(rowTop + (ml::kWeatherIconSize - dc::kFontTinyPx) / 2),
                        FontSize::Tiny, ml::kColorWxStale);
        }
        return;
    }

    drawWeatherIcon(static_cast<weather::Condition>(w.cond), w.isDay, w.stale, ml::kWeatherX, rowTop);

    // Стан праворуч від іконки: один рядок, а якщо не вміщається — у два (поділ за першим пробілом).
    const char* state = (w.cond < ua_text::kConditionCount) ? ua_text::kCondition[w.cond]
                                                            : ua_text::kCondition[ua_text::kConditionCount - 1];
    const char* sp = strchr(state, ' ');
    if (UiFonts::textWidth(state, FontSize::Tiny) <= regionW || sp == nullptr) {
        fitText(state, line, sizeof(line), FontSize::Tiny, regionW);
        D::drawText(line, textX, static_cast<int16_t>(rowTop + (ml::kWeatherIconSize - dc::kFontTinyPx) / 2),
                    FontSize::Tiny, cExtra);
    } else {
        char part[kWxFitCap];
        size_t n = static_cast<size_t>(sp - state);
        if (n >= sizeof(part)) n = sizeof(part) - 1;
        memcpy(part, state, n);
        part[n] = '\0';
        const int16_t y1 = static_cast<int16_t>(rowTop + (ml::kWeatherIconSize - 2 * dc::kFontTinyPx) / 2);
        fitText(part, line, sizeof(line), FontSize::Tiny, regionW);
        D::drawText(line, textX, y1, FontSize::Tiny, cExtra);
        fitText(sp + 1, line, sizeof(line), FontSize::Tiny, regionW);
        D::drawText(line, textX, static_cast<int16_t>(y1 + dc::kFontTinyPx), FontSize::Tiny, cExtra);
    }

    // Нижній рядок (Tiny): ліворуч вітер (стрілка напрямку + швидкість), праворуч тиск, між ними вологість.
    char wind[16];
    snprintf(wind, sizeof(wind), "%d,%d %s", w.windDm / 10, w.windDm % 10, ua_text::kUnitWind);   // десяткова кома
    const int32_t sw = UiFonts::textWidth(wind, FontSize::Tiny);
    drawWindArrow(static_cast<int16_t>(ml::kWeatherX + ml::kWindArrowW / 2),
                  static_cast<int16_t>(ml::kStateY + dc::kFontTinyPx / 2), ml::kWindArrowR, w.windDirDeg, cExtra);
    const int16_t windTextX = static_cast<int16_t>(ml::kWeatherX + ml::kWindArrowW + 3);
    D::drawText(wind, windTextX, ml::kStateY, FontSize::Tiny, cExtra);
    const int32_t windEnd = windTextX + sw;

    char pres[24];   // [S2b3] "760 мм рт. ст." = 20 байт UTF-8 + NUL (було 16 для «гПа»)
    if (w.pressureMm > 0)  snprintf(pres, sizeof(pres), "%u %s", static_cast<unsigned>(w.pressureMm), ua_text::kUnitPressure);
    else                   snprintf(pres, sizeof(pres), "%s %s", ua_text::kPressureUnknown, ua_text::kUnitPressure);
    const int32_t pw = UiFonts::textWidth(pres, FontSize::Tiny);
    const int32_t presX = ml::kRightX - pw;
    D::drawText(pres, static_cast<int16_t>(presX), ml::kStateY, FontSize::Tiny,
                (w.pressureMm > 0) ? cExtra : ml::kColorWxStale);

    char hum[8];
    snprintf(hum, sizeof(hum), "%u%%", static_cast<unsigned>(w.humidity));
    const int32_t hw = UiFonts::textWidth(hum, FontSize::Tiny);
    const int32_t gapL = windEnd + 4;
    const int32_t gapR = presX - 4;
    if (gapR - gapL >= hw) {   // не вміщається — не малюємо, щоб не наїжджати на сусідів
        D::drawText(hum, static_cast<int16_t>(gapL + (gapR - gapL - hw) / 2), ml::kStateY, FontSize::Tiny, cExtra);
    }
}

// [Prompt 10] Текст і колір статусу потоку за StreamStatus.
// [Prompt 33] Раніше drawStreamStatus() малювала це окремим рядком (y=122); тепер це лише
// вибір тексту й кольору (тексти БЕЗ змін), а малює обʼєднаний рядок drawRadio().
//   Idle → сірий "Stopped"; Connecting/Buffering/Reconnecting → жовті;
//   Playing → зелений "Playing"; Error → червоний "Error".
// Wi-Fi статус показується окремою іконкою (не змінюється).
const char* statusText(StreamStatus st, uint16_t& color) {
    switch (st) {
        case StreamStatus::Idle:
            color = c::kColorDim;
            return "Stopped";
        case StreamStatus::Connecting:
            color = c::kColorAccent;
            return "Connecting...";
        case StreamStatus::Buffering:
            color = c::kColorAccent;
            return "Buffering...";
        case StreamStatus::Playing:
            color = c::kColorOk;
            return "Playing";
        case StreamStatus::Error:
            color = c::kColorBad;
            return "Error";
        case StreamStatus::Reconnecting:
            color = c::kColorAccent;
            return "Reconnecting...";
        default:
            color = c::kColorDim;
            return "?";
    }
}

// [Prompt 33] Обʼєднаний рядок екрана Radio: метадані, коли потік грає й вони є; інакше статус.
// Повертає вказівник або на s.trackTitle, або на літерал; color — колір відповідного тексту.
const char* radioInfoLine(const AppStateData& s, uint16_t& color) {
    if (s.streamStatus == StreamStatus::Playing && s.trackTitle[0] != '\0') {
        color = c::kColorTrack;   // [Prompt 35] світліше за kColorDim
        return s.trackTitle;
    }
    return statusText(s.streamStatus, color);
}

// ---------------------------------------------------------------------------
// Екрани
// ---------------------------------------------------------------------------
void drawStandby() {
    D::drawIcon(IconId::Standby, c::kStandbyIconX, c::kStandbyIconY, c::kColorDim);
    drawCentered("Standby", c::kStandbyCaptionY, FontSize::Tiny, c::kColorDim);
}

// ---------------------------------------------------------------------------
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

// P3C_APPLIED: стан носія. 0 = усе гаразд; 1 = SD / USB без носія (мірор модуля тримає стару META / TRACK / TIME);
// 2 = BT без підключеного телефона (так само лишаються старі метадані). У цих станах назва / виконавець / «n / N» /
// прогрес не показуються, стан — «стоп»; для 1 на місці виконавця — «Немає носія».
uint8_t playerMediaState(const PlayerInfo& p, player_view::Src src) {
    if (src == player_view::Src::Sd && !p.sdMounted) return 1;
    if (src == player_view::Src::Usb && !p.usbPresent) return 1;
    if (src == player_view::Src::Bt && p.bt != media_proto::BtStatus::Connected) return 2;
    return 0;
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
    const uint8_t media = playerMediaState(p, src);   // P3C_APPLIED
    const player_view::Phase ph = (media != 0) ? player_view::Phase::Idle : pvPhase(p);

    // Назва треку; порожня (або носія немає) -> прочерк.
    if (media != 0 || player_view::sanitizeText(p.title, s_pvScratch, sizeof(s_pvScratch)) == 0) {
        strlcpy(s_pvScratch, ua_text::kPlayerNoTitle, sizeof(s_pvScratch));
    }
    if (marqueeUpdate(s_station, s_pvScratch, FontSize::XLarge, now)) dirty |= kPvDirtyTitle;

    // Виконавець або короткий показ помилки модуля (реакція лише на зміну errCount).
    const bool banner = player_view::errUpdate(s_pv.err, p.errCount, now, pc::kErrShowMs);
    const bool notice = banner || (media == 1);   // бурштиновий рядок: помилка або «Немає носія»
    if (banner)          strlcpy(s_pvScratch, player_view::errText(p.errCode), sizeof(s_pvScratch));
    else if (media == 1) strlcpy(s_pvScratch, player_view::errText("no_media"), sizeof(s_pvScratch));
    else if (media == 2) s_pvScratch[0] = '\0';
    else                 player_view::sanitizeText(p.artist, s_pvScratch, sizeof(s_pvScratch));
    if (marqueeUpdate(s_track, s_pvScratch, FontSize::Small, now) || notice != s_pv.bannerShown) {
        dirty |= kPvDirtyArtist;
    }
    s_pv.bannerShown = notice;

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
    const uint8_t media = playerMediaState(p, pvSrc(p));   // P3C_APPLIED
    const player_view::Phase ph = (media != 0) ? player_view::Phase::Idle : pvPhase(p);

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
    if (media == 0 && player_view::formatTrackCount(p.trackNo, p.trackTotal, s_pvCount, sizeof(s_pvCount)) > 0) {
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

// [S2c1] Основний екран 320×240 (Radio / ExternalInput; Player — drawPlayerOnline() [P3]). Порядок шарів: смуга стану,
// годинник | погода, розділювач, тег джерела, назва, рядок треку / «Немає зв'язку», VU, гучність (+ мʼют).
void drawMain(const AppStateData& s, int vuLitL, int vuLitR, int peakL, int peakR) {
    const bool radio  = (s.mode == Mode::Radio);
    const bool player = (s.mode == Mode::ExternalInput) && (s.inputIndex == ml::kPlayerInputIndex);

    drawStatusBar(s);
    drawClockBlock();
    D::drawLine(ml::kSepX, ml::kBlockTop, ml::kSepX, ml::kBlockBottom, ml::kColorDivider);
    drawWeatherBlock();
    D::drawLine(ml::kSideMargin, ml::kDividerY, static_cast<int16_t>(ml::kRightX - 1), ml::kDividerY,
                ml::kColorDivider);

    char name[kInputFitCap];   // [Prompt 23b]
    if (radio) {
        // Тег = назва входу («WiFi Radio»); назва станції й обʼєднаний рядок «метадані / статус» — marquee.
        fitText(inputName(s), name, sizeof(name), FontSize::Tiny, ml::kContentW);
        D::drawText(name, ml::kSideMargin, ml::kTagY, FontSize::Tiny, ml::kColorTag);
        marqueeDraw(s_station, ml::kStationY, FontSize::XLarge, ml::kColorStation);
        uint16_t infoColor = c::kColorTrack;
        (void)radioInfoLine(s, infoColor);
        marqueeDraw(s_track, ml::kTrackY, FontSize::Small, infoColor);
    } else if (player && s.player.link == LinkState::Online) {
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

    char vol[8];
    snprintf(vol, sizeof(vol), "%d", static_cast<int>(s.volume));
    const int32_t vw = UiFonts::textWidth(vol, FontSize::XLarge);
    // «Vol» і число — одна група (XLarge), відцентрована між кінцем VU і правим краєм контенту.
    const int32_t lw = UiFonts::textWidth("Vol", FontSize::XLarge);
    const int32_t zoneL = ml::kVuBarX + ml::kVuUsedW;
    int32_t gx = zoneL + (ml::kRightX - zoneL - (lw + ml::kVolLabelGap + vw)) / 2;
    if (gx < zoneL + 4) gx = zoneL + 4;
    D::drawText("Vol", static_cast<int16_t>(gx), ml::kVolY, FontSize::XLarge,
                s.mute ? ml::kColorVolumeMute : ml::kColorVuLabel);
    D::drawText(vol, static_cast<int16_t>(gx + lw + ml::kVolLabelGap), ml::kVolY, FontSize::XLarge,
                s.mute ? ml::kColorVolumeMute : ml::kColorVolume);
    // Мʼют: слот 0 смуги іконок у правому верхньому куті блоку джерела (рядок тегу).
    if (s.mute) D::drawIcon(IconId::Mute, ml::kVolMuteIconX, ml::kVolMuteIconY, c::kColorAccent);
}

// [L1] Збережений зсув вікна списку станцій (перший видимий індекс). Раніше «first» рахувався з індексу вибору
// («вибраний рядок завжди внизу»), тому при русі ВГОРУ курсор лишався на нижньому рядку, а список зсувався.
// Тепер: sel змінюється; якщо sel < first -> first = sel; якщо sel > first + rows - 1 -> first = sel - rows + 1;
// інакше first не змінюється. Початок (перший кадр після відкриття): як було — вибір видно, «прилипає» до низу.
// Скидається в listWindowReset() на кожному кадрі, де список НЕ на екрані. Лише візуальний стан (не AppStateData).
bool s_listFirstValid = false;
uint16_t s_listFirst = 0;

void listWindowReset() {
    s_listFirstValid = false;
}

uint16_t listWindowFirst(uint16_t selIn, size_t count, uint8_t rows) {
    if (count <= rows) {            // список коротший за вікно: прокрутки немає
        s_listFirst = 0;
        s_listFirstValid = true;
        return 0;
    }
    const int cnt = static_cast<int>(count);
    const int r = static_cast<int>(rows);
    const int sel = (selIn >= count) ? (cnt - 1) : static_cast<int>(selIn);   // список міг скоротитись
    const int maxFirst = cnt - r;
    int first;
    if (!s_listFirstValid) {
        first = (sel >= r) ? (sel - r + 1) : 0;
    } else {
        first = static_cast<int>(s_listFirst);
        if (first > maxFirst) first = maxFirst;
        if (first < 0) first = 0;
        if (sel < first) {
            first = sel;
        } else if (sel > first + r - 1) {
            first = sel - r + 1;
        }
    }
    s_listFirst = static_cast<uint16_t>(first);
    s_listFirstValid = true;
    return s_listFirst;
}

// [S2c2b] Список станцій на ВСЮ панель 320×240 (як усі екрани, див. frame()): шапка-смуга
// «Станції» (стиль екрана EQ + Balance), 8 рядків, виділений рядок кольором, позначка станції, що грає зараз
// (смужка ліворуч; лише коли активне радіо). [L1] Прокрутка: збережений зсув вікна (listWindowFirst()) — курсор
// їде по видимих рядках, вікно зсувається лише на краю. Довга назва обрізається fitText() з "...". Усі числа — station_list_cfg.
void drawStationList(const AppStateData& s) {
    D::fillRect(0, 0, slc::kPanelW, slc::kHeaderH, slc::kColorHeaderBg);
    D::drawText(slc::kTitleText, slc::kHeaderPadX, slc::kHeaderTitleY, FontSize::Small, slc::kColorHeaderTitle);
    D::drawLine(0, slc::kHeaderLineY, static_cast<int16_t>(slc::kPanelW - 1), slc::kHeaderLineY,
                slc::kColorHeaderLine);

    // [Prompt 11] Реальні назви зі StationStore.
    const size_t count = StationStore::count();
    if (count == 0) {
        drawCentered(slc::kNoStationsText, slc::kEmptyY, FontSize::Large, slc::kColorEmpty);
        return;
    }

    const int32_t maxW = slc::kPanelW - slc::kTextX - slc::kTextRightPad;
    const uint16_t sel = s.menuSelection;
    const uint16_t first = listWindowFirst(sel, count, slc::kRows);   // [L1] було: sel >= kRows ? sel - kRows + 1 : 0
    const bool radioActive = (s.inputIndex == slc::kRadioInputIndex);
    Station st;
    char text[sizeof(Station::name) + 8];
    for (uint8_t i = 0; i < slc::kRows; ++i) {
        const uint32_t idx = static_cast<uint32_t>(first) + i;
        const int16_t y = static_cast<int16_t>(slc::kRowsTop + i * slc::kRowH);
        const bool isSel = (idx == sel);
        if (isSel) D::fillRect(0, y, slc::kPanelW, slc::kRowH, slc::kColorSelectionBg);
        if (idx >= count || !StationStore::get(idx, st)) continue;  // порожній рядок
        if (radioActive && idx == s.stationIndex) {
            D::fillRect(slc::kMarkX, static_cast<int16_t>(y + slc::kMarkDy), slc::kMarkW, slc::kMarkH,
                        slc::kColorMark);
        }
        fitText(st.name, text, sizeof(text), FontSize::Small, maxW);
        D::drawText(text, slc::kTextX, static_cast<int16_t>(y + slc::kTextDy), FontSize::Small,
                    isSel ? slc::kColorTextSel : slc::kColorText);
    }
}

// ---------------------------------------------------------------------------
// [P17b] Список файлів Player (Mode::Menu + MenuContext::PlayerFileList)
// ---------------------------------------------------------------------------
// Дані — кеш списку media-модуля (core/media_list): UI лише ЧИТАЄ його через MediaLink::listRead (короткий мʼютекс лінка,
// ≤ kRows копій імен за кадр у статичний буфер; весь кеш не копіюється, нових String / динамічної памʼяті немає).
// Курсор (AppStateData::menuSelection), стан шапки (shuffle / repeat з AppStateData::player) — з AppState. Кеш наповнюється
// поза AppState, тож кадр перемальовується й за зміною «підпису» кешу (flSigChanged), а не лише за memcmp знімка.
// Логіка (вікно, обрізання, лічильник) — core/file_list_view; числа й тексти — config/file_list_config.h.
namespace flc = file_list_cfg;

struct FlFrame {                 // копія видимих рядків (статична: display-задача єдина)
    bool     ready;
    uint16_t id;
    uint16_t count;
    bool     truncated;
    uint16_t first;
    char     names[flc::kRows][flc::kNameRawBytes];
    // [P17c2]
    bool     folders;                          // кадр зібрано в режимі «за папками»
    uint16_t rows;                             // усього рядків (файлів або рядків папки)
    uint16_t sel;                              // курсор у межах rows
    folder_nav::RowKind kinds[flc::kRows];
    uint16_t index[flc::kRows];                // File: трек; Folder: запис папки
    char     folderName[flc::kNameRawBytes];
};
FlFrame  s_flFrame = {};
bool     s_flFirstValid = false;   // вікно списку: перший кадр після відкриття «прилипає» до низу (як у списку станцій)
uint16_t s_flFirst = 0;
char     s_flSan[flc::kNameFitBytes];
char     s_flFit[flc::kNameFitBytes];
// [P17c2] Власна копія вмісту папки display-задачі; будується лише при зміні папки / списку.
folder_nav::FolderContent s_flContent;
bool     s_flContentValid = false;
uint16_t s_flContentId = 0;

struct FlSig {                   // що змінилось у кеші / курсорі поза AppState
    bool     ready;
    uint16_t id;
    uint16_t count;
    bool     truncated;
    int32_t  cur;                // поточний трек у списку (-1 — невідомо)
};
FlSig   s_flSig = {};
bool    s_flSigValid = false;
int32_t s_flCur = -1;

struct FlReadCtx {
    uint16_t sel;
    FlFrame* f;
    bool folders;      // [P17c2]
    uint16_t folder;   // [P17c2]
};

void flReadSig(const media_list::MediaListCache& c, void* ctx) {
    FlSig* g = static_cast<FlSig*>(ctx);
    g->ready = c.ready();
    g->id = c.id();
    g->count = c.ready() ? c.trackCount() : static_cast<uint16_t>(0);
    g->truncated = c.truncated();
}

// Викликати щокадру, поки список на екрані. true — кеш або поточний трек змінились (потрібен повний вивід).
bool flSigChanged() {
    FlSig g = {};
    if (!MediaLink::listRead(flReadSig, &g)) return false;   // мʼютекс зайнятий: лишаємо попередній кадр
    g.cur = g.ready ? MediaLink::currentListIndex() : -1;
    // Порівняння ПОЛЕ ЗА ПОЛЕМ (не memcmp): байти вирівнювання не мають викликати зайве перемалювання щокадру.
    const bool changed = !s_flSigValid || g.ready != s_flSig.ready || g.id != s_flSig.id || g.count != s_flSig.count ||
                         g.truncated != s_flSig.truncated || g.cur != s_flSig.cur;
    s_flSig = g;
    s_flSigValid = true;
    s_flCur = g.cur;
    return changed;
}

void flReadRows(const media_list::MediaListCache& c, void* ctx) {
    FlReadCtx* r = static_cast<FlReadCtx*>(ctx);
    FlFrame* f = r->f;
    f->ready = c.ready();
    f->id = c.id();
    f->count = c.ready() ? c.trackCount() : static_cast<uint16_t>(0);
    f->truncated = c.truncated();
    f->first = 0;
    if (f->folders != r->folders) s_flFirstValid = false;   // [P17c2] інший режим -> вікно з початку
    f->folders = r->folders;
    f->rows = 0;
    f->sel = 0;
    f->folderName[0] = '\0';
    if (!f->ready) {
        s_flContentValid = false;
        return;
    }
    const bool atRoot = (r->folder == folder_nav::kRoot);
    if (r->folders) {
        if (!s_flContentValid || s_flContentId != c.id() || s_flContent.folder != r->folder) {
            const folder_nav::Tree t = folder_nav::makeTree(c);
            s_flContentValid = folder_nav::buildContent(t, r->folder, s_flContent);
            s_flContentId = c.id();
            s_flFirstValid = false;
        }
        if (!s_flContentValid) return;
        f->rows = folder_nav::rowCount(s_flContent, atRoot);
        f->sel = folder_view::clampCursor(s_flContent, atRoot, r->sel);
        uint16_t first = 0;
        uint16_t count = 0;
        const char* name = nullptr;
        if (atRoot) strlcpy(f->folderName, flc::kRootName, sizeof(f->folderName));
        else if (c.folder(r->folder, first, count, name)) strlcpy(f->folderName, name, sizeof(f->folderName));
    } else {
        f->rows = f->count;
        f->sel = file_list_view::clampSelection(r->sel, f->count);
    }
    f->first = file_list_view::windowFirst(s_flFirst, s_flFirstValid, f->sel, f->rows, flc::kRows);
    s_flFirst = f->first;
    s_flFirstValid = true;
    for (uint8_t i = 0; i < flc::kRows; ++i) {
        const uint32_t n = static_cast<uint32_t>(f->first) + i;
        f->names[i][0] = '\0';
        if (n >= f->rows) continue;
        folder_nav::Row row = {folder_nav::RowKind::File, static_cast<uint16_t>(n)};
        if (r->folders && !folder_nav::rowAt(s_flContent, atRoot, static_cast<uint16_t>(n), row)) continue;
        f->kinds[i] = row.kind;
        f->index[i] = row.index;
        const char* name = "";
        uint16_t first = 0;
        uint16_t count = 0;
        switch (row.kind) {
            case folder_nav::RowKind::File:   name = c.trackName(row.index); break;
            case folder_nav::RowKind::Folder: if (!c.folder(row.index, first, count, name)) name = ""; break;
            case folder_nav::RowKind::Up:     name = flc::kUpText; break;
            default:                          name = flc::kEmptyFolderText; break;
        }
        strlcpy(f->names[i], name, sizeof(f->names[i]));
    }
}

int32_t flTextWidth(const char* utf8, void*) {
    return UiFonts::textWidth(utf8, FontSize::Small);
}

void flWindowReset() {
    s_flFirstValid = false;
    s_flSigValid = false;
    s_flContentValid = false;   // [P17c2]
}

void drawFileList(const AppStateData& s) {
    const PlayerInfo& p = s.player;

    // Шапка: назва ліворуч, праворуч піктограми shuffle / repeat / «файли» (у P17b завжди «файли»).
    D::fillRect(0, 0, flc::kPanelW, flc::kHeaderH, flc::kColorHeaderBg);
    D::drawText(flc::kTitleText, flc::kHeaderPadX, flc::kHeaderTitleY, FontSize::Small, flc::kColorHeaderTitle);
    D::drawLine(0, flc::kHeaderLineY, static_cast<int16_t>(flc::kPanelW - 1), flc::kHeaderLineY, flc::kColorHeaderLine);
    drawGlyph(player_view::Glyph::Shuffle, flc::glyphX(flc::kSlotShuffle), flc::kGlyphY,
              p.shuffle ? flc::kColorIconOn : flc::kColorIconOff);
    drawGlyph(p.repeat == 1 ? player_view::Glyph::RepeatOne : player_view::Glyph::Repeat, flc::glyphX(flc::kSlotRepeat),
              flc::kGlyphY, p.repeat != 0 ? flc::kColorIconOn : flc::kColorIconOff);
    drawGlyph(s.fileListFolders ? player_view::Glyph::Folder : player_view::Glyph::Files,   // [P17c2]
              flc::glyphX(flc::kSlotScope), flc::kGlyphY, flc::kColorIconScope);

    // Нижній рядок (фон завжди; лічильник — коли є список).
    D::fillRect(0, flc::kFooterY, flc::kPanelW, flc::kFooterH, flc::kColorFooterBg);

    // Кеш: ≤ kRows імен за кадр. Якщо мʼютекс зайнятий — лишається попередній вміст s_flFrame (перший кадр — «Завантаження...»).
    FlReadCtx rc = {s.menuSelection, &s_flFrame, s.fileListFolders, s.fileListFolder};
    MediaLink::listRead(flReadRows, &rc);
    const FlFrame& f = s_flFrame;

    const bool online = (p.link == LinkState::Online);
    const file_list_view::ViewKind vk = file_list_view::viewKind(online, f.ready, f.count);
    const char* status = nullptr;
    if (vk == file_list_view::ViewKind::NoLink)       status = flc::kNoLinkText;
    else if (vk == file_list_view::ViewKind::Loading) status = flc::kLoadingText;
    else if (vk == file_list_view::ViewKind::Empty)   status = flc::kNoFilesText;
    if (status != nullptr) {
        drawCentered(status, flc::kStatusY, FontSize::Large, flc::kColorStatus);
        return;
    }

    for (uint8_t i = 0; i < flc::kRows; ++i) {
        const uint32_t n = static_cast<uint32_t>(f.first) + i;
        const int16_t y = static_cast<int16_t>(flc::kRowsTop + i * flc::kRowH);
        const bool isSel = (n == f.sel);
        if (isSel) D::fillRect(0, y, flc::kPanelW, flc::kRowH, flc::kColorSelectionBg);
        if (n >= f.rows) continue;   // порожній рядок
        const folder_nav::RowKind kind = f.kinds[i];
        if (kind == folder_nav::RowKind::File && static_cast<int32_t>(f.index[i]) == s_flCur) {
            D::fillRect(flc::kMarkX, static_cast<int16_t>(y + flc::kMarkDy), flc::kMarkW, flc::kMarkH, flc::kColorMark);
        }
        uint16_t color = isSel ? flc::kColorTextSel : flc::kColorText;
        int16_t x = flc::kTextX;
        if (kind == folder_nav::RowKind::Folder) {
            drawGlyph(player_view::Glyph::Folder, x, static_cast<int16_t>(y + flc::kRowGlyphDy), color);
            x = flc::kFolderTextX;
        } else if (kind == folder_nav::RowKind::EmptyNote) {
            color = flc::kColorStatus;
        }
        const int32_t maxW = flc::kPanelW - x - flc::kTextRightPad;
        player_view::sanitizeText(f.names[i], s_flSan, sizeof(s_flSan));   // символи, яких немає у шрифті, -> '?'
        file_list_view::fitName(s_flSan, s_flFit, sizeof(s_flFit), maxW, flTextWidth, nullptr);
        D::drawText(s_flFit, x, static_cast<int16_t>(y + flc::kTextDy), FontSize::Small, color);
    }

    char counter[flc::kCounterBytes];
    if (!f.folders) {
        if (file_list_view::formatCounter(f.sel, f.count, f.truncated, counter, sizeof(counter)) > 0) {
            D::drawText(counter, flc::kFooterPadX, flc::kFooterTextY, FontSize::Small, flc::kColorCounter);
        }
    } else if (s_flContentValid) {   // [P17c2] назва папки ліворуч, «N/M» праворуч
        folder_view::formatCounter(s_flContent, s_flContent.folder == folder_nav::kRoot, f.sel, f.truncated, counter,
                                   sizeof(counter));
        const int32_t cw = UiFonts::textWidth(counter, FontSize::Small);
        D::drawText(counter, static_cast<int16_t>(flc::kPanelW - flc::kFooterPadX - cw), flc::kFooterTextY,
                    FontSize::Small, flc::kColorCounter);
        player_view::sanitizeText(f.folderName, s_flSan, sizeof(s_flSan));
        file_list_view::fitName(s_flSan, s_flFit, sizeof(s_flFit),
                                flc::kPanelW - 2 * flc::kFooterPadX - flc::kFooterGap - cw, flTextWidth, nullptr);
        D::drawText(s_flFit, flc::kFooterPadX, flc::kFooterTextY, FontSize::Small, flc::kColorCounter);
    }
}

// [Prompt 49b] Екран «EQ + Balance»: шапка (назва екрана й назва активного входу), вертикальні
// стовпчиків (смуги EQ і баланс) від спільної нульової лінії. Значення зі знаком над кінцем додатного
// стовпчика або під кінцем від'ємного; 0 — лише лінія, значення «0» над нею. Вибраний стовпчик — підсвітка
// колонки, яскравіша заливка й більше значення. Усі координати — у config/eq_screen_config.h (eqc::).
namespace eqc = eq_screen_cfg;

// Підпис смуги ([E4]: формується з eq_cfg::kBandFreqHz, ручного списку немає): <1000 Гц — число (31, 125), ≥1000 — з «k»
// (1k, 10k, 16k), нецілі тисячі — з десятковою ТОЧКОЮ без зайвих нулів (2.8k, 5.6k, 1.5k).
void formatBandLabel(uint16_t hz, char* out, size_t cap) {
    if (hz < 1000u)                 snprintf(out, cap, "%u", static_cast<unsigned>(hz));
    else if (hz % 1000u == 0u)      snprintf(out, cap, "%uk", static_cast<unsigned>(hz / 1000u));
    else                            snprintf(out, cap, "%u.%uk", static_cast<unsigned>(hz / 1000u),
                                             static_cast<unsigned>((hz % 1000u) / 100u));
}

// Значення зі знаком: 0 — без знака, "+3", "-5" (ASCII-мінус; шрифт не має U+2212).
void formatSignedDb(int v, char* out, size_t cap) {
    if (v == 0) snprintf(out, cap, "0");
    else        snprintf(out, cap, "%+d", v);
}

// [E4] Значення колонки (смуга EQ або баланс): кегль і знак підбираються за шириною колонки eqc::kColW (колонка 27 px).
// Порядок: вибране — Small, решта — Tiny; якщо текст із запасом eqc::kValueSidePadPx не влазить — Tiny; якщо й так не влазить
// — додатне без «+» (від'ємне лишається зі знаком «-»). Повертає кегль; out — готовий рядок.
FontSize fitBandValue(int v, bool selected, char* out, size_t cap) {
    formatSignedDb(v, out, cap);
    const int32_t maxW = eqc::kColW - 2 * eqc::kValueSidePadPx;
    if (selected && UiFonts::textWidth(out, FontSize::Small) <= maxW) {
        return FontSize::Small;
    }
    if (v > 0 && UiFonts::textWidth(out, FontSize::Tiny) > maxW) {
        snprintf(out, cap, "%d", v);   // «+18» не влазить у Tiny: без «+»
    }
    return FontSize::Tiny;
}

// [S2c2a] Підпис вибраної смуги в показнику: «125 Гц», «1 кГц», «2.8 кГц» (десяткова ТОЧКА, як у підписах колонок).
void formatBandCaption(uint16_t hz, char* out, size_t cap) {
    if (hz < 1000u)            snprintf(out, cap, "%u%s", static_cast<unsigned>(hz), eqc::kUnitHz);
    else if (hz % 1000u == 0u) snprintf(out, cap, "%u%s", static_cast<unsigned>(hz / 1000u), eqc::kUnitKhz);
    else                       snprintf(out, cap, "%u.%u%s", static_cast<unsigned>(hz / 1000u),
                                        static_cast<unsigned>((hz % 1000u) / 100u), eqc::kUnitKhz);
}

// [S2c2a] Екран «EQ + Balance» на всю панель 320×240: шапка-смуга (заголовок й назва активного входу), показник
// вибраного параметра (підпис ліворуч, значення в дБ праворуч), стовпчики від нульової лінії, підписи внизу.
void drawEqBalance(const AppStateData& s) {
    // Вибраний індекс захищаємо: поза діапазоном — перша смуга (логіка AppController не має такого стану).
    const uint8_t sel = (s.eqSelected < eqc::kColumnCount) ? s.eqSelected : 0;
    const bool selIsBal = (sel == eqc::kBalanceColumn);

    // --- Шапка-смуга: заголовок ліворуч, назва активного входу праворуч (обрізається, щоб не налізти).
    D::fillRect(0, 0, eqc::kPanelW, eqc::kHeaderH, eqc::kColorHeaderBg);
    D::drawText(eqc::kTitleText, eqc::kHeaderPadX, eqc::kHeaderTitleY, FontSize::Small, eqc::kColorHeaderTitle);
    const int32_t titleW = UiFonts::textWidth(eqc::kTitleText, FontSize::Small);
    char name[kInputFitCap];
    const int32_t nameMaxW = eqc::kPanelW - 2 * eqc::kHeaderPadX - titleW - eqc::kHeaderNameGap;
    if (nameMaxW > 0) {
        fitText(inputName(s), name, sizeof(name), FontSize::Small, nameMaxW);
        const int32_t nameW = UiFonts::textWidth(name, FontSize::Small);
        D::drawText(name, static_cast<int16_t>(eqc::kPanelW - eqc::kHeaderPadX - nameW), eqc::kHeaderTitleY,
                    FontSize::Small, eqc::kColorHeaderName);
    }
    D::drawLine(0, eqc::kHeaderLineY, static_cast<int16_t>(eqc::kPanelW - 1), eqc::kHeaderLineY,
                eqc::kColorHeaderLine);

    // --- Показник вибраного параметра: підпис (частота / «Баланс») і значення в дБ.
    char cap[20];
    if (selIsBal) strlcpy(cap, eqc::kBalanceCaption, sizeof(cap));
    else          formatBandCaption(eq_cfg::kBandFreqHz[sel], cap, sizeof(cap));
    const int selValue = selIsBal ? s.balanceDb : s.eqGainsDb[sel];
    char num[8];
    formatSignedDb(selValue, num, sizeof(num));
    char valTxt[20];
    snprintf(valTxt, sizeof(valTxt), "%s%s", num, eqc::kUnitDb);
    const int32_t valW = UiFonts::textWidth(valTxt, FontSize::XLarge);
    const int32_t capW = UiFonts::textWidth(cap, FontSize::Large);
    D::drawText(valTxt, static_cast<int16_t>(eqc::kPanelW - eqc::kReadoutPadX - valW), eqc::kReadoutY,
                FontSize::XLarge, selIsBal ? eqc::kColorBalBar : eqc::kColorEqBar);
    if (eqc::kReadoutPadX + capW + eqc::kReadoutMinGap + valW <= eqc::kPanelW - eqc::kReadoutPadX) {   // значення важливіше за підпис
        D::drawText(cap, eqc::kReadoutPadX, eqc::kReadoutCaptionY, FontSize::Large, eqc::kColorReadoutCaption);
    }

    // --- Підсвітка вибраної колонки (під стовпчиками, над фоном).
    D::fillRect(eqc::colX(sel), eqc::kAreaTop, eqc::kColW, static_cast<int16_t>(eqc::kAreaBottom - eqc::kAreaTop),
                selIsBal ? eqc::kColorBalSel : eqc::kColorEqSel);

    // --- Нульова лінія через усі колонки і розділювач EQ / Bal.
    D::drawLine(eqc::kLeft, eqc::kZeroY, static_cast<int16_t>(eqc::kLeft + eqc::kTotalW - 1), eqc::kZeroY,
                eqc::kColorZero);
    D::drawLine(eqc::kDividerX, eqc::kAreaTop, eqc::kDividerX, eqc::kAreaBottom, eqc::kColorDivider);

    for (uint8_t i = 0; i < eqc::kColumnCount; ++i) {
        const bool isBal    = (i == eqc::kBalanceColumn);
        const bool selected = (i == sel);
        const int  value    = isBal ? s.balanceDb : s.eqGainsDb[i];
        const int  fullDb   = isBal ? eqc::kBalFullDb : eqc::kEqFullDb;
        const int16_t colX  = eqc::colX(i);

        // Висота бару: |value| / fullDb × kHalfH з округленням; обмежено піввисотою.
        int absV = value < 0 ? -value : value;
        if (absV > fullDb) absV = fullDb;
        const int h = (absV * eqc::kHalfH + fullDb / 2) / fullDb;

        // --- Стовпчик від нульової лінії: вгору для додатних, вниз для від'ємних; 0 — без бару.
        if (h > 0) {
            const uint16_t barColor = isBal ? (selected ? eqc::kColorBalBar : eqc::kColorBalBarDim)
                                            : (selected ? eqc::kColorEqBar : eqc::kColorEqBarDim);
            const int16_t barX = static_cast<int16_t>(colX + (eqc::kColW - eqc::kBarW) / 2);
            const int16_t barY = (value > 0) ? static_cast<int16_t>(eqc::kZeroY - h)
                                             : static_cast<int16_t>(eqc::kZeroY + 1);
            D::fillRect(barX, barY, eqc::kBarW, static_cast<int16_t>(h), barColor);
        }

        // --- Значення: над кінцем додатного (і над нульовою лінією для 0), під кінцем від'ємного.
        char val[8];
        const FontSize valFont = fitBandValue(value, selected, val, sizeof(val));   // кегль і знак за шириною колонки
        const int16_t  valH    = (valFont == FontSize::Small) ? eqc::kValueSmallPx : eqc::kValueTinyPx;
        const uint16_t valColor = isBal ? (selected ? eqc::kColorBalBar : eqc::kColorBalValue)
                                        : (selected ? eqc::kColorValueSel : eqc::kColorValueDim);
        const int32_t valTw = UiFonts::textWidth(val, valFont);
        const int16_t valX = static_cast<int16_t>(colX + (eqc::kColW - valTw) / 2);
        const int16_t valY = (value < 0) ? static_cast<int16_t>(eqc::kZeroY + h + eqc::kValueGap)
                                         : static_cast<int16_t>(eqc::kZeroY - h - eqc::kValueGap - valH);
        D::drawText(val, valX, valY, valFont, valColor);
    }

    // --- Підписи внизу: частоти смуг і «Бал».
    for (uint8_t i = 0; i < eqc::kColumnCount; ++i) {
        const bool isBal    = (i == eqc::kBalanceColumn);
        const bool selected = (i == sel);
        char label[12];
        if (isBal) strlcpy(label, eqc::kBalanceLabel, sizeof(label));
        else       formatBandLabel(eq_cfg::kBandFreqHz[i], label, sizeof(label));
        const uint16_t labelColor = selected ? eqc::kColorLabelSel
                                             : (isBal ? eqc::kColorBalValue : eqc::kColorLabelDim);
        const int32_t labelW = UiFonts::textWidth(label, FontSize::Tiny);
        const int16_t labelX = static_cast<int16_t>(eqc::colX(i) + (eqc::kColW - labelW) / 2);
        D::drawText(label, labelX, eqc::kLabelY, FontSize::Tiny, labelColor);
    }
}

void drawPlaceholder(const char* text) {
    drawCentered(text, c::kPlaceholderY, FontSize::Large, dc::kColorFg);
}

// [S2c2c] Спільна шапка службових екранів 320×240 (WifiSetup / OtaUpdate / IrLearn): смуга кольору смуги стану,
// заголовок Small зліва, розділова лінія — той самий вигляд, що в EQ + Balance і списку станцій.
void drawServiceHeader(const char* title) {
    D::fillRect(0, 0, ssc::kPanelW, ssc::kHeaderH, ssc::kColorHeaderBg);
    D::drawText(title, ssc::kHeaderPadX, ssc::kHeaderTitleY, FontSize::Small, ssc::kColorHeaderTitle);
    D::drawLine(0, ssc::kHeaderLineY, static_cast<int16_t>(ssc::kPanelW - 1), ssc::kHeaderLineY,
                ssc::kColorHeaderLine);
}

// [Prompt 12] Екран Mode::WifiSetup: до чого підключитись і що відкрити на телефоні.
// [S2c2c] На всю панель: шапка «Налаштування Wi-Fi», блоки «Мережа» (назва AP) і «Адреса» (адреса порталу), нижня
// смуга-підказка «OK: працювати офлайн» ([Prompt 28]: OK — кнопка / енкодер / IR — запускає офлайн-режим).
// Дані ті самі, що й раніше: AppState.wifiSsid (запасно defaults::kApSsid) і AppState.wifiIp (запасно 192.168.4.1).
void drawWifiSetup(const AppStateData& s) {
    namespace w = ssc::wifi;
    drawServiceHeader(w::kTitleText);

    char fit[48];   // fitText: cap >= довжина джерела + 8 (SSID <= 32 символи; URL ~ 22)
    D::drawText(w::kLabelNetwork, ssc::kSideMargin, w::kNetLabelY, FontSize::Tiny, w::kColorLabel);
    fitText(s.wifiSsid[0] ? s.wifiSsid : defaults::kApSsid, fit, sizeof(fit), FontSize::Large, ssc::kContentW);
    D::drawText(fit, ssc::kSideMargin, w::kNetValueY, FontSize::Large, w::kColorSsid);

    char url[40];
    snprintf(url, sizeof(url), "%s%s", w::kUrlPrefix, s.wifiIp[0] ? s.wifiIp : w::kUrlFallbackIp);
    D::drawText(w::kLabelAddress, ssc::kSideMargin, w::kUrlLabelY, FontSize::Tiny, w::kColorLabel);
    fitText(url, fit, sizeof(fit), FontSize::Large, ssc::kContentW);
    D::drawText(fit, ssc::kSideMargin, w::kUrlValueY, FontSize::Large, w::kColorUrl);

    D::fillRect(0, w::kHintBarY, ssc::kPanelW, w::kHintBarH, w::kColorHintBg);
    D::drawLine(0, w::kHintBarY, static_cast<int16_t>(ssc::kPanelW - 1), w::kHintBarY, ssc::kColorHeaderLine);
    drawCentered(w::kHintText, w::kHintTextY, FontSize::Small, w::kColorHint);
}

// [Prompt 15] Екран Mode::IrLearn: статус (Small) над назвою дії, підказка під нею. Лише інформаційний:
// підтвердження / скасування робиться з вебу.
// [S2c2c] На всю панель: шапка «Навчання пульта», блок по центру висоти: статус · назва дії (XLarge; якщо не влізає
// у ssc::kContentW — Large у тому самому слоті) · підказка (лише «конфлікт», місце зарезервоване). Логіка статусів,
// джерела даних (AppState.irLearn*, action_names) і порядок ті самі.
void drawIrLearn(const AppStateData& s) {
    namespace r = ssc::ir;
    drawServiceHeader(r::kTitleText);

    char line[96];
    const char* hint = "";
    uint16_t color = c::kColorDim;

    switch (s.irLearnStatus) {
        case IrLearnStatus::Waiting:
            strlcpy(line, r::kTextWaiting, sizeof(line));
            color = r::kColorWaiting;
            break;
        case IrLearnStatus::Confirm:
            strlcpy(line, r::kTextConfirm, sizeof(line));
            color = r::kColorConfirm;
            break;
        case IrLearnStatus::Success:
            strlcpy(line, r::kTextSuccess, sizeof(line));
            color = r::kColorSuccess;
            break;
        case IrLearnStatus::Timeout:
            strlcpy(line, r::kTextTimeout, sizeof(line));
            color = r::kColorTimeout;
            break;
        case IrLearnStatus::Conflict:
            snprintf(line, sizeof(line), r::kTextConflictFmt, action_names::name(s.irLearnConflictWith));
            hint = r::kHintConflict;
            color = r::kColorConflict;
            break;
        case IrLearnStatus::Idle:
        default:
            line[0] = '\0';  // кадр-два між зміною режиму й першим статусом
            break;
    }

    char text[112];  // fitText: cap >= довжина джерела + 8
    fitText(line, text, sizeof(text), FontSize::Small, ssc::kContentW);
    if (text[0] != '\0') drawCentered(text, r::kStatusY, FontSize::Small, color);

    const char* action = action_names::name(s.irLearnTarget);
    FontSize actionFont = FontSize::XLarge;
    int16_t actionY = r::kActionY;
    if (UiFonts::textWidth(action, FontSize::XLarge) > ssc::kContentW) {
        actionFont = FontSize::Large;
        actionY = static_cast<int16_t>(actionY + r::kActionLargeDy);
    }
    char name[64];
    fitText(action, name, sizeof(name), actionFont, ssc::kContentW);
    drawCentered(name, actionY, actionFont, r::kColorAction);

    if (hint[0] != '\0') {
        fitText(hint, text, sizeof(text), FontSize::Small, ssc::kContentW);
        drawCentered(text, r::kHintY, FontSize::Small, r::kColorHint);
    }
}

// [Prompt 16] Екран Mode::OtaUpdate: великий відсоток по центру + смуга; під час прошивки дивляться на пристрій, а не на
// телефон. Читає лише AppState.otaProgress.
// [S2c2c] На всю панель: шапка «Оновлення прошивки», відсоток (XLarge), смуга прогресу на всю ширину вмісту (28 px),
// підказка «Не вимикайте живлення». Малюється лише при зміні знімка стану (frame() не перемальовує без змін), без
// блокувань і без звернень до мережі / flash.
void drawOtaUpdate(const AppStateData& s) {
    namespace o = ssc::ota;
    const uint8_t pct = s.otaProgress > 100 ? 100 : s.otaProgress;
    drawServiceHeader(o::kTitleText);

    char num[8];
    snprintf(num, sizeof(num), "%u%%", static_cast<unsigned>(pct));
    drawCentered(num, o::kPercentY, FontSize::XLarge, o::kColorPercent);

    D::drawRect(o::kBarX, o::kBarY, o::kBarW, o::kBarH, o::kColorBarFrame);
    const int16_t inner = static_cast<int16_t>(o::kBarW - 2);
    const int16_t fillW = static_cast<int16_t>((static_cast<int32_t>(inner) * pct) / 100);
    if (fillW > 0) {
        D::fillRect(static_cast<int16_t>(o::kBarX + 1), static_cast<int16_t>(o::kBarY + 1), fillW,
                    static_cast<int16_t>(o::kBarH - 2), o::kColorBarFill);
    }
    drawCentered(o::kHintText, o::kHintY, FontSize::Small, o::kColorHint);
}

// ---------------------------------------------------------------------------
// Підсвітка при вході/виході зі Standby
// ---------------------------------------------------------------------------
void handleModeChange(Mode mode) {
    if (s_modeKnown && mode == s_prevMode) return;

    const bool wasStandby = s_modeKnown && s_prevMode == Mode::Standby;
    const bool isStandby  = mode == Mode::Standby;
    if (isStandby && !wasStandby) {
        s_savedBrightness = D::brightness();
        D::setBrightness(c::kStandbyBrightnessPercent);
    } else if (wasStandby && !isStandby) {
        D::setBrightness(s_savedBrightness);
    }
    // Нова сцена -> marquee починається спочатку.
    s_station.seeded = false;
    s_track.seeded   = false;
    s_prevMode  = mode;
    s_modeKnown = true;
}

// ---------------------------------------------------------------------------
// FrameCallback
// ---------------------------------------------------------------------------
bool frame() {
    const uint32_t now = millis();
    const AppStateData s = AppState::snapshot();   // один знімок на кадр

    handleModeChange(s.mode);
    wifiBarsUpdate(s);   // [Prompt 36] гістерезис іконки Wi-Fi; зміна rssi вже дає зміну знімка

    // [S2c1] Основний екран = Radio / ExternalInput (не під час «тихого» перезапуску).
    const bool mainScreen = !s.restarting && (s.mode == Mode::Radio || s.mode == Mode::ExternalInput);

    // full — потрібен повний вивід кадру (змінилось щось поза VU / marquee); інакше лише рядки [rowMin, rowMax).
    // [P3] Позиція / мітка TIME змінюються раз на секунду й самі по собі НЕ мають перемальовувати весь кадр (повний
    // push ~28-37 мс): екран Player екстраполює позицію сам (playerViewUpdate) і позначає лише рядки смуги прогресу.
    // Тому ці два поля в попередньому знімку підміняються поточними перед порівнянням (s_prev далі замінюється на s).
    s_prev.player.posSec   = s.player.posSec;
    s_prev.player.timeRxMs = s.player.timeRxMs;
    bool full = !s_havePrev || memcmp(&s, &s_prev, sizeof(s)) != 0;
    // [S2c2c] OTA: якщо порівняно з минулим кадром змінився ЛИШЕ otaProgress — передаємо тільки рядки відсотка
    // й смуги (ssc::ota::kProgressBand*). Будь-яка сумнівність (інший режим, інші поля, відмінності в
    // байтах вирівнювання) -> звичайний повний кадр.
    bool otaOnly = false;
    if (full && s_havePrev && s.mode == Mode::OtaUpdate && s_prev.mode == Mode::OtaUpdate) {
        AppStateData a = s;
        AppStateData b = s_prev;
        a.otaProgress = 0;
        b.otaProgress = 0;
        otaOnly = (memcmp(&a, &b, sizeof(a)) == 0);
    }
    if (full) {
        s_prev = s;
        s_havePrev = true;
    }
    if (otaOnly) full = false;   // рядки позначаються нижче (markRows); гістерезис Wi-Fi нижче може знову підняти full
    if (static_cast<int>(s_wifiBars) != s_wifiBarsDrawn) {   // гістерезис змінив іконку без зміни знімка
        s_wifiBarsDrawn = s_wifiBars;
        full = true;
    }
    // [P17b] Список файлів: кеш наповнюється поза AppState (задача media_link) — зміну «підпису» кешу / поточного треку
    // перевіряємо щокадру (один короткий listRead) і лише тоді перемальовуємо. Без змін кадр не виводиться.
    const bool fileListShown = !s.restarting && s.mode == Mode::Menu && s.menuContext == MenuContext::PlayerFileList;
    if (fileListShown && flSigChanged()) full = true;
    int rowMin = 0x7FFF;
    int rowMax = -1;
    auto markRows = [&rowMin, &rowMax](int y, int h) {
        if (y < rowMin) rowMin = y;
        if (y + h > rowMax) rowMax = y + h;
    };
    if (otaOnly) markRows(ssc::ota::kProgressBandY, ssc::ota::kProgressBandH);   // [S2c2c]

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

    // [S2c1] Годинник і погода: неблокуючі знімки (раз на kClockPollMs / kWeatherPollMs), без мережі.
    if (mainScreen) {
        if (clockUpdate(now))   full = true;
        if (weatherUpdate(now)) full = true;
    }

    // [Prompt 17] VU: лише Radio + Playing, інакше рівні 0. read() == false (даних нема) теж дає 0.
    // [Prompt 34] Пік утримується в UI; без даних пік скидається.
    // [S2c1] Player: VU порожні (без базових сегментів); зміна рівнів позначає лише смугу VU.
    int litL = 0;
    int litR = 0;
#if ENABLE_VU
    const bool isPlayer = (s.mode == Mode::ExternalInput) && (s.inputIndex == ml::kPlayerInputIndex);
    if (mainScreen && !isPlayer) {
        bool vuValid = false;
        if (s.mode == Mode::Radio && s.streamStatus == StreamStatus::Playing) {
            float vuL = 0.0f;
            float vuR = 0.0f;
            if (s_vu.read(vuL, vuR)) {
                litL = vuToSegments(vuL);
                litR = vuToSegments(vuR);
                vuValid = true;
            }
        }
#if LINE_PATH_ENABLE
        // [Prompt 48d] Зовнішні входи (inputIndex >= 1): рівні з line_path (VuSourceLinePath).
        else if (s.mode == Mode::ExternalInput && s.inputIndex >= 1) {
            float vuL = 0.0f;
            float vuR = 0.0f;
            if (s_vuLine.read(vuL, vuR)) {
                litL = vuToSegments(vuL);
                litR = vuToSegments(vuR);
                vuValid = true;
            }
        }
#endif
        // Базовий рівень: перші kVuMinSegments сегментів світяться завжди (тиша, пауза, обрив).
        if (litL < ml::kVuMinSegments) litL = ml::kVuMinSegments;
        if (litR < ml::kVuMinSegments) litR = ml::kVuMinSegments;
        if (vuValid) {
            vuPeakUpdate(s_peakL, litL, now);
            vuPeakUpdate(s_peakR, litR, now);
        } else {
            vuPeakReset(s_peakL);
            vuPeakReset(s_peakR);
        }
    } else {
        vuPeakReset(s_peakL);
        vuPeakReset(s_peakR);
    }
#endif
    if (litL != s_vuLitL || litR != s_vuLitR || s_peakL.seg != s_vuPeakDrawnL ||
        s_peakR.seg != s_vuPeakDrawnR) {
        s_vuLitL = litL;
        s_vuLitR = litR;
        s_vuPeakDrawnL = s_peakL.seg;
        s_vuPeakDrawnR = s_peakR.seg;
        if (mainScreen) markRows(ml::kVuLY, ml::kVuBandH);
    }

    if (mainScreen && s.mode == Mode::Radio) {
        // [Prompt 35] Назва станції — XLarge; [S2c1] marquee лише позначає свої рядки (часткова передача).
        if (marqueeUpdate(s_station, s.stationName[0] ? s.stationName : "No station", FontSize::XLarge, now)) {
            markRows(ml::kStationY, dc::kFontXLargePx);
        }
        // [Prompt 33] Зміна станції — рядок «метадані / статус» починається спочатку (навіть якщо
        // текст не змінився). Зміну самого тексту (метадані ↔ статус, нові метадані) marqueeUpdate
        // ловить сам через strcmp.
        if (!s_trackStationKnown || s.stationIndex != s_trackStation) {
            s_trackStationKnown = true;
            s_trackStation      = s.stationIndex;
            s_track.seeded      = false;
        }
        uint16_t infoColor = c::kColorTrack;   // колір тут не потрібен, лише текст
        const char* info = radioInfoLine(s, infoColor);
        if (marqueeUpdate(s_track, info, FontSize::Small, now)) {   // [S2c1] Small (було Large)
            markRows(ml::kTrackY, dc::kFontSmallPx);
        }
    }

    if (!full && rowMax < 0) return false;   // панель лишається як була

    D::fillScreen(dc::kColorBg);
    if (s.restarting) {  // [Prompt 28] «тихий» перезапуск: один рядок замість будь-якого екрана
        drawPlaceholder("Restarting...");  // три крапки ASCII: U+2026 немає у шрифті
        return true;
    }
    switch (s.mode) {
        case Mode::Standby:       drawStandby();                 break;
        case Mode::Radio:
        case Mode::ExternalInput: drawMain(s, litL, litR, s_peakL.seg, s_peakR.seg); break;   // [S2c1]
        case Mode::Menu:
            if (s.menuContext == MenuContext::StationList)    drawStationList(s);
            else if (s.menuContext == MenuContext::EqBalance) drawEqBalance(s);   // [Prompt 49a/49b]
            else if (s.menuContext == MenuContext::PlayerFileList) drawFileList(s);   // [P17b]
            else                                              drawPlaceholder("Menu (TODO)");
            break;
        case Mode::IrLearn:       drawIrLearn(s);                break;   // [Prompt 15]
        case Mode::WifiSetup:     drawWifiSetup(s);              break;
        case Mode::OtaUpdate:     drawOtaUpdate(s);              break;   // [Prompt 16]
        default:                  drawPlaceholder("?");          break;
    }
    // [L1] Список станцій не на екрані — наступне відкриття почнеться з початкового положення вікна.
    if (!(s.mode == Mode::Menu && s.menuContext == MenuContext::StationList)) listWindowReset();
    // [P17b] Список файлів не на екрані — наступне відкриття почнеться з початкового положення вікна й перемалюється.
    if (!fileListShown) flWindowReset();
    // [S2c1] Змінились лише VU / marquee: передати тільки їхні рядки (буфер перемальовано повністю).
    if (((mainScreen && ml::kPartialPush) || otaOnly) && !full && rowMax > rowMin) {   // [S2c2c] + OTA
        D::setPushBand(static_cast<int16_t>(rowMin), static_cast<int16_t>(rowMax - rowMin));
    }
    return true;
}

}  // namespace

bool UiScreens::begin() {
    s_havePrev  = false;
    s_modeKnown = false;
    s_station.seeded = false;
    s_track.seeded   = false;
    s_trackStationKnown = false;   // [Prompt 33]
    s_vuLitL = 0;
    s_vuLitR = 0;
    s_vuPeakDrawnL = 0;   // [Prompt 34]
    s_vuPeakDrawnR = 0;
#if ENABLE_VU
    vuPeakReset(s_peakL);
    vuPeakReset(s_peakR);
#endif
    // [S2c1] Знімки годинника / погоди: нульові (valid = false) -> перший же кадр вважається зміною.
    s_clock = ClockView();
    s_wx    = WeatherView();
    s_clockPolled   = false;
    s_weatherPolled = false;
    s_wifiBarsDrawn = -1;
    DisplayManager::setFrameCallback(&frame);
    return true;
}
