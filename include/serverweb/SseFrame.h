#pragma once

#include <string>
#include <string_view>

namespace serverweb {

// Builds one SSE event frame: "event: <event>\ndata: <data>\n\n".
// `data` should be a single line (no embedded newlines); for multi-line
// payloads, callers should JSON-encode and pass the JSON string here.
inline std::string SseFrame(std::string_view event, std::string_view data) {
    std::string out;
    out.reserve(event.size() + data.size() + 16);
    out.append("event: ");
    out.append(event);
    out.push_back('\n');
    out.append("data: ");
    out.append(data);
    out.append("\n\n");
    return out;
}

} // namespace serverweb
