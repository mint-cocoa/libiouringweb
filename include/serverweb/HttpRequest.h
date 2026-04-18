#pragma once

#include <serverweb/Cookie.h>
#include <serverweb/HttpMethod.h>

#include <nlohmann/json.hpp>

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace serverweb {

class HttpRequest {
public:
    struct Header {
        std::string name;
        std::string value;
    };

    HttpMethod method = HttpMethod::kUnknown;
    std::string path;
    std::string query;
    std::string body;
    bool keep_alive = true;
    std::string authenticated_user_id;

    // Server-generated identifier for log correlation. Populated by
    // HttpSession before the router dispatches. Opaque format.
    std::string request_id;

    std::string_view GetHeader(std::string_view name) const {
        for (auto& h : headers_) {
            if (CaseInsensitiveEqual(h.name, name))
                return h.value;
        }
        return {};
    }

    bool HasHeader(std::string_view name) const {
        for (auto& h : headers_) {
            if (CaseInsensitiveEqual(h.name, name))
                return true;
        }
        return false;
    }

    std::string_view ContentType() const {
        return GetHeader("Content-Type");
    }

    std::optional<std::string> Cookie(std::string_view name) const {
        return ExtractCookie(GetHeader("Cookie"), name);
    }

    template <typename T = nlohmann::json>
    std::optional<T> Json() const {
        if (body.empty()) return std::nullopt;
        try {
            auto parsed = nlohmann::json::parse(body);
            if constexpr (std::is_same_v<std::remove_cv_t<T>, nlohmann::json>) {
                return parsed;
            } else {
                return parsed.get<T>();
            }
        } catch (...) {
            return std::nullopt;
        }
    }

    std::uint64_t ContentLength() const {
        auto val = GetHeader("Content-Length");
        if (val.empty()) return 0;
        std::uint64_t result = 0;
        std::from_chars(val.data(), val.data() + val.size(), result);
        return result;
    }

    // Lazy query parameter lookup: "key=value&key2=value2"
    std::string_view QueryParam(std::string_view name) const {
        auto found = FindQueryParam(name);
        return found.value_or(std::string_view{});
    }

    bool HasQueryParam(std::string_view name) const {
        return FindQueryParam(name).has_value();
    }

    template <typename T>
    std::optional<T> QueryParamAs(std::string_view name) const {
        auto found = FindQueryParam(name);
        if (!found) return std::nullopt;
        return ConvertParam<T>(*found);
    }

    template <typename T>
    T QueryParam(std::string_view name, T default_value) const {
        auto parsed = QueryParamAs<T>(name);
        return parsed ? *std::move(parsed) : std::move(default_value);
    }

    void AddHeader(std::string name, std::string value) {
        headers_.push_back({std::move(name), std::move(value)});
    }

    void ReserveHeaders(std::size_t count) {
        headers_.reserve(count);
    }

    void ReserveBody(std::size_t size) {
        body.reserve(size);
    }

    const std::vector<Header>& headers() const { return headers_; }

    // Route parameter access (set by Router after RadixTree match)
    std::string_view Param(std::string_view name) const {
        auto found = FindParam(name);
        return found.value_or(std::string_view{});
    }

    template <typename T>
    std::optional<T> ParamAs(std::string_view name) const {
        auto found = FindParam(name);
        if (!found) return std::nullopt;
        return ConvertParam<T>(*found);
    }

    template <typename T>
    T Param(std::string_view name, T default_value) const {
        auto parsed = ParamAs<T>(name);
        return parsed ? *std::move(parsed) : std::move(default_value);
    }

    bool HasParam(std::string_view name) const {
        for (auto& [k, v] : params_)
            if (k == name) return true;
        return false;
    }

    void SetParams(std::vector<std::pair<std::string_view, std::string_view>> params) {
        params_ = std::move(params);
    }

    void ClearParams() { params_.clear(); }

    void Clear() {
        method = HttpMethod::kUnknown;
        path.clear();
        query.clear();
        body.clear();
        headers_.clear();
        keep_alive = true;
        params_.clear();
        authenticated_user_id.clear();
        request_id.clear();
    }

private:
    std::optional<std::string_view> FindQueryParam(std::string_view name) const {
        if (query.empty()) return std::nullopt;

        std::string_view q = query;
        while (!q.empty()) {
            auto amp = q.find('&');
            auto pair = q.substr(0, amp);
            auto eq = pair.find('=');

            std::string_view key;
            std::string_view value;
            if (eq != std::string_view::npos) {
                key = pair.substr(0, eq);
                value = pair.substr(eq + 1);
            } else {
                key = pair;
            }

            if (key == name) return value;

            if (amp == std::string_view::npos) break;
            q = q.substr(amp + 1);
        }
        return std::nullopt;
    }

    std::optional<std::string_view> FindParam(std::string_view name) const {
        for (auto& [k, v] : params_)
            if (k == name) return v;
        return std::nullopt;
    }

    template <typename>
    struct AlwaysFalse : std::false_type {};

    template <typename T>
    static std::optional<T> ConvertParam(std::string_view value) {
        using U = std::remove_cv_t<T>;

        if constexpr (std::is_same_v<U, std::string_view>) {
            return value;
        } else if constexpr (std::is_same_v<U, std::string>) {
            return std::string(value);
        } else if constexpr (std::is_same_v<U, bool>) {
            if (value == "true" || value == "1") return true;
            if (value == "false" || value == "0") return false;
            return std::nullopt;
        } else if constexpr (std::is_integral_v<U>) {
            if (value.empty()) return std::nullopt;
            U result{};
            auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
            if (ec != std::errc{} || ptr != value.data() + value.size()) {
                return std::nullopt;
            }
            return result;
        } else if constexpr (std::is_floating_point_v<U>) {
            if (value.empty()) return std::nullopt;
            U result{};
            auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
            if (ec != std::errc{} || ptr != value.data() + value.size()) {
                return std::nullopt;
            }
            return result;
        } else {
            static_assert(AlwaysFalse<T>::value,
                          "HttpRequest Param/QueryParam supports string, string_view, bool, integral, and floating-point types");
        }
    }

    static bool CaseInsensitiveEqual(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (ToLower(a[i]) != ToLower(b[i]))
                return false;
        }
        return true;
    }

    static char ToLower(char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    }
    std::vector<Header> headers_;
    std::vector<std::pair<std::string_view, std::string_view>> params_;
};

} // namespace serverweb
