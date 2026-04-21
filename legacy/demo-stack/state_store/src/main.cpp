#include <shared/TraceEvent.h>

#include <libiouring_server/http/HttpResponse.h>
#include <libiouring_server/http/WebServer.h>

#include <nlohmann/json.hpp>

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

uint16_t ReadPort() {
    if (const char* raw = std::getenv("STATE_STORE_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18083;
}

std::string ReadEventBusHost() {
    if (const char* raw = std::getenv("EVENT_BUS_HOST")) return raw;
    return "event_bus";
}

uint16_t ReadEventBusPort() {
    if (const char* raw = std::getenv("EVENT_BUS_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18084;
}

struct Document {
    int id = 0;
    std::string title;
    std::string body;
};

struct FileEntry {
    int id = 0;
    std::string name;
    std::string mime_type;
    std::size_t size = 0;
};

struct Workspace {
    int id = 0;
    std::string name;
    std::string description;
    std::vector<Document> documents;
    std::vector<FileEntry> files;
};

json FileToJson(const FileEntry& file, int workspace_id) {
    return {
        {"id", file.id},
        {"workspace_id", workspace_id},
        {"name", file.name},
        {"mime_type", file.mime_type},
        {"size", file.size},
    };
}

json WorkspaceToJson(const Workspace& ws) {
    json documents = json::array();
    for (const auto& doc : ws.documents) {
        documents.push_back({{"id", doc.id}, {"title", doc.title}, {"workspace_id", ws.id}});
    }
    json files = json::array();
    for (const auto& file : ws.files) {
        files.push_back(FileToJson(file, ws.id));
    }
    return {
        {"id", ws.id},
        {"name", ws.name},
        {"description", ws.description},
        {"document_count", ws.documents.size()},
        {"file_count", ws.files.size()},
        {"documents", documents},
        {"files", files},
    };
}

json DocumentToJson(const Document& doc, int workspace_id) {
    return {
        {"id", doc.id},
        {"title", doc.title},
        {"workspace_id", workspace_id},
        {"body", doc.body},
    };
}

struct InMemoryStore {
    Workspace FindWorkspace(int id) const {
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& ws : workspaces) {
            if (ws.id == id) return ws;
        }
        return {};
    }

    std::optional<Document> FindDocument(int workspace_id, int doc_id) const {
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& ws : workspaces) {
            if (ws.id != workspace_id) continue;
            for (const auto& doc : ws.documents) {
                if (doc.id == doc_id) return doc;
            }
        }
        return std::nullopt;
    }

    std::vector<json> ListDocuments() const {
        std::vector<json> out;
        std::lock_guard<std::mutex> lock(mu);
        for (const auto& ws : workspaces) {
            for (const auto& doc : ws.documents) {
                out.push_back(DocumentToJson(doc, ws.id));
            }
        }
        return out;
    }

    Workspace CreateWorkspace(const std::string& name, const std::string& description) {
        std::lock_guard<std::mutex> lock(mu);
        Workspace ws;
        ws.id = next_workspace_id++;
        ws.name = name;
        ws.description = description;
        workspaces.push_back(ws);
        return workspaces.back();
    }

    bool DeleteWorkspace(int id) {
        std::lock_guard<std::mutex> lock(mu);
        const auto before = workspaces.size();
        workspaces.erase(
            std::remove_if(workspaces.begin(), workspaces.end(),
                           [id](const Workspace& ws) { return ws.id == id; }),
            workspaces.end());
        return workspaces.size() != before;
    }

    std::optional<Document> CreateDocument(
        int workspace_id, const std::string& title, const std::string& body) {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& ws : workspaces) {
            if (ws.id != workspace_id) continue;
            Document doc;
            doc.id = next_document_id++;
            doc.title = title;
            doc.body = body;
            ws.documents.push_back(doc);
            return ws.documents.back();
        }
        return std::nullopt;
    }

    std::optional<FileEntry> CreateFile(
        int workspace_id,
        const std::string& name,
        const std::string& mime_type,
        std::size_t size) {
        std::lock_guard<std::mutex> lock(mu);
        for (auto& ws : workspaces) {
            if (ws.id != workspace_id) continue;
            FileEntry file;
            file.id = next_file_id++;
            file.name = name;
            file.mime_type = mime_type;
            file.size = size;
            ws.files.push_back(file);
            return ws.files.back();
        }
        return std::nullopt;
    }

    std::vector<Workspace> workspaces;
    std::vector<std::string> messages;
    int next_workspace_id = 2;
    int next_document_id = 3;
    int next_file_id = 2;
    mutable std::mutex mu;

    InMemoryStore() {
        Workspace default_ws;
        default_ws.id = 1;
        default_ws.name = "Demo Workspace";
        default_ws.description = "제품 팀이 문서, 파일, 대화를 함께 다루는 기본 공간";
        default_ws.documents.push_back({1, "Welcome", "Hello from shared state store"});
        default_ws.documents.push_back({2, "Roadmap", "Realtime flow demo"});
        default_ws.files.push_back({1, "kickoff-notes.pdf", "application/pdf", 184320});
        workspaces.push_back(std::move(default_ws));
    }
};

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    demo::trace::TracePublisher publisher("state_store", "persistence", "state_store");
    publisher.SetEventBus(ReadEventBusHost(), ReadEventBusPort());
    auto store = std::make_shared<InMemoryStore>();

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.ContentType("application/json").Body(R"({"ok":true,"service":"state_store"})").Send();
    });

    server.Get("/state/workspaces", [store, &publisher](RequestContext& ctx) {
        std::vector<json> out;
        {
            std::lock_guard<std::mutex> lock(store->mu);
            for (const auto& ws : store->workspaces) {
                out.push_back(WorkspaceToJson(ws));
            }
        }
        ctx.response.Json(json(out).dump()).Send();
        publisher.Publish(ctx.request, "state", "list_workspaces", "app_api", "state_store",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk), "listed workspaces");
    });

    server.Post("/state/workspaces", [store, &publisher](RequestContext& ctx) {
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (!payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid json"})").Send();
            return;
        }
        const auto name = payload.value("name", std::string{});
        const auto description = payload.value("description", std::string{});
        if (name.empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"name required"})").Send();
            return;
        }
        const auto ws = store->CreateWorkspace(name, description);
        publisher.Publish(ctx.request, "state", "create_workspace", "app_api", "state_store",
                         ctx.request.path, "POST", static_cast<int>(HttpStatus::kCreated),
                         "workspace created");
        ctx.response.Status(HttpStatus::kCreated).Json(WorkspaceToJson(ws).dump()).Send();
    });

    server.Get("/state/workspaces/:id", [store, &publisher](RequestContext& ctx) {
        auto id = ctx.request.ParamAs<int>("id").value_or(-1);
        const auto ws = store->FindWorkspace(id);
        if (ws.id == 0) {
            publisher.Publish(ctx.request, "state", "workspace_missing", "app_api", "state_store",
                             ctx.request.path, "GET", static_cast<int>(HttpStatus::kNotFound), "workspace missing");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"workspace not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "state", "get_workspace", "app_api", "state_store",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk), "got workspace");
        ctx.response.Json(WorkspaceToJson(ws).dump()).Send();
    });

    server.Delete("/state/workspaces/:id", [store, &publisher](RequestContext& ctx) {
        const auto id = ctx.request.ParamAs<int>("id").value_or(-1);
        if (id < 0) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid workspace id"})").Send();
            return;
        }
        if (!store->DeleteWorkspace(id)) {
            publisher.Publish(ctx.request, "state", "workspace_delete_missing", "app_api", "state_store",
                             ctx.request.path, "DELETE", static_cast<int>(HttpStatus::kNotFound),
                             "workspace missing");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"workspace not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "state", "delete_workspace", "app_api", "state_store",
                         ctx.request.path, "DELETE", static_cast<int>(HttpStatus::kOk),
                         "workspace deleted");
        ctx.response.Json(R"({"ok":true})").Send();
    });

    server.Get("/state/documents", [store, &publisher](RequestContext& ctx) {
        const auto docs = store->ListDocuments();
        publisher.Publish(ctx.request, "state", "list_documents", "app_api", "state_store",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk), "listed documents");
        ctx.response.Json(json(docs).dump()).Send();
    });

    server.Get("/state/documents/:id", [store, &publisher](RequestContext& ctx) {
        auto doc_id = ctx.request.ParamAs<int>("id").value_or(-1);
        {
            std::lock_guard<std::mutex> lock(store->mu);
            for (const auto& ws : store->workspaces) {
                for (const auto& doc : ws.documents) {
                    if (doc.id == doc_id) {
                        publisher.Publish(ctx.request, "state", "get_document", "app_api", "state_store",
                                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk),
                                         "got document");
                        ctx.response.Json(DocumentToJson(doc, ws.id).dump()).Send();
                        return;
                    }
                }
            }
        }
        publisher.Publish(ctx.request, "state", "document_missing", "app_api", "state_store",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kNotFound), "document missing");
        ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"document not found"})").Send();
    });

    server.Post("/state/workspaces/:id/documents", [store, &publisher](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (workspace_id < 0 || !payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid request"})").Send();
            return;
        }
        const auto title = payload.value("title", std::string{});
        const auto body = payload.value("body", std::string{});
        if (title.empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"title required"})").Send();
            return;
        }
        const auto doc = store->CreateDocument(workspace_id, title, body);
        if (!doc) {
            publisher.Publish(ctx.request, "state", "document_workspace_missing", "app_api", "state_store",
                             ctx.request.path, "POST", static_cast<int>(HttpStatus::kNotFound),
                             "workspace missing");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"workspace not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "state", "create_document", "app_api", "state_store",
                         ctx.request.path, "POST", static_cast<int>(HttpStatus::kCreated),
                         "document created");
        ctx.response.Status(HttpStatus::kCreated).Json(DocumentToJson(*doc, workspace_id).dump()).Send();
    });

    server.Post("/state/workspaces/:id/files", [store, &publisher](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (workspace_id < 0 || !payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid request"})").Send();
            return;
        }
        const auto name = payload.value("name", std::string{});
        const auto mime_type = payload.value("mime_type", std::string{"application/octet-stream"});
        const auto size = payload.value("size", std::size_t{0});
        if (name.empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"name required"})").Send();
            return;
        }
        const auto file = store->CreateFile(workspace_id, name, mime_type, size);
        if (!file) {
            publisher.Publish(ctx.request, "state", "file_workspace_missing", "app_api", "state_store",
                             ctx.request.path, "POST", static_cast<int>(HttpStatus::kNotFound),
                             "workspace missing");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"workspace not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "state", "create_file", "app_api", "state_store",
                         ctx.request.path, "POST", static_cast<int>(HttpStatus::kCreated),
                         "file metadata stored");
        ctx.response.Status(HttpStatus::kCreated).Json(FileToJson(*file, workspace_id).dump()).Send();
    });

    server.Get("/state/messages", [store, &publisher](RequestContext& ctx) {
        std::vector<json> out;
        {
            std::lock_guard<std::mutex> lock(store->mu);
            for (const auto& msg : store->messages) {
                out.push_back(msg);
            }
        }
        ctx.response.Json(json(out).dump()).Send();
        publisher.Publish(ctx.request, "state", "list_messages", "app_api", "state_store",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk), "listed messages");
    });

    server.Post("/state/messages", [store, &publisher](RequestContext& ctx) {
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (payload.is_discarded()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid json"})").Send();
            return;
        }
        auto body = payload.value("body", std::string{"{}"});
        {
            std::lock_guard<std::mutex> lock(store->mu);
            store->messages.push_back(body);
        }
        publisher.Publish(ctx.request, "state", "append_message", "app_api", "state_store",
                         ctx.request.path, "POST", static_cast<int>(HttpStatus::kCreated),
                         "message stored");
        ctx.response.Status(HttpStatus::kCreated).Json(json({{"ok", true}}).dump()).Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
