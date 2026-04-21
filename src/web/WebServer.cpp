#include <serverweb/WebServer.h>
#include <serverweb/HttpSession.h>
#include <serverweb/HttpResponse.h>
#include <serverweb/HttpStatus.h>
#include <serverweb/WsHandshake.h>

#include <spdlog/spdlog.h>

#include <csignal>
#include <chrono>
#include <thread>

namespace serverweb {

namespace {

std::atomic<bool> g_stop_requested{false};

void WebServerSignalHandler(int) {
    g_stop_requested.store(true, std::memory_order_relaxed);
}

} // namespace

WebServer::WebServer(const WebServerConfig& config)
    : config_(config) {}

WebServer::~WebServer() {
    Stop();
}

void WebServer::Use(MiddlewareRef mw) {
    global_middlewares_.push_back(std::move(mw));
}

void WebServer::Route(HttpMethod method, std::string path, HttpHandler handler) {
    router_.Route(method, std::move(path), std::move(handler));
}

void WebServer::WebSocket(std::string path,
                           std::shared_ptr<ws::WebSocketHandler> handler) {
    Route(HttpMethod::kGet, std::move(path),
        [handler](RequestContext& ctx) {
            if (!ws::WsHandshake::ValidateUpgrade(ctx.request)) {
                ctx.response.Status(HttpStatus::kBadRequest)
                    .Body("WebSocket upgrade required").Send();
                return;
            }

            auto key = ctx.request.GetHeader("Sec-WebSocket-Key");
            auto accept = ws::WsHandshake::ComputeAcceptKey(key);
            auto buf = ws::WsHandshake::BuildUpgradeResponse(accept, ctx.pool);

            ctx.session.SendResponse(std::move(buf));
            ctx.response.MarkSent();
            ctx.session.UpgradeToWebSocket(handler);
        });
}

RouteGroup WebServer::Group(std::string prefix) {
    return RouteGroup(router_, std::move(prefix));
}

void WebServer::Start() {
    running_ = true;
    const Router* router = &router_;
    auto global_pipeline = std::make_shared<Pipeline>();
    for (const auto& mw : global_middlewares_) {
        global_pipeline->Use(mw);
    }
    RequestDispatcher dispatch_request =
        [router, global_pipeline](RequestContext& ctx) {
            if (global_pipeline->Empty()) {
                router->Dispatch(ctx);
                return;
            }
            global_pipeline->Execute(ctx, [&ctx, router]() {
                router->Dispatch(ctx);
            });
        };

    for (std::uint16_t i = 0; i < config_.worker_count; ++i) {
        auto w = std::make_unique<Worker>();
        Worker* worker = w.get();

        servercore::ring::IoRingConfig ring_cfg;
        ring_cfg.queue_depth = config_.ring.queue_depth;
        ring_cfg.buf_ring.buf_count = config_.ring.buf_count;
        ring_cfg.buf_ring.buf_size = config_.ring.buf_size;
        ring_cfg.buf_ring.group_id = static_cast<std::uint16_t>(i + 1);
        ring_cfg.submit_batch_size = config_.ring.submit_batch_size;
        ring_cfg.cqe_batch_budget = config_.ring.cqe_batch_budget;

        auto ring_result = servercore::ring::IoRing::Create(ring_cfg);
        if (!ring_result) {
            spdlog::error("WebServer: failed to create IoRing for worker {}", i);
            continue;
        }
        w->ring = std::move(*ring_result);

        const auto parser_options = config_.parser;
        const auto timeouts = config_.timeouts;
        const auto backpressure = config_.backpressure;
        servercore::io::SessionFactory factory =
            [dispatch_request, parser_options, timeouts, backpressure, worker](
                     int fd, servercore::ring::IoRing& ring,
                     servercore::buffer::BufferPool& pool,
                     servercore::ContextId)
                -> servercore::io::SessionRef {
            auto sess = std::make_shared<HttpSession>(
                fd, ring, pool, dispatch_request,
                backpressure.send_queue_max_pending,
                parser_options, timeouts.request);
            sess->SetSessionId(
                worker->next_session_id.fetch_add(1, std::memory_order_relaxed));
            sess->SetInactivityTimeout(timeouts.inactivity);
            sess->SetBackpressureWatermarks(
                backpressure.send_queue_high_watermark,
                backpressure.send_queue_low_watermark);
            sess->SetDisconnectOnHighWatermark(
                backpressure.disconnect_on_high_watermark);
            sess->SetConnectedCallback([worker](servercore::io::SessionRef session) {
                worker->live_sessions.fetch_add(1, std::memory_order_relaxed);
                std::lock_guard lock(worker->sessions_mu);
                worker->sessions.emplace(session.get(), std::move(session));
            });
            sess->SetDisconnectCallback([worker](servercore::io::SessionRef session) {
                worker->live_sessions.fetch_sub(1, std::memory_order_relaxed);
                std::lock_guard lock(worker->sessions_mu);
                worker->sessions.erase(session.get());
            });
            return sess;
        };

        servercore::Address addr{config_.host, config_.port};
        w->listener = std::make_shared<servercore::io::Listener>(
            *w->ring, w->pool, addr, std::move(factory), i,
            config_.max_sessions_per_worker);
        w->listener->SetSessionCountFn([worker]() {
            return worker->live_sessions.load(std::memory_order_relaxed);
        });

        auto listen_result = w->listener->Start();
        if (!listen_result) {
            spdlog::error("WebServer: worker {} failed to listen on port {}",
                          i, config_.port);
            continue;
        }

        w->thread = std::thread([this, raw = w.get()] { WorkerLoop(*raw); });
        workers_.push_back(std::move(w));
    }

    spdlog::info("WebServer: listening on {}:{} ({} workers)",
                 config_.host, config_.port, config_.worker_count);
}

void WebServer::Stop() {
    if (workers_.empty()) return;

    StopAccepting();
    DrainSessions(false);
    if (!WaitForZeroSessions(config_.shutdown.drain_timeout)) {
        spdlog::warn("WebServer: graceful drain timed out after {}ms, forcing close",
                     config_.shutdown.drain_timeout.count());
        DrainSessions(true);
        WaitForZeroSessions(config_.shutdown.force_close_timeout);
    }

    running_ = false;
    for (auto& w : workers_) {
        if (w->thread.joinable()) w->thread.join();
    }
    workers_.clear();
    spdlog::info("WebServer: stopped");
}

void WebServer::InstallStopSignalHandlers() {
    std::signal(SIGINT, WebServerSignalHandler);
    std::signal(SIGTERM, WebServerSignalHandler);
}

void WebServer::RequestStop() noexcept {
    g_stop_requested.store(true, std::memory_order_relaxed);
}

bool WebServer::StopRequested() noexcept {
    return g_stop_requested.load(std::memory_order_relaxed);
}

void WebServer::WaitForStopSignal(std::chrono::milliseconds poll_interval) {
    if (poll_interval <= std::chrono::milliseconds{0}) {
        poll_interval = std::chrono::milliseconds{100};
    }
    while (!StopRequested()) {
        std::this_thread::sleep_for(poll_interval);
    }
}

void WebServer::ResetStopRequestedForTests() noexcept {
    g_stop_requested.store(false, std::memory_order_relaxed);
}

void WebServer::StopAccepting() {
    for (auto& w : workers_) {
        w->ring->Post([listener = w->listener] {
            if (listener) listener->Stop();
        });
    }
}

void WebServer::DrainSessions(bool force_close) {
    for (auto& w : workers_) {
        std::vector<servercore::io::SessionRef> sessions;
        {
            std::lock_guard lock(w->sessions_mu);
            sessions.reserve(w->sessions.size());
            for (auto& [_, session] : w->sessions) {
                sessions.push_back(session);
            }
        }

        if (sessions.empty()) continue;

        w->ring->Post([sessions = std::move(sessions), force_close]() mutable {
            for (auto& session : sessions) {
                if (!session || session->Disconnecting()) continue;
                if (force_close)
                    session->Disconnect();
                else
                    session->DisconnectAfterFlush();
            }
        });
    }
}

bool WebServer::WaitForZeroSessions(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        bool all_zero = true;
        for (const auto& w : workers_) {
            if (w->live_sessions.load(std::memory_order_relaxed) != 0) {
                all_zero = false;
                break;
            }
        }
        if (all_zero) return true;
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
}

void WebServer::WorkerLoop(Worker& w) {
    servercore::ring::IoRing::SetCurrent(w.ring.get());
    while (running_) {
        w.ring->Dispatch(config_.ring.io_timeout);
        w.ring->ProcessPostedTasks();
    }
}

} // namespace serverweb
