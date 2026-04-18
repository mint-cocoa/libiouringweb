#include <libiouring_server/http/HttpResponse.h>
#include <libiouring_server/http/WebServer.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using json = nlohmann::json;
using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

struct Note {
    int id = 0;
    std::string title;
};

class NoteStore {
public:
    Note Create(std::string title) {
        std::lock_guard<std::mutex> lock(mu_);
        Note note{next_id_++, std::move(title)};
        notes_.push_back(note);
        return note;
    }

    std::vector<Note> List() const {
        std::lock_guard<std::mutex> lock(mu_);
        return notes_;
    }

    std::optional<Note> Find(int id) const {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = std::find_if(notes_.begin(), notes_.end(), [id](const Note& note) {
            return note.id == id;
        });
        if (it == notes_.end()) {
            return std::nullopt;
        }
        return *it;
    }

private:
    mutable std::mutex mu_;
    std::vector<Note> notes_;
    int next_id_ = 1;
};

uint16_t ReadPort() {
    if (const char* raw = std::getenv("REST_JSON_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 8081;
}

json ToJson(const Note& note) {
    return {
        {"id", note.id},
        {"title", note.title},
    };
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    auto store = std::make_shared<NoteStore>();

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    server.Get("/notes", [store](RequestContext& ctx) {
        json body = json::array();
        for (const auto& note : store->List()) {
            body.push_back(ToJson(note));
        }
        ctx.response.Json(body.dump()).Send();
    });

    server.Get("/notes/:id", [store](RequestContext& ctx) {
        auto note = store->Find(ctx.request.ParamAs<int>("id").value_or(-1));
        if (!note.has_value()) {
            ctx.response.Status(HttpStatus::kNotFound)
                .Json(R"({"error":"note not found"})").Send();
            return;
        }
        ctx.response.Json(ToJson(*note).dump()).Send();
    });

    server.Post("/notes", [store](RequestContext& ctx) {
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (payload.is_discarded() || !payload.contains("title")) {
            ctx.response.Status(HttpStatus::kBadRequest)
                .Json(R"({"error":"title is required"})").Send();
            return;
        }

        const auto note = store->Create(payload["title"].get<std::string>());
        ctx.response.Status(HttpStatus::kCreated)
            .Json(ToJson(note).dump()).Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
