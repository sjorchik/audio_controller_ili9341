#include "core/ir_panasonic.h"

namespace ir_panasonic {

namespace {

namespace cfg = ir_panasonic_cfg;

bool nearNominal(uint32_t value, uint32_t nominal) {
    const uint32_t tol = nominal * cfg::kLeaderTolerancePercent / 100;
    return value >= nominal - tol && value <= nominal + tol;
}

bool isMark(uint32_t value) {
    return value >= cfg::kMarkMinUs && value <= cfg::kMarkMaxUs;
}

}  // namespace

Status decode(const uint16_t* intervalsUs, size_t count, Frame& out) {
    if (intervalsUs == nullptr || count != cfg::kFrameIntervals) return Status::BadLength;
    if (!nearNominal(intervalsUs[0], cfg::kLeaderMarkUs) || !nearNominal(intervalsUs[1], cfg::kLeaderSpaceUs)) {
        return Status::BadLeader;
    }

    Frame f = {};
    for (size_t bit = 0; bit < cfg::kFrameBits; ++bit) {
        const uint32_t mark = intervalsUs[2 + bit * 2];
        const uint32_t space = intervalsUs[3 + bit * 2];
        if (!isMark(mark)) return Status::BadMark;
        if (space > cfg::kBit1MaxUs) return Status::BadBit;
        if (space >= cfg::kBitThresholdUs) f.bytes[bit / 8] |= static_cast<uint8_t>(1u << (bit % 8));
    }
    if (!isMark(intervalsUs[cfg::kFrameIntervals - 1])) return Status::BadMark;

    // Контрольна сума Kaseikyo.
    if (f.bytes[5] != static_cast<uint8_t>(f.bytes[2] ^ f.bytes[3] ^ f.bytes[4])) return Status::BadChecksum;

    for (size_t i = 0; i < cfg::kFrameBytes; ++i) f.code48 |= static_cast<uint64_t>(f.bytes[i]) << (8 * i);
    f.cmd = f.bytes[4];
    out = f;
    return Status::Ok;
}

}  // namespace ir_panasonic
