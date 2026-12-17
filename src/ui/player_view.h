#pragma once

// [P3] Чиста логіка екрана Player (основний екран 320×240, вхід Player). Без Arduino / LovyanGFX / FreeRTOS —
// тестується на ПК (test/player_view_test.cpp). Малює все screens.cpp; тут лише обчислення:
//   - безпечний текст для шрифтів (нормалізація типографських символів, заміна відсутніх гліфів на '?',
//     обрізання по межі UTF-8-символу);
//   - текст тега джерела (правило видимості імені BT), «n / N», «мм:сс»;
//   - позиція: екстраполяція між прийомами TIME, антидрижання, частка прогресу;
//   - показ помилки модуля (реакція лише на ЗМІНУ лічильника ERR);
//   - піктограми shuffle / repeat / стан як ASCII-арт (малюються рядками fillRect).
// Усі пороги / тривалості приходять параметрами (значення — config/player_screen_config.h).

#include <stddef.h>
#include <stdint.h>

namespace player_view {

// ---------------------------------------------------------------------------
// Піктограми: kGlyphH рядків по kGlyphW символів, 'X' = піксель, '.' = порожньо.
// ---------------------------------------------------------------------------
constexpr int kGlyphW = 16;
constexpr int kGlyphH = 14;

// [P17b] Files / Folder додано В КІНЕЦЬ: піктограма режиму списку файлів («усі файли» / «за папками») в шапці екрана списку.
enum class Glyph : uint8_t { Shuffle, Repeat, RepeatOne, Play, Pause, Stop, Scan, Files, Folder };

// kGlyphH вказівників на рядки; ніколи не nullptr.
const char* const* glyphRows(Glyph g);

// ---------------------------------------------------------------------------
// Нейтральні типи (адаптер PlayerInfo -> ці типи — у screens.cpp)
// ---------------------------------------------------------------------------
enum class Src : uint8_t { None, Sd, Usb, Bt };
enum class Phase : uint8_t { Idle, Scan, Play, Pause, Stop };

const char* srcName(Src s);      // для логу: "none" / "sd" / "usb" / "bt"
const char* phaseName(Phase p);  // для логу: "idle" / "scan" / "play" / "pause" / "stop"

// ---------------------------------------------------------------------------
// Текст
// ---------------------------------------------------------------------------

// Копіює UTF-8 `in` у `out` (cap байт разом із '\0'), роблячи його безпечним для шрифтів проєкту:
//  - типографські символи -> ASCII: тире / мінус (U+2010..2015, U+2212) -> '-'; лапки-апострофи
//    (U+2018..201B, U+2032) -> '\''; подвійні лапки (U+201C..201F, U+2033) -> '"'; U+2026 -> "...";
//  - керівні символи, U+00A0 -> пробіл (без пробілу на початку й подвійних; пробіли в кінці прибираються);
//    U+00AD пропускається;
//  - усе, чого немає в шрифтах (див. kGlyphRanges у .cpp), і некоректний UTF-8 -> '?' (по одному на символ /
//    на зайвий байт);
//  - вихід ніколи не обривається посеред символу. Хвіст `out` після '\0' обнулено.
// Повертає довжину без '\0'. in == nullptr або cap == 0 -> 0 (out[0] = '\0', якщо cap > 0).
size_t sanitizeText(const char* in, char* out, size_t cap);

// «мм:сс»; хвилини без обмеження до 5 цифр («123:45»), понад 99999:59 затискається. Потрібно cap >= 9.
size_t formatTime(uint32_t sec, char* out, size_t cap);

// Тег джерела: None -> «Player», Sd -> «SD», Usb -> «USB», Bt -> «BT» або «BT <ім'я>». Імʼя додається ЛИШЕ
// коли btConnected і імʼя не порожнє після sanitizeText (імʼя лишається в дзеркалі модуля після `src off`).
size_t formatTag(Src src, bool btConnected, const char* btName, char* out, size_t cap);

// «n / N»; no == 0 або total == 0 (невідомо) -> порожній рядок, повертає 0. Потрібно cap >= 14.
size_t formatTrackCount(uint16_t no, uint16_t total, char* out, size_t cap);

// ---------------------------------------------------------------------------
// Позиція й прогрес
// ---------------------------------------------------------------------------

// Мс від rxMs до nowMs за модулем 2^32 (знакова різниця); від'ємна (rxMs «у майбутньому») -> 0.
uint32_t elapsedMs(uint32_t nowMs, uint32_t rxMs);

// Позиція зараз: posSec + elapsed/1000 лише коли playing (elapsed обмежено maxExtrapolateMs); не далі durSec,
// якщо durSec > 0; без переповнення.
uint32_t extrapolatePos(uint32_t posSec, uint32_t durSec, uint32_t rxMs, uint32_t nowMs, bool playing,
                        uint32_t maxExtrapolateMs);

// Частка 0..1000 (проміле); durSec == 0 -> -1 («немає»). pos >= dur -> 1000.
int progressPermille(uint32_t posSec, uint32_t durSec);

// Ширина заповнення в пікселях для widthPx: floor(permille * widthPx / 1000), затиснута 0..widthPx.
int32_t progressFillPx(int permille, int32_t widthPx);

// Антидрижання: після нового TIME позиція модуля може на секунду «відскочити» назад відносно екстраполяції.
// Назад дозволено лише більше ніж на backJitterSec (перемотка / новий трек); зміна key скидає фільтр.
struct PosFilter {
    uint32_t last;
    uint32_t key;
    bool have;
    uint8_t phase;        // 0 = невідомо, 1 = грало, 2 = пауза (для відновлення після паузи без зникання смуги)
    uint32_t playSince;   // момент початку поточного відтворення (відновлення / перший кадр)
};
uint32_t trackKey(uint16_t trackNo, Src src, const char* title);   // FNV-1a
uint32_t filterPos(PosFilter& f, uint32_t pos, uint32_t key, uint32_t backJitterSec);
void filterReset(PosFilter& f);

struct ProgressParams {
    uint32_t maxExtrapolateMs;  // стеля екстраполяції між TIME
    uint32_t timeStaleMs;       // у Play без TIME довше за це — час не показується
    uint32_t backJitterSec;     // див. PosFilter
};

struct ProgressView {
    bool hasTimes;    // показувати «мм:сс» позиції
    bool hasBar;      // є тривалість -> смуга й «мм:сс» тривалості
    bool dim;         // пауза -> приглушено
    bool scanning;    // скан носія: «Сканування...» замість смуги й часів
    uint32_t posSec;
    uint32_t durSec;
    int permille;     // -1, якщо !hasBar
};

// Що малювати зараз. Play / Pause: час є лише якщо TIME колись приходив (rxMs != 0) і, у Play, не застарів;
// Scan: scanning; Idle / Stop: нічого (фільтр скидається).
ProgressView makeProgress(Phase ph, uint32_t posSec, uint32_t durSec, uint32_t rxMs, uint32_t nowMs,
                          PosFilter& filter, uint32_t key, const ProgressParams& prm);

// true, якщо вигляд однаковий (для рішення «чи перемальовувати смугу»).
bool sameProgress(const ProgressView& a, const ProgressView& b);

// ---------------------------------------------------------------------------
// Помилка модуля: реакція лише на ЗМІНУ errCount (модуль errCode не скидає)
// ---------------------------------------------------------------------------
struct ErrTracker {
    uint32_t last;
    uint32_t showUntilMs;
    bool known;
    bool showing;
};

// Скинути (екран Player закрито / модуль не Online): наступний errUpdate лише запамʼятає лічильник.
void errReset(ErrTracker& t);

// Викликати кожен кадр на екрані Player. Перший виклик після errReset — базова лінія (без показу). Далі зміна
// лічильника на ненульове значення = нова помилка: показ на showMs. Повертає true, поки показ триває.
bool errUpdate(ErrTracker& t, uint32_t errCount, uint32_t nowMs, uint32_t showMs);

// Український текст за кодом ERR (config/ua_text_config.h); невідомий / порожній код — загальне «Помилка».
const char* errText(const char* code);

}  // namespace player_view
