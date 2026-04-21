#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace demo {

struct HttpResponse {
    int status = 0;
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
};

class HttpClient {
public:
    enum class Method {
        kGet,
        kPost,
        kPut,
        kDelete,
    };

    static HttpResponse Get(
        const std::string& host,
        std::uint16_t port,
        const std::string& path,
        const std::vector<std::pair<std::string, std::string>>& headers = {});

    static HttpResponse Post(
        const std::string& host,
        std::uint16_t port,
        const std::string& path,
        const std::string& body = {},
        const std::vector<std::pair<std::string, std::string>>& headers = {});

    static HttpResponse Delete(
        const std::string& host,
        std::uint16_t port,
        const std::string& path,
        const std::vector<std::pair<std::string, std::string>>& headers = {});

    static HttpResponse Put(
        const std::string& host,
        std::uint16_t port,
        const std::string& path,
        const std::string& body = {},
        const std::vector<std::pair<std::string, std::string>>& headers = {});

    static HttpResponse Request(
        Method method,
        const std::string& host,
        std::uint16_t port,
        const std::string& path,
        const std::string& body,
        const std::vector<std::pair<std::string, std::string>>& headers);
};

} // namespace demo
