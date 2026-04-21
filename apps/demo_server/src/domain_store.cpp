#include "domain_store.h"

#include <algorithm>
#include <chrono>

namespace demo_server {

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

nlohmann::json ToJson(const Document& document) {
    return {
        {"id", document.id},
        {"workspace_id", document.workspace_id},
        {"title", document.title},
        {"body", document.body},
        {"created_at_ms", document.created_at_ms},
    };
}

nlohmann::json ToJson(const Message& message) {
    return {
        {"id", message.id},
        {"workspace_id", message.workspace_id},
        {"author_id", message.author_id},
        {"text", message.text},
        {"timestamp_ms", message.timestamp_ms},
    };
}

nlohmann::json ToSummaryJson(const Workspace& workspace) {
    return {
        {"id", workspace.id},
        {"name", workspace.name},
        {"description", workspace.description},
        {"document_count", workspace.documents.size()},
        {"message_count", workspace.messages.size()},
    };
}

nlohmann::json ToDetailJson(const Workspace& workspace) {
    nlohmann::json documents = nlohmann::json::array();
    for (const auto& document : workspace.documents) {
        documents.push_back(ToJson(document));
    }

    nlohmann::json messages = nlohmann::json::array();
    for (const auto& message : workspace.messages) {
        messages.push_back(ToJson(message));
    }

    auto out = ToSummaryJson(workspace);
    out["documents"] = std::move(documents);
    out["messages"] = std::move(messages);
    return out;
}

InMemoryWorkspaceRepository::InMemoryWorkspaceRepository() {
    Workspace workspace;
    workspace.id = next_workspace_id_++;
    workspace.name = "Demo Workspace";
    workspace.description = "liburingweb demo server workspace";
    workspace.documents.push_back({
        .id = next_document_id_++,
        .workspace_id = workspace.id,
        .title = "Welcome",
        .body = "Start here. Create documents and send chat messages to see realtime updates.",
        .created_at_ms = NowMs(),
    });
    workspace.messages.push_back({
        .id = next_message_id_++,
        .workspace_id = workspace.id,
        .author_id = "system",
        .text = "Welcome to the demo server.",
        .timestamp_ms = NowMs(),
    });
    workspaces_.push_back(std::move(workspace));
}

std::vector<Workspace> InMemoryWorkspaceRepository::ListWorkspaces() const {
    std::lock_guard lock(mu_);
    return workspaces_;
}

std::optional<Workspace> InMemoryWorkspaceRepository::GetWorkspace(int workspace_id) const {
    std::lock_guard lock(mu_);
    for (const auto& workspace : workspaces_) {
        if (workspace.id == workspace_id) {
            return workspace;
        }
    }
    return std::nullopt;
}

Workspace InMemoryWorkspaceRepository::CreateWorkspace(
    std::string name,
    std::string description) {
    std::lock_guard lock(mu_);
    Workspace workspace;
    workspace.id = next_workspace_id_++;
    workspace.name = std::move(name);
    workspace.description = std::move(description);
    workspaces_.push_back(workspace);
    return workspaces_.back();
}

std::vector<Document> InMemoryWorkspaceRepository::ListDocuments(int workspace_id) const {
    std::lock_guard lock(mu_);
    for (const auto& workspace : workspaces_) {
        if (workspace.id == workspace_id) {
            return workspace.documents;
        }
    }
    return {};
}

std::optional<Document> InMemoryWorkspaceRepository::AddDocument(
    int workspace_id,
    std::string title,
    std::string body) {
    std::lock_guard lock(mu_);
    for (auto& workspace : workspaces_) {
        if (workspace.id != workspace_id) {
            continue;
        }
        workspace.documents.push_back({
            .id = next_document_id_++,
            .workspace_id = workspace_id,
            .title = std::move(title),
            .body = std::move(body),
            .created_at_ms = NowMs(),
        });
        return workspace.documents.back();
    }
    return std::nullopt;
}

std::vector<Message> InMemoryWorkspaceRepository::ListMessages(int workspace_id) const {
    std::lock_guard lock(mu_);
    for (const auto& workspace : workspaces_) {
        if (workspace.id == workspace_id) {
            return workspace.messages;
        }
    }
    return {};
}

std::optional<Message> InMemoryWorkspaceRepository::AddMessage(
    int workspace_id,
    std::string author_id,
    std::string text) {
    std::lock_guard lock(mu_);
    for (auto& workspace : workspaces_) {
        if (workspace.id != workspace_id) {
            continue;
        }
        workspace.messages.push_back({
            .id = next_message_id_++,
            .workspace_id = workspace_id,
            .author_id = std::move(author_id),
            .text = std::move(text),
            .timestamp_ms = NowMs(),
        });
        return workspace.messages.back();
    }
    return std::nullopt;
}

} // namespace demo_server
