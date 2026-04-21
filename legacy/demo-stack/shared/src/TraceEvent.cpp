#include <shared/HttpClient.h>
#include <shared/TraceEvent.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

namespace {

struct PendingTracePublish {
    std::string host;
    std::uint16_t port = 0;
    std::string payload;
    std::string request_id;
};

class AsyncTraceDispatcher {
public:
    static AsyncTraceDispatcher& Instance() {
        static AsyncTraceDispatcher dispatcher;
        return dispatcher;
    }

    void Enqueue(PendingTracePublish publish) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (queue_.size() >= kMaxQueueSize) {
                queue_.pop_front();
            }
            queue_.push_back(std::move(publish));
        }
        cv_.notify_one();
    }

private:
    AsyncTraceDispatcher() : worker_([this] { Run(); }) {}

    ~AsyncTraceDispatcher() {
        {
            std::lock_guard<std::mutex> lock(mu_);
            stopping_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    void Run() {
        while (true) {
            PendingTracePublish publish;
            {
                std::unique_lock<std::mutex> lock(mu_);
                cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
                if (stopping_ && queue_.empty()) {
                    return;
                }
                publish = std::move(queue_.front());
                queue_.pop_front();
            }

            demo::HttpClient::Post(
                publish.host, publish.port, "/publish", publish.payload,
                {{"X-Request-Id", publish.request_id}});
        }
    }

    static constexpr std::size_t kMaxQueueSize = 2048;

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<PendingTracePublish> queue_;
    bool stopping_ = false;
    std::thread worker_;
};

}  // namespace

namespace demo::trace {

uint64_t NowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

std::string NormalizeHost(std::string host) {
    if (!host.empty()) return host;
    return "event_bus";
}

std::string EnsureRequestId(const serverweb::HttpRequest& request, const std::string& fallback) {
    auto maybe = request.GetHeader("X-Request-Id");
    if (!maybe.empty()) return std::string(maybe);
    return fallback;
}

TracePublisher::TracePublisher(std::string service_name,
                               std::string layer,
                               std::string component)
    : service_(std::move(service_name)),
      layer_(std::move(layer)),
      component_(std::move(component)) {}

void TracePublisher::SetEventBus(std::string host, std::uint16_t port) {
    event_bus_host_ = NormalizeHost(std::move(host));
    event_bus_port_ = port;
}

TraceEvent TracePublisher::Publish(const serverweb::HttpRequest& request,
                                  std::string event,
                                  std::string action,
                                  std::string from,
                                  std::string to,
                                  std::string path,
                                  std::string method,
                                  int status,
                                  std::string details) const {
    TraceEvent trace;
    trace.request_id = EnsureRequestId(request, request.request_id);
    trace.timestamp_ms = NowMs();
    trace.service = service_;
    trace.layer = layer_;
    trace.component = component_;
    trace.event = std::move(event);
    trace.action = std::move(action);
    trace.from = std::move(from);
    trace.to = std::move(to);
    trace.path = std::move(path);
    trace.method = std::move(method);
    trace.status = status;
    trace.details = std::move(details);
    trace.origin = "backend";

    const auto payload = nlohmann::json(trace::ToJson(trace));
    AsyncTraceDispatcher::Instance().Enqueue(PendingTracePublish{
        .host = event_bus_host_,
        .port = event_bus_port_,
        .payload = payload.dump(),
        .request_id = trace.request_id,
    });
    return trace;
}

} // namespace demo::trace
