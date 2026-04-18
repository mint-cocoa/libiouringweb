#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace serverweb {

inline std::optional<std::string> ExtractCookie(
    std::string_view cookie_header, std::string_view name) {
    if (cookie_header.empty()) return std::nullopt;

    std::string_view remaining = cookie_header;
    while (!remaining.empty()) {
        while (!remaining.empty() && remaining.front() == ' ') {
            remaining.remove_prefix(1);
        }

        auto semi = remaining.find(';');
        auto pair = remaining.substr(0, semi);

        auto eq = pair.find('=');
        if (eq != std::string_view::npos) {
            auto key = pair.substr(0, eq);
            while (!key.empty() && key.back() == ' ') {
                key.remove_suffix(1);
            }
            if (key == name) {
                return std::string(pair.substr(eq + 1));
            }
        }

        if (semi == std::string_view::npos) break;
        remaining.remove_prefix(semi + 1);
    }

    return std::nullopt;
}

} // namespace serverweb
