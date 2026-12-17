#pragma once

// [P17b] Константи екрана «Список файлів» Player (Mode::Menu + MenuContext::PlayerFileList).
// Екран на ВСЮ панель 320×240, у стилі списку станцій (config/station_list_config.h): шапка, рядки по 26 px,
// виділений рядок, позначка треку, що грає зараз. Відмінності: в шапці три піктограми (shuffle / repeat / «файли»)
// і внизу рядок-лічильник «N/M». Усі числа екрана — тут, screens.cpp литеральних координат для нього не містить.
// Розкладка (320×240):
//   y 0..29     шапка: «Файли» (Small) ліворуч, праворуч піктограми [shuffle] [repeat] [файли / папки]
//   y 30        розділова лінія
//   y 32..213   7 рядків по 26 px (Small 17 px); виділений рядок — суцільна заливка на всю ширину
//   y 214..239  нижній рядок: «N/M» (Small), після нього «*», якщо список обрізано
//   x 6..9      позначка треку, що грає зараз (смужка бурштинового кольору)
//   x 18..312   імʼя файла (довге обрізається з "..." по ширині в пікселях й по символах UTF-8)
// Лише ЧИСЛА й тексти; логіка (курсор, вікно, обрізання, таймер, закриття) — core/file_list_view.*.

#include <stddef.h>
#include <stdint.h>

#include "config/display_config.h"
#include "config/media_list_config.h"
#include "config/player_screen_config.h"
#include "config/screens_config.h"
#include "config/station_list_config.h"

namespace file_list_cfg {

namespace ml = screens_cfg::main_layout;
namespace pc = player_screen_cfg;
namespace slc = station_list_cfg;

constexpr int16_t kPanelW = display_cfg::kPanelW;   // 320
constexpr int16_t kPanelH = display_cfg::kPanelH;   // 240

// --- Поведінка ---
// Автозакриття: бездіяльність, мс. Скидається будь-якою подією користувача у списку (енкодер, кнопки, IR-дія).
constexpr uint32_t kTimeoutMs = 30000;
static_assert(kTimeoutMs >= 1000, "timeout is too short to use the file list");

// --- Тексти (українською; три крапки ASCII — U+2026 немає у шрифті) ---
constexpr const char* kTitleText    = "Файли";
constexpr const char* kLoadingText  = "Завантаження...";
constexpr const char* kNoLinkText   = "Немає зв'язку";
constexpr const char* kNoFilesText  = "Немає файлів";
constexpr const char* kEllipsis     = "...";
constexpr const char* kTruncMark    = "*";   // біля лічильника: список обрізано (модулем або кешем S3)

// --- [P17c2] Режим «за папками» ---
constexpr const char* kUpText          = "..";
constexpr const char* kEmptyFolderText = "Порожня папка";
constexpr const char* kRootName        = "/";   // назва кореня в нижньому рядку

// --- Шапка ---
constexpr int16_t kHeaderH      = 30;
constexpr int16_t kHeaderPadX   = 8;
constexpr int16_t kHeaderTitleY = (kHeaderH - display_cfg::kFontSmallPx) / 2;
constexpr int16_t kHeaderLineY  = kHeaderH;

// Піктограми праворуч: слот 0 = крайній правий («файли / папки»), 1 = repeat, 2 = shuffle.
constexpr int16_t kGlyphW        = pc::kGlyphBoxW;
constexpr int16_t kGlyphH        = pc::kGlyphBoxH;
constexpr int16_t kGlyphGap      = 10;
constexpr int16_t kGlyphRightPad = 8;
constexpr int16_t kGlyphY        = (kHeaderH - kGlyphH) / 2;
constexpr uint8_t kSlotScope     = 0;
constexpr uint8_t kSlotRepeat    = 1;
constexpr uint8_t kSlotShuffle   = 2;
constexpr int16_t glyphX(uint8_t slot) {
    return static_cast<int16_t>(kPanelW - kGlyphRightPad - (slot + 1) * kGlyphW - slot * kGlyphGap);
}

// --- Рядки ---
constexpr int16_t kRowsTop      = kHeaderLineY + 2;     // 32
constexpr int16_t kRowH         = 26;
constexpr uint8_t kRows         = 7;                    // видимих рядків (≤ kMaxVisibleRows)
constexpr int16_t kRowsBottom   = kRowsTop + kRows * kRowH;   // 214
constexpr uint8_t kMaxVisibleRows = 12;                 // стеля копії імен за кадр (рішення планування, п. 9)
constexpr int16_t kTextX        = 18;
constexpr int16_t kTextRightPad = ml::kSideMargin;
constexpr int16_t kTextDy       = (kRowH - display_cfg::kFontSmallPx) / 2;
constexpr int16_t kStatusY      = (kRowsBottom - kRowsTop - display_cfg::kFontLargePx) / 2 + kRowsTop;   // «Завантаження...» тощо (Large)

// Позначка треку, що грає зараз.
constexpr int16_t kMarkX  = 6;
constexpr int16_t kMarkW  = 4;
constexpr int16_t kMarkH  = 14;
constexpr int16_t kMarkDy = (kRowH - kMarkH) / 2;

// --- Нижній рядок ---
constexpr int16_t kFooterY     = kRowsBottom;
constexpr int16_t kFooterH     = kPanelH - kRowsBottom;   // 26
constexpr int16_t kFooterTextY = kFooterY + (kFooterH - display_cfg::kFontSmallPx) / 2;
constexpr int16_t kFooterPadX  = 8;

// [P17c2] Рядок папки: піктограма перед імʼям; нижній рядок: назва папки ліворуч, «N/M» праворуч.
constexpr int16_t kFolderTextX = kTextX + kGlyphW + 6;
constexpr int16_t kRowGlyphDy  = (kRowH - kGlyphH) / 2;
constexpr int16_t kFooterGap   = 12;   // мінімальний проміжок між назвою папки й лічильником

// --- Буфери (статичні, display-задача) ---
constexpr size_t kNameRawBytes = media_list_cfg::kTrackNameMax + 1;   // сире імʼя з кешу (≤ 96 Б + '\0')
constexpr size_t kNameFitBytes = media_list_cfg::kTrackNameMax + 8;   // після sanitizeText + "..." (cap >= довжина + 8)
constexpr size_t kCounterBytes = 24;                                  // «65535/65535*»

// --- [P17c1] Навігація по папках (core/folder_nav.*) ---
// Глибина стека курсорів = максимальна глибина запису папки в кеші списку (media_list_cfg::kMaxFolderDepth: корінь = 0,
// тож зайти можна максимум на kMaxFolderDepth рівнів). Записи глибше за kMaxDepth ігноруються (їх не видно в списку).
constexpr uint8_t kMaxDepth = static_cast<uint8_t>(media_list_cfg::kMaxFolderDepth);
// Скільки підпапок одного рівня вміщає модель вмісту папки (масив індексів у FolderContent). Файли папки — суцільний
// діапазон треків кеша, окремо їх не зберігаємо.
constexpr size_t kMaxSubfolders = media_list_cfg::kMaxFolders;
// Стеля рядків моделі одного екрана: «..» + підпапки + файли (або «порожня папка»). Не менше за kMaxTracks кеша.
constexpr size_t kMaxFolderRows = static_cast<size_t>(media_list_cfg::kMaxTracks) + media_list_cfg::kMaxFolders + 2;

// --- Кольори (ті самі, що в списку станцій) ---
constexpr uint16_t kColorBg          = slc::kColorBg;
constexpr uint16_t kColorHeaderBg    = slc::kColorHeaderBg;
constexpr uint16_t kColorHeaderTitle = slc::kColorHeaderTitle;
constexpr uint16_t kColorHeaderLine  = slc::kColorHeaderLine;
constexpr uint16_t kColorSelectionBg = slc::kColorSelectionBg;
constexpr uint16_t kColorText        = slc::kColorText;
constexpr uint16_t kColorTextSel     = slc::kColorTextSel;
constexpr uint16_t kColorMark        = slc::kColorMark;
constexpr uint16_t kColorStatus      = slc::kColorEmpty;       // «Завантаження...» / «Немає зв'язку» / «Немає файлів»
constexpr uint16_t kColorFooterBg    = slc::kColorHeaderBg;
constexpr uint16_t kColorCounter     = slc::kColorEmpty;
constexpr uint16_t kColorIconOn      = pc::kColorIconOn;       // shuffle / repeat увімкнено
constexpr uint16_t kColorIconOff     = pc::kColorIconOff;      // вимкнено
constexpr uint16_t kColorIconScope   = pc::kColorIconOn;       // «файли» / «папки» (завжди «увімкнено»)

static_assert(kMaxDepth >= 1, "folder navigation needs at least one level");
static_assert(kMaxFolderRows >= media_list_cfg::kMaxTracks && kMaxFolderRows <= 65535, "folder rows must fit uint16_t and cover the cache");
static_assert(kRows >= 2 && kRows <= kMaxVisibleRows, "file list rows out of range");
static_assert(kRowsTop > kHeaderLineY, "rows must start below the header line");
static_assert(kRowsBottom <= kPanelH, "file list rows leave the panel");
static_assert(kFooterH >= display_cfg::kFontSmallPx, "footer row too low for the counter");
static_assert(kFooterTextY >= kFooterY && kFooterTextY + display_cfg::kFontSmallPx <= kPanelH, "counter outside the panel");
static_assert(kTextDy >= 0 && kTextDy + display_cfg::kFontSmallPx <= kRowH, "file name does not fit in its row");
static_assert(kMarkDy >= 0 && kMarkDy + kMarkH <= kRowH, "playing mark does not fit in its row");
static_assert(kMarkX + kMarkW < kTextX, "playing mark overlaps the file name");
static_assert(kPanelW - kTextX - kTextRightPad >= 100, "file name area too narrow");
static_assert(kGlyphY >= 0 && kGlyphY + kGlyphH <= kHeaderH, "glyph does not fit in the header");
static_assert(glyphX(kSlotShuffle) > kHeaderPadX + 60, "icons overlap the header title");
static_assert(kStatusY >= kRowsTop, "status text above the rows");

}  // namespace file_list_cfg
