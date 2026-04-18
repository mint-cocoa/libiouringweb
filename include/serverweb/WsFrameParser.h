#pragma once
#include <serverweb/WsFrame.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace serverweb::ws {

// Bounds + protocol-strictness knobs for WsFrameParser. Defaults are
// lenient (legacy behavior preserved); a server parsing client→server
// frames should construct the parser with `require_client_mask = true`
// per RFC 6455 §5.3.
struct WsFrameParserOptions {
    // Max bytes in a single frame's payload. Exceeding this raises a
    // protocol error and stops further parsing.
    std::uint64_t max_frame_size    = 16 * 1024 * 1024;   // 16 MiB

    // Max bytes across all fragments of one logical message. Guards
    // against a fragmentation-bomb where each fragment slips under
    // max_frame_size but the aggregate is unbounded.
    std::uint64_t max_message_size  = 64 * 1024 * 1024;   // 64 MiB

    // Enforce RFC 6455 §5.3: every client→server frame MUST be masked.
    // Leave false when the parser is used for the reverse direction,
    // e.g. a reverse proxy reading unmasked server→client frames.
    bool require_client_mask        = false;
};

class WsFrameParser {
public:
    using OnFrameCallback = std::function<void(WsOpcode opcode,
                                                std::vector<std::uint8_t> payload)>;
    using OnErrorCallback = std::function<void(std::string_view reason)>;

    WsFrameParser() = default;
    explicit WsFrameParser(WsFrameParserOptions opts) : opts_(opts) {}

    void SetOnFrame(OnFrameCallback cb) { on_frame_ = std::move(cb); }
    void SetOnError(OnErrorCallback cb) { on_error_ = std::move(cb); }

    std::size_t Feed(const char* data, std::size_t len);
    bool HasError() const { return error_; }
    void Reset();

private:
    enum class State { Header, PayloadLen16, PayloadLen64, MaskKey, Payload };

    WsFrameParserOptions opts_;
    State state_ = State::Header;
    WsFrame current_;
    std::size_t payload_received_ = 0;
    bool error_ = false;

    WsOpcode fragment_opcode_ = WsOpcode::kContinuation;
    std::vector<std::uint8_t> fragment_buffer_;
    bool in_fragment_ = false;

    std::vector<std::uint8_t> buffer_;

    OnFrameCallback on_frame_;
    OnErrorCallback on_error_;

    void SetError(std::string_view reason);
    void ProcessFrame();
    void Unmask();
    std::size_t ParseBuffer();
};

} // namespace serverweb::ws
