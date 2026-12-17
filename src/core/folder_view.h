#pragma once

// [P17c2] Чиста логіка режиму «за папками» екрана «Список файлів» Player: політика курсора та лічильник «N/M».
// Доповнює core/folder_nav.* (дерево й рядки). Без Arduino: тестується на ПК (test/folder_view_test.cpp).
// «Реальні» рядки = підпапки + файли; «..» та «Порожня папка» реальними не є.

#include <stddef.h>
#include <stdint.h>

#include "core/folder_nav.h"

namespace folder_view {

// Кількість реальних рядків папки (M у лічильнику).
uint16_t realRows(const folder_nav::FolderContent& c);
// Скільки рядків доступно курсору: усі, крім примітки «Порожня папка» (вона не вибирається).
uint16_t selectableRows(const folder_nav::FolderContent& c, bool atRoot);
// Затискає курсор у доступні рядки.
uint16_t clampCursor(const folder_nav::FolderContent& c, bool atRoot, uint16_t sel);
// Курсор після входу в папку: перший реальний рядок; у порожній папці — «..».
uint16_t enterCursor(const folder_nav::FolderContent& c, bool atRoot);
// Курсор після «..»: на папку, з якої вийшли; якщо її немає — збережений курсор (затиснутий).
uint16_t upCursor(const folder_nav::FolderContent& c, bool atRoot, const folder_nav::UpResult& up);
// «N/M» + «*», якщо truncated. N — позиція серед реальних рядків (на «..» — 0). Повертає довжину без '\0'.
size_t formatCounter(const folder_nav::FolderContent& c, bool atRoot, uint16_t sel, bool truncated, char* out,
                     size_t cap);

// ---------------------------------------------------------------------------------------------
// [P17c3] Синхронізація зі SCOPE модуля. `scope` модуля — єдине джерело правди для режиму екрана; усе нижче — чисті
// inline-функції (без folder_nav.cpp), тестуються на ПК (test/folder_view_scope_test.cpp).
// ---------------------------------------------------------------------------------------------
enum class ListMode : uint8_t { All, Folders };

// Режим екрана за scope модуля (PlayerInfo.scopeKnown / scopeFolder): невідомий -> «усі файли» (SCOPE 0).
inline ListMode modeForScope(bool scopeKnown, bool scopeFolder) {
    return (scopeKnown && scopeFolder) ? ListMode::Folders : ListMode::All;
}

// Чи треба перемкнути екран, щоб він збігся з бажаним режимом.
inline bool needsSwitch(bool screenFolders, ListMode want) {
    return screenFolders != (want == ListMode::Folders);
}

// Значення для SCOPE при RIGHT: протилежне ПОТОЧНОМУ scope модуля (true = SCOPE 1 «за папками»).
inline bool nextScopeFolder(bool scopeKnown, bool scopeFolder) {
    return modeForScope(scopeKnown, scopeFolder) == ListMode::All;
}

// Що робить BACK / MENU: «за папками» на глибині > 0 — на рівень вгору (як «..»); у корені й у «усіх файлах» — закрити.
enum class BackAction : uint8_t { Close, Up };
inline BackAction backAction(bool screenFolders, bool atRoot) {
    return (screenFolders && !atRoot) ? BackAction::Up : BackAction::Close;
}

// Трек для folder_nav::openAtTrack при вмиканні «за папками»: поточний трек, якщо він у межах кеша; інакше kNone
// (openAtTrack тоді дає корінь і курсор 0).
inline uint16_t openTrack(int32_t currentTrack, uint16_t trackCount) {
    return (currentTrack >= 0 && currentTrack < static_cast<int32_t>(trackCount)) ? static_cast<uint16_t>(currentTrack)
                                                                                  : folder_nav::kNone;
}

}  // namespace folder_view

