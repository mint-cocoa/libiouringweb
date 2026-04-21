#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace demo_server {

std::uint64_t NowMs();

struct Document {
    int id = 0;
    int workspace_id = 0;
    std::string title;
    std::string body;
    std::uint64_t created_at_ms = 0;
};

struct Message {
    int id = 0;
    int workspace_id = 0;
    std::string author_id;
    std::string text;
    std::uint64_t timestamp_ms = 0;
};

struct Workspace {
    int id = 0;
    std::string name;
    std::string description;
    std::vector<Document> documents;
    std::vector<Message> messages;
};

nlohmann::json ToJson(const Document& document);
nlohmann::json ToJson(const Message& message);
nlohmann::json ToSummaryJson(const Workspace& workspace);
nlohmann::json ToDetailJson(const Workspace& workspace);

class IWorkspaceRepository {
public:
    virtual ~IWorkspaceRepository() = default;
    virtual std::vector<Workspace> ListWorkspaces() const = 0;
    virtual std::optional<Workspace> GetWorkspace(int workspace_id) const = 0;
    virtual Workspace CreateWorkspace(std::string name, std::string description) = 0;
    virtual std::vector<Document> ListDocuments(int workspace_id) const = 0;
    virtual std::optional<Document> AddDocument(
        int workspace_id,
        std::string title,
        std::string body) = 0;
    virtual std::vector<Message> ListMessages(int workspace_id) const = 0;
    virtual std::optional<Message> AddMessage(
        int workspace_id,
        std::string author_id,
        std::string text) = 0;
};

class InMemoryWorkspaceRepository final : public IWorkspaceRepository {
public:
    InMemoryWorkspaceRepository();

    std::vector<Workspace> ListWorkspaces() const override;
    std::optional<Workspace> GetWorkspace(int workspace_id) const override;
    Workspace CreateWorkspace(std::string name, std::string description) override;
    std::vector<Document> ListDocuments(int workspace_id) const override;
    std::optional<Document> AddDocument(
        int workspace_id,
        std::string title,
        std::string body) override;
    std::vector<Message> ListMessages(int workspace_id) const override;
    std::optional<Message> AddMessage(
        int workspace_id,
        std::string author_id,
        std::string text) override;

private:
    std::vector<Workspace> workspaces_;
    int next_workspace_id_ = 1;
    int next_document_id_ = 1;
    int next_message_id_ = 1;
    mutable std::mutex mu_;
};

} // namespace demo_server
