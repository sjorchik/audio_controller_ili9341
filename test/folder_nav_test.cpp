// [P17c1] ПК-тест чистої логіки навігації по папках (core/folder_nav.*).
// Збірка (одним рядком): g++ -std=c++17 -Wall -Wextra -I src test/folder_nav_test.cpp src/core/folder_nav.cpp -o folder_nav_test
//   (з ASan / UBSan: додати -fsanitize=address,undefined -g)
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "core/folder_nav.h"

using namespace folder_nav;
namespace cfg = file_list_cfg;

// Тест припускає, що кеш має глибину >= 3 (дерево sampleTree) і вміщує >= 33 підпапки одного рівня (тест на 1024 записи).
static_assert(cfg::kMaxDepth >= 3, "folder_nav_test assumes media_list_cfg::kMaxFolderDepth >= 3");

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Синтетичний кеш: той самий інтерфейс, що в MediaListCache (folderCount, trackCount, folder, folderDepth).
struct FakeCache {
    struct R { uint16_t first, count; uint8_t depth; };
    std::vector<R> recs;
    uint16_t tracks = 0;
    mutable uint32_t calls = 0;   // лічильник звернень до записів (перевірка лінійності)

    // Додає запис: власні n файлів (треки нумеруються підряд, як у pre-order).
    uint16_t add(uint8_t depth, uint16_t n) {
        recs.push_back({tracks, n, depth});
        tracks = static_cast<uint16_t>(tracks + n);
        return static_cast<uint16_t>(recs.size() - 1);
    }
    uint16_t folderCount() const { return static_cast<uint16_t>(recs.size()); }
    uint16_t trackCount() const { return tracks; }
    bool folder(uint16_t k, uint16_t& first, uint16_t& count, const char*& name) const {
        ++calls;
        if (k >= recs.size()) return false;
        first = recs[k].first;
        count = recs[k].count;
        name = "";
        return true;
    }
    uint8_t folderDepth(uint16_t k) const { return k < recs.size() ? recs[k].depth : 0; }
};

static std::vector<Row> allRows(const FolderContent& c, bool atRoot) {
    std::vector<Row> v;
    const uint16_t n = rowCount(c, atRoot);
    for (uint16_t i = 0; i < n; ++i) {
        Row r;
        if (rowAt(c, atRoot, i, r)) v.push_back(r);
    }
    return v;
}

// Типове дерево (індекси записів):
//  0 root(d0, 2 файли: тр 0,1)
//  1  A(d1, 1 файл: тр 2)
//  2   A1(d2, 2 файли: тр 3,4)
//  3    A1x(d3, 1 файл: тр 5)
//  4   A2(d2, 0 файлів)
//  5  B(d1, 3 файли: тр 6,7,8)
//  6  C(d1, 0 файлів, лише підпапка)
//  7   C1(d2, 1 файл: тр 9)
static FakeCache sampleTree() {
    FakeCache c;
    c.add(0, 2); c.add(1, 1); c.add(2, 2); c.add(3, 1); c.add(2, 0); c.add(1, 3); c.add(1, 0); c.add(2, 1);
    return c;
}

int main() {
    // ---------------- Порожній список й один запис ----------------
    {
        FakeCache c;
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc));                 // віртуальний порожній корінь: лише примітка
        CHECK(fc.subCount == 0 && fc.fileCount == 0 && rowCount(fc, true) == 1);
        Row er; CHECK(rowAt(fc, true, 0, er) && er.kind == RowKind::EmptyNote);
        CHECK(!buildContent(t, 5, fc));
        CHECK(folderOfTrack(t, 0) == kNone);
        CHECK(parentFolder(t, 0) == kNone);
        uint16_t chain[4];
        CHECK(ancestors(t, 0, chain, 4) == 1 && chain[0] == kRoot);   // віртуальний корінь
        CHECK(ancestors(t, 1, chain, 4) == 0);
        FolderNav nav; uint16_t cur = 99;
        CHECK(!openAtTrack(t, 0, nav, cur) && cur == 0 && nav.atRoot());
    }
    {   // один запис-корінь з одним файлом
        FakeCache c; c.add(0, 1);
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc));
        CHECK(fc.subCount == 0 && fc.fileFirst == 0 && fc.fileCount == 1 && !fc.truncated);
        CHECK(rowCount(fc, true) == 1);
        Row r; CHECK(rowAt(fc, true, 0, r) && r.kind == RowKind::File && r.index == 0);
        CHECK(!rowAt(fc, true, 1, r));
        CHECK(folderOfTrack(t, 0) == kRoot && folderOfTrack(t, 1) == kNone);
        FolderNav nav; uint16_t cur = 99;
        CHECK(openAtTrack(t, 0, nav, cur) && nav.atRoot() && cur == 0);
    }
    {   // один запис-корінь без файлів: «порожня папка»
        FakeCache c; c.add(0, 0);
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc));
        CHECK(rowCount(fc, true) == 1);
        Row r; CHECK(rowAt(fc, true, 0, r) && r.kind == RowKind::EmptyNote);
    }

    // ---------------- Пласке (без папок) ----------------
    {
        FakeCache c; c.add(0, 5);   // корінь з 5 файлами
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc) && fc.subCount == 0 && fc.fileCount == 5);
        const std::vector<Row> v = allRows(fc, true);
        CHECK(v.size() == 5);
        for (uint16_t i = 0; i < 5; ++i) CHECK(v[i].kind == RowKind::File && v[i].index == i);
        CHECK(rowOfTrack(fc, true, 3) == 3 && rowOfTrack(fc, true, 5) == kNoRow);
        CHECK(folderOfTrack(t, 4) == kRoot);
    }
    {   // зовсім без записів папок, але треки є: віртуальний корінь
        struct NoFolders {
            uint16_t folderCount() const { return 0; }
            uint16_t trackCount() const { return 4; }
            bool folder(uint16_t, uint16_t&, uint16_t&, const char*&) const { return false; }
            uint8_t folderDepth(uint16_t) const { return 0; }
        } nf;
        Tree t = makeTree(nf);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc) && fc.fileFirst == 0 && fc.fileCount == 4 && fc.subCount == 0);
        CHECK(!buildContent(t, 1, fc));
        CHECK(folderOfTrack(t, 3) == kRoot && folderOfTrack(t, 4) == kNone);
        uint16_t ch[2]; CHECK(ancestors(t, kRoot, ch, 2) == 1 && ch[0] == kRoot);
        FolderNav nav; uint16_t cur = 0;
        CHECK(openAtTrack(t, 2, nav, cur) && nav.atRoot() && cur == 2);
    }

    // ---------------- Вкладене дерево на 3+ рівні ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        CHECK(t.folders == 8 && t.tracks == 10);
        FolderContent fc;
        // корінь: підпапки A(1), B(5), C(6); файли 0,1
        CHECK(buildContent(t, kRoot, fc));
        CHECK(fc.subCount == 3 && fc.sub[0] == 1 && fc.sub[1] == 5 && fc.sub[2] == 6);
        CHECK(fc.fileFirst == 0 && fc.fileCount == 2);
        std::vector<Row> v = allRows(fc, true);
        CHECK(v.size() == 5);
        CHECK(v[0].kind == RowKind::Folder && v[0].index == 1);
        CHECK(v[2].kind == RowKind::Folder && v[2].index == 6);
        CHECK(v[3].kind == RowKind::File && v[3].index == 0 && v[4].index == 1);
        CHECK(rowOfFolder(fc, true, 5) == 1 && rowOfFolder(fc, true, 2) == kNoRow);
        // A: «..», підпапки A1(2), A2(4), файл 2; онук A1x(3) не показується
        CHECK(buildContent(t, 1, fc));
        CHECK(fc.subCount == 2 && fc.sub[0] == 2 && fc.sub[1] == 4);
        CHECK(fc.fileFirst == 2 && fc.fileCount == 1);
        v = allRows(fc, false);
        CHECK(v.size() == 4 && v[0].kind == RowKind::Up && v[1].index == 2 && v[2].index == 4 && v[3].kind == RowKind::File && v[3].index == 2);
        CHECK(rowOfFolder(fc, false, 4) == 2 && rowOfTrack(fc, false, 2) == 3);
        // A1: лише підпапка A1x і файли 3,4
        CHECK(buildContent(t, 2, fc) && fc.subCount == 1 && fc.sub[0] == 3 && fc.fileFirst == 3 && fc.fileCount == 2);
        // A1x: листок
        CHECK(buildContent(t, 3, fc) && fc.subCount == 0 && fc.fileFirst == 5 && fc.fileCount == 1);
        // B: файли 6..8, без підпапок
        CHECK(buildContent(t, 5, fc) && fc.subCount == 0 && fc.fileFirst == 6 && fc.fileCount == 3);
        // недійсна папка
        CHECK(!buildContent(t, 8, fc) && !buildContent(t, kNone, fc));
    }

    // ---------------- Порожня папка ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, 4, fc));   // A2: ні файлів, ні підпапок
        CHECK(fc.subCount == 0 && fc.fileCount == 0);
        CHECK(rowCount(fc, false) == 2);   // «..» + примітка
        Row r;
        CHECK(rowAt(fc, false, 0, r) && r.kind == RowKind::Up);
        CHECK(rowAt(fc, false, 1, r) && r.kind == RowKind::EmptyNote);
        CHECK(!rowAt(fc, false, 2, r));
        CHECK(rowOfTrack(fc, false, 0) == kNoRow);
    }

    // ---------------- Папка лише з підпапками ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, 6, fc));   // C: count 0, одна підпапка C1
        CHECK(fc.subCount == 1 && fc.sub[0] == 7 && fc.fileCount == 0);
        CHECK(rowCount(fc, false) == 2);
        Row r; CHECK(rowAt(fc, false, 1, r) && r.kind == RowKind::Folder && r.index == 7);
    }

    // ---------------- Остання папка в кінці списку ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, 7, fc));   // C1 — останній запис
        CHECK(fc.subCount == 0 && fc.fileFirst == 9 && fc.fileCount == 1);
        CHECK(folderOfTrack(t, 9) == 7);
        CHECK(parentFolder(t, 7) == 6);
        // нащадки останньої папки не виходять за межі (scan зупиняється на кінці)
        CHECK(buildContent(t, 6, fc) && fc.subCount == 1);
    }

    // ---------------- Обрізане дерево ----------------
    {
        // Кеш вмістив лише 4 треки: записи за межею мають first >= tracks; папка без нащадків.
        FakeCache c;
        c.add(0, 2); c.add(1, 2);
        c.recs.push_back({4, 3, 1});     // запис цілком поза треками (кеш обрізано)
        c.recs.push_back({4, 0, 2});     // і його нащадок
        Tree t = makeTree(c);
        CHECK(t.tracks == 4);
        FolderContent fc;
        CHECK(buildContent(t, 2, fc) && fc.fileCount == 0 && fc.subCount == 1);   // порожня, не падає
        CHECK(buildContent(t, 3, fc) && fc.fileCount == 0 && fc.subCount == 0);
        // діапазон частково поза треками — затискається
        FakeCache d; d.add(0, 0); d.recs.push_back({0, 10, 1}); d.tracks = 6;
        Tree td = makeTree(d);
        CHECK(buildContent(td, 1, fc) && fc.fileFirst == 0 && fc.fileCount == 6);
        CHECK(folderOfTrack(td, 5) == 1 && folderOfTrack(td, 6) == kNone);
    }

    // ---------------- Глибина понад kMaxDepth ----------------
    {
        // Ланцюжок глибин 0..kMaxDepth + 3: по одному файлу в кожній.
        FakeCache c;
        const uint8_t top = static_cast<uint8_t>(cfg::kMaxDepth + 3);
        for (uint8_t d = 0; d <= top; ++d) c.add(d, 1);
        Tree t = makeTree(c);
        FolderContent fc;
        const uint16_t last = static_cast<uint16_t>(cfg::kMaxDepth);   // запис глибини kMaxDepth — найглибша досяжна
        CHECK(buildContent(t, last, fc));
        CHECK(fc.subCount == 0);                       // глибша підпапка ігнорується
        CHECK(fc.fileCount == 1 && fc.fileFirst == last);
        uint16_t chain[cfg::kMaxDepth + 2];
        CHECK(ancestors(t, last, chain, cfg::kMaxDepth + 2) == cfg::kMaxDepth + 1);
        CHECK(chain[0] == kRoot && chain[cfg::kMaxDepth] == last);
        CHECK(ancestors(t, static_cast<uint16_t>(last + 1), chain, cfg::kMaxDepth + 2) == 0);   // недосяжна
        CHECK(buildContent(t, static_cast<uint16_t>(last + 1), fc) && fc.subCount == 0);          // без падіння
        // відкриття на треці в недосяжній папці -> корінь
        FolderNav nav; uint16_t cur = 5;
        CHECK(!openAtTrack(t, static_cast<uint16_t>(last + 2), nav, cur) && nav.atRoot() && cur == 0);
        // відкриття на треці в найглибшій досяжній папці
        CHECK(openAtTrack(t, last, nav, cur) && nav.depth() == cfg::kMaxDepth && nav.current() == last);
        // стек повний: далі не зайти
        CHECK(!nav.enter(static_cast<uint16_t>(last + 1), 0) && nav.depth() == cfg::kMaxDepth);
        // сама глибина > 255 у записі (uint8) не ламає: ланцюжок до 255
        FakeCache e;
        for (uint16_t d = 0; d < 256; ++d) e.add(static_cast<uint8_t>(d), 0);
        Tree te = makeTree(e);
        CHECK(buildContent(te, 0, fc) && fc.subCount == 1);
        CHECK(buildContent(te, 255, fc) && fc.subCount == 0);
        CHECK(ancestors(te, 255, chain, cfg::kMaxDepth + 2) == 0);
    }

    // ---------------- enter / up з відновленням курсора ----------------
    {
        FolderNav nav;
        CHECK(nav.atRoot() && nav.current() == kRoot && nav.depth() == 0);
        UpResult u = nav.up();
        CHECK(!u.ok && nav.atRoot());                  // вихід із кореня — нічого
        CHECK(!nav.enter(kRoot, 0) && !nav.enter(kNone, 0));
        CHECK(nav.enter(1, 7));                        // у корені курсор був на рядку 7
        CHECK(!nav.atRoot() && nav.current() == 1 && nav.depth() == 1);
        CHECK(nav.enter(2, 3));                        // у папці 1 — на рядку 3
        CHECK(nav.enter(3, 0));                        // у папці 2 — на рядку 0
        CHECK(nav.current() == 3 && nav.depth() == 3);
        u = nav.up();
        CHECK(u.ok && u.left == 3 && u.cursor == 0 && nav.current() == 2);
        u = nav.up();
        CHECK(u.ok && u.left == 2 && u.cursor == 3 && nav.current() == 1);
        // повторний вхід в іншу папку не бере старий курсор
        CHECK(nav.enter(4, 9));
        u = nav.up();
        CHECK(u.ok && u.left == 4 && u.cursor == 9 && nav.current() == 1);
        u = nav.up();
        CHECK(u.ok && u.left == 1 && u.cursor == 7 && nav.atRoot());
        u = nav.up();
        CHECK(!u.ok);
        // reset
        nav.enter(1, 1); nav.enter(2, 2);
        nav.reset();
        CHECK(nav.atRoot() && nav.depth() == 0 && !nav.up().ok);
        // повний стек і відкат
        for (uint8_t i = 0; i < cfg::kMaxDepth; ++i) CHECK(nav.enter(static_cast<uint16_t>(i + 1), i));
        CHECK(!nav.enter(100, 0));
        for (int i = cfg::kMaxDepth - 1; i >= 0; --i) {
            u = nav.up();
            CHECK(u.ok && u.left == static_cast<uint16_t>(i + 1) && u.cursor == i);
        }
        CHECK(nav.atRoot());
    }

    // ---------------- Обхід по моделі: вхід через рядок, вихід через «..» ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        FolderNav nav; FolderContent fc;
        CHECK(buildContent(t, nav.current(), fc));
        uint16_t cursor = rowOfFolder(fc, nav.atRoot(), 1);      // стали на папці A
        CHECK(cursor == 0);
        Row r; CHECK(rowAt(fc, nav.atRoot(), cursor, r) && r.kind == RowKind::Folder);
        CHECK(nav.enter(r.index, cursor));
        CHECK(buildContent(t, nav.current(), fc) && !nav.atRoot());
        cursor = rowOfFolder(fc, nav.atRoot(), 4);               // A2
        CHECK(cursor == 2);
        CHECK(rowAt(fc, nav.atRoot(), cursor, r) && r.index == 4);
        CHECK(nav.enter(r.index, cursor));
        CHECK(buildContent(t, nav.current(), fc));
        CHECK(rowAt(fc, nav.atRoot(), 0, r) && r.kind == RowKind::Up);
        UpResult u = nav.up();
        CHECK(u.ok && u.left == 4 && u.cursor == 2 && nav.current() == 1);
        CHECK(buildContent(t, nav.current(), fc));
        CHECK(rowAt(fc, nav.atRoot(), u.cursor, r) && r.kind == RowKind::Folder && r.index == 4);   // курсор повернувся на A2
        CHECK(nav.revalidate(t));
    }

    // ---------------- Батьківська папка ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        CHECK(parentFolder(t, 0) == kNone);       // корінь
        CHECK(parentFolder(t, 1) == 0);           // A -> root
        CHECK(parentFolder(t, 2) == 1);           // A1 -> A
        CHECK(parentFolder(t, 3) == 2);           // A1x -> A1 (глибина 3)
        CHECK(parentFolder(t, 4) == 1);           // A2 -> A (повернення на глибину 1 після гілки)
        CHECK(parentFolder(t, 5) == 0);           // B -> root
        CHECK(parentFolder(t, 6) == 0);           // C -> root
        CHECK(parentFolder(t, 7) == 6);           // C1 -> C
        CHECK(parentFolder(t, 8) == kNone);       // поза межами
        CHECK(parentFolder(t, kNone) == kNone);
        // порушена структура (другий запис глибини 0, пропуск рівня)
        FakeCache bad; bad.add(0, 1); bad.add(0, 1); bad.add(2, 1);
        Tree tb = makeTree(bad);
        CHECK(parentFolder(tb, 1) == kNone);
        CHECK(parentFolder(tb, 2) == kNone);
        FolderContent fc; CHECK(buildContent(tb, 0, fc) && fc.subCount == 0);   // без падіння
    }

    // ---------------- Ланцюжок предків ----------------
    {
        FakeCache c = sampleTree();
        Tree t = makeTree(c);
        uint16_t ch[8];
        CHECK(ancestors(t, 0, ch, 8) == 1 && ch[0] == 0);
        CHECK(ancestors(t, 3, ch, 8) == 4 && ch[0] == 0 && ch[1] == 1 && ch[2] == 2 && ch[3] == 3);
        CHECK(ancestors(t, 4, ch, 8) == 3 && ch[0] == 0 && ch[1] == 1 && ch[2] == 4);
        CHECK(ancestors(t, 7, ch, 8) == 3 && ch[1] == 6 && ch[2] == 7);
        CHECK(ancestors(t, 5, ch, 8) == 2 && ch[1] == 5);
        CHECK(ancestors(t, 3, ch, 3) == 0);        // cap замалий
        CHECK(ancestors(t, 99, ch, 8) == 0);
        CHECK(ancestors(t, 3, nullptr, 8) == 0);
        // відкриття списку на треці: трек 5 — в A1x (запис 3): корінь -> A -> A1 -> A1x
        FolderNav nav; uint16_t cur = 0;
        CHECK(openAtTrack(t, 5, nav, cur));
        CHECK(nav.depth() == 3 && nav.current() == 3);
        FolderContent fc; CHECK(buildContent(t, nav.current(), fc));
        CHECK(cur == 1 + 0 + 0);                       // «..» + 0 підпапок + перший файл => рядок 1
        Row r; CHECK(rowAt(fc, false, cur, r) && r.kind == RowKind::File && r.index == 5);
        // курсори предків = рядки відповідних підпапок
        UpResult u = nav.up();   // з A1x у A1
        CHECK(u.ok && u.left == 3 && u.cursor == 1);   // в A1: «..», A1x -> рядок 1
        u = nav.up();            // з A1 у A
        CHECK(u.ok && u.left == 2 && u.cursor == 1);   // в A: «..», A1 (перша підпапка) -> рядок 1
        u = nav.up();            // з A у корінь
        CHECK(u.ok && u.left == 1 && u.cursor == 0);   // в корені A — перший рядок
        CHECK(nav.atRoot());
        // трек 9 (C1): корінь -> C -> C1; C — третя підпапка кореня -> рядок 2
        CHECK(openAtTrack(t, 9, nav, cur) && nav.depth() == 2 && nav.current() == 7);
        CHECK(buildContent(t, 7, fc) && cur == 1);
        u = nav.up(); CHECK(u.cursor == 1 && u.left == 7);
        u = nav.up(); CHECK(u.cursor == 2 && u.left == 6);
        // трек 1 — власний файл кореня: рядок = 3 підпапки + 1
        CHECK(openAtTrack(t, 1, nav, cur) && nav.atRoot() && cur == 4);
        // трек без папки (поза списком)
        CHECK(!openAtTrack(t, 10, nav, cur) && nav.atRoot() && cur == 0);
        // перевірка revalidate: стан із чужого дерева скидається
        nav.reset(); nav.enter(7, 0);                  // 7 не є підпапкою кореня (глибина 2, рівень 1)
        CHECK(!nav.revalidate(t) && nav.atRoot());
        nav.enter(5, 0); nav.enter(6, 0);              // 6 — не дитина 5
        CHECK(!nav.revalidate(t) && nav.atRoot());
        FakeCache shrunk; shrunk.add(0, 1);
        nav.enter(1, 0);
        CHECK(!nav.revalidate(makeTree(shrunk)) && nav.atRoot());   // кеш перезавантажився й скоротився
        nav.enter(1, 0); nav.enter(2, 0);
        CHECK(nav.revalidate(t) && nav.depth() == 2);
    }

    // ---------------- Папка в кінці списку, що закінчується глибоким записом ----------------
    {
        // root(0) -> X(1) -> Y(2) -> Z(3); усі в кінці; після Z нічого
        FakeCache c; c.add(0, 1); c.add(1, 0); c.add(2, 0); c.add(3, 2);
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, 1, fc) && fc.subCount == 1 && fc.sub[0] == 2);
        CHECK(buildContent(t, 3, fc) && fc.subCount == 0 && fc.fileCount == 2);
        FolderNav nav; uint16_t cur = 0;
        CHECK(openAtTrack(t, 2, nav, cur) && nav.depth() == 3 && cur == 2);   // «..» + файл 1 => рядок 2 (треки 1,2 у Z)
    }

    // ---------------- 1024 записи: лінійність (кількість звернень, не час) ----------------
    {
        // 1024 записи: корінь + 32 папки глибини 1, у кожній 31 підпапка глибини 2 (по 1 файлу).
        FakeCache c; c.add(0, 3);
        for (int a = 0; a < 32; ++a) {
            c.add(1, 1);
            for (int b = 0; b < 31; ++b) c.add(2, 1);
        }
        CHECK(c.folderCount() == 1025);
        // Складніше за kMaxFolders у прошивці — тест перевіряє лише складність; обмежимо підпапки kMaxSubfolders.
        Tree t = makeTree(c);
        c.calls = 0;
        uint32_t built = 0;
        for (uint16_t k = 0; k < t.folders; ++k) {
            FolderContent fc;
            if (buildContent(t, k, fc)) ++built;
        }
        CHECK(built == 1025);
        // сума підстрибків по піддеревах: ≤ n * (depth + 2) звернень із запасом ×2
        CHECK(c.calls <= static_cast<uint32_t>(1025) * (cfg::kMaxDepth + 2) * 2);
        // той самий список ×4: звернень не більше ніж ×~5 (лінійно, не квадратично)
        FakeCache c4; c4.add(0, 3);
        for (int a = 0; a < 128; ++a) {
            c4.add(1, 1);
            for (int b = 0; b < 31; ++b) c4.add(2, 1);
        }
        Tree t4 = makeTree(c4);
        const uint32_t before = c.calls;
        c.calls = 0; c4.calls = 0;
        for (uint16_t k = 0; k < t.folders; ++k) { FolderContent fc; buildContent(t, k, fc); }
        for (uint16_t k = 0; k < t4.folders; ++k) { FolderContent fc; buildContent(t4, k, fc); }
        (void)before;
        CHECK(c4.calls <= c.calls * 5);
        // ланцюжок предків для найдальшого запису — теж лінійно
        c.calls = 0;
        uint16_t ch[cfg::kMaxDepth + 1];
        CHECK(ancestors(t, 1024, ch, cfg::kMaxDepth + 1) == 3);
        CHECK(c.calls <= 1025u * 2);
        // відкриття на останньому треці
        FolderNav nav; uint16_t cur = 0;
        if (cfg::kMaxSubfolders >= 33) {   // інакше остання папка не потрапляє в модель кореня (обрізано) — це правильно
            CHECK(openAtTrack(t, static_cast<uint16_t>(t.tracks - 1), nav, cur) && nav.depth() == 2);
        } else {
            CHECK(!openAtTrack(t, static_cast<uint16_t>(t.tracks - 1), nav, cur) && nav.atRoot() && cur == 0);
        }
    }

    // ---------------- Обмеження kMaxSubfolders ----------------
    {
        FakeCache c; c.add(0, 0);
        for (size_t i = 0; i < cfg::kMaxSubfolders + 5; ++i) c.add(1, 0);
        Tree t = makeTree(c);
        FolderContent fc;
        CHECK(buildContent(t, kRoot, fc));
        CHECK(fc.truncated && fc.subCount == cfg::kMaxSubfolders);
        CHECK(rowCount(fc, true) == cfg::kMaxSubfolders);
        CHECK(rowCount(fc, true) <= cfg::kMaxFolderRows);
    }

    printf("folder_nav_test: OK, %d checks\n", g_checks);
    return 0;
}
