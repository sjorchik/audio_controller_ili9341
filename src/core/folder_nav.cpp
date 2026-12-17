// [P17c1] Чиста логіка навігації по папках. Див. core/folder_nav.h.

#include "core/folder_nav.h"

namespace folder_nav {

namespace {

constexpr uint8_t kMaxDepth = file_list_cfg::kMaxDepth;

struct Rec {
    uint16_t first;
    uint16_t count;
    uint8_t depth;
};

bool getRec(const Tree& t, uint16_t k, Rec& r) {
    if (t.folder == nullptr || k >= t.folders) return false;
    return t.folder(t.ctx, k, &r.first, &r.count, &r.depth);
}

// Власні треки папки (діапазон затиснуто до наявних треків). Для плаского списку корінь володіє всіма треками.
bool fileRange(const Tree& t, uint16_t folder, uint16_t& first, uint16_t& count) {
    first = 0;
    count = 0;
    if (t.folders == 0) {
        if (folder != kRoot) return false;
        count = t.tracks;
        return true;
    }
    Rec r;
    if (!getRec(t, folder, r)) return false;
    if (r.first >= t.tracks) return true;   // діапазон поза треками (обрізаний кеш) — порожньо
    uint32_t n = r.count;
    if (static_cast<uint32_t>(r.first) + n > t.tracks) n = static_cast<uint32_t>(t.tracks) - r.first;
    first = r.first;
    count = static_cast<uint16_t>(n);
    return true;
}

// Наступна пряма підпапка папки глибини parentDepth, починаючи з запису from. Онуки пропускаються, запис глибини
// <= parentDepth завершує підпапки. Підпапки глибше за kMaxDepth ігноруються. Нема -> kNone.
uint16_t nextChild(const Tree& t, uint8_t parentDepth, uint32_t from) {
    for (uint32_t j = from; j < t.folders; ++j) {
        Rec r;
        if (!getRec(t, static_cast<uint16_t>(j), r)) return kNone;
        if (r.depth <= parentDepth) return kNone;
        if (r.depth == parentDepth + 1 && r.depth <= kMaxDepth) return static_cast<uint16_t>(j);
    }
    return kNone;
}

// Кількість підпапок (із тим самим обмеженням kMaxSubfolders, що й у buildContent).
uint16_t countSubfolders(const Tree& t, uint16_t folder, uint8_t depth) {
    uint16_t n = 0;
    uint16_t j = nextChild(t, depth, static_cast<uint32_t>(folder) + 1);
    while (j != kNone && n < file_list_cfg::kMaxSubfolders) {
        ++n;
        j = nextChild(t, depth, static_cast<uint32_t>(j) + 1);
    }
    return n;
}

// Позиція child серед підпапок parent (0-базна) або kNone.
uint16_t subPosition(const Tree& t, uint16_t parent, uint8_t parentDepth, uint16_t child) {
    uint16_t n = 0;
    uint16_t j = nextChild(t, parentDepth, static_cast<uint32_t>(parent) + 1);
    while (j != kNone && n < file_list_cfg::kMaxSubfolders) {
        if (j == child) return n;
        ++n;
        j = nextChild(t, parentDepth, static_cast<uint32_t>(j) + 1);
    }
    return kNone;
}

uint8_t depthOf(const Tree& t, uint16_t k) {
    Rec r;
    if (t.folders == 0 || !getRec(t, k, r)) return 0;
    return r.depth;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
uint16_t parentFolder(const Tree& t, uint16_t k) {
    Rec r;
    if (k == kRoot || !getRec(t, k, r)) return kNone;
    if (r.depth == 0) return kNone;   // другий корінь — порушена структура
    for (uint32_t j = k; j-- > 0;) {
        Rec p;
        if (!getRec(t, static_cast<uint16_t>(j), p)) return kNone;
        if (p.depth + 1 == r.depth) return static_cast<uint16_t>(j);
        if (p.depth < r.depth) return kNone;   // pre-order порушено: між батьком і k немає запису глибини d − 1
    }
    return kNone;
}

uint16_t folderOfTrack(const Tree& t, uint16_t track) {
    if (track >= t.tracks) return kNone;
    if (t.folders == 0) return kRoot;
    // Записи відсортовані за first; серед рівних first останній має count > 0 (як MediaListCache::folderOfTrack).
    uint32_t lo = 0;
    uint32_t hi = t.folders;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        Rec r;
        if (!getRec(t, static_cast<uint16_t>(mid), r)) return kNone;
        if (r.first <= track) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return kNone;
    Rec r;
    if (!getRec(t, static_cast<uint16_t>(lo - 1), r)) return kNone;
    if (static_cast<uint32_t>(track) < static_cast<uint32_t>(r.first) + r.count) return static_cast<uint16_t>(lo - 1);
    return kNone;
}

uint8_t ancestors(const Tree& t, uint16_t k, uint16_t* out, uint8_t cap) {
    if (out == nullptr || cap == 0) return 0;
    if (t.folders == 0) {
        if (k != kRoot) return 0;
        out[0] = kRoot;
        return 1;
    }
    Rec r;
    if (!getRec(t, k, r)) return 0;
    if (r.depth > kMaxDepth || static_cast<uint32_t>(r.depth) + 1 > cap) return 0;
    if ((k == kRoot) != (r.depth == 0)) return 0;   // корінь — лише запис 0 і лише глибина 0
    const uint8_t len = static_cast<uint8_t>(r.depth + 1);
    // Іде вгору одним проходом назад: батько на рівні d − 1 лежить лівіше за запис рівня d.
    uint16_t cur = k;
    uint8_t d = r.depth;
    out[d] = k;
    uint32_t j = k;
    while (d > 0) {
        bool found = false;
        while (j-- > 0) {
            Rec p;
            if (!getRec(t, static_cast<uint16_t>(j), p)) return 0;
            if (p.depth + 1 == d) {
                found = true;
                break;
            }
            if (p.depth < d) return 0;   // pre-order порушено
        }
        if (!found) return 0;
        --d;
        cur = static_cast<uint16_t>(j);
        out[d] = cur;
    }
    if (out[0] != kRoot) return 0;
    return len;
}

// ---------------------------------------------------------------------------------------------
bool buildContent(const Tree& t, uint16_t folder, FolderContent& out) {
    out.folder = folder;
    out.subCount = 0;
    out.fileFirst = 0;
    out.fileCount = 0;
    out.truncated = false;
    if (!fileRange(t, folder, out.fileFirst, out.fileCount)) {
        out.fileFirst = 0;
        out.fileCount = 0;
        return false;
    }
    if (t.folders == 0) return true;   // плаский список: підпапок немає
    const uint8_t d = depthOf(t, folder);
    uint16_t j = nextChild(t, d, static_cast<uint32_t>(folder) + 1);
    while (j != kNone) {
        if (out.subCount >= file_list_cfg::kMaxSubfolders) {
            out.truncated = true;
            break;
        }
        out.sub[out.subCount++] = j;
        j = nextChild(t, d, static_cast<uint32_t>(j) + 1);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
uint16_t rowCount(const FolderContent& c, bool atRoot) {
    const uint32_t up = atRoot ? 0 : 1;
    const uint32_t body = static_cast<uint32_t>(c.subCount) + c.fileCount;
    uint32_t n = up + (body == 0 ? 1 : body);
    if (n > file_list_cfg::kMaxFolderRows) n = file_list_cfg::kMaxFolderRows;
    return static_cast<uint16_t>(n);
}

bool rowAt(const FolderContent& c, bool atRoot, uint16_t r, Row& out) {
    out.kind = RowKind::EmptyNote;
    out.index = 0;
    if (r >= rowCount(c, atRoot)) return false;
    uint32_t i = r;
    if (!atRoot) {
        if (i == 0) {
            out.kind = RowKind::Up;
            return true;
        }
        --i;
    }
    if (c.subCount == 0 && c.fileCount == 0) {   // i == 0: єдиний рядок-примітка
        out.kind = RowKind::EmptyNote;
        return true;
    }
    if (i < c.subCount) {
        out.kind = RowKind::Folder;
        out.index = c.sub[i];
        return true;
    }
    i -= c.subCount;
    if (i < c.fileCount) {
        out.kind = RowKind::File;
        out.index = static_cast<uint16_t>(c.fileFirst + i);
        return true;
    }
    return false;
}

uint16_t rowOfFolder(const FolderContent& c, bool atRoot, uint16_t folderIdx) {
    for (uint16_t i = 0; i < c.subCount; ++i) {
        if (c.sub[i] == folderIdx) return static_cast<uint16_t>(i + (atRoot ? 0 : 1));
    }
    return kNoRow;
}

uint16_t rowOfTrack(const FolderContent& c, bool atRoot, uint16_t track) {
    if (track < c.fileFirst || static_cast<uint32_t>(track) >= static_cast<uint32_t>(c.fileFirst) + c.fileCount) return kNoRow;
    const uint32_t r = (atRoot ? 0u : 1u) + c.subCount + (track - c.fileFirst);
    return r < rowCount(c, atRoot) ? static_cast<uint16_t>(r) : kNoRow;
}

// ---------------------------------------------------------------------------------------------
void FolderNav::reset() {
    depth_ = 0;
    for (uint8_t i = 0; i < kMaxDepth; ++i) {
        path_[i] = kNone;
        cursors_[i] = 0;
    }
}

bool FolderNav::enter(uint16_t folderIdx, uint16_t cursor) {
    if (folderIdx == kRoot || folderIdx == kNone) return false;
    if (depth_ >= kMaxDepth) return false;
    path_[depth_] = folderIdx;
    cursors_[depth_] = cursor;
    ++depth_;
    return true;
}

UpResult FolderNav::up() {
    UpResult r;
    r.ok = false;
    r.left = kNone;
    r.cursor = 0;
    if (depth_ == 0) return r;
    --depth_;
    r.ok = true;
    r.left = path_[depth_];
    r.cursor = cursors_[depth_];
    path_[depth_] = kNone;
    cursors_[depth_] = 0;
    return r;
}

bool FolderNav::revalidate(const Tree& t) {
    for (uint8_t i = 0; i < depth_; ++i) {
        const uint16_t k = path_[i];
        const uint16_t expectParent = (i == 0) ? kRoot : path_[i - 1];
        if (t.folders == 0 || k >= t.folders || depthOf(t, k) != i + 1 || parentFolder(t, k) != expectParent) {
            reset();
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
bool openAtTrack(const Tree& t, uint16_t track, FolderNav& nav, uint16_t& cursor) {
    nav.reset();
    cursor = 0;
    const uint16_t f = folderOfTrack(t, track);
    if (f == kNone) return false;
    uint16_t chain[file_list_cfg::kMaxDepth + 1];
    const uint8_t len = ancestors(t, f, chain, static_cast<uint8_t>(file_list_cfg::kMaxDepth + 1));
    if (len == 0) return false;
    for (uint8_t i = 1; i < len; ++i) {
        const uint16_t parent = chain[i - 1];
        const uint16_t pos = subPosition(t, parent, static_cast<uint8_t>(i - 1), chain[i]);
        if (pos == kNone) {   // підпапка не потрапила в модель (обрізано) — курсор лишаємо на початку
            nav.reset();
            return false;
        }
        const uint16_t cur = static_cast<uint16_t>(pos + (parent == kRoot ? 0 : 1));
        if (!nav.enter(chain[i], cur)) {
            nav.reset();
            return false;
        }
    }
    uint16_t first = 0;
    uint16_t count = 0;
    fileRange(t, f, first, count);
    const uint8_t d = static_cast<uint8_t>(len - 1);
    const uint32_t row = (f == kRoot ? 0u : 1u) + countSubfolders(t, f, d) + (track - first);
    cursor = static_cast<uint16_t>(row);
    return true;
}

}  // namespace folder_nav
