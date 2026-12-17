// [P17b] ПК-тест чистої логіки екрана «Список файлів» (core/file_list_view.*) і нових піктограм (ui/player_view.*).
// Збірка (одним рядком): g++ -std=c++17 -Wall -Wextra -I src test/file_list_view_test.cpp
//   src/core/file_list_view.cpp src/ui/player_view.cpp -o file_list_view_test
#include <initializer_list>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/file_list_view.h"
#include "ui/player_view.h"

using namespace file_list_view;
using media_list::PlayFileResult;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Фіксована таблиця ширин (пікселі): ASCII = 10, кирилиця (2 Б) = 12, 3-байтові = 14, 4-байтові = 16, "." = 4.
// Пізніше ширина "..." = 12. Рахується по ЗВ'ЯЗНИХ символах UTF-8, тож розрив у середині символу дав би інший результат.
static int32_t tableWidth(const char* s, void*) {
    int32_t w = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(s); *p;) {
        if (*p < 0x80)           { w += (*p == '.') ? 4 : 10; p += 1; }
        else if ((*p & 0xE0) == 0xC0) { w += 12; p += 2; }
        else if ((*p & 0xF0) == 0xE0) { w += 14; p += 3; }
        else if ((*p & 0xF8) == 0xF0) { w += 16; p += 4; }
        else                     { w += 10; p += 1; }   // «чужий» байт
    }
    return w;
}

// Усі байти виводу — повні символи UTF-8 (без висячих продовжень і обірваних ведучих).
static bool validUtf8(const char* s) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s);
    while (*p) {
        int n = (*p < 0x80) ? 1 : ((*p & 0xE0) == 0xC0) ? 2 : ((*p & 0xF0) == 0xE0) ? 3 : ((*p & 0xF8) == 0xF0) ? 4 : 0;
        if (n == 0) return false;
        for (int i = 1; i < n; ++i) if ((p[i] & 0xC0) != 0x80) return false;
        p += n;
    }
    return true;
}

int main() {
    // ---------------- Курсор ----------------
    CHECK(moveSelection(0, 0, 1) == 0);               // порожній
    CHECK(moveSelection(5, 0, -1) == 0);
    CHECK(moveSelection(0, 1, 1) == 0);               // 1 елемент: завжди 0
    CHECK(moveSelection(0, 1, -1) == 0);
    CHECK(moveSelection(0, 10, 1) == 1);
    CHECK(moveSelection(9, 10, 1) == 0);              // обгортання вперед (як у списку станцій)
    CHECK(moveSelection(0, 10, -1) == 9);             // обгортання назад
    CHECK(moveSelection(3, 10, 4) == 7);
    CHECK(moveSelection(8, 10, 5) == 3);              // крок енкодера з акселерацією
    CHECK(moveSelection(1, 10, -5) == 6);
    CHECK(moveSelection(50, 10, 0) == 9);             // sel поза межами (список скоротився) -> затиск
    CHECK(moveSelection(0, 1024, -1) == 1023);        // 1024 елементи
    CHECK(moveSelection(1023, 1024, 1) == 0);
    CHECK(moveSelection(500, 1024, 1) == 501);
    CHECK(moveSelection(0, 2048, -1) == 2047);
    CHECK(clampSelection(5, 0) == 0);
    CHECK(clampSelection(5, 3) == 2);
    CHECK(clampSelection(1, 3) == 1);
    CHECK(initialSelection(-1, 10) == 0);             // невідомо
    CHECK(initialSelection(7, 10) == 7);              // поточний трек
    CHECK(initialSelection(10, 10) == 0);             // поза межами
    CHECK(initialSelection(0, 0) == 0);

    // ---------------- Вікно ----------------
    const uint8_t R = 7;
    CHECK(windowFirst(0, false, 0, 0, R) == 0);       // порожній
    CHECK(windowFirst(0, false, 0, 1, R) == 0);       // 1 елемент
    CHECK(windowFirst(0, false, 2, 5, R) == 0);       // коротший за екран
    CHECK(windowFirst(0, false, 6, 7, R) == 0);       // рівно екран
    CHECK(windowFirst(0, false, 0, 100, R) == 0);     // початок
    CHECK(windowFirst(0, false, 3, 100, R) == 0);     // перший кадр: видно, зверху
    CHECK(windowFirst(0, false, 50, 100, R) == 44);   // перший кадр: «прилипає» до низу
    CHECK(windowFirst(0, false, 99, 100, R) == 93);   // кінець
    CHECK(windowFirst(10, true, 12, 100, R) == 10);   // курсор у вікні — вікно стоїть
    CHECK(windowFirst(10, true, 16, 100, R) == 10);   // нижній рядок вікна
    CHECK(windowFirst(10, true, 17, 100, R) == 11);   // вийшов униз — вікно на 1
    CHECK(windowFirst(10, true, 9, 100, R) == 9);     // вийшов угору
    CHECK(windowFirst(10, true, 99, 100, R) == 93);   // обгортання вперед (стрибок)
    CHECK(windowFirst(93, true, 0, 100, R) == 0);     // обгортання назад
    CHECK(windowFirst(200, true, 99, 100, R) == 93);  // старе вікно поза межами (список скоротився)
    CHECK(windowFirst(5, true, 500, 100, R) == 93);   // sel поза межами
    CHECK(windowFirst(0, false, 1023, 1024, R) == 1017);   // 1024 елементи, кінець
    CHECK(windowFirst(0, true, 0, 1024, R) == 0);

    // ---------------- Обрізання ----------------
    char out[128];
    // ASCII: 6 символів = 60 px
    CHECK(fitName("abcdef", out, sizeof(out), 60, tableWidth, nullptr) == 6 && strcmp(out, "abcdef") == 0);       // рівно по ширині
    // на 1 px вужче: «abcdef» (60) не влізає в 59 -> префікс + "..." (12): 59 - 12 = 47 -> 4 символи (40)
    CHECK(fitName("abcdef", out, sizeof(out), 59, tableWidth, nullptr) == 7 && strcmp(out, "abcd...") == 0);
    CHECK(tableWidth(out, nullptr) <= 59);
    CHECK(fitName("abcdef", out, sizeof(out), 1000, tableWidth, nullptr) == 6 && strcmp(out, "abcdef") == 0);     // з запасом
    CHECK(fitName("", out, sizeof(out), 10, tableWidth, nullptr) == 0 && out[0] == '\0');                         // порожнє імʼя
    // Кирилиця (12 px/символ): "Привіт" = 6 * 12 = 72
    CHECK(fitName("Привіт", out, sizeof(out), 72, tableWidth, nullptr) == 12 && strcmp(out, "Привіт") == 0);
    // 71: потрібен префікс; 71 - 12 = 59 -> 4 символи кирилиці (48) -> "Прив..."
    CHECK(fitName("Привіт", out, sizeof(out), 71, tableWidth, nullptr) > 0 && strcmp(out, "Прив...") == 0);
    CHECK(validUtf8(out));
    // Суміш ASCII + кирилиця: "Track Світло" ширини 10*6 + 12*6 = 132
    CHECK(fitName("Track Світло", out, sizeof(out), 132, tableWidth, nullptr) == strlen("Track Світло"));
    {
        const size_t n = fitName("Track Світло", out, sizeof(out), 100, tableWidth, nullptr);
        CHECK(n == strlen(out) && validUtf8(out) && tableWidth(out, nullptr) <= 100);
        CHECK(n >= 3 && strcmp(out + n - 3, "...") == 0);
        // найдовший можливий: ще один символ не влізав би
        char longer[128];
        const size_t pre = n - 3;
        // додаємо наступний символ оригіналу (повний) і перевіряємо, що з ним уже не влізає
        const char* full = "Track Світло";
        size_t nextLen = 1;
        if (static_cast<uint8_t>(full[pre]) >= 0xC0) nextLen = 2;
        memcpy(longer, full, pre + nextLen);
        memcpy(longer + pre + nextLen, "...", 4);
        CHECK(tableWidth(longer, nullptr) > 100);
    }
    // Ніколи не розриваємо символ: перебір усіх ширин для змішаного імені з 3- і 4-байтовими символами
    {
        const char* mixed = "A\xD0\x96" "B\xE2\x82\xAC" "C\xF0\x9F\x8E\xB5" "D\xD1\x84" "E";   // A Ж B € C 🎵 D ф E
        for (int32_t w = 0; w <= 160; ++w) {
            const size_t n = fitName(mixed, out, sizeof(out), w, tableWidth, nullptr);
            CHECK(n == strlen(out));
            CHECK(validUtf8(out));
            CHECK(tableWidth(out, nullptr) <= w || out[0] == '\0');
        }
    }
    // Ширина "..." (12) більша за доступну -> порожньо
    CHECK(fitName("abcdef", out, sizeof(out), 11, tableWidth, nullptr) == 0 && out[0] == '\0');
    CHECK(fitName("abcdef", out, sizeof(out), 0, tableWidth, nullptr) == 0 && out[0] == '\0');
    // Рівно "..." (12): префікс порожній
    CHECK(fitName("abcdef", out, sizeof(out), 12, tableWidth, nullptr) == 3 && strcmp(out, "...") == 0);
    // Обмеження буфера: cap малий
    CHECK(fitName("abcdef", out, 5, 1000, tableWidth, nullptr) == 4);   // «abcdef» не влізає в 5 Б -> "a..." (4 Б)
    CHECK(strcmp(out, "a...") == 0);
    CHECK(fitName("abcdef", out, 3, 1000, tableWidth, nullptr) == 0 && out[0] == '\0');            // навіть "..." не влізає
    CHECK(fitName("abc", out, 0, 1000, tableWidth, nullptr) == 0);
    CHECK(fitName("abc", nullptr, 8, 1000, tableWidth, nullptr) == 0);
    CHECK(fitName(nullptr, out, sizeof(out), 1000, tableWidth, nullptr) == 0 && out[0] == '\0');
    // Імʼя 96 байт (межа контракту) вписується в буфер kTrackNameMax + 8
    {
        char name96[97];
        for (int i = 0; i < 48; ++i) { name96[2 * i] = static_cast<char>(0xD0); name96[2 * i + 1] = static_cast<char>(0x96); }
        name96[96] = '\0';
        char buf[96 + 8];
        const size_t n = fitName(name96, buf, sizeof(buf), 295, tableWidth, nullptr);
        CHECK(n == strlen(buf) && validUtf8(buf) && tableWidth(buf, nullptr) <= 295);
        CHECK(fitName(name96, buf, sizeof(buf), 10000, tableWidth, nullptr) == 96);
    }

    // ---------------- Таймер ----------------
    CHECK(!timedOut(1000, 1000, 30000));
    CHECK(!timedOut(30999, 1000, 30000));
    CHECK(timedOut(31000, 1000, 30000));              // рівно 30 с
    CHECK(timedOut(100000, 1000, 30000));
    CHECK(!timedOut(500, 1000, 30000));               // lastAction «у майбутньому»
    // скидання подією
    {
        uint32_t last = 1000;
        CHECK(!timedOut(30000, last, 30000));
        last = 29000;                                 // подія (рух енкодера) скинула таймер
        CHECK(!timedOut(58999, last, 30000));
        CHECK(timedOut(59000, last, 30000));
    }
    // переповнення uint32_t
    CHECK(!timedOut(0x00000010u, 0xFFFFFFF0u, 30000));            // 32 мс після переповнення
    CHECK(timedOut(30000u - 16u, 0xFFFFFFF0u, 30000));            // 29984 + 16 = 30000 мс
    CHECK(!timedOut(29000u - 16u, 0xFFFFFFF0u, 30000));
    CHECK(timedOut(0u, 0u - 30000u, 30000));                      // рівно 30 с через 0

    // ---------------- Repeat ----------------
    CHECK(nextRepeat(0) == 2);   // off -> all
    CHECK(nextRepeat(2) == 1);   // all -> one
    CHECK(nextRepeat(1) == 0);   // one -> off
    CHECK(nextRepeat(7) == 2);   // невідоме -> як з off
    { uint8_t r = 0; r = nextRepeat(r); r = nextRepeat(r); r = nextRepeat(r); CHECK(r == 0); }   // цикл

    // ---------------- Результат PLAYFILE ----------------
    CHECK(onPlayResult(PlayFileResult::Ok) == PlayAction::Close);
    CHECK(onPlayResult(PlayFileResult::Stale) == PlayAction::Close);
    CHECK(onPlayResult(PlayFileResult::NotOnline) == PlayAction::Close);
    CHECK(onPlayResult(PlayFileResult::OutOfRange) == PlayAction::Close);
    CHECK(onPlayResult(PlayFileResult::NotReady) == PlayAction::Stay);
    CHECK(onPlayResult(PlayFileResult::TooFast) == PlayAction::Stay);
    CHECK(onPlayResult(PlayFileResult::QueueFull) == PlayAction::Stay);

    CHECK(strcmp(playResultName(PlayFileResult::Stale), "stale_list") == 0);
    CHECK(strcmp(playResultName(PlayFileResult::Ok), "ok") == 0);
    CHECK(strcmp(playResultName(PlayFileResult::NotReady), "list_not_ready") == 0);

    // ---------------- Що показувати ----------------
    CHECK(viewKind(false, true, 10) == ViewKind::NoLink);
    CHECK(viewKind(false, false, 0) == ViewKind::NoLink);
    CHECK(viewKind(true, false, 0) == ViewKind::Loading);
    CHECK(viewKind(true, false, 10) == ViewKind::Loading);
    CHECK(viewKind(true, true, 0) == ViewKind::Empty);
    CHECK(viewKind(true, true, 1) == ViewKind::Rows);

    // ---------------- Лічильник ----------------
    char cnt[24];
    CHECK(formatCounter(0, 0, false, cnt, sizeof(cnt)) > 0 && strcmp(cnt, "0/0") == 0);
    CHECK(formatCounter(0, 1, false, cnt, sizeof(cnt)) > 0 && strcmp(cnt, "1/1") == 0);
    CHECK(formatCounter(11, 1235, false, cnt, sizeof(cnt)) > 0 && strcmp(cnt, "12/1235") == 0);
    CHECK(formatCounter(1234, 1235, true, cnt, sizeof(cnt)) > 0 && strcmp(cnt, "1235/1235*") == 0);   // обрізано -> «*»
    CHECK(formatCounter(5000, 10, false, cnt, sizeof(cnt)) > 0 && strcmp(cnt, "10/10") == 0);           // sel поза межами
    CHECK(formatCounter(65534, 65535, true, cnt, sizeof(cnt)) > 0 && strlen(cnt) < sizeof(cnt));
    CHECK(formatCounter(0, 5, false, nullptr, 0) == 0);

    // ---------------- Предикат закриття ----------------
    CloseInput ok = {};
    ok.onPlayer = true;
    ok.listId = 7;
    ok.baseId = 7;
    CHECK(closeReason(ok) == CloseReason::None);
    { CloseInput c = ok; c.standby = true;       CHECK(closeReason(c) == CloseReason::Standby); }
    { CloseInput c = ok; c.otaActive = true;     CHECK(closeReason(c) == CloseReason::Ota); }
    { CloseInput c = ok; c.irLearn = true;       CHECK(closeReason(c) == CloseReason::IrLearn); }
    { CloseInput c = ok; c.wifiSetup = true;     CHECK(closeReason(c) == CloseReason::WifiSetup); }
    { CloseInput c = ok; c.onPlayer = false;     CHECK(closeReason(c) == CloseReason::InputChange); }
    { CloseInput c = ok; c.linkLost = true;      CHECK(closeReason(c) == CloseReason::LinkLost); }
    { CloseInput c = ok; c.sourceChanged = true; CHECK(closeReason(c) == CloseReason::SourceChange); }
    { CloseInput c = ok; c.mediaGone = true;     CHECK(closeReason(c) == CloseReason::MediaGone); }
    { CloseInput c = ok; c.listId = 8;           CHECK(closeReason(c) == CloseReason::StaleList); }    // LISTID змінився
    { CloseInput c = ok; c.listId = 0;           CHECK(closeReason(c) == CloseReason::StaleList); }    // LISTID,0 / scan
    { CloseInput c = ok; c.baseId = 0; c.listId = 0; CHECK(closeReason(c) == CloseReason::None); }     // ще не завантажено — не «stale»
    { CloseInput c = ok; c.baseId = 0; c.listId = 9; CHECK(closeReason(c) == CloseReason::None); }     // перший id після відкриття
    { CloseInput c = ok; c.timedOut = true;      CHECK(closeReason(c) == CloseReason::Timeout); }
    // Пріоритет: standby важливіший за все; таймаут — найнижчий
    { CloseInput c = ok; c.timedOut = true; c.listId = 8; CHECK(closeReason(c) == CloseReason::StaleList); }
    { CloseInput c = ok; c.standby = true; c.onPlayer = false; c.timedOut = true; CHECK(closeReason(c) == CloseReason::Standby); }
    // Базовий LISTID
    CHECK(trackedListId(0, 0) == 0);
    CHECK(trackedListId(0, 5) == 5);
    CHECK(trackedListId(5, 6) == 5);   // базовий не міняється
    CHECK(trackedListId(5, 0) == 5);
    CHECK(strcmp(closeReasonName(CloseReason::Timeout), "timeout") == 0);
    CHECK(strcmp(closeReasonName(CloseReason::StaleList), "stale_list") == 0);
    CHECK(strcmp(closeReasonName(CloseReason::None), "none") == 0);

    // ---------------- Піктограми Files / Folder (ui/player_view) ----------------
    for (player_view::Glyph g : {player_view::Glyph::Files, player_view::Glyph::Folder}) {
        const char* const* r = player_view::glyphRows(g);
        CHECK(r != nullptr);
        int px = 0;
        for (int y = 0; y < player_view::kGlyphH; ++y) {
            CHECK(r[y] != nullptr && static_cast<int>(strlen(r[y])) == player_view::kGlyphW);
            for (int x = 0; x < player_view::kGlyphW; ++x) {
                CHECK(r[y][x] == 'X' || r[y][x] == '.');
                px += (r[y][x] == 'X');
            }
        }
        CHECK(px > 20);   // не порожня
    }
    CHECK(player_view::glyphRows(player_view::Glyph::Files) != player_view::glyphRows(player_view::Glyph::Folder));

    printf("OK: %d checks\n", g_checks);
    return 0;
}
