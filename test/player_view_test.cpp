// ПК-тест [P3]: g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I src test/player_view_test.cpp src/ui/player_view.cpp -o player_view_test
#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include "ui/player_view.h"
using namespace player_view;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static bool san(const char* in, const char* want, size_t cap = 64) {
    char b[64];
    sanitizeText(in, b, cap);
    if (strcmp(b, want) != 0) { printf("  san('%s') = '%s', want '%s'\n", in, b, want); return false; }
    return true;
}

int main() {
    // --- піктограми: розміри, алфавіт, непорожні ---
    const Glyph all[] = {Glyph::Shuffle, Glyph::Repeat, Glyph::RepeatOne, Glyph::Play, Glyph::Pause, Glyph::Stop, Glyph::Scan};
    for (Glyph g : all) {
        const char* const* r = glyphRows(g);
        int px = 0;
        for (int y = 0; y < kGlyphH; ++y) {
            CHECK(r[y] != nullptr && (int)strlen(r[y]) == kGlyphW);
            for (int x = 0; x < kGlyphW; ++x) { CHECK(r[y][x] == 'X' || r[y][x] == '.'); px += r[y][x] == 'X'; }
        }
        CHECK(px > 8);
    }
    // ескіз піктограм для перегляду очима
    for (Glyph g : {Glyph::Shuffle, Glyph::Repeat, Glyph::RepeatOne, Glyph::Play, Glyph::Pause, Glyph::Stop, Glyph::Scan}) {
        const char* const* r = glyphRows(g);
        for (int y = 0; y < kGlyphH; ++y) printf("%s\n", r[y]);
        printf("\n");
    }

    // --- sanitizeText ---
    CHECK(san("Привіт, світе", "Привіт, світе"));
    CHECK(san("Ґрунт Їжачок Єдність", "Ґрунт Їжачок Єдність"));
    CHECK(san("a\xE2\x80\x94" "b", "a-b"));                 // —
    CHECK(san("a\xE2\x80\x93" "b", "a-b"));                 // –
    CHECK(san("\xE2\x80\x9CX\xE2\x80\x9D", "\"X\""));       // “X”
    CHECK(san("it\xE2\x80\x99s", "it's"));                  // ’
    CHECK(san("wait\xE2\x80\xA6", "wait..."));              // …
    CHECK(san("\xE2\x88\x92" "5", "-5"));                   // −
    CHECK(san("caf\xC3\xA9 \xC5\x82", "caf\xC3\xA9 \xC5\x82")); // é ł (Latin-1 / Ext-A)
    CHECK(san("\xE4\xBD\xA0\xE5\xA5\xBD", "??"));           // CJK
    CHECK(san("x\xF0\x9F\x98\x80y", "x?y"));                // емодзі = один '?'
    CHECK(san("a\tb\nc", "a b c"));                         // керівні -> пробіл
    CHECK(san("  a  ", "  a"));                             // звичайні пробіли лишаються, хвостові прибираються
    CHECK(san("\t\tab\r\n", "ab"));                         // керівні на початку / в кінці зникають
    CHECK(san("a\xC2\xA0\xC2\xA0" "b", "a b"));               // NBSP -> один пробіл
    CHECK(san("a\xC2\xAD" "b", "ab"));                       // SHY пропускається
    CHECK(san("ab\xD0", "ab?"));                             // обірваний UTF-8
    CHECK(san("\xFF\xFE", "??"));                           // сміття
    CHECK(san("\xC0\x80", "??"));                           // overlong
    CHECK(san("\xED\xA0\x80", "???"));                      // сурогат
    CHECK(san("", ""));
    // обрізання по межі символу: «Привіт» = 12 байт, cap 6 -> 2 літери (4 байти)
    { char b[6]; CHECK(sanitizeText("Привіт", b, sizeof b) == 4 && strcmp(b, "Пр") == 0); }
    { char b[4]; CHECK(sanitizeText("Привіт", b, sizeof b) == 2 && strcmp(b, "П") == 0); }
    { char b[4]; CHECK(sanitizeText("a\xE2\x80\xA6", b, sizeof b) == 1 && strcmp(b, "a") == 0); }  // "..." не влазить цілком
    { char b[8]; memset(b, 'z', sizeof b); sanitizeText("ab", b, sizeof b); CHECK(b[2] == 0 && b[7] == 0); }
    { char b[4] = {1,1,1,1}; CHECK(sanitizeText(nullptr, b, sizeof b) == 0 && b[0] == 0); }
    CHECK(sanitizeText("x", nullptr, 4) == 0);
    { char b[4]; CHECK(sanitizeText("x", b, 0) == 0); }

    // --- formatTime ---
    char t[16];
    formatTime(0, t, sizeof t);        CHECK(strcmp(t, "00:00") == 0);
    formatTime(59, t, sizeof t);       CHECK(strcmp(t, "00:59") == 0);
    formatTime(60, t, sizeof t);       CHECK(strcmp(t, "01:00") == 0);
    formatTime(3599, t, sizeof t);     CHECK(strcmp(t, "59:59") == 0);
    formatTime(99 * 60 + 59, t, sizeof t); CHECK(strcmp(t, "99:59") == 0);
    formatTime(100 * 60, t, sizeof t); CHECK(strcmp(t, "100:00") == 0);
    formatTime(123 * 60 + 45, t, sizeof t); CHECK(strcmp(t, "123:45") == 0);
    formatTime(0xFFFFFFFFu, t, sizeof t);   CHECK(strcmp(t, "99999:59") == 0);
    { char b[4]; formatTime(3599, b, sizeof b); CHECK(strlen(b) <= 3); }
    CHECK(formatTime(1, nullptr, 4) == 0);

    // --- formatTag ---
    char tag[56];
    formatTag(Src::None, false, "x", tag, sizeof tag);          CHECK(strcmp(tag, "Player") == 0);
    formatTag(Src::Sd, true, "Phone", tag, sizeof tag);         CHECK(strcmp(tag, "SD") == 0);
    formatTag(Src::Usb, true, "Phone", tag, sizeof tag);        CHECK(strcmp(tag, "USB") == 0);
    formatTag(Src::Bt, true, "Phone", tag, sizeof tag);         CHECK(strcmp(tag, "BT Phone") == 0);
    formatTag(Src::Bt, false, "Phone", tag, sizeof tag);        CHECK(strcmp(tag, "BT") == 0);   // імʼя лишилось у дзеркалі
    formatTag(Src::Bt, true, "", tag, sizeof tag);              CHECK(strcmp(tag, "BT") == 0);
    formatTag(Src::Bt, true, nullptr, tag, sizeof tag);         CHECK(strcmp(tag, "BT") == 0);
    formatTag(Src::Bt, true, "\xE2\x80\x99s \xE4\xBD\xA0", tag, sizeof tag); CHECK(strcmp(tag, "BT 's ?") == 0);
    formatTag(Src::Bt, true, "Телефон", tag, sizeof tag);       CHECK(strcmp(tag, "BT Телефон") == 0);
    { char b[8]; formatTag(Src::Bt, true, "Телефон", b, sizeof b); CHECK(strcmp(b, "BT ") == 0 || strcmp(b, "BT Т") == 0 || strcmp(b, "BT Те") == 0); CHECK(strlen(b) < 8); }
    { char b[6]; formatTag(Src::Bt, true, "Телефон", b, sizeof b); CHECK(strcmp(b, "BT ") == 0 || strcmp(b, "BT Т") == 0); }
    CHECK(formatTag(Src::Sd, false, nullptr, nullptr, 8) == 0);

    // --- formatTrackCount ---
    char cnt[16];
    CHECK(formatTrackCount(3, 120, cnt, sizeof cnt) == 7 && strcmp(cnt, "3 / 120") == 0);
    CHECK(formatTrackCount(0, 120, cnt, sizeof cnt) == 0 && cnt[0] == 0);
    CHECK(formatTrackCount(3, 0, cnt, sizeof cnt) == 0 && cnt[0] == 0);
    CHECK(formatTrackCount(0, 0, cnt, sizeof cnt) == 0);
    CHECK(formatTrackCount(65535, 65535, cnt, sizeof cnt) == 13 && strcmp(cnt, "65535 / 65535") == 0);

    // --- elapsedMs / extrapolatePos ---
    CHECK(elapsedMs(1500, 1000) == 500);
    CHECK(elapsedMs(1000, 1500) == 0);                       // «майбутнє»
    CHECK(elapsedMs(100, 0xFFFFFF00u) == 356);               // wrap millis()
    CHECK(extrapolatePos(10, 200, 1000, 3500, true, 3000) == 12);
    CHECK(extrapolatePos(10, 200, 1000, 3500, false, 3000) == 10);   // пауза: без екстраполяції
    CHECK(extrapolatePos(10, 200, 1000, 100000, true, 3000) == 13);  // стеля 3 с
    CHECK(extrapolatePos(199, 200, 0, 5000, true, 5000) == 200);     // не далі dur
    CHECK(extrapolatePos(250, 200, 0, 0, false, 3000) == 200);       // pos > dur -> dur
    CHECK(extrapolatePos(250, 0, 0, 0, false, 3000) == 250);         // dur = 0: без обмеження
    CHECK(extrapolatePos(10, 0, 0xFFFFFF00u, 100, true, 3000) == 10);// wrap: 356 мс -> +0
    CHECK(extrapolatePos(10, 0, 0xFFFFFC00u, 1100, true, 5000) == 12); // wrap: 2 с
    CHECK(extrapolatePos(0xFFFFFFFFu, 0, 0, 5000, true, 5000) == 0xFFFFFFFFu);  // без переповнення

    // --- progress ---
    CHECK(progressPermille(10, 0) == -1);
    CHECK(progressPermille(0, 100) == 0);
    CHECK(progressPermille(50, 100) == 500);
    CHECK(progressPermille(100, 100) == 1000);
    CHECK(progressPermille(500, 100) == 1000);               // dur < pos
    CHECK(progressPermille(1, 3) == 333);
    CHECK(progressFillPx(-1, 175) == 0 && progressFillPx(0, 175) == 0);
    CHECK(progressFillPx(500, 175) == 87 && progressFillPx(1000, 175) == 175 && progressFillPx(5000, 175) == 175);
    CHECK(progressFillPx(500, 0) == 0 && progressFillPx(500, -5) == 0);

    // --- PosFilter ---
    PosFilter f; filterReset(f);
    CHECK(filterPos(f, 10, 1, 2) == 10);
    CHECK(filterPos(f, 11, 1, 2) == 11);
    CHECK(filterPos(f, 10, 1, 2) == 11);                     // відскок на 1 с ігнорується
    CHECK(filterPos(f, 9, 1, 2) == 11);                      // на 2 с теж
    CHECK(filterPos(f, 8, 1, 2) == 8);                       // на 3 с — це перемотка / новий трек
    CHECK(filterPos(f, 9, 1, 2) == 9);
    CHECK(filterPos(f, 3, 2, 2) == 3);                       // інший ключ скидає фільтр
    CHECK(trackKey(1, Src::Sd, "a") != trackKey(2, Src::Sd, "a"));
    CHECK(trackKey(1, Src::Sd, "a") != trackKey(1, Src::Usb, "a"));
    CHECK(trackKey(1, Src::Sd, "a") != trackKey(1, Src::Sd, "b"));
    CHECK(trackKey(1, Src::Sd, "a") == trackKey(1, Src::Sd, "a"));
    CHECK(trackKey(1, Src::Sd, nullptr) == trackKey(1, Src::Sd, ""));

    // --- makeProgress ---
    const ProgressParams prm = {3000, 2500, 2};
    PosFilter pf; filterReset(pf);
    ProgressView v = makeProgress(Phase::Play, 10, 200, 1000, 2200, pf, 7, prm);
    CHECK(v.hasTimes && v.hasBar && !v.dim && !v.scanning && v.posSec == 11 && v.durSec == 200 && v.permille == 55);
    v = makeProgress(Phase::Play, 10, 200, 0, 2200, pf, 7, prm);     // TIME ще не приходив
    CHECK(!v.hasTimes && !v.hasBar && v.permille == -1);
    v = makeProgress(Phase::Play, 10, 200, 1000, 4000, pf, 7, prm);  // 3 с без TIME у Play
    CHECK(!v.hasTimes);
    filterReset(pf);
    v = makeProgress(Phase::Pause, 10, 200, 1000, 400000, pf, 7, prm);   // пауза: час лишається, не біжить
    CHECK(v.hasTimes && v.dim && v.posSec == 10 && v.hasBar);
    v = makeProgress(Phase::Play, 10, 0, 1000, 1500, pf, 7, prm);    // dur невідома: лише позиція
    CHECK(v.hasTimes && !v.hasBar && v.permille == -1 && v.posSec == 10);
    v = makeProgress(Phase::Scan, 10, 200, 1000, 1500, pf, 7, prm);
    CHECK(v.scanning && !v.hasTimes);
    v = makeProgress(Phase::Stop, 10, 200, 1000, 1500, pf, 7, prm);
    CHECK(!v.hasTimes && !v.scanning);
    v = makeProgress(Phase::Idle, 10, 200, 1000, 1500, pf, 7, prm);
    CHECK(!v.hasTimes && !v.scanning);
    v = makeProgress(Phase::Play, 5, 4, 1000, 1000, pf, 7, prm);     // pos > dur
    CHECK(v.posSec == 4 && v.permille == 1000);
    // wrap millis() у середині треку
    filterReset(pf);
    v = makeProgress(Phase::Play, 20, 300, 0xFFFFFC18u, 1000 - 1000 + 0x18u + 1000u, pf, 9, prm);
    CHECK(v.hasTimes && v.posSec == 22);
    // антидрижання через makeProgress
    filterReset(pf);
    v = makeProgress(Phase::Play, 10, 200, 1000, 2100, pf, 5, prm);  CHECK(v.posSec == 11);
    v = makeProgress(Phase::Play, 10, 200, 2150, 2200, pf, 5, prm);  CHECK(v.posSec == 11);  // новий TIME «10» — не назад
    ProgressView a = v, b = v;
    CHECK(sameProgress(a, b));
    b.posSec++; CHECK(!sameProgress(a, b));
    b = a; b.dim = !b.dim; CHECK(!sameProgress(a, b));

    // --- відновлення після паузи: смуга не зникає, позиція не стрибає ---
    filterReset(pf);
    v = makeProgress(Phase::Play, 10, 200, 1000, 1500, pf, 3, prm);   CHECK(v.hasTimes && v.posSec == 10);
    v = makeProgress(Phase::Pause, 12, 200, 2000, 2100, pf, 3, prm);  CHECK(v.hasTimes && v.dim && v.posSec == 12);
    v = makeProgress(Phase::Pause, 12, 200, 2000, 60000, pf, 3, prm); CHECK(v.hasTimes && v.posSec == 12);
    v = makeProgress(Phase::Play, 12, 200, 2000, 60000, pf, 3, prm);  // resume, TIME ще старий
    CHECK(v.hasTimes && v.hasBar && !v.dim && v.posSec == 12);
    v = makeProgress(Phase::Play, 12, 200, 2000, 61000, pf, 3, prm);  CHECK(v.hasTimes && v.posSec == 13);
    v = makeProgress(Phase::Play, 13, 200, 61020, 61100, pf, 3, prm); CHECK(v.hasTimes && v.posSec == 13);   // свіжий TIME
    v = makeProgress(Phase::Play, 13, 200, 61020, 70000, pf, 3, prm); CHECK(!v.hasTimes);                      // TIME пропав
    // швидка пауза / відновлення: стара мітка не додає зайвого
    filterReset(pf);
    makeProgress(Phase::Play, 10, 200, 1000, 1100, pf, 4, prm);
    makeProgress(Phase::Pause, 11, 200, 1900, 2000, pf, 4, prm);
    v = makeProgress(Phase::Play, 11, 200, 1900, 2400, pf, 4, prm);   CHECK(v.posSec == 11);
    // перший кадр на Play (вхід на екран під час відтворення)
    filterReset(pf);
    v = makeProgress(Phase::Play, 50, 200, 9000, 9300, pf, 5, prm);   CHECK(v.hasTimes && v.posSec == 50);
    // Pause без попереднього Play (вхід на екран під паузою)
    filterReset(pf);
    v = makeProgress(Phase::Pause, 50, 200, 100, 90000, pf, 5, prm);  CHECK(v.hasTimes && v.dim && v.posSec == 50);

    // --- ErrTracker ---
    ErrTracker e; errReset(e);
    CHECK(!errUpdate(e, 5, 1000, 3000));                     // базова лінія — без показу (стара помилка)
    CHECK(!errUpdate(e, 5, 1100, 3000));
    CHECK(errUpdate(e, 6, 2000, 3000));                      // нова помилка
    CHECK(errUpdate(e, 6, 4999, 3000));
    CHECK(!errUpdate(e, 6, 5000, 3000));                     // 3 с минуло
    CHECK(!errUpdate(e, 6, 9000, 3000));
    CHECK(errUpdate(e, 7, 10000, 3000));
    CHECK(errUpdate(e, 8, 11000, 3000));                     // друга помилка під час показу продовжує
    CHECK(!errUpdate(e, 8, 14000, 3000));
    CHECK(!errUpdate(e, 0, 15000, 3000));                    // лічильник скинуто модулем: без показу
    CHECK(errUpdate(e, 1, 16000, 3000));                     // нова після скидання
    errReset(e);
    CHECK(!errUpdate(e, 1, 17000, 3000));                    // після reset — знову базова лінія
    // wrap millis()
    errReset(e); errUpdate(e, 1, 0xFFFFFF00u, 3000);
    CHECK(errUpdate(e, 2, 0xFFFFFF10u, 3000));
    CHECK(errUpdate(e, 2, 100, 3000));                       // через wrap ще < 3 с
    CHECK(!errUpdate(e, 2, 4000, 3000));

    // --- errText ---
    CHECK(strcmp(errText("no_media"), "Немає носія") == 0);
    CHECK(strcmp(errText("read_fail"), "Помилка читання") == 0);
    CHECK(strcmp(errText("decode_fail"), "Помилка декодування") == 0);
    CHECK(strcmp(errText("too_many_files"), "Забагато файлів") == 0);
    CHECK(strcmp(errText("bt_fail"), "Помилка Bluetooth") == 0);
    CHECK(strcmp(errText("bad_state"), "Недоступно зараз") == 0);
    CHECK(strcmp(errText("unknown_cmd"), "Помилка") == 0);
    CHECK(strcmp(errText("zzz"), "Помилка") == 0);
    CHECK(strcmp(errText(""), "Помилка") == 0 && strcmp(errText(nullptr), "Помилка") == 0);

    CHECK(strcmp(srcName(Src::Bt), "bt") == 0 && strcmp(phaseName(Phase::Pause), "pause") == 0);

    printf("OK: %d checks\n", g_checks);
    return 0;
}
