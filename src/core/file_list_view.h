#pragma once

// [P17b] Чиста логіка екрана «Список файлів» Player (без Arduino / LovyanGFX / FreeRTOS — тестується на ПК:
// test/file_list_view_test.cpp). Курсор, вікно, обрізання імен, таймер автозакриття, предикат закриття списку,
// цикл repeat, реакція на результат PLAYFILE, лічильник «N/M». Малює screens.cpp, стан тримає AppController.
// Усі числа (рядків на екрані, таймаут) приходять параметрами; значення — config/file_list_config.h.

#include <stddef.h>
#include <stdint.h>

#include "core/media_list.h"   // media_list::PlayFileResult (чистий заголовок)

namespace file_list_view {

// --- Курсор ---
// Крок по колу (як у списку станцій: модуль count, обгортання в обидва боки). count == 0 -> 0.
uint16_t moveSelection(uint16_t sel, uint16_t count, int delta);
// Затискає sel у 0..count-1 (список міг скоротитись). count == 0 -> 0.
uint16_t clampSelection(uint16_t sel, uint16_t count);
// Початковий курсор: cur (0-базний індекс поточного треку; < 0 — невідомо) або 0, якщо поза межами.
uint16_t initialSelection(int32_t cur, uint16_t count);

// --- Вікно ---
// Перший видимий рядок. Поки курсор у вікні — вікно не рухається (їде курсор); на краю вікно зсувається.
// prevValid == false (перший кадр після відкриття): курсор видно, «прилипає» до низу (як у списку станцій).
// count <= rows -> 0.
uint16_t windowFirst(uint16_t prevFirst, bool prevValid, uint16_t sel, uint16_t count, uint8_t rows);

// --- Обрізання імен ---
// Ширина тексту в пікселях (UTF-8, нульовий кінець); ctx — довільний контекст викликача (у прошивці — шрифт).
typedef int32_t (*WidthFn)(const char* utf8, void* ctx);
// Вписує src у maxW пікселів: якщо влізає — копія; інакше найдовший префікс по МЕЖІ UTF-8-символу + "..." (ASCII).
// Багатобайтові символи не розриваються. Якщо навіть "..." ширше за maxW — порожній рядок. cap — розмір out разом із
// '\0' (текст також обмежено cap - 1 байтом; cap > 192 затискається до 192). Повертає довжину без '\0'.
// cap == 0 або out == nullptr -> 0. src == nullptr -> порожній рядок.
size_t fitName(const char* src, char* out, size_t cap, int32_t maxW, WidthFn width, void* ctx);

// --- Таймер ---
// true, якщо від lastActionMs пройшло >= timeoutMs (знакова різниця за модулем 2^32: переповнення millis() не заважає;
// lastActionMs «у майбутньому» -> false).
bool timedOut(uint32_t nowMs, uint32_t lastActionMs, uint32_t timeoutMs);

// --- Repeat ---
// Цикл LEFT: off (0) -> all (2) -> one (1) -> off (0). Невідоме значення -> 2 (як з off).
uint8_t nextRepeat(uint8_t cur);

// --- Вибір файла ---
enum class PlayAction : uint8_t { Close, Stay };
// Успіх -> Close; Stale / NotOnline / OutOfRange -> Close (список недійсний); NotReady / TooFast / QueueFull -> Stay
// (користувач може повторити).
PlayAction onPlayResult(media_list::PlayFileResult r);
// Для логу: "ok" / "not_online" / "list_not_ready" / "stale_list" / "out_of_range" / "too_fast" / "queue_full" (як у веб-API).
const char* playResultName(media_list::PlayFileResult r);

// --- Що показувати ---
enum class ViewKind : uint8_t { Rows, Loading, NoLink, Empty };
// linkOnline == false -> NoLink; !ready -> Loading; ready && count == 0 -> Empty; інакше Rows.
ViewKind viewKind(bool linkOnline, bool ready, uint16_t count);

// «N/M» (N = sel + 1) + «*», якщо truncated; count == 0 -> «0/0». Повертає довжину; cap >= 16.
size_t formatCounter(uint16_t sel, uint16_t count, bool truncated, char* out, size_t cap);

// --- Закриття списку ---
enum class CloseReason : uint8_t {
    None,
    Standby,       // standby (також «тихий» перезапуск)
    Ota,           // початок OTA
    IrLearn,       // початок навчання IR
    WifiSetup,     // піднято AP / налаштування Wi-Fi
    InputChange,   // активний вхід більше не Player
    LinkLost,      // лінк був Online і зник
    SourceChange,  // модуль перемкнув джерело (SD <-> USB, off, BT)
    MediaGone,     // носій активного джерела зник (SD вийнято / USB відключено)
    StaleList,     // LISTID змінився (або став 0) — список недійсний
    Timeout,       // бездіяльність kTimeoutMs
};
const char* closeReasonName(CloseReason r);   // для логу: "standby", "ota", ...

struct CloseInput {
    bool onPlayer;        // активний вхід = Player
    bool standby;
    bool otaActive;
    bool irLearn;
    bool wifiSetup;
    bool linkLost;        // лінк був Online після відкриття списку, а зараз не Online
    bool sourceChanged;   // джерело модуля відрізняється від того, що було при відкритті
    bool mediaGone;       // активне джерело SD / USB без носія
    uint16_t listId;      // поточний LISTID кешу (0 = немає)
    uint16_t baseId;      // LISTID, з яким працює список (0 = ще не зафіксовано)
    bool timedOut;        // див. timedOut()
};
// Перша збіжна причина за порядком переліку CloseReason (від найсерйознішої). None — тримати список відкритим.
CloseReason closeReason(const CloseInput& in);
// Базовий LISTID: перший ненульовий, побачений після відкриття, лишається базовим. Повертає нове значення base.
uint16_t trackedListId(uint16_t base, uint16_t currentId);

}  // namespace file_list_view
