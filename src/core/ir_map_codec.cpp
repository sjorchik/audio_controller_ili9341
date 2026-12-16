#include "core/ir_map_codec.h"

#include <stdio.h>
#include <string.h>

namespace ir_map {

namespace {

namespace cfg = ir_map_cfg;

uint32_t crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Читає запис з blob. false — невідомий протокол або недопустимий код.
bool readEntry(const uint8_t* p, uint8_t actionCount, Entry& e) {
    if (p[0] >= actionCount) return false;
    if (p[1] != static_cast<uint8_t>(Protocol::Rc5) && p[1] != static_cast<uint8_t>(Protocol::Panasonic)) {
        return false;
    }
    e.action = p[0];
    e.code.proto = static_cast<Protocol>(p[1]);
    memcpy(e.code.data, p + 2, cfg::kCodeBytes);
    return isValid(e.code);
}

}  // namespace

Code Code::rc5(uint8_t addr, uint8_t cmd) {
    Code c = {};
    c.proto = Protocol::Rc5;
    c.data[0] = addr;
    c.data[1] = cmd;
    return c;
}

Code Code::panasonic(uint64_t code48) {
    Code c = {};
    c.proto = Protocol::Panasonic;
    for (size_t i = 0; i < cfg::kCodeBytes; ++i) c.data[i] = static_cast<uint8_t>(code48 >> (8 * i));
    return c;
}

uint64_t Code::code48() const {
    uint64_t v = 0;
    for (size_t i = 0; i < cfg::kCodeBytes; ++i) v |= static_cast<uint64_t>(data[i]) << (8 * i);
    return v;
}

bool Code::operator==(const Code& other) const {
    return proto == other.proto && memcmp(data, other.data, sizeof(data)) == 0;
}

int findCode(const Entry* entries, size_t count, const Code& code) {
    for (size_t i = 0; i < count; ++i) {
        if (entries[i].code == code) return static_cast<int>(i);
    }
    return -1;
}

bool isValid(const Code& code) {
    switch (code.proto) {
        case Protocol::Rc5:
            if (code.data[0] > 31 || code.data[1] > 127) return false;
            for (size_t i = 2; i < cfg::kCodeBytes; ++i) {
                if (code.data[i] != 0) return false;
            }
            return true;
        case Protocol::Panasonic:
            return code.data[5] == static_cast<uint8_t>(code.data[2] ^ code.data[3] ^ code.data[4]);
    }
    return false;
}

size_t encode(const Entry* entries, size_t count, uint8_t* buf, size_t capacity) {
    const size_t total = cfg::kHeaderBytes + count * cfg::kEntryBytes + cfg::kCrcBytes;
    if (count > ir_cfg::kMaxMapEntries || capacity < total) return 0;

    size_t n = 0;
    buf[n++] = cfg::kFormatVersion;
    buf[n++] = static_cast<uint8_t>(count);
    for (size_t i = 0; i < count; ++i) {
        buf[n++] = entries[i].action;
        buf[n++] = static_cast<uint8_t>(entries[i].code.proto);
        memcpy(buf + n, entries[i].code.data, cfg::kCodeBytes);
        n += cfg::kCodeBytes;
    }
    const uint32_t crc = crc32(buf, n);
    for (size_t i = 0; i < cfg::kCrcBytes; ++i) buf[n++] = static_cast<uint8_t>((crc >> (8 * i)) & 0xFF);
    return n;
}

const char* decode(const uint8_t* buf, size_t len, uint8_t actionCount, Entry* out, uint8_t& count) {
    if (len < cfg::kHeaderBytes + cfg::kCrcBytes) return "blob too short";
    if (buf[0] != cfg::kFormatVersion) return "format version mismatch";
    const uint8_t n = buf[1];
    if (n > ir_cfg::kMaxMapEntries) return "too many entries";
    if (len != cfg::kHeaderBytes + static_cast<size_t>(n) * cfg::kEntryBytes + cfg::kCrcBytes) return "bad length";

    const size_t body = len - cfg::kCrcBytes;
    uint32_t stored = 0;
    for (size_t i = 0; i < cfg::kCrcBytes; ++i) stored |= static_cast<uint32_t>(buf[body + i]) << (8 * i);
    if (stored != crc32(buf, body)) return "CRC mismatch";

    // Спершу перевірка всіх записів, потім запис в out (out не чіпається при помилці).
    for (uint8_t i = 0; i < n; ++i) {
        const uint8_t* p = buf + cfg::kHeaderBytes + i * cfg::kEntryBytes;
        Entry e;
        if (!readEntry(p, actionCount, e)) return "invalid entry";
        for (uint8_t j = 0; j < i; ++j) {
            const uint8_t* q = buf + cfg::kHeaderBytes + j * cfg::kEntryBytes;
            if (memcmp(p + 1, q + 1, cfg::kEntryBytes - 1) == 0) return "duplicate code";
        }
    }
    for (uint8_t i = 0; i < n; ++i) {
        readEntry(buf + cfg::kHeaderBytes + i * cfg::kEntryBytes, actionCount, out[i]);
    }
    count = n;
    return nullptr;
}

Text formatPanasonic(const Code& code) {
    Text t = {};
    const uint64_t v = code.code48();
    snprintf(t.s, sizeof(t.s), "0x%04lX%08lX", static_cast<unsigned long>((v >> 32) & 0xFFFFu),
             static_cast<unsigned long>(v & 0xFFFFFFFFu));
    return t;
}

bool parsePanasonic(const char* text, Code& out) {
    if (text == nullptr || strlen(text) != kPanasonicTextSize - 1) return false;
    if (text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
    uint64_t v = 0;
    for (size_t i = 2; i < kPanasonicTextSize - 1; ++i) {
        const int d = hexValue(text[i]);
        if (d < 0) return false;
        v = (v << 4) | static_cast<uint64_t>(d);
    }
    const Code c = Code::panasonic(v);
    if (!isValid(c)) return false;
    out = c;
    return true;
}

Text describe(const Code& code) {
    Text t = {};
    if (code.proto == Protocol::Panasonic) {
        snprintf(t.s, sizeof(t.s), "pan=%.14s", formatPanasonic(code).s);
    } else {
        snprintf(t.s, sizeof(t.s), "addr=%u cmd=%u", static_cast<unsigned>(code.addr()),
                 static_cast<unsigned>(code.cmd()));
    }
    return t;
}

}  // namespace ir_map
