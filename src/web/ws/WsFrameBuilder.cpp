#include <serverweb/ws/WsFrameBuilder.h>

#include <random>

namespace serverweb::ws {

namespace {

void WriteMaskingKey(std::uint8_t out[4]) {
    static thread_local std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<std::uint32_t> dist(0, 255);
    for (int i = 0; i < 4; ++i) {
        out[i] = static_cast<std::uint8_t>(dist(rng));
    }
}

} // namespace

std::vector<std::uint8_t> BuildFrame(WsOpcode opcode,
                                     std::string_view payload,
                                     bool masked) {
    std::vector<std::uint8_t> out;
    out.reserve(2 + 4 + payload.size());

    // Byte 0: FIN(1) + RSV(0) + opcode(4)
    out.push_back(static_cast<std::uint8_t>(0x80 | static_cast<std::uint8_t>(opcode)));

    // Byte 1: MASK + payload length indicator
    std::uint8_t mask_bit = masked ? 0x80 : 0x00;
    auto len = payload.size();
    if (len < 126) {
        out.push_back(mask_bit | static_cast<std::uint8_t>(len));
    } else if (len <= 0xFFFF) {
        out.push_back(mask_bit | 126);
        out.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>(len & 0xFF));
    } else {
        out.push_back(mask_bit | 127);
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>((static_cast<std::uint64_t>(len) >> shift) & 0xFF));
        }
    }

    // Masking key (only when masked)
    std::uint8_t key[4]{};
    if (masked) {
        WriteMaskingKey(key);
        out.push_back(key[0]);
        out.push_back(key[1]);
        out.push_back(key[2]);
        out.push_back(key[3]);
    }

    // Payload (XORed with key when masked)
    auto base = out.size();
    out.resize(base + payload.size());
    for (std::size_t i = 0; i < payload.size(); ++i) {
        std::uint8_t b = static_cast<std::uint8_t>(payload[i]);
        if (masked) b ^= key[i % 4];
        out[base + i] = b;
    }

    return out;
}

} // namespace serverweb::ws
