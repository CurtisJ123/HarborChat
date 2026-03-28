#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "protocol/Protocol.h"

namespace harborchat::client {

class VoiceClient {
  public:
    struct Callbacks {
        std::function<void(const protocol::ServerSnapshot&)> snapshot_changed;
        std::function<void(const std::string&)> error;
        std::function<void(bool)> connection_changed;
        std::function<void(const protocol::VoicePacket&)> voice_packet;
    };

    VoiceClient();
    ~VoiceClient();

    VoiceClient(const VoiceClient&) = delete;
    VoiceClient& operator=(const VoiceClient&) = delete;

    void set_callbacks(Callbacks callbacks);

    bool connect(const protocol::ClientConfig& config);
    void disconnect();

    [[nodiscard]] bool is_connected() const;
    [[nodiscard]] protocol::ServerSnapshot snapshot() const;
    [[nodiscard]] protocol::SessionId self_session_id() const;
    [[nodiscard]] protocol::ClientConfig config() const;

    void create_voice_channel(const std::string& name);
    void create_text_channel(const std::string& name);
    void rename_channel(protocol::ChannelId channel_id, const std::string& name);
    void set_channel_permissions(protocol::ChannelId channel_id, const std::vector<protocol::ChannelRolePermission>& permissions);
    void join_channel(protocol::ChannelId channel_id);
    void leave_channel();
    void set_nickname(const std::string& nickname);
    void set_mute(bool muted, bool deafened);
    void set_server_settings(const std::string& server_name, const std::string& password);
    void admin_set_member_state(protocol::SessionId target_session_id, bool muted, bool deafened);
    void admin_move_member(protocol::SessionId target_session_id, protocol::ChannelId channel_id);
    void admin_set_member_role(protocol::SessionId target_session_id, const std::string& role);
    void admin_kick_member(protocol::SessionId target_session_id);
    void admin_ban_member(protocol::SessionId target_session_id);
    void admin_unban_nickname(const std::string& nickname);
    void send_text_message(protocol::ChannelId channel_id, const std::string& content);
    void send_voice(const std::vector<std::uint8_t>& opus_frame, protocol::ChannelId channel_id);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace harborchat::client
