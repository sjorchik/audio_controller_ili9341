#pragma once

// [P17c1] Чиста логіка навігації по папках для екрана «Список файлів» Player (режим «за папками»).
// Без Arduino / FreeRTOS / MediaLink / дисплея: тестується на ПК (test/folder_nav_test.cpp).
//
// Модель даних = кеш списку (core/media_list.h, UART-контракт v6):
//   * треки — плоский список (0-базний індекс);
//   * записи папок — pre-order послідовність {глибина, перший трек, кількість ВЛАСНИХ треків}; запис 0 — КОРІНЬ
//     (глибина 0, count може бути 0); кожен наступний запис має глибину 1..(попередня + 1);
//   * вміст папки f (глибина d) = її власні треки [first, first + count) + підпапки: записи глибини d + 1, що йдуть
//     після f до першого запису глибини <= d. Глибші записи (онуки) належать підпапкам і тут не показуються.
// Папка в цьому модулі = номер запису (uint16_t); корінь = 0. Порядок рядків: «..» (не в корені), підпапки (за порядком
// кеша), файли (за порядком кеша). Нічого не сортується.
// Якщо записів папок немає зовсім (folders == 0), а треки є — це «плаский» список: віртуальний корінь із усіма треками.
//
// Жодної динамічної пам'яті: масиви фіксованого розміру від config/file_list_config.h. НЕ потокобезпечний: викликач
// тримає м'ютекс кеша на час виклику функцій із Tree.

#include <stddef.h>
#include <stdint.h>

#include "config/file_list_config.h"

namespace folder_nav {

constexpr uint16_t kNone = 0xFFFF;     // немає папки / рядка (те саме значення, що MediaListCache::kNoFolder)
constexpr uint16_t kRoot = 0;          // запис кореня
constexpr uint16_t kNoRow = 0xFFFF;

// ---------------------------------------------------------------------------------------------
// Доступ до дерева (легкий інтерфейс: колбек + контекст; у прошивці — обгортка над MediaListCache, у тестах — синтетика)
// ---------------------------------------------------------------------------------------------
struct Tree {
    const void* ctx;
    uint16_t folders;   // кількість записів папок
    uint16_t tracks;    // кількість треків
    // Запис k (< folders): first — 0-базний перший трек, count — власні треки, depth — глибина. false — поза межами.
    bool (*folder)(const void* ctx, uint16_t k, uint16_t* first, uint16_t* count, uint8_t* depth);
};

// Обгортка над будь-яким класом із методами folderCount(), trackCount(), folder(k, first, count, name) і
// folderDepth(k) (тобто над media_list::MediaListCache). Кеш мусить жити, поки живе Tree.
template <class Cache>
struct CacheAccess {
    static bool folder(const void* ctx, uint16_t k, uint16_t* first, uint16_t* count, uint8_t* depth) {
        const Cache& c = *static_cast<const Cache*>(ctx);
        const char* name = nullptr;
        if (!c.folder(k, *first, *count, name)) return false;
        *depth = c.folderDepth(k);
        return true;
    }
};
template <class Cache>
Tree makeTree(const Cache& cache) {
    Tree t;
    t.ctx = &cache;
    t.folders = cache.folderCount();
    t.tracks = cache.trackCount();
    t.folder = &CacheAccess<Cache>::folder;
    return t;
}

// ---------------------------------------------------------------------------------------------
// Запити до дерева
// ---------------------------------------------------------------------------------------------
// Батьківська папка запису k: найближчий попередній запис глибини depth(k) − 1. Корінь / недійсний k / запис глибини 0
// не в корені -> kNone.
uint16_t parentFolder(const Tree& t, uint16_t k);
// Запис папки, що ВЛАСНО містить трек idx (бінарний пошук; записи з count = 0 не повертаються). Нема -> kNone.
// Для плаского списку (folders == 0) -> kRoot, якщо idx < tracks.
uint16_t folderOfTrack(const Tree& t, uint16_t track);
// Ланцюжок предків від кореня до k ВКЛЮЧНО: out[0] = kRoot, out[len − 1] = k; len = depth(k) + 1. Повертає len.
// 0 — помилка: k недійсний, структура дерева порушена, або глибина k > kMaxDepth (папка недосяжна), або len > cap.
uint8_t ancestors(const Tree& t, uint16_t k, uint16_t* out, uint8_t cap);

// ---------------------------------------------------------------------------------------------
// Вміст папки
// ---------------------------------------------------------------------------------------------
struct FolderContent {
    uint16_t folder;                                  // запис папки
    uint16_t sub[file_list_cfg::kMaxSubfolders];      // записи підпапок (прямих нащадків), за порядком кеша
    uint16_t subCount;
    uint16_t fileFirst;                               // перший власний трек (0-базний)
    uint16_t fileCount;                               // кількість власних треків (затиснуто до наявних треків)
    bool truncated;                                   // підпапок більше, ніж kMaxSubfolders
};

// Будує вміст папки. false — папка недійсна (k >= folders; для folders == 0 дозволено лише kRoot, навіть без треків —
// тоді вміст порожній і модель дає один EmptyNote). Підпапки глибше за
// kMaxDepth не потрапляють у вміст. out при false — порожній вміст.
bool buildContent(const Tree& t, uint16_t folder, FolderContent& out);

// ---------------------------------------------------------------------------------------------
// Рядки екрана (модель)
// ---------------------------------------------------------------------------------------------
enum class RowKind : uint8_t { Up, Folder, File, EmptyNote };
struct Row {
    RowKind kind;
    uint16_t index;   // Folder: запис папки; File: 0-базний трек; Up / EmptyNote: 0
};
// Кількість рядків: [«..» якщо !atRoot] + підпапки + файли; якщо ні підпапок, ні файлів — один EmptyNote.
uint16_t rowCount(const FolderContent& c, bool atRoot);
// Рядок r (0-базний). false — поза межами.
bool rowAt(const FolderContent& c, bool atRoot, uint16_t r, Row& out);
// Рядок, у якому лежить підпапка / трек (для курсора). Нема -> kNoRow.
uint16_t rowOfFolder(const FolderContent& c, bool atRoot, uint16_t folderIdx);
uint16_t rowOfTrack(const FolderContent& c, bool atRoot, uint16_t track);

// ---------------------------------------------------------------------------------------------
// Стан навігації: поточна папка + стек курсорів
// ---------------------------------------------------------------------------------------------
struct UpResult {
    bool ok;            // false — вже в корені, нічого не змінено
    uint16_t left;      // папка, з якої вийшли
    uint16_t cursor;    // рядок у батьківській папці, який відновити (там, де стояв курсор при вході)
};

class FolderNav {
public:
    FolderNav() { reset(); }
    // Корінь, порожній стек.
    void reset();
    // Поточна папка (запис); корінь = kRoot.
    uint16_t current() const { return depth_ == 0 ? kRoot : path_[depth_ - 1]; }
    bool atRoot() const { return depth_ == 0; }
    // Скільки рівнів нижче кореня (0 = корінь).
    uint8_t depth() const { return depth_; }
    // Заходить у підпапку folderIdx; cursor — рядок ПОТОЧНОЇ папки, на якому стояв курсор (запам'ятовується для up()).
    // false (стан не змінено): folderIdx == kRoot / kNone, або стек повний (kMaxDepth). Що folderIdx справді підпапка
    // поточної — відповідальність викликача (береться з рядка Folder моделі).
    bool enter(uint16_t folderIdx, uint16_t cursor);
    // Виходить у батьківську папку.
    UpResult up();
    // Перевіряє стек проти (можливо, перезавантаженого) дерева: кожен рівень мусить існувати, мати глибину = номер
    // рівня й справжнього батька. Інакше reset(). Повертає true, якщо стан лишився.
    bool revalidate(const Tree& t);

private:
    uint16_t path_[file_list_cfg::kMaxDepth];     // path_[i] = папка на рівні i + 1
    uint16_t cursors_[file_list_cfg::kMaxDepth];  // cursors_[i] = курсор у папці рівня i (0 = корінь) у момент входу
    uint8_t depth_;
};

// Відкриває навігацію в папці, що містить трек (для відкриття списку на поточному треку): nav = ланцюжок від кореня,
// cursor = рядок треку в його папці, а курсори предків — рядки відповідних підпапок. true — трек знайдено й досяжний.
// false — nav = корінь, cursor = 0 (трек без папки, папка глибше за kMaxDepth, пошкоджене дерево).
bool openAtTrack(const Tree& t, uint16_t track, FolderNav& nav, uint16_t& cursor);

}  // namespace folder_nav
