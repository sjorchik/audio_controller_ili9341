// [P17c2] Див. core/folder_view.h.

#include "core/folder_view.h"

#include <stdio.h>

namespace folder_view {

uint16_t realRows(const folder_nav::FolderContent& c) {
    return static_cast<uint16_t>(c.subCount + c.fileCount);
}

uint16_t selectableRows(const folder_nav::FolderContent& c, bool atRoot) {
    if (realRows(c) == 0) return atRoot ? 0 : 1;
    return folder_nav::rowCount(c, atRoot);
}

uint16_t clampCursor(const folder_nav::FolderContent& c, bool atRoot, uint16_t sel) {
    const uint16_t n = selectableRows(c, atRoot);
    if (n == 0) return 0;
    return sel >= n ? static_cast<uint16_t>(n - 1) : sel;
}

uint16_t enterCursor(const folder_nav::FolderContent& c, bool atRoot) {
    return (!atRoot && realRows(c) > 0) ? 1 : 0;
}

uint16_t upCursor(const folder_nav::FolderContent& c, bool atRoot, const folder_nav::UpResult& up) {
    const uint16_t row = folder_nav::rowOfFolder(c, atRoot, up.left);
    return row != folder_nav::kNoRow ? row : clampCursor(c, atRoot, up.cursor);
}

size_t formatCounter(const folder_nav::FolderContent& c, bool atRoot, uint16_t sel, bool truncated, char* out,
                     size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    const unsigned m = realRows(c);
    unsigned n = 0;
    if (m > 0) {
        n = static_cast<unsigned>(clampCursor(c, atRoot, sel)) + (atRoot ? 1u : 0u);
        if (n > m) n = m;
    }
    const int w = snprintf(out, cap, "%u/%u%s", n, m, truncated ? "*" : "");
    if (w < 0) {
        out[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : cap - 1;
}

}  // namespace folder_view
