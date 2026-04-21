#include "realtime_hub.h"

#include <algorithm>
#include <exception>

namespace demo_server {

void InMemoryRealtimeHub::Register(
    std::uint64_t workspace_id,
    std::shared_ptr<serverweb::HttpSession> session) {
    std::lock_guard lock(mu_);
    auto& sessions = sessions_[workspace_id];
    std::erase_if(sessions, [](const std::weak_ptr<serverweb::HttpSession>& candidate) {
        return candidate.expired();
    });
    sessions.push_back(session);
    session_workspace_[session.get()] = workspace_id;
}

void InMemoryRealtimeHub::Unregister(serverweb::HttpSession& session) {
    std::lock_guard lock(mu_);
    auto it = session_workspace_.find(&session);
    if (it == session_workspace_.end()) {
        return;
    }

    auto sessions_it = sessions_.find(it->second);
    if (sessions_it != sessions_.end()) {
        auto& sessions = sessions_it->second;
        std::erase_if(sessions, [&session](const std::weak_ptr<serverweb::HttpSession>& candidate) {
            auto live = candidate.lock();
            return !live || live.get() == &session;
        });
        if (sessions.empty()) {
            sessions_.erase(sessions_it);
        }
    }

    session_workspace_.erase(it);
}

void InMemoryRealtimeHub::Broadcast(
    std::uint64_t workspace_id,
    const std::string& payload) {
    std::lock_guard lock(mu_);
    auto it = sessions_.find(workspace_id);
    if (it == sessions_.end()) {
        return;
    }

    auto& sessions = it->second;
    for (auto iter = sessions.begin(); iter != sessions.end();) {
        auto live = iter->lock();
        if (!live) {
            iter = sessions.erase(iter);
            continue;
        }
        try {
            live->SendText(payload);
            ++iter;
        } catch (const std::exception&) {
            session_workspace_.erase(live.get());
            iter = sessions.erase(iter);
        }
    }
}

int InMemoryRealtimeHub::Connections() const {
    std::lock_guard lock(mu_);
    return static_cast<int>(session_workspace_.size());
}

} // namespace demo_server
