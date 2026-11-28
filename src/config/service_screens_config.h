#pragma once

// Константи службових екранів 320×240: WifiSetup (портал точки доступу), OtaUpdate (прогрес прошивки),
// IrLearn (навчання IR-пульта).
// [S2c2c] Створено: ці три екрани малюються на ВСЮ панель 320×240 у стилі основного екрана, EQ + Balance і
// списку станцій: шапка-смуга кольору смуги стану (ml::kColorStatusBg) із заголовком екрана, розділова лінія,
// решта висоти — вміст. Функції екранів не змінені (що показується — те саме, що й було; змінено розкладку,
// шрифти, кольори й мову підписів). Палітра — з screens_cfg::main_layout; усі числа й рядки екранів — тут,
// screens.cpp литеральних координат, кольорів і підписів для цих екранів не містить.
// Шрифти кирилицю мають (підтверджено S2c1 / S2c2a / S2c2b). Апостроф у рядках — ASCII ', типографських
// символів (— “ ” … ’) немає: їх у шрифтах немає.
//
// Розкладка (y, пікселів; висоти шрифтів: XLarge 36, Large 24, Small 17, Tiny 14):
//   Спільна шапка:  0..23 смуга (заголовок Small зліва), 24 розділова лінія, вміст — від y = 28.
//   WifiSetup:      блок «Мережа» (мітка Tiny + SSID Large) і блок «Адреса» (мітка Tiny + URL Large), по центру
//                   висоти над нижньою смугою-підказкою; смуга-підказка «OK: працювати офлайн» (Small) y 200..239.
//   OtaUpdate:      блок по центру висоти вмісту: відсоток (XLarge) · смуга прогресу на всю ширину (28 px) ·
//                   підказка «Не вимикайте живлення» (Small).
//   IrLearn:        блок по центру висоти вмісту: статус (Small) · назва дії (XLarge, якщо не влізає — Large) ·
//                   підказка (Small; лише в стані «конфлікт», місце під неї зарезервоване, щоб не стрибало).

#include <stdint.h>

#include "config/display_config.h"
#include "config/screens_config.h"

namespace service_screen_cfg {

namespace ml = screens_cfg::main_layout;

constexpr int16_t kPanelW = display_cfg::kPanelW;   // 320
constexpr int16_t kPanelH = display_cfg::kPanelH;   // 240

// ---------------------------------------------------------------------------
// Спільна шапка (та сама, що в eq_screen_cfg / station_list_cfg)
// ---------------------------------------------------------------------------
constexpr int16_t kHeaderH      = ml::kStatusH;                                  // 24: висота смуги
constexpr int16_t kHeaderPadX   = 8;                                             // бічний відступ заголовка
constexpr int16_t kHeaderTitleY = (kHeaderH - display_cfg::kFontSmallPx) / 2;    // Small, по центру смуги
constexpr int16_t kHeaderLineY  = kHeaderH;                                      // розділова лінія під шапкою
constexpr int16_t kBodyTop      = kHeaderLineY + 4;                              // 28: верх області вмісту
constexpr int16_t kBodyBottom   = kPanelH;                                       // 240: низ області вмісту
constexpr int16_t kSideMargin   = ml::kSideMargin;                               // 8
constexpr int16_t kContentW     = kPanelW - 2 * kSideMargin;                     // 304: ширина тексту

constexpr uint16_t kColorBg          = ml::kColorBg;
constexpr uint16_t kColorHeaderBg    = ml::kColorStatusBg;
constexpr uint16_t kColorHeaderTitle = ml::kColorWxCity;
constexpr uint16_t kColorHeaderLine  = ml::kColorDivider;

// Висота «стопки» елементів (сума висот + проміжків) -> верх стопки, щоб вона стояла по центру області [top, bottom).
constexpr int16_t centerTop(int16_t top, int16_t bottom, int16_t stackH) {
    return static_cast<int16_t>(top + (bottom - top - stackH) / 2);
}

// ---------------------------------------------------------------------------
// WifiSetup: що показує пристрій, поки піднята точка доступу (назва AP, адреса порталу, підказка про офлайн)
// ---------------------------------------------------------------------------
namespace wifi {

constexpr const char* kTitleText    = "Налаштування Wi-Fi";
constexpr const char* kLabelNetwork = "Мережа";
constexpr const char* kLabelAddress = "Адреса";
constexpr const char* kHintText     = "OK: працювати офлайн";   // OK (кнопка / енкодер / IR) = офлайн-режим
constexpr const char* kUrlPrefix    = "http://";
constexpr const char* kUrlFallbackIp = "192.168.4.1";           // як було: коли IP у стані порожній

// Нижня смуга-підказка (на всю ширину, колір смуги стану).
constexpr int16_t kHintBarH = 40;
constexpr int16_t kHintBarY = kBodyBottom - kHintBarH;                                   // 200
constexpr int16_t kHintTextY = kHintBarY + (kHintBarH - display_cfg::kFontSmallPx) / 2;  // Small, по центру смуги

// Два блоки «мітка + значення», по центру висоти між шапкою й смугою-підказкою.
constexpr int16_t kLabelH    = display_cfg::kFontTinyPx;    // 14
constexpr int16_t kLabelGap  = 4;                           // мітка -> значення
constexpr int16_t kValueH    = display_cfg::kFontLargePx;   // 24
constexpr int16_t kBlockH    = kLabelH + kLabelGap + kValueH;   // 42
constexpr int16_t kBlockGap  = 30;                          // між блоками
constexpr int16_t kStackH    = 2 * kBlockH + kBlockGap;     // 114
constexpr int16_t kStackTop  = centerTop(kBodyTop, kHintBarY, kStackH);   // 57
constexpr int16_t kNetLabelY = kStackTop;
constexpr int16_t kNetValueY = kNetLabelY + kLabelH + kLabelGap;
constexpr int16_t kUrlLabelY = kStackTop + kBlockH + kBlockGap;
constexpr int16_t kUrlValueY = kUrlLabelY + kLabelH + kLabelGap;

constexpr uint16_t kColorLabel   = ml::kColorStatusText;        // мітки «Мережа» / «Адреса»
constexpr uint16_t kColorSsid    = screens_cfg::kColorAccent;   // назва точки доступу (як було: жовтий)
constexpr uint16_t kColorUrl     = display_cfg::kColorWhite;    // адреса порталу (було сірий; тепер білий — головне для користувача)
constexpr uint16_t kColorHintBg  = ml::kColorStatusBg;
constexpr uint16_t kColorHint    = ml::kColorWxCity;

static_assert(kStackTop >= kBodyTop, "WifiSetup blocks start above the content area");
static_assert(kUrlValueY + kValueH <= kHintBarY, "WifiSetup blocks overlap the hint bar");
static_assert(kHintBarY > kBodyTop, "WifiSetup hint bar starts above the content area");
static_assert(kHintTextY >= kHintBarY && kHintTextY + display_cfg::kFontSmallPx <= kBodyBottom,
              "WifiSetup hint text does not fit the hint bar");

}  // namespace wifi

// ---------------------------------------------------------------------------
// OtaUpdate: відсоток, смуга прогресу, підказка. Читає лише AppState.otaProgress.
// ---------------------------------------------------------------------------
namespace ota {

constexpr const char* kTitleText = "Оновлення прошивки";
constexpr const char* kHintText  = "Не вимикайте живлення";

constexpr int16_t kPercentH = display_cfg::kFontXLargePx;   // 36
constexpr int16_t kGapAfterPercent = 16;
constexpr int16_t kBarH     = 28;
constexpr int16_t kGapAfterBar = 18;
constexpr int16_t kHintH    = display_cfg::kFontSmallPx;    // 17
constexpr int16_t kStackH   = kPercentH + kGapAfterPercent + kBarH + kGapAfterBar + kHintH;   // 115
constexpr int16_t kStackTop = centerTop(kBodyTop, kBodyBottom, kStackH);                       // 76
constexpr int16_t kPercentY = kStackTop;
constexpr int16_t kBarY     = kPercentY + kPercentH + kGapAfterPercent;
constexpr int16_t kHintY    = kBarY + kBarH + kGapAfterBar;
constexpr int16_t kBarX     = kSideMargin;
constexpr int16_t kBarW     = kContentW;                    // смуга на всю ширину вмісту (304)
// Рядки, що змінюються при зміні лише відсотка (відсоток + смуга): передаються на панель окремою смугою
// (DisplayManager::setPushBand), коли інші поля стану не змінились. 36 + 16 + 28 = 80 з 240 рядків.
constexpr int16_t kProgressBandY = kPercentY;
constexpr int16_t kProgressBandH = kBarY + kBarH - kPercentY;

constexpr uint16_t kColorPercent = ml::kColorAmber;
constexpr uint16_t kColorBarFrame = screens_cfg::kColorDim;
constexpr uint16_t kColorBarFill  = ml::kColorAmber;
constexpr uint16_t kColorHint     = screens_cfg::kColorDim;

static_assert(kBarW > 2 && kBarH > 2, "OTA bar must have room for the frame");
static_assert(kStackTop >= kBodyTop && kHintY + kHintH <= kBodyBottom, "OtaUpdate block leaves the content area");
static_assert(kProgressBandY >= kBodyTop && kProgressBandY + kProgressBandH <= kHintY, "OTA progress band must not include the hint");

}  // namespace ota

// ---------------------------------------------------------------------------
// IrLearn: статус навчання (Small) над назвою дії (XLarge / Large) і підказка (Small). Лише інформаційний.
// ---------------------------------------------------------------------------
namespace ir {

constexpr const char* kTitleText = "Навчання пульта";
// Статуси (за IrLearnStatus). Назва дії береться з action_names::name() (як було).
constexpr const char* kTextWaiting  = "Натисніть кнопку для дії:";
constexpr const char* kTextConfirm  = "Натисніть ще раз";
constexpr const char* kTextSuccess  = "Збережено!";
constexpr const char* kTextTimeout  = "Час вичерпано";
constexpr const char* kTextConflictFmt = "Вже призначено: %s";   // %s — назва дії, з якою конфлікт
constexpr const char* kHintConflict = "Вирішіть у веб-інтерфейсі";

constexpr int16_t kStatusH = display_cfg::kFontSmallPx;     // 17
constexpr int16_t kGapAfterStatus = 14;
constexpr int16_t kActionH = display_cfg::kFontXLargePx;    // 36 (слот під назву дії)
constexpr int16_t kGapAfterAction = 14;
constexpr int16_t kHintH   = display_cfg::kFontSmallPx;     // 17
constexpr int16_t kStackH  = kStatusH + kGapAfterStatus + kActionH + kGapAfterAction + kHintH;   // 98
constexpr int16_t kStackTop = centerTop(kBodyTop, kBodyBottom, kStackH);                          // 85
constexpr int16_t kStatusY = kStackTop;
constexpr int16_t kActionY = kStatusY + kStatusH + kGapAfterStatus;
constexpr int16_t kHintY   = kActionY + kActionH + kGapAfterAction;
// Якщо назва дії в XLarge не влазить у kContentW — Large по центру того самого слота.
constexpr int16_t kActionLargeDy = (kActionH - display_cfg::kFontLargePx) / 2;

constexpr uint16_t kColorWaiting  = screens_cfg::kColorAccent;
constexpr uint16_t kColorConfirm  = screens_cfg::kColorAccent;
constexpr uint16_t kColorSuccess  = screens_cfg::kColorOk;
constexpr uint16_t kColorTimeout  = screens_cfg::kColorBad;
constexpr uint16_t kColorConflict = screens_cfg::kColorBad;
constexpr uint16_t kColorAction   = display_cfg::kColorFg;
constexpr uint16_t kColorHint     = screens_cfg::kColorDim;

static_assert(kStackTop >= kBodyTop && kHintY + kHintH <= kBodyBottom, "IrLearn block leaves the content area");

}  // namespace ir

static_assert(kHeaderTitleY >= 0 && kHeaderLineY >= kHeaderTitleY + display_cfg::kFontSmallPx,
              "header title must fit the strip");
static_assert(kContentW >= 200, "content area is too narrow");

}  // namespace service_screen_cfg
