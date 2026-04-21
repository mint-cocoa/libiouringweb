#pragma once

#include <nlohmann/json.hpp>

#include <serverweb/HttpRequest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace demo::trace {

struct TraceEvent {
    std::string request_id;
    std::uint64_t timestamp_ms = 0;
    std::string service;
    std::string layer;
    std::string component;
    std::string event;
    std::string action;
    std::string from;
    std::string to;
    std::string path;
    std::string method;
    int status = 0;
    std::string details;
    std::string origin;
};

inline nlohmann::json ToJson(const TraceEvent& event) {
    return nlohmann::json{
        {"request_id", event.request_id},
        {"timestamp_ms", event.timestamp_ms},
        {"service", event.service},
        {"layer", event.layer},
        {"component", event.component},
        {"event", event.event},
        {"action", event.action},
        {"from", event.from},
        {"to", event.to},
        {"path", event.path},
        {"method", event.method},
        {"status", event.status},
        {"details", event.details},
        {"origin", event.origin},
    };
}

uint64_t NowMs();

std::string NormalizeHost(std::string host);

std::string EnsureRequestId(const serverweb::HttpRequest& request, const std::string& fallback);

class TracePublisher {
public:
    explicit TracePublisher(std::string service_name,
                           std::string layer = "service",
                           std::string component = "service");
    void SetEventBus(std::string host, std::uint16_t port);

    TraceEvent Publish(
        const serverweb::HttpRequest& request,
        std::string event,
        std::string action,
        std::string from,
        std::string to,
        std::string path = {},
        std::string method = {},
        int status = 0,
        std::string details = {}) const;

private:
    std::string service_;
    std::string layer_;
    std::string component_;
    std::string event_bus_host_ = "event_bus";
    std::uint16_t event_bus_port_ = 18084;
};

} // namespace demo::trace
