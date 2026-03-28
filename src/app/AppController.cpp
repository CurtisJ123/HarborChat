#include "app/AppController.h"
#include "app/PushToTalkBinding.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <windows.h>
#include <bcrypt.h>

#include "audio/AudioEngine.h"
#include "client/VoiceClient.h"
#include "config/AppConfig.h"
#include "server/VoiceServer.h"

namespace harborchat::app {
namespace {

constexpr std::string_view kLegacyHostProfileId = "legacy-default";

nlohmann::json make_ok(nlohmann::json payload = nlohmann::json::object()) {
    payload["ok"] = true;
    return payload;
}

nlohmann::json make_error(std::string message) {
    return {
        {"ok", false},
        {"error", std::move(message)},
    };
}

bool is_port_in_use_error(std::string_view message) {
    return message.find("address already in use") != std::string_view::npos
        || message.find("Only one usage of each socket address") != std::string_view::npos;
}

bool is_blank(std::string_view value) {
    return value.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

bool is_valid_theme(std::string_view theme) {
    return theme == "discord" || theme == "light" || theme == "harbor";
}

bool nt_success(NTSTATUS status) {
    return status >= 0;
}

std::string hex_encode(const std::uint8_t* data, std::size_t size) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string encoded;
    encoded.resize(size * 2);
    for (std::size_t index = 0; index < size; ++index) {
        encoded[index * 2] = kDigits[(data[index] >> 4) & 0x0f];
        encoded[index * 2 + 1] = kDigits[data[index] & 0x0f];
    }
    return encoded;
}

std::optional<std::vector<std::uint8_t>> hex_decode(std::string_view value) {
    if (value.size() % 2 != 0) {
        return std::nullopt;
    }

    auto decode_nibble = [](char character) -> int {
        if (character >= '0' && character <= '9') {
            return character - '0';
        }
        if (character >= 'a' && character <= 'f') {
            return character - 'a' + 10;
        }
        if (character >= 'A' && character <= 'F') {
            return character - 'A' + 10;
        }
        return -1;
    };

    std::vector<std::uint8_t> decoded;
    decoded.reserve(value.size() / 2);
    for (std::size_t index = 0; index < value.size(); index += 2) {
        const auto high = decode_nibble(value[index]);
        const auto low = decode_nibble(value[index + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        decoded.push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    return decoded;
}

std::optional<std::string> sha256_hex(std::span<const std::uint8_t> data) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD object_length = 0;
    DWORD hash_length = 0;
    DWORD copied = 0;
    std::vector<std::uint8_t> object_buffer;
    std::vector<std::uint8_t> hash_buffer;

    if (!nt_success(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
        return std::nullopt;
    }

    auto cleanup = [&]() {
        if (hash != nullptr) {
            BCryptDestroyHash(hash);
        }
        if (algorithm != nullptr) {
            BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    };

    if (!nt_success(BCryptGetProperty(
            algorithm,
            BCRYPT_OBJECT_LENGTH,
            reinterpret_cast<PUCHAR>(&object_length),
            sizeof(object_length),
            &copied,
            0))) {
        cleanup();
        return std::nullopt;
    }

    if (!nt_success(BCryptGetProperty(
            algorithm,
            BCRYPT_HASH_LENGTH,
            reinterpret_cast<PUCHAR>(&hash_length),
            sizeof(hash_length),
            &copied,
            0))) {
        cleanup();
        return std::nullopt;
    }

    object_buffer.resize(object_length);
    hash_buffer.resize(hash_length);

    if (!nt_success(BCryptCreateHash(
            algorithm,
            &hash,
            object_buffer.data(),
            static_cast<ULONG>(object_buffer.size()),
            nullptr,
            0,
            0))) {
        cleanup();
        return std::nullopt;
    }

    if (!data.empty()
        && !nt_success(BCryptHashData(
            hash,
            const_cast<PUCHAR>(reinterpret_cast<const UCHAR*>(data.data())),
            static_cast<ULONG>(data.size()),
            0))) {
        cleanup();
        return std::nullopt;
    }

    if (!nt_success(BCryptFinishHash(
            hash,
            hash_buffer.data(),
            static_cast<ULONG>(hash_buffer.size()),
            0))) {
        cleanup();
        return std::nullopt;
    }

    cleanup();
    return hex_encode(hash_buffer.data(), hash_buffer.size());
}

std::optional<std::string> fingerprint_for_secret(std::string_view secret_hex) {
    const auto decoded = hex_decode(secret_hex);
    if (!decoded.has_value() || decoded->empty()) {
        return std::nullopt;
    }
    return sha256_hex(*decoded);
}

bool ensure_client_secret(config::StoredAppConfig& config, const config::ConfigStore& store) {
    const auto existing = hex_decode(config.client_secret);
    if (existing.has_value() && existing->size() >= 32) {
        return true;
    }

    std::array<std::uint8_t, 32> secret_bytes {};
    if (!nt_success(BCryptGenRandom(nullptr, secret_bytes.data(), static_cast<ULONG>(secret_bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
        return false;
    }

    config.client_secret = hex_encode(secret_bytes.data(), secret_bytes.size());
    return store.save(config);
}

std::optional<std::string> current_client_fingerprint(const config::StoredAppConfig& config) {
    if (config.client_secret.empty()) {
        return std::nullopt;
    }
    return fingerprint_for_secret(config.client_secret);
}

struct HostProfileSummary {
    std::string id;
    std::string name;
    std::uint16_t port {41000};
    bool password_protected {};
    bool legacy {};
    std::uint64_t updated_at_ms {};
};

void to_json(nlohmann::json& json, const HostProfileSummary& value) {
    json = {
        {"id", value.id},
        {"name", value.name},
        {"port", value.port},
        {"passwordProtected", value.password_protected},
        {"legacy", value.legacy},
        {"updatedAtMs", value.updated_at_ms},
    };
}

std::filesystem::path host_profiles_directory(const config::ConfigStore& store) {
    return store.base_directory() / "servers";
}

std::filesystem::path host_profile_storage_directory(const config::ConfigStore& store, std::string_view profile_id) {
    if (profile_id.empty() || profile_id == kLegacyHostProfileId) {
        return store.base_directory();
    }
    return host_profiles_directory(store) / std::string {profile_id};
}

std::string server_storage_directory(const config::ConfigStore& store, const std::string& profile_id) {
    return host_profile_storage_directory(store, profile_id).string();
}

std::filesystem::path server_profile_json_path(const std::filesystem::path& storage_directory) {
    return storage_directory / "server.json";
}

std::filesystem::path legacy_server_profile_json_path(const std::filesystem::path& storage_directory) {
    return storage_directory / "server_state.json";
}

std::uint64_t current_time_ms() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::uint64_t file_time_to_unix_ms(const std::filesystem::file_time_type& time) {
    const auto file_now = std::filesystem::file_time_type::clock::now();
    const auto system_now = std::chrono::system_clock::now();
    const auto system_time = system_now + (time - file_now);
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(system_time.time_since_epoch()).count());
}

std::string slugify_profile_name(std::string_view value) {
    std::string slug;
    slug.reserve(value.size());
    bool previous_dash = false;
    for (const unsigned char character : value) {
        if (std::isalnum(character)) {
            slug.push_back(static_cast<char>(std::tolower(character)));
            previous_dash = false;
        } else if (!previous_dash) {
            slug.push_back('-');
            previous_dash = true;
        }
    }

    while (!slug.empty() && slug.front() == '-') {
        slug.erase(slug.begin());
    }
    while (!slug.empty() && slug.back() == '-') {
        slug.pop_back();
    }

    if (slug.empty()) {
        slug = "server";
    }
    return slug;
}

std::string make_new_host_profile_id(const config::ConfigStore& store, std::string_view server_name) {
    const auto base = slugify_profile_name(server_name);
    const auto stamp = std::to_string(current_time_ms());
    for (std::uint32_t attempt = 0; attempt < 1000; ++attempt) {
        auto candidate = base + "-" + stamp;
        if (attempt != 0) {
            candidate += "-" + std::to_string(attempt);
        }
        if (!std::filesystem::exists(host_profile_storage_directory(store, candidate))) {
            return candidate;
        }
    }
    return base + "-" + stamp + "-overflow";
}

std::optional<nlohmann::json> read_server_profile_json(const std::filesystem::path& storage_directory) {
    const auto primary_path = server_profile_json_path(storage_directory);
    const auto legacy_path = legacy_server_profile_json_path(storage_directory);
    for (const auto& path : {primary_path, legacy_path}) {
        if (!std::filesystem::exists(path)) {
            continue;
        }

        try {
            std::ifstream input(path);
            if (!input.is_open()) {
                continue;
            }

            nlohmann::json state;
            input >> state;
            return state;
        } catch (...) {
        }
    }

    return std::nullopt;
}

std::optional<HostProfileSummary> load_host_profile_summary(
    const std::string& profile_id,
    const std::filesystem::path& storage_directory,
    bool legacy) {
    const auto state = read_server_profile_json(storage_directory);
    if (!state.has_value()) {
        return std::nullopt;
    }

    HostProfileSummary summary;
    summary.id = profile_id;
    summary.legacy = legacy;
    summary.name = legacy ? "Saved Server" : storage_directory.filename().string();

    if (state->contains("server")) {
        const auto& server_json = state->at("server");
        if (server_json.contains("name")) {
            summary.name = server_json.at("name").get<std::string>();
        }
        if (server_json.contains("port")) {
            summary.port = server_json.at("port").get<std::uint16_t>();
        }
        if (server_json.contains("password")) {
            summary.password_protected = !server_json.at("password").get<std::string>().empty();
        }
    } else if (state->contains("serverName")) {
        summary.name = state->at("serverName").get<std::string>();
    }

    if (is_blank(summary.name)) {
        summary.name = "HarborChat";
    }

    std::error_code error;
    const auto json_path = std::filesystem::exists(server_profile_json_path(storage_directory), error)
        ? server_profile_json_path(storage_directory)
        : legacy_server_profile_json_path(storage_directory);
    if (!error && std::filesystem::exists(json_path, error)) {
        summary.updated_at_ms = file_time_to_unix_ms(std::filesystem::last_write_time(json_path, error));
    }

    return summary;
}

std::vector<HostProfileSummary> scan_host_profiles(const config::ConfigStore& store) {
    std::vector<HostProfileSummary> profiles;

    if (auto legacy = load_host_profile_summary(
            std::string {kLegacyHostProfileId},
            store.base_directory(),
            true);
        legacy.has_value()) {
        profiles.push_back(std::move(*legacy));
    }

    const auto directory = host_profiles_directory(store);
    std::error_code error;
    if (std::filesystem::exists(directory, error)) {
        for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
            if (error || !entry.is_directory()) {
                continue;
            }

            const auto profile_id = entry.path().filename().string();
            if (profile_id.empty()) {
                continue;
            }

            if (auto summary = load_host_profile_summary(profile_id, entry.path(), false); summary.has_value()) {
                profiles.push_back(std::move(*summary));
            }
        }
    }

    std::sort(
        profiles.begin(),
        profiles.end(),
        [](const HostProfileSummary& left, const HostProfileSummary& right) {
            if (left.updated_at_ms != right.updated_at_ms) {
                return left.updated_at_ms > right.updated_at_ms;
            }
            return left.name < right.name;
        });

    return profiles;
}

bool host_profile_exists(const config::ConfigStore& store, const std::string& profile_id) {
    if (profile_id.empty()) {
        return false;
    }
    return read_server_profile_json(host_profile_storage_directory(store, profile_id)).has_value();
}

bool write_server_profile_json(const std::filesystem::path& storage_directory, const nlohmann::json& state) {
    try {
        std::filesystem::create_directories(storage_directory);
        std::ofstream output(server_profile_json_path(storage_directory), std::ios::trunc);
        if (!output.is_open()) {
            return false;
        }
        output << state.dump(2);
        return true;
    } catch (...) {
        return false;
    }
}

std::string profile_name_from_state(const nlohmann::json& state) {
    if (state.contains("server") && state.at("server").contains("name")) {
        return state.at("server").at("name").get<std::string>();
    }
    if (state.contains("serverName")) {
        return state.at("serverName").get<std::string>();
    }
    return "HarborChat";
}

void set_profile_name(nlohmann::json& state, const std::string& name) {
    if (!state.contains("server")) {
        state["server"] = {
            {"name", name},
            {"bindAddress", "0.0.0.0"},
            {"port", 41000},
            {"password", ""},
        };
    } else {
        state["server"]["name"] = name;
    }
    state["serverName"] = name;
}

nlohmann::json serialize_devices(const std::vector<audio::AudioDeviceInfo>& devices) {
    nlohmann::json output = nlohmann::json::array();
    for (const auto& device : devices) {
        output.push_back({
            {"id", device.id},
            {"name", device.name},
            {"isDefault", device.is_default},
        });
    }
    return output;
}

}  // namespace

struct AppController::Impl {
    mutable std::mutex mutex;
    UiCallbacks callbacks;

    config::ConfigStore store;
    config::StoredAppConfig config;

    server::VoiceServer server;
    client::VoiceClient client;
    audio::AudioEngine audio;

    protocol::ServerSnapshot snapshot;
    std::vector<audio::AudioDeviceInfo> input_devices;
    std::vector<audio::AudioDeviceInfo> output_devices;
    std::vector<HostProfileSummary> host_profiles;

    std::string connection_status {"idle"};
    std::string connected_host;
    std::string current_host_profile_id;
    std::uint16_t connected_port {};
    std::string last_error;
    std::unordered_map<protocol::SessionId, float> remote_volumes;
    bool initialized {};
    bool client_connected {};
    bool host_mode {};
    bool server_running {};
    bool audio_running {};
    bool preview_audio_active {};
    bool push_to_talk_pressed {};
    bool mic_test_enabled {};
    float input_level {};

    void publish_state() {
        UiCallbacks current_callbacks;
        nlohmann::json state;
        {
            std::scoped_lock lock(mutex);
            current_callbacks = callbacks;
            state = build_state_locked();
        }

        if (current_callbacks.state_changed) {
            current_callbacks.state_changed(state);
        }
    }

    void set_error(std::string message) {
        {
            std::scoped_lock lock(mutex);
            last_error = std::move(message);
        }
        publish_state();
    }

    void refresh_devices() {
        const auto inputs = audio.list_input_devices();
        const auto outputs = audio.list_output_devices();
        std::scoped_lock lock(mutex);
        input_devices = inputs;
        output_devices = outputs;
    }

    void refresh_host_profiles() {
        const auto profiles = scan_host_profiles(store);
        std::scoped_lock lock(mutex);
        host_profiles = profiles;
    }

    void merge_recent_server(const std::string& label, const std::string& host, std::uint16_t port, bool password_protected) {
        std::scoped_lock lock(mutex);
        config::RecentServer recent {
            .label = label,
            .host = host,
            .port = port,
            .password_protected = password_protected,
        };

        config.recent_servers.erase(
            std::remove_if(
                config.recent_servers.begin(),
                config.recent_servers.end(),
                [&](const config::RecentServer& item) {
                    return item.host == host && item.port == port;
                }),
            config.recent_servers.end());

        config.recent_servers.insert(config.recent_servers.begin(), recent);
        if (config.recent_servers.size() > 8) {
            config.recent_servers.resize(8);
        }
        (void)store.save(config);
    }

    void update_self_audio_flags() {
        protocol::MemberState self_member;
        bool found = false;
        bool can_speak = false;
        {
            std::scoped_lock lock(mutex);
            auto iterator = std::find_if(
                snapshot.members.begin(),
                snapshot.members.end(),
                [&](const protocol::MemberState& member) {
                    return member.session_id == snapshot.self_session_id;
                });
            if (iterator != snapshot.members.end()) {
                self_member = *iterator;
                found = true;
                if (self_member.channel_id != 0) {
                    const auto channel_iterator = std::find_if(
                        snapshot.channels.begin(),
                        snapshot.channels.end(),
                        [&](const protocol::ChannelSummary& channel) {
                            return channel.id == self_member.channel_id && protocol::is_voice_channel_kind(channel.kind);
                        });
                    can_speak = channel_iterator != snapshot.channels.end() && channel_iterator->can_write;
                }
            }
        }

        if (!found) {
            return;
        }

        audio.set_capture_enabled(can_speak && !self_member.muted && !self_member.deafened);
        audio.set_playback_enabled(!self_member.deafened);
    }

    void patch_self_member(bool muted, bool deafened) {
        {
            std::scoped_lock lock(mutex);
            auto iterator = std::find_if(
                snapshot.members.begin(),
                snapshot.members.end(),
                [&](const protocol::MemberState& member) {
                    return member.session_id == snapshot.self_session_id;
                });
            if (iterator != snapshot.members.end()) {
                iterator->muted = muted;
                iterator->deafened = deafened;
            }
        }
        update_self_audio_flags();
        publish_state();
    }

    nlohmann::json build_state_locked() const {
        nlohmann::json self = {
            {"sessionId", snapshot.self_session_id},
            {"nickname", config.nickname},
            {"role", std::string {protocol::kRoleMember}},
            {"voiceChannelId", 0},
            {"muted", false},
            {"deafened", false},
            {"speaking", false},
            {"isAdmin", false},
        };

        const auto iterator = std::find_if(
            snapshot.members.begin(),
            snapshot.members.end(),
            [&](const protocol::MemberState& member) {
                return member.session_id == snapshot.self_session_id;
            });
        if (iterator != snapshot.members.end()) {
            self = {
                {"sessionId", iterator->session_id},
                {"nickname", iterator->nickname},
                {"role", iterator->role},
                {"voiceChannelId", iterator->channel_id},
                {"muted", iterator->muted},
                {"deafened", iterator->deafened},
                {"speaking", iterator->speaking},
                {"isAdmin", iterator->is_admin},
            };
        }

        nlohmann::json remote_volumes = nlohmann::json::object();
        for (const auto& member : snapshot.members) {
            const auto iterator = this->remote_volumes.find(member.session_id);
            remote_volumes[std::to_string(member.session_id)] = iterator != this->remote_volumes.end() ? iterator->second : 1.0f;
        }

        return {
            {"connection",
             {
                 {"status", connection_status},
                 {"hostMode", host_mode},
                 {"hostProfileId", current_host_profile_id},
                 {"host", connected_host},
                 {"port", connected_port},
                 {"connected", client_connected},
                 {"serverRunning", server_running},
             }},
            {"snapshot", snapshot},
            {"self", self},
            {"settings",
             {
                 {"nickname", config.nickname},
                 {"theme", config.theme},
                 {"pushToTalkEnabled", config.push_to_talk_enabled},
                 {"pushToTalkKey", config.push_to_talk_key},
                 {"setupComplete", config.setup_complete},
                 {"recentServers", config.recent_servers},
                 {"hostProfiles", host_profiles},
                 {"lastHostPort", config.last_host_port},
                 {"lastHostProfileId", config.last_host_profile_id},
                 {"lastServerName", config.last_server_name},
                 {"lastServerPasswordEnabled", config.last_server_password_enabled},
                 {"inputDeviceId", config.input_device_id},
                 {"outputDeviceId", config.output_device_id},
             }},
            {"audio",
             {
                 {"inputDevices", serialize_devices(input_devices)},
                 {"outputDevices", serialize_devices(output_devices)},
                 {"selectedInputDeviceId", config.input_device_id},
                 {"selectedOutputDeviceId", config.output_device_id},
                 {"inputLevel", input_level},
                 {"micTestEnabled", mic_test_enabled},
                 {"pushToTalkPressed", push_to_talk_pressed},
                 {"remoteVolumes", remote_volumes},
                 {"running", audio_running},
             }},
            {"lastError", last_error},
        };
    }
};

AppController::AppController()
    : impl_(std::make_unique<Impl>()) {}

AppController::~AppController() {
    shutdown();
}

bool AppController::initialize() {
    {
        std::scoped_lock lock(impl_->mutex);
        if (impl_->initialized) {
            return true;
        }
        impl_->config = impl_->store.load();
    }

    {
        std::scoped_lock lock(impl_->mutex);
        if (!ensure_client_secret(impl_->config, impl_->store)) {
            impl_->last_error = "Failed to create a local client identity.";
            return false;
        }
    }

    impl_->server.set_callbacks({
        .state_changed = [this]() {
            impl_->refresh_host_profiles();
            impl_->publish_state();
        },
        .error = [this](const std::string& message) {
            impl_->set_error(message);
        },
    });

    impl_->client.set_callbacks({
        .snapshot_changed = [this](const protocol::ServerSnapshot& snapshot) {
            {
                std::scoped_lock lock(impl_->mutex);
                impl_->snapshot = snapshot;
                impl_->connection_status = impl_->host_mode ? "hosting" : "connected";
                std::unordered_map<protocol::SessionId, float> next_remote_volumes;
                for (const auto& member : snapshot.members) {
                    const auto iterator = impl_->remote_volumes.find(member.session_id);
                    next_remote_volumes[member.session_id] = iterator != impl_->remote_volumes.end() ? iterator->second : 1.0f;
                }
                impl_->remote_volumes = std::move(next_remote_volumes);
            }
            impl_->update_self_audio_flags();
            impl_->publish_state();
        },
        .error = [this](const std::string& message) {
            impl_->set_error(message);
        },
        .connection_changed = [this](bool connected) {
            {
                std::scoped_lock lock(impl_->mutex);
                impl_->client_connected = connected;
                if (!connected) {
                    impl_->snapshot = {};
                    impl_->remote_volumes.clear();
                    impl_->connection_status = impl_->server_running ? "hosting" : "idle";
                }
            }
            impl_->publish_state();
        },
        .voice_packet = [this](const protocol::VoicePacket& packet) {
            impl_->audio.enqueue_remote_packet(packet.sender_session_id, packet.sequence, packet.opus_payload);
        },
    });

    impl_->audio.set_callbacks({
        .encoded_frame = [this](std::vector<std::uint8_t> opus_frame) {
            protocol::ChannelId channel_id {};
            bool should_send = false;
            {
                std::scoped_lock lock(impl_->mutex);
                const auto iterator = std::find_if(
                    impl_->snapshot.members.begin(),
                    impl_->snapshot.members.end(),
                    [&](const protocol::MemberState& member) {
                        return member.session_id == impl_->snapshot.self_session_id;
                    });
                if (iterator != impl_->snapshot.members.end() && !iterator->muted && !iterator->deafened) {
                    channel_id = iterator->channel_id;
                    const auto channel_iterator = std::find_if(
                        impl_->snapshot.channels.begin(),
                        impl_->snapshot.channels.end(),
                        [&](const protocol::ChannelSummary& channel) {
                            return channel.id == channel_id && protocol::is_voice_channel_kind(channel.kind);
                        });
                    should_send = channel_id != 0
                        && channel_iterator != impl_->snapshot.channels.end()
                        && channel_iterator->can_write
                        && impl_->client_connected
                        && (!impl_->config.push_to_talk_enabled || impl_->push_to_talk_pressed);
                }
            }

            if (should_send) {
                impl_->client.send_voice(opus_frame, channel_id);
            }
        },
        .error = [this](const std::string& message) {
            impl_->set_error(message);
        },
        .input_level_changed = [this](float level) {
            std::scoped_lock lock(impl_->mutex);
            impl_->input_level = level;
        },
    });

    impl_->refresh_devices();
    impl_->refresh_host_profiles();

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->initialized = true;
    }

    impl_->publish_state();
    return true;
}

void AppController::shutdown() {
    {
        std::scoped_lock lock(impl_->mutex);
        if (!impl_->initialized) {
            return;
        }
    }

    disconnect();

    std::scoped_lock lock(impl_->mutex);
    impl_->initialized = false;
}

void AppController::set_ui_callbacks(UiCallbacks callbacks) {
    std::scoped_lock lock(impl_->mutex);
    impl_->callbacks = std::move(callbacks);
}

void AppController::clear_ui_callbacks() {
    std::scoped_lock lock(impl_->mutex);
    impl_->callbacks = {};
}

nlohmann::json AppController::host_server(const nlohmann::json& payload) {
    disconnect();

    const auto nickname = payload.value("nickname", impl_->config.nickname.empty() ? std::string {"Guest"} : impl_->config.nickname);
    auto server_name = payload.value("serverName", impl_->config.last_server_name);
    if (is_blank(server_name)) {
        server_name = impl_->config.last_server_name.empty() ? std::string {"HarborChat"} : impl_->config.last_server_name;
    }
    const auto password = payload.value("password", std::string {});
    const auto requested_port = payload.value("port", impl_->config.last_host_port);
    const auto input_device_id = payload.value("inputDeviceId", impl_->config.input_device_id);
    const auto output_device_id = payload.value("outputDeviceId", impl_->config.output_device_id);
    const auto create_new = payload.value("createNew", true);
    const auto requested_profile_id = payload.value("profileId", std::string {});
    const auto client_id = current_client_fingerprint(impl_->config);
    if (!client_id.has_value()) {
        impl_->set_error("Failed to load the local client identity.");
        return make_error("Failed to load the local client identity.");
    }

    std::string host_profile_id;
    if (create_new) {
        host_profile_id = make_new_host_profile_id(impl_->store, server_name);
    } else {
        host_profile_id = requested_profile_id;
        if (host_profile_id.empty()) {
            return make_error("Choose a saved server or create a new one.");
        }
        if (!host_profile_exists(impl_->store, host_profile_id)) {
            impl_->refresh_host_profiles();
            impl_->publish_state();
            return make_error("That saved server could not be found.");
        }
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.nickname = nickname;
        impl_->config.last_host_port = requested_port;
        impl_->config.last_host_profile_id = host_profile_id;
        impl_->config.input_device_id = input_device_id;
        impl_->config.output_device_id = output_device_id;
        impl_->last_error.clear();
        (void)impl_->store.save(impl_->config);
    }

    const protocol::ServerConfig server_config {
        .server_name = server_name,
        .bind_address = "0.0.0.0",
        .port = requested_port,
        .password = password,
        .storage_directory = server_storage_directory(impl_->store, host_profile_id),
    };

    if (!impl_->server.start(server_config)) {
        std::string error_message;
        {
            std::scoped_lock lock(impl_->mutex);
            error_message = impl_->last_error;
        }

        if (error_message.empty()) {
            error_message = "Failed to start the local server.";
        } else if (is_port_in_use_error(error_message)) {
            error_message = "Port " + std::to_string(requested_port) + " is already in use. Close the other HarborChat host or choose a different port.";
        }

        impl_->set_error(error_message);
        return make_error(std::move(error_message));
    }

    if (!impl_->audio.start(input_device_id, output_device_id)) {
        impl_->server.stop();
        impl_->set_error("Failed to start audio devices.");
        return make_error("Failed to start audio devices.");
    }
    impl_->audio.set_mic_test_enabled(impl_->mic_test_enabled);

    const auto effective_server_config = impl_->server.config();
    const auto bound_port = effective_server_config.port;
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->host_mode = true;
        impl_->server_running = true;
        impl_->audio_running = true;
        impl_->preview_audio_active = false;
        impl_->connection_status = "hosting";
        impl_->current_host_profile_id = host_profile_id;
        impl_->connected_host = "127.0.0.1";
        impl_->connected_port = bound_port;
        impl_->config.last_host_port = bound_port;
        impl_->config.last_host_profile_id = host_profile_id;
        impl_->config.last_server_name = effective_server_config.server_name;
        impl_->config.last_server_password_enabled = !effective_server_config.password.empty();
        (void)impl_->store.save(impl_->config);
    }

    impl_->refresh_host_profiles();
    impl_->merge_recent_server(
        effective_server_config.server_name,
        "127.0.0.1",
        bound_port,
        !effective_server_config.password.empty());

    impl_->client.connect(protocol::ClientConfig {
        .host = "127.0.0.1",
        .port = bound_port,
        .nickname = nickname,
        .client_id = *client_id,
        .password = effective_server_config.password,
    });

    impl_->publish_state();
    return make_ok({{"port", bound_port}});
}

nlohmann::json AppController::join_server(const nlohmann::json& payload) {
    disconnect();

    const auto nickname = payload.value("nickname", impl_->config.nickname.empty() ? std::string {"Guest"} : impl_->config.nickname);
    const auto host = payload.value("host", std::string {"127.0.0.1"});
    const auto port = payload.value("port", std::uint16_t {41000});
    const auto password = payload.value("password", std::string {});
    const auto input_device_id = payload.value("inputDeviceId", impl_->config.input_device_id);
    const auto output_device_id = payload.value("outputDeviceId", impl_->config.output_device_id);
    const auto client_id = current_client_fingerprint(impl_->config);
    if (!client_id.has_value()) {
        impl_->set_error("Failed to load the local client identity.");
        return make_error("Failed to load the local client identity.");
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.nickname = nickname;
        impl_->config.input_device_id = input_device_id;
        impl_->config.output_device_id = output_device_id;
        impl_->last_error.clear();
        (void)impl_->store.save(impl_->config);
        impl_->client_connected = false;
        impl_->host_mode = false;
        impl_->server_running = false;
        impl_->audio_running = false;
        impl_->preview_audio_active = false;
        impl_->connection_status = "connecting";
        impl_->current_host_profile_id.clear();
        impl_->connected_host = host;
        impl_->connected_port = port;
    }

    if (!impl_->audio.start(input_device_id, output_device_id)) {
        impl_->set_error("Failed to start audio devices.");
        return make_error("Failed to start audio devices.");
    }
    impl_->audio.set_mic_test_enabled(impl_->mic_test_enabled);
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->audio_running = true;
    }

    impl_->merge_recent_server(host, host, port, !password.empty());

    impl_->client.connect(protocol::ClientConfig {
        .host = host,
        .port = port,
        .nickname = nickname,
        .client_id = *client_id,
        .password = password,
    });

    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::disconnect() {
    impl_->client.disconnect();
    impl_->audio.stop();
    if (impl_->server.is_running()) {
        impl_->server.stop();
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->snapshot = {};
        impl_->remote_volumes.clear();
        impl_->client_connected = false;
        impl_->host_mode = false;
        impl_->server_running = false;
        impl_->audio_running = false;
        impl_->preview_audio_active = false;
        impl_->current_host_profile_id.clear();
        impl_->connection_status = "idle";
        impl_->connected_host.clear();
        impl_->connected_port = 0;
        impl_->push_to_talk_pressed = false;
        impl_->input_level = 0.0f;
    }

    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::create_voice_channel(const nlohmann::json& payload) {
    const auto name = payload.value("name", std::string {});
    if (name.empty()) {
        return make_error("Channel name cannot be empty.");
    }
    impl_->client.create_voice_channel(name);
    return make_ok();
}

nlohmann::json AppController::create_text_channel(const nlohmann::json& payload) {
    const auto name = payload.value("name", std::string {});
    if (name.empty()) {
        return make_error("Channel name cannot be empty.");
    }
    impl_->client.create_text_channel(name);
    return make_ok();
}

nlohmann::json AppController::rename_channel(const nlohmann::json& payload) {
    const auto channel_id = payload.value("channelId", protocol::ChannelId {});
    const auto name = payload.value("name", std::string {});
    if (channel_id == 0 || is_blank(name)) {
        return make_error("A valid channel and name are required.");
    }

    impl_->client.rename_channel(channel_id, name);
    return make_ok();
}

nlohmann::json AppController::set_channel_permissions(const nlohmann::json& payload) {
    const auto channel_id = payload.value("channelId", protocol::ChannelId {});
    if (channel_id == 0 || !payload.contains("permissions")) {
        return make_error("A valid channel and permission list are required.");
    }

    std::vector<protocol::ChannelRolePermission> permissions;
    try {
        permissions = payload.at("permissions").get<std::vector<protocol::ChannelRolePermission>>();
    } catch (...) {
        return make_error("Invalid channel permissions.");
    }

    if (permissions.empty()) {
        return make_error("At least one permission row is required.");
    }

    impl_->client.set_channel_permissions(channel_id, permissions);
    return make_ok();
}

nlohmann::json AppController::join_voice_channel(const nlohmann::json& payload) {
    const auto channel_id = payload.value("channelId", protocol::ChannelId {});
    if (channel_id == 0) {
        return make_error("A valid channel ID is required.");
    }
    impl_->client.join_channel(channel_id);
    return make_ok();
}

nlohmann::json AppController::set_nickname(const nlohmann::json& payload) {
    const auto nickname = payload.value("nickname", std::string {});
    if (nickname.empty()) {
        return make_error("Nickname cannot be empty.");
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.nickname = nickname;
        auto iterator = std::find_if(
            impl_->snapshot.members.begin(),
            impl_->snapshot.members.end(),
            [&](const protocol::MemberState& member) {
                return member.session_id == impl_->snapshot.self_session_id;
            });
        if (iterator != impl_->snapshot.members.end()) {
            iterator->nickname = nickname;
        }
        (void)impl_->store.save(impl_->config);
    }

    impl_->client.set_nickname(nickname);
    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::save_settings(const nlohmann::json& payload) {
    const auto nickname = payload.value("nickname", impl_->config.nickname);
    const auto input_device_id = payload.value("inputDeviceId", impl_->config.input_device_id);
    const auto output_device_id = payload.value("outputDeviceId", impl_->config.output_device_id);
    const auto theme = payload.value("theme", impl_->config.theme);
    const auto push_to_talk_enabled = payload.value("pushToTalkEnabled", impl_->config.push_to_talk_enabled);
    const auto push_to_talk_key = payload.value("pushToTalkKey", impl_->config.push_to_talk_key);
    const auto setup_complete = payload.value("setupComplete", impl_->config.setup_complete);
    const auto canonical_push_to_talk_key_value = canonical_push_to_talk_key(push_to_talk_key);

    if (nickname.empty()) {
        return make_error("Username cannot be empty.");
    }
    if (!is_valid_theme(theme)) {
        return make_error("Invalid theme.");
    }
    if (canonical_push_to_talk_key_value.empty()) {
        return make_error("Invalid push-to-talk key.");
    }

    if (!impl_->audio.set_input_device(input_device_id)) {
        return make_error("Failed to switch input device.");
    }
    if (!impl_->audio.set_output_device(output_device_id)) {
        return make_error("Failed to switch output device.");
    }

    bool connected = false;
    {
        std::scoped_lock lock(impl_->mutex);
        connected = impl_->client_connected;
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.nickname = nickname;
        impl_->config.input_device_id = input_device_id;
        impl_->config.output_device_id = output_device_id;
        impl_->config.theme = theme;
        impl_->config.push_to_talk_enabled = push_to_talk_enabled;
        impl_->config.push_to_talk_key = canonical_push_to_talk_key_value;
        if (!push_to_talk_enabled) {
            impl_->push_to_talk_pressed = false;
        }
        impl_->config.setup_complete = setup_complete;
        impl_->last_error.clear();

        auto iterator = std::find_if(
            impl_->snapshot.members.begin(),
            impl_->snapshot.members.end(),
            [&](const protocol::MemberState& member) {
                return member.session_id == impl_->snapshot.self_session_id;
            });
        if (iterator != impl_->snapshot.members.end()) {
            iterator->nickname = nickname;
        }

        (void)impl_->store.save(impl_->config);
    }

    if (connected) {
        impl_->client.set_nickname(nickname);
    }

    impl_->refresh_devices();
    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::send_text_message(const nlohmann::json& payload) {
    const auto channel_id = payload.value("channelId", protocol::ChannelId {});
    const auto content = payload.value("content", std::string {});
    if (channel_id == 0 || content.empty()) {
        return make_error("A target text channel and a message are required.");
    }

    impl_->client.send_text_message(channel_id, content);
    return make_ok();
}

nlohmann::json AppController::set_mute(const nlohmann::json& payload) {
    const auto muted = payload.value("muted", false);

    bool deafened = false;
    {
        std::scoped_lock lock(impl_->mutex);
        const auto iterator = std::find_if(
            impl_->snapshot.members.begin(),
            impl_->snapshot.members.end(),
            [&](const protocol::MemberState& member) {
                return member.session_id == impl_->snapshot.self_session_id;
            });
        if (iterator != impl_->snapshot.members.end()) {
            deafened = iterator->deafened;
        }
    }

    impl_->client.set_mute(muted, deafened);
    impl_->patch_self_member(muted, deafened);
    return make_ok();
}

nlohmann::json AppController::set_deafen(const nlohmann::json& payload) {
    const auto deafened = payload.value("deafened", false);

    bool muted = deafened;
    {
        std::scoped_lock lock(impl_->mutex);
        const auto iterator = std::find_if(
            impl_->snapshot.members.begin(),
            impl_->snapshot.members.end(),
            [&](const protocol::MemberState& member) {
                return member.session_id == impl_->snapshot.self_session_id;
            });
        if (iterator != impl_->snapshot.members.end()) {
            muted = deafened ? true : iterator->muted;
        }
    }

    impl_->client.set_mute(muted, deafened);
    impl_->patch_self_member(muted, deafened);
    return make_ok();
}

nlohmann::json AppController::set_push_to_talk_pressed(const nlohmann::json& payload) {
    const auto pressed = payload.value("pressed", false);
    bool changed = false;
    {
        std::scoped_lock lock(impl_->mutex);
        const auto next_pressed = impl_->config.push_to_talk_enabled ? pressed : false;
        changed = impl_->push_to_talk_pressed != next_pressed;
        impl_->push_to_talk_pressed = next_pressed;
    }

    if (changed) {
        impl_->publish_state();
    }
    return make_ok();
}

nlohmann::json AppController::set_mic_test(const nlohmann::json& payload) {
    const auto enabled = payload.value("enabled", false);
    bool should_stop_preview = false;

    if (enabled) {
        std::string input_device_id;
        std::string output_device_id;
        bool should_start_preview = false;
        {
            std::scoped_lock lock(impl_->mutex);
            should_start_preview = !impl_->client_connected && !impl_->server_running && !impl_->audio_running;
            input_device_id = impl_->config.input_device_id;
            output_device_id = impl_->config.output_device_id;
        }

        if (should_start_preview) {
            if (!impl_->audio.start(input_device_id, output_device_id)) {
                impl_->set_error("Failed to start audio devices for mic test.");
                return make_error("Failed to start audio devices for mic test.");
            }

            std::scoped_lock lock(impl_->mutex);
            impl_->audio_running = true;
            impl_->preview_audio_active = true;
        }
    }

    impl_->audio.set_mic_test_enabled(enabled);
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->mic_test_enabled = enabled;
        if (!enabled && impl_->preview_audio_active && !impl_->client_connected && !impl_->server_running) {
            impl_->preview_audio_active = false;
            impl_->audio_running = false;
            impl_->input_level = 0.0f;
            should_stop_preview = true;
        }
    }

    if (should_stop_preview) {
        impl_->audio.stop();
    }

    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::set_user_volume(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    const auto volume = payload.value("volume", 1.0f);
    if (session_id == 0) {
        return make_error("A valid member is required.");
    }

    impl_->audio.set_remote_volume(session_id, volume);
    {
        std::scoped_lock lock(impl_->mutex);
        impl_->remote_volumes[session_id] = std::clamp(volume, 0.0f, 2.0f);
    }
    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::set_server_settings(const nlohmann::json& payload) {
    const auto server_name = payload.value("serverName", std::string {});
    const auto password = payload.value("password", std::string {});
    if (server_name.empty()) {
        return make_error("Server name cannot be empty.");
    }

    impl_->client.set_server_settings(server_name, password);

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.last_server_name = server_name;
        impl_->config.last_server_password_enabled = !password.empty();
        (void)impl_->store.save(impl_->config);
    }

    if (impl_->server_running) {
        impl_->merge_recent_server(server_name, "127.0.0.1", impl_->connected_port, !password.empty());
    }

    return make_ok();
}

nlohmann::json AppController::manage_host_profile(const nlohmann::json& payload) {
    const auto action = payload.value("action", std::string {});
    const auto profile_id = payload.value("profileId", std::string {});
    if (profile_id.empty()) {
        return make_error("Choose a saved server profile.");
    }

    const auto storage_directory = host_profile_storage_directory(impl_->store, profile_id);
    auto state = read_server_profile_json(storage_directory);
    if (!state.has_value()) {
        impl_->refresh_host_profiles();
        impl_->publish_state();
        return make_error("That saved server profile could not be found.");
    }

    if (action == "rename") {
        const auto name = payload.value("name", std::string {});
        if (is_blank(name)) {
            return make_error("Profile name cannot be empty.");
        }

        set_profile_name(*state, name);
        if (!write_server_profile_json(storage_directory, *state)) {
            return make_error("Failed to rename the saved server.");
        }

        {
            std::scoped_lock lock(impl_->mutex);
            if (impl_->config.last_host_profile_id == profile_id) {
                impl_->config.last_server_name = name;
                (void)impl_->store.save(impl_->config);
            }
        }

        impl_->refresh_host_profiles();
        impl_->publish_state();
        return make_ok();
    }

    if (action == "duplicate") {
        const auto next_name = payload.value("name", profile_name_from_state(*state) + " Copy");
        const auto next_profile_id = make_new_host_profile_id(impl_->store, next_name);
        set_profile_name(*state, next_name);
        if (!write_server_profile_json(host_profile_storage_directory(impl_->store, next_profile_id), *state)) {
            return make_error("Failed to duplicate the saved server.");
        }

        {
            std::scoped_lock lock(impl_->mutex);
            impl_->config.last_host_profile_id = next_profile_id;
            impl_->config.last_server_name = next_name;
            impl_->config.last_server_password_enabled = state->contains("server")
                && state->at("server").value("password", std::string {}).size() > 0;
            (void)impl_->store.save(impl_->config);
        }

        impl_->refresh_host_profiles();
        impl_->publish_state();
        return make_ok({{"profileId", next_profile_id}});
    }

    if (action == "delete") {
        try {
            if (profile_id == kLegacyHostProfileId) {
                std::filesystem::remove(server_profile_json_path(storage_directory));
                std::filesystem::remove(legacy_server_profile_json_path(storage_directory));
            } else {
                std::filesystem::remove_all(storage_directory);
            }
        } catch (...) {
            return make_error("Failed to delete the saved server.");
        }

        {
            std::scoped_lock lock(impl_->mutex);
            if (impl_->config.last_host_profile_id == profile_id) {
                impl_->config.last_host_profile_id.clear();
                impl_->config.last_server_name = "HarborChat";
                impl_->config.last_server_password_enabled = false;
                (void)impl_->store.save(impl_->config);
            }
        }

        impl_->refresh_host_profiles();
        impl_->publish_state();
        return make_ok();
    }

    return make_error("Unknown host profile action.");
}

nlohmann::json AppController::admin_set_member_state(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    const auto muted = payload.value("muted", false);
    const auto deafened = payload.value("deafened", false);
    if (session_id == 0) {
        return make_error("A valid member is required.");
    }

    impl_->client.admin_set_member_state(session_id, muted, deafened);
    return make_ok();
}

nlohmann::json AppController::admin_move_member(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    const auto channel_id = payload.value("channelId", protocol::ChannelId {});
    if (session_id == 0 || channel_id == 0) {
        return make_error("A member and voice channel are required.");
    }

    impl_->client.admin_move_member(session_id, channel_id);
    return make_ok();
}

nlohmann::json AppController::admin_set_member_role(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    const auto role = payload.value("role", std::string {});
    if (session_id == 0 || !protocol::is_valid_role(role) || role == protocol::kRoleHost) {
        return make_error("A valid member role is required.");
    }

    impl_->client.admin_set_member_role(session_id, role);
    return make_ok();
}

nlohmann::json AppController::admin_kick_member(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    if (session_id == 0) {
        return make_error("A valid member is required.");
    }

    impl_->client.admin_kick_member(session_id);
    return make_ok();
}

nlohmann::json AppController::admin_ban_member(const nlohmann::json& payload) {
    const auto session_id = payload.value("sessionId", protocol::SessionId {});
    if (session_id == 0) {
        return make_error("A valid member is required.");
    }

    impl_->client.admin_ban_member(session_id);
    return make_ok();
}

nlohmann::json AppController::admin_unban_nickname(const nlohmann::json& payload) {
    const auto nickname = payload.value("nickname", std::string {});
    if (is_blank(nickname)) {
        return make_error("Choose a banned nickname.");
    }

    impl_->client.admin_unban_nickname(nickname);
    return make_ok();
}

nlohmann::json AppController::list_audio_devices() {
    impl_->refresh_devices();
    impl_->publish_state();
    return {
        {"ok", true},
        {"inputDevices", serialize_devices(impl_->input_devices)},
        {"outputDevices", serialize_devices(impl_->output_devices)},
    };
}

nlohmann::json AppController::set_input_device(const nlohmann::json& payload) {
    const auto device_id = payload.value("deviceId", std::string {});
    if (!impl_->audio.set_input_device(device_id)) {
        return make_error("Failed to switch input device.");
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.input_device_id = device_id;
        (void)impl_->store.save(impl_->config);
    }

    impl_->refresh_devices();
    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::set_output_device(const nlohmann::json& payload) {
    const auto device_id = payload.value("deviceId", std::string {});
    if (!impl_->audio.set_output_device(device_id)) {
        return make_error("Failed to switch output device.");
    }

    {
        std::scoped_lock lock(impl_->mutex);
        impl_->config.output_device_id = device_id;
        (void)impl_->store.save(impl_->config);
    }

    impl_->refresh_devices();
    impl_->publish_state();
    return make_ok();
}

nlohmann::json AppController::get_live_audio_state() const {
    std::scoped_lock lock(impl_->mutex);
    return {
        {"ok", true},
        {"inputLevel", impl_->input_level},
        {"micTestEnabled", impl_->mic_test_enabled},
        {"pushToTalkPressed", impl_->push_to_talk_pressed},
        {"running", impl_->audio_running},
    };
}

nlohmann::json AppController::get_app_state() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->build_state_locked();
}

}  // namespace harborchat::app
