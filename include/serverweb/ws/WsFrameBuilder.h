#pragma once

#include <serverweb/WsFrame.h>

#include <cstdint>
#include <string_view>
#include <vector>

namespace serverweb::ws {

// Build a single WebSocket frame.
//
//   opcode  — frame opcode (Text/Binary/Close/Ping/Pong/Continuation).
//   payload — frame payload bytes.
//   masked  — true for client→server frames (RFC 6455 §5.3 requires masking on
//             that direction); false for server→client frames.
//
// FIN is always set (no fragmentation in this builder; callers needing fragmented
// output should call BuildFrame multiple times with appropriate opcodes).
std::vector<std::uint8_t> BuildFrame(WsOpcode opcode,
                                     std::string_view payload,
                                     bool masked);

} // namespace serverweb::ws
