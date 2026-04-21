#pragma once

#include <serverweb/HttpParser.h>
#include <serverweb/HttpMethod.h>
#include <serverweb/RouteGroup.h>
#include <serverweb/Router.h>
#include <serverweb/WebSocketHandler.h>

#include <servercore/ring/IoRing.h>
#include <servercore/io/Listener.h>
#include <servercore/buffer/SendBuffer.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace serverweb {

struct WebServerConfig {
    struct RingOptions {
        std::uint32_t queue_depth = 2048;
        std::uint32_t buf_count = 4096;
        std::uint32_t buf_size = 4096;
        std::uint32_t submit_batch_size = 1;
        std::uint32_t cqe_batch_budget = 0;
        std::chrono::milliseconds io_timeout{1};
    };

    struct TimeoutOptions {
        // Max time between successful recvs on an HTTP session before it is
        // closed. Set to 0 to disable. Defaults to 30s: long enough for slow
        // links, short enough to evict abandoned connections.
        std::chrono::milliseconds inactivity{30000};

        // Max time from the first byte of a request until that request is
        // complete. Set to 0 to disable. Expiry sends 408 then closes.
        std::chrono::milliseconds request{0};
    };

    struct ShutdownOptions {
        // Time to let active sessions drain after listeners stop accepting.
        std::chrono::milliseconds drain_timeout{1000};

        // Extra grace period after forced disconnect is triggered.
        std::chrono::milliseconds force_close_timeout{200};
    };

    struct BackpressureOptions {
        std::uint32_t send_queue_max_pending = 4096;
        std::uint32_t send_queue_high_watermark = 0;
        std::uint32_t send_queue_low_watermark = 0;
        bool disconnect_on_high_watermark = false;
    };

    std::string host = "0.0.0.0";
    std::uint16_t port = 8080;
    std::uint16_t worker_count = 4;
    std::uint32_t max_sessions_per_worker = 0;  // 0 = unlimited
    RingOptions ring;
    HttpParserOptions parser;
    TimeoutOptions timeouts;
    ShutdownOptions shutdown;
    BackpressureOptions backpressure;
};

// High-level HTTP web server built on ServerCore's IoRing.
//
// Each worker thread owns an independent io_uring instance and listener
// (SO_REUSEPORT). This mirrors the Ring-per-thread architecture used by
// GameServer — the only difference is that incoming connections are
// upgraded to HttpSession instead of PacketSession.
//
// Usage:
//   WebServer server(config);
//   server.Get("/", [](RequestContext& ctx) {
//       ctx.response.Body("Hello").Send();
//   });
//   server.Start();   // blocks until Stop()
//   server.Stop();
class WebServer {
public:
    explicit WebServer(const WebServerConfig& config);
    ~WebServer();

    // Global middleware runs before route dispatch, including unmatched paths.
    // Middleware may short-circuit and send a response directly.
    void Use(MiddlewareRef mw);

    // Route registration (must be called before Start)
    void Route(HttpMethod method, std::string path, HttpHandler handler);

    void Get(std::string path, HttpHandler handler) {
        Route(HttpMethod::kGet, std::move(path), std::move(handler));
    }
    void Head(std::string path, HttpHandler handler) {
        Route(HttpMethod::kHead, std::move(path), std::move(handler));
    }
    void Post(std::string path, HttpHandler handler) {
        Route(HttpMethod::kPost, std::move(path), std::move(handler));
    }
    void Put(std::string path, HttpHandler handler) {
        Route(HttpMethod::kPut, std::move(path), std::move(handler));
    }
    void Delete(std::string path, HttpHandler handler) {
        Route(HttpMethod::kDelete, std::move(path), std::move(handler));
    }

    // WebSocket endpoint registration
    void WebSocket(std::string path,
                   std::shared_ptr<ws::WebSocketHandler> handler);

    RouteGroup Group(std::string prefix);

    void Start();
    void Stop();
    static void InstallStopSignalHandlers();
    static void RequestStop() noexcept;
    static bool StopRequested() noexcept;
    static void WaitForStopSignal(std::chrono::milliseconds poll_interval =
                                      std::chrono::milliseconds{100});
    static void ResetStopRequestedForTests() noexcept;

private:
    struct Worker {
        std::unique_ptr<servercore::ring::IoRing> ring;
        std::shared_ptr<servercore::io::Listener> listener;
        servercore::buffer::BufferPool pool;
        std::atomic<std::size_t> live_sessions{0};
        std::mutex sessions_mu;
        std::unordered_map<servercore::io::Session*, servercore::io::SessionRef> sessions;
        std::atomic<servercore::SessionId> next_session_id{1};
        std::thread thread;
    };

    void StopAccepting();
    void DrainSessions(bool force_close);
    bool WaitForZeroSessions(std::chrono::milliseconds timeout);
    void WorkerLoop(Worker& w);

    WebServerConfig config_;
    Router router_;
    std::vector<MiddlewareRef> global_middlewares_;
    std::vector<std::unique_ptr<Worker>> workers_;
    std::atomic<bool> running_{false};
};

} // namespace serverweb
