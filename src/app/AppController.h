#pragma once

#include <functional>
#include <memory>

#include <nlohmann/json.hpp>

namespace harborchat::app {

class AppController {
  public:
    struct UiCallbacks {
        std::function<void(const nlohmann::json&)> state_changed;
    };

    AppController();
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    bool initialize();
    void shutdown();

    void set_ui_callbacks(UiCallbacks callbacks);
    void clear_ui_callbacks();

    nlohmann::json host_server(const nlohmann::json& payload);
    nlohmann::json join_server(const nlohmann::json& payload);
    nlohmann::json disconnect();
    nlohmann::json create_voice_channel(const nlohmann::json& payload);
    nlohmann::json create_text_channel(const nlohmann::json& payload);
    nlohmann::json rename_channel(const nlohmann::json& payload);
    nlohmann::json set_channel_permissions(const nlohmann::json& payload);
    nlohmann::json join_voice_channel(const nlohmann::json& payload);
    nlohmann::json set_nickname(const nlohmann::json& payload);
    nlohmann::json save_settings(const nlohmann::json& payload);
    nlohmann::json send_text_message(const nlohmann::json& payload);
    nlohmann::json set_mute(const nlohmann::json& payload);
    nlohmann::json set_deafen(const nlohmann::json& payload);
    nlohmann::json set_push_to_talk_pressed(const nlohmann::json& payload);
    nlohmann::json set_mic_test(const nlohmann::json& payload);
    nlohmann::json set_user_volume(const nlohmann::json& payload);
    nlohmann::json set_server_settings(const nlohmann::json& payload);
    nlohmann::json manage_host_profile(const nlohmann::json& payload);
    nlohmann::json admin_set_member_state(const nlohmann::json& payload);
    nlohmann::json admin_move_member(const nlohmann::json& payload);
    nlohmann::json admin_set_member_role(const nlohmann::json& payload);
    nlohmann::json admin_kick_member(const nlohmann::json& payload);
    nlohmann::json admin_ban_member(const nlohmann::json& payload);
    nlohmann::json admin_unban_nickname(const nlohmann::json& payload);
    nlohmann::json list_audio_devices();
    nlohmann::json set_input_device(const nlohmann::json& payload);
    nlohmann::json set_output_device(const nlohmann::json& payload);
    nlohmann::json get_live_audio_state() const;
    nlohmann::json get_app_state() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace harborchat::app
