#include "auth_service.h"

#include <libiouring_server/http/CookieAuthMiddleware.h>

#include <chrono>

namespace demo_server {

nlohmann::json ToJson(const DemoUser& user) {
    return {
        {"id", user.id},
        {"username", user.username},
        {"name", user.display_name},
        {"email", user.email},
    };
}

std::string BuildSessionCookie(std::string_view token) {
    return "token=" + std::string(token) + "; Path=/; HttpOnly; SameSite=Lax";
}

std::string BuildExpiredSessionCookie() {
    return "token=; Path=/; Max-Age=0";
}

DemoAuthService::DemoAuthService(std::string jwt_secret)
    : jwt_(std::move(jwt_secret))
    , demo_user_({
          .id = "user-1",
          .username = "demo",
          .display_name = "Demo User",
          .email = "demo@example.com",
      })
    , demo_password_("password") {}

std::optional<std::string> DemoAuthService::Login(
    std::string_view username,
    std::string_view password) const {
    if (username != demo_user_.username || password != demo_password_) {
        return std::nullopt;
    }

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    const auto exp = now + 3600;
    return jwt_.Encode({
        .sub = demo_user_.id,
        .iat = now,
        .exp = exp,
    });
}

std::optional<DemoUser> DemoAuthService::Authenticate(
    const serverweb::HttpRequest& request) const {
    auto token = serverweb::middleware::CookieAuth::ExtractCookie(
        request.GetHeader("Cookie"), "token");
    if (!token.has_value()) {
        return std::nullopt;
    }

    auto claims = jwt_.Decode(*token);
    if (!claims.has_value() || claims->sub != demo_user_.id) {
        return std::nullopt;
    }

    return demo_user_;
}

const DemoUser& DemoAuthService::DefaultUser() const {
    return demo_user_;
}

} // namespace demo_server
