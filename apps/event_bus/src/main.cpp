#include <libiouring_server/http/WebServer.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <vector>
#include <cstddef>

#include <shared/TraceEvent.h>

using json = nlohmann::json;
using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

struct LoggedEvent {
    std::size_t seq = 0;
    json body;
};

uint16_t ReadPort() {
    if (const char* raw = std::getenv("EVENT_BUS_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18084;
}

struct MemoryTraceLog {
    std::deque<LoggedEvent> events;
    std::mutex mu;
    std::size_t max_size = 2000;
    std::size_t next_seq = 1;
} trace_store;

void AppendEvent(const json& payload) {
    std::unique_lock lock(trace_store.mu);
    trace_store.events.push_back({trace_store.next_seq++, payload});
    if (trace_store.events.size() > trace_store.max_size) {
        trace_store.events.pop_front();
    }
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 4;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"event_bus"})").Send();
    });

    server.Post("/publish", [](RequestContext& ctx) {
        const auto payload = json::parse(ctx.request.body, nullptr, false);
        if (!payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid trace event"})").Send();
            return;
        }
        auto event = payload;
        if (!event.contains("timestamp_ms")) {
            event["timestamp_ms"] = demo::trace::NowMs();
        }
        if (!event.contains("request_id")) {
            event["request_id"] = ctx.request.request_id;
        }
        if (!event.contains("path") && !ctx.request.path.empty()) {
            event["path"] = ctx.request.path;
        }
        if (!event.contains("origin")) {
            event["origin"] = "backend";
        }
        AppendEvent(event);
        ctx.response.Json(R"({"ok":true})").Send();
    });

    server.Get("/api/events", [](RequestContext& ctx) {
        std::vector<json> snapshot;
        const auto since = ctx.request.QueryParam<std::uint64_t>("since", 0);
        auto limit = ctx.request.QueryParam<int>("limit", 200);
        if (limit < 1) {
            limit = 1;
        } else if (limit > 1000) {
            limit = 1000;
        }
        {
            std::lock_guard lock(trace_store.mu);
            snapshot.reserve(trace_store.events.size());
            for (const auto& entry : trace_store.events) {
                const auto timestamp_ms = entry.body.value("timestamp_ms", static_cast<std::uint64_t>(0));
                if (timestamp_ms <= since) {
                    continue;
                }
                snapshot.push_back(entry.body);
            }
        }
        if (snapshot.size() > static_cast<std::size_t>(limit)) {
            snapshot.erase(snapshot.begin(),
                           snapshot.end() - static_cast<std::ptrdiff_t>(limit));
        }
        ctx.response.Status(HttpStatus::kOk).Json(json(snapshot).dump()).Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
