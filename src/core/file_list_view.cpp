// [P17b] Чиста логіка екрана «Список файлів» Player. Див. core/file_list_view.h.

#include "core/file_list_view.h"

#include <stdio.h>
#include <string.h>

namespace file_list_view {

namespace {
constexpr size_t kMaxFitCap = 192;   // стеля cap у fitName (масив меж на стеку: 384 Б)
constexpr const char* kDots = "...";
constexpr size_t kDotsLen = 3;

inline bool isContinuation(char c) {
    return (static_cast<uint8_t>(c) & 0xC0) == 0x80;
}
}  // namespace

uint16_t moveSelection(uint16_t sel, uint16_t count, int delta) {
    if (count == 0) return 0;
    if (sel >= count) sel = static_cast<uint16_t>(count - 1);
    int32_t n = (static_cast<int32_t>(sel) + static_cast<int32_t>(delta)) % static_cast<int32_t>(count);
    if (n < 0) n += count;
    return static_cast<uint16_t>(n);
}

uint16_t clampSelection(uint16_t sel, uint16_t count) {
    if (count == 0) return 0;
    return sel >= count ? static_cast<uint16_t>(count - 1) : sel;
}

uint16_t initialSelection(int32_t cur, uint16_t count) {
    if (cur < 0 || cur >= static_cast<int32_t>(count)) return 0;
    return static_cast<uint16_t>(cur);
}

uint16_t windowFirst(uint16_t prevFirst, bool prevValid, uint16_t selIn, uint16_t count, uint8_t rows) {
    if (rows == 0 || count <= rows) return 0;
    const int cnt = static_cast<int>(count);
    const int r = static_cast<int>(rows);
    const int sel = (selIn >= count) ? (cnt - 1) : static_cast<int>(selIn);
    const int maxFirst = cnt - r;
    int first;
    if (!prevValid) {
        first = (sel >= r) ? (sel - r + 1) : 0;
    } else {
        first = static_cast<int>(prevFirst);
        if (first > maxFirst) first = maxFirst;
        if (first < 0) first = 0;
        if (sel < first) {
            first = sel;
        } else if (sel > first + r - 1) {
            first = sel - r + 1;
        }
    }
    return static_cast<uint16_t>(first);
}

size_t fitName(const char* src, char* out, size_t cap, int32_t maxW, WidthFn width, void* ctx) {
    if (out == nullptr || cap == 0) return 0;
    out[0] = '\0';
    if (src == nullptr || width == nullptr) return 0;
    if (cap > kMaxFitCap) cap = kMaxFitCap;

    const size_t len = strlen(src);
    // 1. Влізає повністю (і в буфер) — копія без змін.
    if (len < cap) {
        memcpy(out, src, len + 1);
        if (width(out, ctx) <= maxW) return len;
    }
    // 2. Межі символів: допустимі довжини префікса p (p == 0 або src[p] — не продовження). p <= cap - 4 (місце під "...").
    if (cap < kDotsLen + 1) {   // навіть "..." не влізе в буфер
        out[0] = '\0';
        return 0;
    }
    const size_t pMax = (len < cap - kDotsLen - 1) ? len : (cap - kDotsLen - 1);
    uint16_t bnd[kMaxFitCap];
    size_t n = 0;
    for (size_t p = 0; p <= pMax; ++p) {
        if (p == len || !isContinuation(src[p])) bnd[n++] = static_cast<uint16_t>(p);
    }
    // 3. Двійковий пошук найбільшого префікса, з яким «префікс + ...» влізає (ширина монотонна за довжиною).
    auto fits = [&](size_t k) -> bool {
        const size_t p = bnd[k];
        memcpy(out, src, p);
        memcpy(out + p, kDots, kDotsLen + 1);
        return width(out, ctx) <= maxW;
    };
    if (!fits(0)) {   // навіть самі "..." не влізають
        out[0] = '\0';
        return 0;
    }
    size_t lo = 0;
    size_t hi = n - 1;
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (fits(mid)) lo = mid;
        else           hi = mid - 1;
    }
    const size_t p = bnd[lo];
    memcpy(out, src, p);
    memcpy(out + p, kDots, kDotsLen + 1);
    return p + kDotsLen;
}

bool timedOut(uint32_t nowMs, uint32_t lastActionMs, uint32_t timeoutMs) {
    const int32_t diff = static_cast<int32_t>(nowMs - lastActionMs);
    return diff >= 0 && static_cast<uint32_t>(diff) >= timeoutMs;
}

uint8_t nextRepeat(uint8_t cur) {
    switch (cur) {
        case 2:  return 1;   // all -> one
        case 1:  return 0;   // one -> off
        case 0:
        default: return 2;   // off -> all
    }
}

PlayAction onPlayResult(media_list::PlayFileResult r) {
    using media_list::PlayFileResult;
    switch (r) {
        case PlayFileResult::Ok:
        case PlayFileResult::Stale:
        case PlayFileResult::NotOnline:
        case PlayFileResult::OutOfRange:
            return PlayAction::Close;
        case PlayFileResult::NotReady:
        case PlayFileResult::TooFast:
        case PlayFileResult::QueueFull:
        default:
            return PlayAction::Stay;
    }
}

const char* playResultName(media_list::PlayFileResult r) {
    using media_list::PlayFileResult;
    switch (r) {
        case PlayFileResult::Ok:         return "ok";
        case PlayFileResult::NotOnline:  return "not_online";
        case PlayFileResult::NotReady:   return "list_not_ready";
        case PlayFileResult::Stale:      return "stale_list";
        case PlayFileResult::OutOfRange: return "out_of_range";
        case PlayFileResult::TooFast:    return "too_fast";
        case PlayFileResult::QueueFull:  return "queue_full";
    }
    return "?";
}

ViewKind viewKind(bool linkOnline, bool ready, uint16_t count) {
    if (!linkOnline) return ViewKind::NoLink;
    if (!ready) return ViewKind::Loading;
    if (count == 0) return ViewKind::Empty;
    return ViewKind::Rows;
}

size_t formatCounter(uint16_t sel, uint16_t count, bool truncated, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return 0;
    const unsigned n = (count == 0) ? 0u : static_cast<unsigned>(clampSelection(sel, count)) + 1u;
    const int w = snprintf(out, cap, "%u/%u%s", n, static_cast<unsigned>(count), truncated ? "*" : "");
    if (w < 0) {
        out[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : cap - 1;
}

const char* closeReasonName(CloseReason r) {
    switch (r) {
        case CloseReason::Standby:      return "standby";
        case CloseReason::Ota:          return "ota";
        case CloseReason::IrLearn:      return "ir_learn";
        case CloseReason::WifiSetup:    return "wifi_setup";
        case CloseReason::InputChange:  return "input_change";
        case CloseReason::LinkLost:     return "link_lost";
        case CloseReason::SourceChange: return "source_change";
        case CloseReason::MediaGone:    return "media_gone";
        case CloseReason::StaleList:    return "stale_list";
        case CloseReason::Timeout:      return "timeout";
        case CloseReason::None:
        default:                        return "none";
    }
}

CloseReason closeReason(const CloseInput& in) {
    if (in.standby) return CloseReason::Standby;
    if (in.otaActive) return CloseReason::Ota;
    if (in.irLearn) return CloseReason::IrLearn;
    if (in.wifiSetup) return CloseReason::WifiSetup;
    if (!in.onPlayer) return CloseReason::InputChange;
    if (in.linkLost) return CloseReason::LinkLost;
    if (in.sourceChanged) return CloseReason::SourceChange;
    if (in.mediaGone) return CloseReason::MediaGone;
    if (in.baseId != 0 && in.listId != in.baseId) return CloseReason::StaleList;   // зміна id або LISTID,0
    if (in.timedOut) return CloseReason::Timeout;
    return CloseReason::None;
}

uint16_t trackedListId(uint16_t base, uint16_t currentId) {
    return base != 0 ? base : currentId;
}

}  // namespace file_list_view
