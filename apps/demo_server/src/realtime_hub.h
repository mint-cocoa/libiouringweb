#pragma once

#include <libiouring_server/http/HttpSession.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace demo_server {

class IRealtimeHub {
public:
    virtual ~IRealtimeHub() = default;
    virtual void Register(
        std::uint64_t workspace_id,
        std::shared_ptr<serverweb::HttpSession> session) = 0;
    virtual void Unregister(serverweb::HttpSession& session) = 0;
    virtual void Broadcast(std::uint64_t workspace_id, const std::string& payload) = 0;
    virtual int Connections() const = 0;
};

class InMemoryRealtimeHub final : public IRealtimeHub {
public:
    void Register(
        std::uint64_t workspace_id,
        std::shared_ptr<serverweb::HttpSession> session) override;
    void Unregister(serverweb::HttpSession& session) override;
    void Broadcast(std::uint64_t workspace_id, const std::string& payload) override;
    int Connections() const override;

private:
    mutable std::mutex mu_;
    std::unordered_map<std::uint64_t,
                       std::vector<std::weak_ptr<serverweb::HttpSession>>> sessions_;
    std::unordered_map<serverweb::HttpSession*, std::uint64_t> session_workspace_;
};

} // namespace demo_server
