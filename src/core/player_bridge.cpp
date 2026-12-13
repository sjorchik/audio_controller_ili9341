#include "core/player_bridge.h"

#include <string.h>

namespace player_bridge {

void fillPlayerInfo(PlayerInfo& out, const MediaState& in) {
    out.link = in.link;
    out.source = in.source;
    out.play = in.play;
    out.shuffle = in.shuffle;
    out.repeat = in.repeat;
    out.scopeKnown = in.scopeKnown;  // [P4c-a]
    out.scopeFolder = in.scopeFolder;
    out.sdMounted = in.sdMounted;
    out.usbPresent = in.usbPresent;
    out.bt = in.bt;
    out.trackNo = in.trackNo;
    out.trackTotal = in.trackTotal;
    out.posSec = in.posSec;
    out.durSec = in.durSec;
    out.timeRxMs = in.timeRxMs;
    out.errCount = in.errCount;
    player_logic::copyUtf8(out.errCode, sizeof(out.errCode), in.lastErrCode);
    player_logic::copyUtf8(out.artist, sizeof(out.artist), in.artist);
    player_logic::copyUtf8(out.title, sizeof(out.title), in.title);
    player_logic::copyUtf8(out.album, sizeof(out.album), in.album);
    player_logic::copyUtf8(out.btName, sizeof(out.btName),
                           player_logic::publishBtName(in.bt == media_proto::BtStatus::Connected, in.btName));
    player_logic::copyUtf8(out.fwVersion, sizeof(out.fwVersion), in.fwVersion);
}

static uint32_t fnv(uint32_t h, const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

uint32_t infoSignature(const PlayerInfo& p) {
    uint32_t h = 2166136261u;
    const uint8_t small[] = {static_cast<uint8_t>(p.link), static_cast<uint8_t>(p.source),
                             static_cast<uint8_t>(p.play), static_cast<uint8_t>(p.bt)};
    h = fnv(h, small, sizeof small);
    h = fnv(h, &p.trackNo, sizeof p.trackNo);
    h = fnv(h, &p.trackTotal, sizeof p.trackTotal);
    h = fnv(h, &p.errCount, sizeof p.errCount);
    h = fnv(h, p.title, strnlen(p.title, sizeof p.title));
    return h;
}

player_logic::SrcId srcFromProto(media_proto::Source s) {
    switch (s) {
        case media_proto::Source::Sd:  return player_logic::SrcId::Sd;
        case media_proto::Source::Usb: return player_logic::SrcId::Usb;
        case media_proto::Source::Bt:  return player_logic::SrcId::Bt;
        case media_proto::Source::Off:
        default:                       return player_logic::SrcId::Off;
    }
}

media_proto::Source srcToProto(player_logic::SrcId s) {
    switch (s) {
        case player_logic::SrcId::Sd:  return media_proto::Source::Sd;
        case player_logic::SrcId::Usb: return media_proto::Source::Usb;
        case player_logic::SrcId::Bt:  return media_proto::Source::Bt;
        case player_logic::SrcId::Off:
        default:                       return media_proto::Source::Off;
    }
}

}  // namespace player_bridge
