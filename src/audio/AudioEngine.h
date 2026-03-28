#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "protocol/Protocol.h"

namespace harborchat::audio {

struct AudioDeviceInfo {
    std::string id;
    std::string name;
    bool is_default {};
};

class AudioEngine {
  public:
    struct Callbacks {
        std::function<void(std::vector<std::uint8_t>)> encoded_frame;
        std::function<void(const std::string&)> error;
        std::function<void(float)> input_level_changed;
    };

    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void set_callbacks(Callbacks callbacks);

    bool start(const std::string& input_device_id, const std::string& output_device_id);
    void stop();

    [[nodiscard]] bool is_running() const;

    [[nodiscard]] std::vector<AudioDeviceInfo> list_input_devices() const;
    [[nodiscard]] std::vector<AudioDeviceInfo> list_output_devices() const;

    bool set_input_device(const std::string& device_id);
    bool set_output_device(const std::string& device_id);

    [[nodiscard]] std::string input_device_id() const;
    [[nodiscard]] std::string output_device_id() const;

    void set_capture_enabled(bool enabled);
    void set_playback_enabled(bool enabled);
    void set_mic_test_enabled(bool enabled);
    [[nodiscard]] bool mic_test_enabled() const;
    [[nodiscard]] float input_level() const;

    void set_remote_volume(protocol::SessionId sender_session_id, float volume);
    [[nodiscard]] float remote_volume(protocol::SessionId sender_session_id) const;
    void remove_remote_volume(protocol::SessionId sender_session_id);

    void enqueue_remote_packet(
        protocol::SessionId sender_session_id,
        std::uint32_t sequence,
        const std::vector<std::uint8_t>& opus_frame);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace harborchat::audio
