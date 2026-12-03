#pragma once

// [P2] Міст MediaState -> PlayerInfo і відповідність джерел. Чисті функції (без Arduino) — тестуються на ПК.

#include <stdint.h>

#include "core/media_protocol.h"
#include "core/media_state.h"
#include "core/player_info.h"
#include "core/player_logic.h"

namespace player_bridge {

// Повне перезаписування out з дзеркала модуля: рядки обрізано по межі UTF-8-символу, імʼя BT лише при
// bt == Connected (після `src off` модуль лишає його в дзеркалі).
void fillPlayerInfo(PlayerInfo& out, const MediaState& in);

// Підпис змістовних полів (FNV-1a): змінюється, коли змінився звʼязок / джерело / стан / трек / назва / BT / ERR.
// Для логу «лише при зміні» (позиція в підпис не входить).
uint32_t infoSignature(const PlayerInfo& p);

player_logic::SrcId srcFromProto(media_proto::Source s);
media_proto::Source srcToProto(player_logic::SrcId s);

}  // namespace player_bridge
