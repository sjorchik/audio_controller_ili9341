#include "core/player_logic.h"

#include <string.h>

namespace player_logic {

SrcId nextSource(SrcId cur) {
    switch (cur) {
        case SrcId::Sd:  return SrcId::Usb;
        case SrcId::Usb: return SrcId::Bt;
        case SrcId::Bt:  return SrcId::Sd;
        case SrcId::Off:
        default:         return SrcId::Sd;
    }
}

Cmd mapKey(Key k, uint8_t input, uint8_t playerInput) {
    if (input != playerInput) {
        return Cmd::None;
    }
    switch (k) {
        case Key::Left:  return Cmd::Prev;
        case Key::Right: return Cmd::Next;
        case Key::Ok:    return Cmd::TogglePlayPause;
    }
    return Cmd::None;
}

bool shouldPauseOnLeave(uint8_t fromInput, uint8_t toInput, bool online, uint8_t playerInput, bool enabled) {
    return enabled && online && fromInput == playerInput && toInput != playerInput;
}

bool allowLog(uint32_t nowMs, uint32_t& lastMs, uint32_t periodMs, bool& everLogged) {
    if (!everLogged || static_cast<uint32_t>(nowMs - lastMs) >= periodMs) {
        everLogged = true;
        lastMs = nowMs;
        return true;
    }
    return false;
}

size_t copyUtf8(char* dst, size_t cap, const char* src) {
    if (dst == nullptr || cap == 0) {
        return 0;
    }
    memset(dst, 0, cap);
    if (src == nullptr) {
        return 0;
    }
    size_t n = strnlen(src, cap - 1);
    // Якщо src довший за місце — шукаємо межу символу; якщо вмістився — перевіряємо лише обірваний хвіст.
    const bool truncated = src[n] != '\0';
    if (truncated || n > 0) {
        // Відкочуємось до початку останнього символу й дивимось, чи він повний.
        size_t i = n;
        while (i > 0 && (static_cast<uint8_t>(src[i - 1]) & 0xC0) == 0x80) {
            --i;  // continuation bytes
        }
        if (i > 0) {
            const uint8_t lead = static_cast<uint8_t>(src[i - 1]);
            size_t need = 1;
            if (lead >= 0xF0)      need = 4;
            else if (lead >= 0xE0) need = 3;
            else if (lead >= 0xC0) need = 2;
            const size_t have = n - (i - 1);
            if (have < need) {
                n = i - 1;  // останній символ обірваний — відкидаємо
            }
        }
    }
    memcpy(dst, src, n);
    return n;
}

const char* publishBtName(bool btConnected, const char* name) {
    return (btConnected && name != nullptr) ? name : "";
}

}  // namespace player_logic
