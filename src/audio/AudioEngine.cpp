#include "audio/AudioEngine.h"

#include <objbase.h>

#define MA_COINIT_VALUE COINIT_APARTMENTTHREADED
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#include <opus/opus.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <sstream>
#include <unordered_map>

#include "audio/JitterBuffer.h"

namespace harborchat::audio {
namespace {

std::string to_hex(const void* data, std::size_t size) {
    std::ostringstream stream;
    stream << std::hex;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t index = 0; index < size; ++index) {
        stream.width(2);
        stream.fill('0');
        stream << static_cast<unsigned>(bytes[index]);
    }
    return stream.str();
}

bool from_hex(const std::string& value, void* data, std::size_t size) {
    if (value.size() != size * 2) {
        return false;
    }

    auto* bytes = static_cast<std::uint8_t*>(data);
    for (std::size_t index = 0; index < size; ++index) {
        try {
            const auto part = value.substr(index * 2, 2);
            bytes[index] = static_cast<std::uint8_t>(std::stoi(part, nullptr, 16));
        } catch (...) {
            return false;
        }
    }
    return true;
}

std::vector<AudioDeviceInfo> enumerate_devices(ma_context& context, ma_device_type type) {
    ma_device_info* playback_infos = nullptr;
    ma_uint32 playback_count = 0;
    ma_device_info* capture_infos = nullptr;
    ma_uint32 capture_count = 0;

    std::vector<AudioDeviceInfo> devices {
        AudioDeviceInfo {"", "System Default", true},
    };

    if (ma_context_get_devices(&context, &playback_infos, &playback_count, &capture_infos, &capture_count) != MA_SUCCESS) {
        return devices;
    }

    const auto* infos = type == ma_device_type_capture ? capture_infos : playback_infos;
    const auto count = type == ma_device_type_capture ? capture_count : playback_count;
    for (ma_uint32 index = 0; index < count; ++index) {
        devices.push_back(AudioDeviceInfo {
            .id = to_hex(&infos[index].id, sizeof(infos[index].id)),
            .name = infos[index].name,
            .is_default = infos[index].isDefault != 0,
        });
    }

    return devices;
}

}  // namespace

struct AudioEngine::Impl {
    // Audio callbacks and control operations both touch shared engine state.
    // A recursive mutex keeps teardown/reporting helpers safe when they re-enter
    // state-mutating paths on the same thread.
    mutable std::recursive_mutex mutex;
    mutable std::mutex mic_monitor_mutex;
    Callbacks callbacks;

    ma_context context {};
    bool context_initialized {};

    ma_device capture_device {};
    bool capture_initialized {};

    ma_device playback_device {};
    bool playback_initialized {};

    OpusEncoder* encoder {};
    std::unordered_map<protocol::SessionId, OpusDecoder*> decoders;
    std::unordered_map<protocol::SessionId, JitterBuffer> buffers;
    std::unordered_map<protocol::SessionId, float> remote_volumes;

    std::vector<float> capture_accumulator;
    std::deque<float> mic_monitor_buffer;
    std::string selected_input_device_id;
    std::string selected_output_device_id;

    bool running {};
    bool capture_enabled {true};
    bool playback_enabled {true};
    bool mic_test_enabled {};
    float current_input_level {};
    float last_reported_input_level {-1.0f};
    std::chrono::steady_clock::time_point last_input_level_report {};

    struct DeviceStopState {
        bool capture_initialized {};
        bool playback_initialized {};
    };

    ~Impl() {
        shutdown();
    }

    void shutdown() {
        stop_devices();
        if (encoder != nullptr) {
            opus_encoder_destroy(encoder);
            encoder = nullptr;
        }
        for (auto& [_, decoder] : decoders) {
            opus_decoder_destroy(decoder);
        }
        decoders.clear();
        buffers.clear();
        if (context_initialized) {
            ma_context_uninit(&context);
            context_initialized = false;
        }
    }

    void report_error(const std::string& message) const {
        if (callbacks.error) {
            callbacks.error(message);
        }
    }

    void report_input_level(float level) {
        std::function<void(float)> callback;
        {
            std::scoped_lock lock(mutex);
            current_input_level = level;
            callback = callbacks.input_level_changed;
        }

        if (!callback) {
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        {
            std::scoped_lock lock(mutex);
            if (last_reported_input_level >= 0.0f
                && std::fabs(level - last_reported_input_level) < 0.02f
                && now - last_input_level_report < std::chrono::milliseconds(80)) {
                return;
            }

            last_reported_input_level = level;
            last_input_level_report = now;
        }

        callback(level);
    }

    bool ensure_context() {
        if (context_initialized) {
            return true;
        }

        const ma_backend backends[] = {ma_backend_wasapi};
        if (ma_context_init(backends, 1, nullptr, &context) != MA_SUCCESS) {
            report_error("Failed to initialize audio context.");
            return false;
        }

        context_initialized = true;
        return true;
    }

    bool ensure_encoder() {
        if (encoder != nullptr) {
            return true;
        }

        int error = OPUS_OK;
        encoder = opus_encoder_create(
            static_cast<opus_int32>(protocol::kSampleRate),
            static_cast<int>(protocol::kChannels),
            OPUS_APPLICATION_VOIP,
            &error);
        if (error != OPUS_OK || encoder == nullptr) {
            encoder = nullptr;
            report_error("Failed to create Opus encoder.");
            return false;
        }

        opus_encoder_ctl(encoder, OPUS_SET_BITRATE(24000));
        opus_encoder_ctl(encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
        return true;
    }

    static void capture_callback(ma_device* device, void* output, const void* input, ma_uint32 frame_count) {
        (void)output;
        auto* self = static_cast<Impl*>(device->pUserData);
        if (self != nullptr) {
            self->handle_capture(static_cast<const float*>(input), frame_count);
        }
    }

    static void playback_callback(ma_device* device, void* output, const void* input, ma_uint32 frame_count) {
        (void)input;
        auto* self = static_cast<Impl*>(device->pUserData);
        if (self != nullptr) {
            self->handle_playback(static_cast<float*>(output), frame_count);
        }
    }

    bool configure_device(ma_device_type type, const std::string& device_id, ma_device& device, bool& initialized) {
        ma_device_config config = ma_device_config_init(type);
        config.sampleRate = protocol::kSampleRate;
        config.periodSizeInFrames = protocol::kSamplesPerFrame;
        config.dataCallback = type == ma_device_type_capture ? &capture_callback : &playback_callback;
        config.pUserData = this;

        ma_device_id parsed_id {};
        ma_device_id* parsed_ptr = nullptr;
        if (!device_id.empty() && from_hex(device_id, &parsed_id, sizeof(parsed_id))) {
            parsed_ptr = &parsed_id;
        }

        if (type == ma_device_type_capture) {
            config.capture.format = ma_format_f32;
            config.capture.channels = protocol::kChannels;
            config.capture.pDeviceID = parsed_ptr;
        } else {
            config.playback.format = ma_format_f32;
            config.playback.channels = protocol::kChannels;
            config.playback.pDeviceID = parsed_ptr;
        }

        if (ma_device_init(&context, &config, &device) != MA_SUCCESS) {
            return false;
        }

        if (ma_device_start(&device) != MA_SUCCESS) {
            ma_device_uninit(&device);
            return false;
        }

        initialized = true;
        return true;
    }

    DeviceStopState begin_stop_devices() {
        std::scoped_lock lock(mutex);
        DeviceStopState state {
            .capture_initialized = capture_initialized,
            .playback_initialized = playback_initialized,
        };
        capture_initialized = false;
        playback_initialized = false;
        running = false;
        return state;
    }

    void stop_devices() {
        const auto state = begin_stop_devices();
        if (state.capture_initialized) {
            ma_device_uninit(&capture_device);
        }
        if (state.playback_initialized) {
            ma_device_uninit(&playback_device);
        }

        {
            std::scoped_lock lock(mutex);
            capture_accumulator.clear();
            current_input_level = 0.0f;
            last_reported_input_level = -1.0f;
            for (auto& [_, buffer] : buffers) {
                buffer.reset();
            }
        }
        {
            std::scoped_lock mic_lock(mic_monitor_mutex);
            mic_monitor_buffer.clear();
        }

        report_input_level(0.0f);
    }

    bool restart_devices() {
        stop_devices();

        std::string input_device_id;
        std::string output_device_id;
        {
            std::scoped_lock lock(mutex);
            if (!ensure_context() || !ensure_encoder()) {
                return false;
            }
            input_device_id = selected_input_device_id;
            output_device_id = selected_output_device_id;
        }

        if (!configure_device(ma_device_type_capture, input_device_id, capture_device, capture_initialized)) {
            report_error("Failed to start the selected input device.");
            stop_devices();
            return false;
        }

        if (!configure_device(ma_device_type_playback, output_device_id, playback_device, playback_initialized)) {
            report_error("Failed to start the selected output device.");
            stop_devices();
            return false;
        }

        {
            std::scoped_lock lock(mutex);
            running = true;
        }
        return true;
    }

    void handle_capture(const float* input, ma_uint32 frame_count) {
        if (input == nullptr) {
            return;
        }

        float sum = 0.0f;
        for (ma_uint32 index = 0; index < frame_count; ++index) {
            sum += input[index] * input[index];
        }
        const auto level = frame_count == 0
            ? 0.0f
            : std::clamp(std::sqrt(sum / static_cast<float>(frame_count)) * 2.4f, 0.0f, 1.0f);
        report_input_level(level);

        {
            std::scoped_lock mic_lock(mic_monitor_mutex);
            if (mic_test_enabled) {
                mic_monitor_buffer.insert(mic_monitor_buffer.end(), input, input + frame_count);
                const auto max_monitor_samples = static_cast<std::size_t>(protocol::kSamplesPerFrame * 12);
                while (mic_monitor_buffer.size() > max_monitor_samples) {
                    mic_monitor_buffer.pop_front();
                }
            }
        }

        std::function<void(std::vector<std::uint8_t>)> encoded_callback;
        std::vector<std::vector<std::uint8_t>> encoded_frames;
        {
            std::scoped_lock lock(mutex);
            if (!capture_enabled || encoder == nullptr) {
                return;
            }

            capture_accumulator.insert(capture_accumulator.end(), input, input + frame_count);
            encoded_callback = callbacks.encoded_frame;
            while (capture_accumulator.size() >= protocol::kSamplesPerFrame) {
                std::array<std::uint8_t, protocol::kMaxOpusPacketBytes> encoded {};
                const int bytes = opus_encode_float(
                    encoder,
                    capture_accumulator.data(),
                    static_cast<int>(protocol::kSamplesPerFrame),
                    encoded.data(),
                    static_cast<opus_int32>(encoded.size()));

                if (bytes > 0 && encoded_callback) {
                    encoded_frames.emplace_back(encoded.begin(), encoded.begin() + bytes);
                }

                capture_accumulator.erase(
                    capture_accumulator.begin(),
                    capture_accumulator.begin() + static_cast<std::ptrdiff_t>(protocol::kSamplesPerFrame));
            }
        }

        if (encoded_callback) {
            for (auto& frame : encoded_frames) {
                encoded_callback(std::move(frame));
            }
        }
    }

    void handle_playback(float* output, ma_uint32 frame_count) {
        if (output == nullptr) {
            return;
        }

        std::fill(output, output + frame_count, 0.0f);
        {
            std::scoped_lock lock(mutex);
            if (!playback_enabled) {
                return;
            }

            std::vector<float> mix_buffer(frame_count, 0.0f);
            for (auto& [session_id, buffer] : buffers) {
                std::fill(mix_buffer.begin(), mix_buffer.end(), 0.0f);
                const auto copied = buffer.pop_into(mix_buffer.data(), frame_count);
                const auto volume = remote_volumes.contains(session_id) ? remote_volumes[session_id] : 1.0f;
                for (ma_uint32 index = 0; index < copied; ++index) {
                    output[index] += mix_buffer[index] * volume;
                }
            }
        }

        {
            std::scoped_lock mic_lock(mic_monitor_mutex);
            if (mic_test_enabled) {
                for (ma_uint32 index = 0; index < frame_count && !mic_monitor_buffer.empty(); ++index) {
                    output[index] += mic_monitor_buffer.front() * 0.8f;
                    mic_monitor_buffer.pop_front();
                }
            }
        }

        for (ma_uint32 index = 0; index < frame_count; ++index) {
            output[index] = std::clamp(output[index], -1.0f, 1.0f);
        }
    }
};

AudioEngine::AudioEngine()
    : impl_(std::make_unique<Impl>()) {}

AudioEngine::~AudioEngine() = default;

void AudioEngine::set_callbacks(Callbacks callbacks) {
    std::scoped_lock lock(impl_->mutex);
    impl_->callbacks = std::move(callbacks);
}

bool AudioEngine::start(const std::string& input_device_id, const std::string& output_device_id) {
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->selected_input_device_id = input_device_id;
        impl_->selected_output_device_id = output_device_id;
    }
    return impl_->restart_devices();
}

void AudioEngine::stop() {
    impl_->stop_devices();
}

bool AudioEngine::is_running() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->running;
}

std::vector<AudioDeviceInfo> AudioEngine::list_input_devices() const {
    std::scoped_lock lock(impl_->mutex);
    if (!impl_->ensure_context()) {
        return {AudioDeviceInfo {"", "System Default", true}};
    }
    return enumerate_devices(impl_->context, ma_device_type_capture);
}

std::vector<AudioDeviceInfo> AudioEngine::list_output_devices() const {
    std::scoped_lock lock(impl_->mutex);
    if (!impl_->ensure_context()) {
        return {AudioDeviceInfo {"", "System Default", true}};
    }
    return enumerate_devices(impl_->context, ma_device_type_playback);
}

bool AudioEngine::set_input_device(const std::string& device_id) {
    bool should_restart = false;
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->selected_input_device_id = device_id;
        should_restart = impl_->running;
    }
    return !should_restart || impl_->restart_devices();
}

bool AudioEngine::set_output_device(const std::string& device_id) {
    bool should_restart = false;
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->selected_output_device_id = device_id;
        should_restart = impl_->running;
    }
    return !should_restart || impl_->restart_devices();
}

std::string AudioEngine::input_device_id() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->selected_input_device_id;
}

std::string AudioEngine::output_device_id() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->selected_output_device_id;
}

void AudioEngine::set_capture_enabled(bool enabled) {
    std::scoped_lock lock(impl_->mutex);
    impl_->capture_enabled = enabled;
}

void AudioEngine::set_playback_enabled(bool enabled) {
    std::scoped_lock lock(impl_->mutex);
    impl_->playback_enabled = enabled;
}

void AudioEngine::set_mic_test_enabled(bool enabled) {
    std::scoped_lock lock(impl_->mutex);
    {
        std::scoped_lock mic_lock(impl_->mic_monitor_mutex);
        impl_->mic_test_enabled = enabled;
        if (!enabled) {
            impl_->mic_monitor_buffer.clear();
        }
    }
}

bool AudioEngine::mic_test_enabled() const {
    std::scoped_lock lock(impl_->mic_monitor_mutex);
    return impl_->mic_test_enabled;
}

float AudioEngine::input_level() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->current_input_level;
}

void AudioEngine::set_remote_volume(protocol::SessionId sender_session_id, float volume) {
    std::scoped_lock lock(impl_->mutex);
    impl_->remote_volumes[sender_session_id] = std::clamp(volume, 0.0f, 2.0f);
}

float AudioEngine::remote_volume(protocol::SessionId sender_session_id) const {
    std::scoped_lock lock(impl_->mutex);
    if (const auto iterator = impl_->remote_volumes.find(sender_session_id); iterator != impl_->remote_volumes.end()) {
        return iterator->second;
    }
    return 1.0f;
}

void AudioEngine::remove_remote_volume(protocol::SessionId sender_session_id) {
    std::scoped_lock lock(impl_->mutex);
    impl_->remote_volumes.erase(sender_session_id);
}

void AudioEngine::enqueue_remote_packet(
    protocol::SessionId sender_session_id,
    std::uint32_t sequence,
    const std::vector<std::uint8_t>& opus_frame) {
    std::scoped_lock lock(impl_->mutex);
    if (!impl_->ensure_encoder()) {
        return;
    }

    OpusDecoder*& decoder = impl_->decoders[sender_session_id];
    if (decoder == nullptr) {
        int error = OPUS_OK;
        decoder = opus_decoder_create(
            static_cast<opus_int32>(protocol::kSampleRate),
            static_cast<int>(protocol::kChannels),
            &error);
        if (error != OPUS_OK || decoder == nullptr) {
            decoder = nullptr;
            impl_->report_error("Failed to create Opus decoder.");
            return;
        }
    }

    std::vector<float> decoded(protocol::kSamplesPerFrame);
    const int samples = opus_decode_float(
        decoder,
        opus_frame.data(),
        static_cast<opus_int32>(opus_frame.size()),
        decoded.data(),
        static_cast<int>(decoded.size()),
        0);

    if (samples <= 0) {
        return;
    }

    decoded.resize(static_cast<std::size_t>(samples));
    impl_->buffers[sender_session_id].push(sequence, std::move(decoded));
}

}  // namespace harborchat::audio
