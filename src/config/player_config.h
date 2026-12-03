#pragma once

// [P2] (namespace pstate_cfg: player_cfg уже зайнятий audio_player_config.h) Константи керування входом Player (media-модуль) і дзеркала стану в AppState.
// Лише числа й прапорці; логіка — core/player_logic.*.

#include <stddef.h>
#include <stdint.h>

namespace pstate_cfg {

// Вихід з Player (або standby) -> команда pause модулю (контракт: PAUSE). Якщо звʼязок не Online — нічого.
constexpr bool kPauseOnLeave = true;

// Розміри рядків дзеркала в AppState (UTF-8, з '\0'). МЕНШІ за MediaState (media_link_cfg): AppState.snapshot()
// копіюється за значенням у стек UI / web, тож кожен байт тут множиться. Довші значення обрізаються по межі символу.
constexpr size_t kArtistMax  = 48;
constexpr size_t kTitleMax   = 64;
constexpr size_t kAlbumMax   = 48;
constexpr size_t kBtNameMax  = 32;
constexpr size_t kErrCodeMax = 24;   // як media_link_cfg::kErrCodeMax
constexpr size_t kFwMax      = 24;   // як media_link_cfg::kFwTextMax

// Не-Player входи: публікується лише linkState, не частіше за цей період (мс).
constexpr uint32_t kLinkPublishPeriodMs = 1000;

// Лог відхилених команд (Offline / Incompatible): не частіше за цей період (мс).
constexpr uint32_t kRejectLogPeriodMs = 5000;

}  // namespace pstate_cfg
