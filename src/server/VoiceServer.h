#pragma once

#include <functional>
#include <memory>
#include <string>

#include "protocol/Protocol.h"

namespace harborchat::server {

class VoiceServer {
  public:
    struct Callbacks {
        std::function<void()> state_changed;
        std::function<void(const std::string&)> error;
    };

    VoiceServer();
    ~VoiceServer();

    VoiceServer(const VoiceServer&) = delete;
    VoiceServer& operator=(const VoiceServer&) = delete;

    void set_callbacks(Callbacks callbacks);

    bool start(const protocol::ServerConfig& config);
    void stop();

    [[nodiscard]] bool is_running() const;
    [[nodiscard]] protocol::ServerSnapshot snapshot() const;
    [[nodiscard]] protocol::ServerConfig config() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace harborchat::server
