#include <shared/HttpClient.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>
#include <string_view>

namespace {

void SetTimeout(int fd) {
    struct timeval tv{};
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

std::string MethodToString(demo::HttpClient::Method method) {
    switch (method) {
        case demo::HttpClient::Method::kGet:
            return "GET";
        case demo::HttpClient::Method::kPost:
            return "POST";
        case demo::HttpClient::Method::kPut:
            return "PUT";
        case demo::HttpClient::Method::kDelete:
            return "DELETE";
    }
    return "GET";
}

} // namespace

namespace demo {

HttpResponse HttpClient::Get(
    const std::string& host,
    std::uint16_t port,
    const std::string& path,
    const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(Method::kGet, host, port, path, {}, headers);
}

HttpResponse HttpClient::Post(
    const std::string& host,
    std::uint16_t port,
    const std::string& path,
    const std::string& body,
    const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(Method::kPost, host, port, path, body, headers);
}

HttpResponse HttpClient::Delete(
    const std::string& host,
    std::uint16_t port,
    const std::string& path,
    const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(Method::kDelete, host, port, path, {}, headers);
}

HttpResponse HttpClient::Put(
    const std::string& host,
    std::uint16_t port,
    const std::string& path,
    const std::string& body,
    const std::vector<std::pair<std::string, std::string>>& headers) {
    return Request(Method::kPut, host, port, path, body, headers);
}

HttpResponse HttpClient::Request(
    Method method,
    const std::string& host,
    std::uint16_t port,
    const std::string& path,
    const std::string& body,
    const std::vector<std::pair<std::string, std::string>>& headers) {
    HttpResponse out;
    if (host.empty()) return out;

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &result) != 0) {
        return out;
    }

    int fd = -1;
    for (addrinfo* it = result; it != nullptr; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        SetTimeout(fd);
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(result);
    if (fd < 0) return out;

    std::ostringstream req;
    req << MethodToString(method) << ' ' << path << " HTTP/1.1\r\n";
    req << "Host: " << host << ":" << port << "\r\n";
    req << "Connection: close\r\n";
    req << "Content-Type: application/json\r\n";
    bool has_len = false;
    for (const auto& header : headers) {
        req << header.first << ": " << header.second << "\r\n";
        if (header.first == "Content-Length") has_len = true;
    }
    if (!body.empty() || method == Method::kPost || method == Method::kPut) {
        if (!has_len) {
            req << "Content-Length: " << body.size() << "\r\n";
        }
    }
    req << "\r\n";
    req << body;

    const std::string request_text = req.str();
    if (send(fd, request_text.data(), request_text.size(), 0) < 0) {
        close(fd);
        return out;
    }

    std::string raw;
    char buffer[4096];
    while (true) {
        ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
        if (n <= 0) break;
        raw.append(buffer, buffer + n);
    }
    close(fd);

    const auto header_end = raw.find("\r\n\r\n");
    if (header_end == std::string::npos) {
        return out;
    }

    const std::string_view status_line(raw.data(),
                                      raw.find("\r\n"));
    auto status_space = status_line.find(' ');
    if (status_space != std::string_view::npos) {
        auto code_start = status_space + 1;
        auto code_end = status_line.find(' ', code_start);
        try {
            out.status = std::stoi(std::string(status_line.substr(code_start, code_end - code_start)));
        } catch (...) {
            out.status = 0;
        }
    }

    const std::string_view header_block(raw.data(), header_end);
    const std::string_view body_block(raw.data() + header_end + 4, raw.size() - header_end - 4);
    std::string_view remain = header_block;
    while (!remain.empty()) {
        auto eol = remain.find("\r\n");
        auto line = remain.substr(0, eol);
        auto colon = line.find(": ");
        if (colon != std::string_view::npos) {
            auto name = std::string(line.substr(0, colon));
            auto value = std::string(line.substr(colon + 2));
            out.headers.emplace_back(std::move(name), std::move(value));
        }
        if (eol == std::string_view::npos) break;
        remain.remove_prefix(eol + 2);
    }

    out.body = body_block;
    return out;
}

} // namespace demo
