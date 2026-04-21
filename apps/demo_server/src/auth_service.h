#pragma once

#include <libiouring_server/http/HttpRequest.h>
#include <libiouring_server/http/JwtCodec.h>

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace demo_server {

struct DemoUser {
    std::string id;
    std::string username;
    std::string display_name;
    std::string email;
};

nlohmann::json ToJson(const DemoUser& user);
std::string BuildSessionCookie(std::string_view token);
std::string BuildExpiredSessionCookie();

class IAuthService {
public:
    virtual ~IAuthService() = default;
    virtual std::optional<std::string> Login(
        std::string_view username,
        std::string_view password) const = 0;
    virtual std::optional<DemoUser> Authenticate(
        const serverweb::HttpRequest& request) const = 0;
    virtual const DemoUser& DefaultUser() const = 0;
};

class DemoAuthService final : public IAuthService {
public:
    explicit DemoAuthService(std::string jwt_secret);

    std::optional<std::string> Login(
        std::string_view username,
        std::string_view password) const override;
    std::optional<DemoUser> Authenticate(
        const serverweb::HttpRequest& request) const override;
    const DemoUser& DefaultUser() const override;

private:
    serverweb::auth::JwtCodec jwt_;
    DemoUser demo_user_;
    std::string demo_password_;
};

} // namespace demo_server
