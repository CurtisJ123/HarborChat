#include "server/VoiceServer.h"

#include <asio.hpp>

#include <array>
#include <cctype>
#include <chrono>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "transport/MessageFraming.h"

namespace harborchat::server {
using asio::ip::tcp;
using asio::ip::udp;

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kHeartbeatTimeout = std::chrono::seconds(15);
constexpr auto kSpeakingTimeout = std::chrono::milliseconds(750);
constexpr protocol::ChannelId kLobbyVoiceChannelId = 1;
constexpr protocol::ChannelId kGeneralTextChannelId = 2;

struct ChannelPermissionData {
    bool can_read {true};
    bool can_write {true};
};

using ChannelPermissionMap = std::unordered_map<std::string, ChannelPermissionData>;

struct ChannelData {
    protocol::ChannelId id {};
    std::string name;
    std::string kind {std::string {protocol::kChannelKindVoice}};
    std::vector<protocol::TextMessage> messages;
    ChannelPermissionMap permissions;
};

struct Session {
    explicit Session(asio::io_context& io_context)
        : socket(io_context) {}

    tcp::socket socket;
    asio::streambuf read_buffer;
    std::deque<std::string> write_queue;

    protocol::SessionId session_id {};
    std::string nickname;
    std::string client_id;
    std::string role {std::string {protocol::kRoleMember}};
    protocol::ChannelId channel_id {kLobbyVoiceChannelId};
    bool muted {};
    bool deafened {};
    bool speaking {};
    bool is_admin {};
    bool authenticated {};
    bool voice_endpoint_known {};
    udp::endpoint voice_endpoint;
    Clock::time_point last_heartbeat {Clock::now()};
    Clock::time_point last_voice_activity {Clock::time_point::min()};
};

asio::ip::address parse_address(const std::string& value) {
    std::error_code error;
    const auto address = asio::ip::make_address(value, error);
    if (error) {
        return asio::ip::make_address("0.0.0.0");
    }
    return address;
}

bool is_blank(std::string_view value) {
    return value.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

std::string normalize_nickname(std::string_view value) {
    std::string normalized;
    normalized.reserve(value.size());
    for (const unsigned char character : value) {
        normalized.push_back(static_cast<char>(std::tolower(character)));
    }
    return normalized;
}

std::vector<std::string> known_roles() {
    return {
        std::string {protocol::kRoleHost},
        std::string {protocol::kRoleModerator},
        std::string {protocol::kRoleMember},
        std::string {protocol::kRoleGuest},
    };
}

ChannelPermissionData default_channel_permission(std::string_view kind, std::string_view role) {
    if (role == protocol::kRoleHost) {
        return {.can_read = true, .can_write = true};
    }

    if (protocol::is_text_channel_kind(std::string {kind}) && role == protocol::kRoleGuest) {
        return {.can_read = true, .can_write = false};
    }

    return {.can_read = true, .can_write = true};
}

ChannelPermissionMap default_channel_permissions(std::string_view kind) {
    ChannelPermissionMap permissions;
    for (const auto& role : known_roles()) {
        permissions.emplace(role, default_channel_permission(kind, role));
    }
    return permissions;
}

ChannelPermissionData effective_channel_permission(
    const ChannelPermissionMap& permissions,
    std::string_view kind,
    std::string_view role) {
    if (role == protocol::kRoleHost) {
        return {.can_read = true, .can_write = true};
    }

    if (const auto iterator = permissions.find(std::string {role}); iterator != permissions.end()) {
        return {
            .can_read = iterator->second.can_read || iterator->second.can_write,
            .can_write = iterator->second.can_write,
        };
    }

    return default_channel_permission(kind, role);
}

ChannelPermissionMap normalize_channel_permissions(
    std::string_view kind,
    const std::vector<protocol::ChannelRolePermission>& requested_permissions) {
    auto permissions = default_channel_permissions(kind);
    for (const auto& permission : requested_permissions) {
        if (!protocol::is_valid_role(permission.role) || permission.role == protocol::kRoleHost) {
            continue;
        }

        permissions[permission.role] = ChannelPermissionData {
            .can_read = permission.can_read || permission.can_write,
            .can_write = permission.can_write,
        };
    }

    permissions[std::string {protocol::kRoleHost}] = {.can_read = true, .can_write = true};
    return permissions;
}

std::vector<protocol::ChannelRolePermission> summarize_channel_permissions(const ChannelData& channel) {
    std::vector<protocol::ChannelRolePermission> permissions;
    permissions.reserve(known_roles().size());
    for (const auto& role : known_roles()) {
        const auto access = effective_channel_permission(channel.permissions, channel.kind, role);
        permissions.push_back(protocol::ChannelRolePermission {
            .role = role,
            .can_read = access.can_read,
            .can_write = access.can_write,
        });
    }
    return permissions;
}

bool role_can_manage_channels(const std::string& role) {
    return role == protocol::kRoleHost || role == protocol::kRoleModerator;
}

bool role_can_manage_members(const std::string& role) {
    return role == protocol::kRoleHost || role == protocol::kRoleModerator;
}

bool role_can_change_server_settings(const std::string& role) {
    return role == protocol::kRoleHost;
}

bool role_can_assign_roles(const std::string& role) {
    return role == protocol::kRoleHost;
}

bool can_manage_target_role(const std::string& actor_role, const std::string& target_role) {
    if (actor_role == protocol::kRoleHost) {
        return target_role != protocol::kRoleHost;
    }
    if (actor_role == protocol::kRoleModerator) {
        return target_role == protocol::kRoleMember || target_role == protocol::kRoleGuest;
    }
    return false;
}

bool is_valid_client_id(std::string_view value) {
    return value.size() == 64
        && std::all_of(
            value.begin(),
            value.end(),
            [](unsigned char character) {
                return std::isxdigit(character) != 0;
            });
}

std::string normalize_client_id(std::string_view value) {
    std::string normalized;
    normalized.reserve(value.size());
    for (const unsigned char character : value) {
        normalized.push_back(static_cast<char>(std::tolower(character)));
    }
    return normalized;
}

std::uint64_t now_ms() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

}  // namespace

struct VoiceServer::Impl {
    mutable std::mutex mutex;
    Callbacks callbacks;

    asio::io_context io_context;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> work_guard;
    std::thread io_thread;

    std::unique_ptr<tcp::acceptor> acceptor;
    std::unique_ptr<udp::socket> udp_socket;
    asio::steady_timer housekeeping_timer {io_context};
    std::array<std::uint8_t, 65536> udp_buffer {};
    udp::endpoint udp_remote_endpoint;

    protocol::ServerConfig config;
    std::unordered_map<protocol::SessionId, std::shared_ptr<Session>> sessions;
    std::map<protocol::ChannelId, ChannelData> channels;
    std::unordered_map<std::string, std::string> stored_roles;
    std::unordered_map<std::string, std::string> banned_clients;
    std::vector<std::string> banned_nicknames;

    protocol::SessionId next_session_id {1};
    protocol::ChannelId next_channel_id {3};
    protocol::MessageId next_message_id {1};
    bool running {};

    ~Impl() {
        stop();
    }

    void notify_state_changed() const {
        if (callbacks.state_changed) {
            callbacks.state_changed();
        }
    }

    void report_error(const std::string& message) const {
        if (callbacks.error) {
            callbacks.error(message);
        }
    }

    bool is_banned_nickname_locked(std::string_view nickname) const {
        const auto normalized = normalize_nickname(nickname);
        return std::any_of(
            banned_nicknames.begin(),
            banned_nicknames.end(),
            [&](const std::string& current) {
                return current == normalized;
            });
    }

    bool is_banned_client_locked(std::string_view client_id) const {
        if (!is_valid_client_id(client_id)) {
            return false;
        }
        return banned_clients.contains(normalize_client_id(client_id));
    }

    bool has_connected_host_locked() const {
        return std::any_of(
            sessions.begin(),
            sessions.end(),
            [](const auto& item) {
                return item.second->authenticated && item.second->role == protocol::kRoleHost;
            });
    }

    std::string stored_role_for_client_locked(std::string_view client_id) const {
        if (!is_valid_client_id(client_id)) {
            return std::string {protocol::kRoleMember};
        }

        const auto iterator = stored_roles.find(normalize_client_id(client_id));
        if (iterator == stored_roles.end() || !protocol::is_valid_role(iterator->second) || iterator->second == protocol::kRoleHost) {
            return std::string {protocol::kRoleMember};
        }
        return iterator->second;
    }

    void persist_role_assignment_locked(std::string_view client_id, std::string_view role) {
        if (!is_valid_client_id(client_id)) {
            return;
        }

        const auto normalized_client_id = normalize_client_id(client_id);

        if (role == protocol::kRoleMember || role == protocol::kRoleHost) {
            stored_roles.erase(normalized_client_id);
        } else {
            stored_roles[normalized_client_id] = std::string {role};
        }
    }

    void remove_role_assignment_locked(std::string_view client_id) {
        if (!is_valid_client_id(client_id)) {
            return;
        }
        stored_roles.erase(normalize_client_id(client_id));
    }

    void add_ban_locked(std::string_view nickname, std::string_view client_id) {
        const auto normalized_nickname = normalize_nickname(nickname);
        if (!normalized_nickname.empty() && !is_banned_nickname_locked(normalized_nickname)) {
            banned_nicknames.push_back(normalized_nickname);
            std::sort(banned_nicknames.begin(), banned_nicknames.end());
            banned_nicknames.erase(std::unique(banned_nicknames.begin(), banned_nicknames.end()), banned_nicknames.end());
        }

        if (is_valid_client_id(client_id)) {
            banned_clients[normalize_client_id(client_id)] = normalized_nickname;
        }
    }

    void remove_ban_locked(std::string_view nickname) {
        const auto normalized_nickname = normalize_nickname(nickname);
        banned_nicknames.erase(
            std::remove(banned_nicknames.begin(), banned_nicknames.end(), normalized_nickname),
            banned_nicknames.end());

        for (auto iterator = banned_clients.begin(); iterator != banned_clients.end();) {
            if (iterator->second == normalized_nickname) {
                iterator = banned_clients.erase(iterator);
            } else {
                ++iterator;
            }
        }
    }

    ChannelPermissionData channel_permission_locked(const ChannelData& channel, std::string_view role) const {
        return effective_channel_permission(channel.permissions, channel.kind, role);
    }

    bool channel_can_read_locked(const ChannelData& channel, std::string_view role) const {
        return channel_permission_locked(channel, role).can_read;
    }

    bool channel_can_write_locked(const ChannelData& channel, std::string_view role) const {
        return channel_permission_locked(channel, role).can_write;
    }

    protocol::ChannelId fallback_voice_channel_id_locked(std::string_view role) const {
        const auto lobby_iterator = channels.find(kLobbyVoiceChannelId);
        if (lobby_iterator != channels.end()
            && protocol::is_voice_channel_kind(lobby_iterator->second.kind)
            && channel_can_read_locked(lobby_iterator->second, role)) {
            return kLobbyVoiceChannelId;
        }

        for (const auto& [channel_id, channel] : channels) {
            if (protocol::is_voice_channel_kind(channel.kind) && channel_can_read_locked(channel, role)) {
                return channel_id;
            }
        }

        return 0;
    }

    std::vector<std::shared_ptr<Session>> normalize_session_channel_access_locked() {
        std::vector<std::shared_ptr<Session>> moved_sessions;
        for (const auto& [_, session] : sessions) {
            if (!session->authenticated) {
                continue;
            }

            const auto iterator = channels.find(session->channel_id);
            if (session->channel_id != 0
                && iterator != channels.end()
                && protocol::is_voice_channel_kind(iterator->second.kind)
                && channel_can_read_locked(iterator->second, session->role)) {
                continue;
            }

            const auto fallback_channel_id = fallback_voice_channel_id_locked(session->role);
            if (session->channel_id != fallback_channel_id) {
                session->channel_id = fallback_channel_id;
                moved_sessions.push_back(session);
            }
        }

        return moved_sessions;
    }

    std::filesystem::path persistence_path() const {
        if (config.storage_directory.empty()) {
            return {};
        }
        return std::filesystem::path(config.storage_directory) / "server.json";
    }

    std::filesystem::path legacy_persistence_path() const {
        if (config.storage_directory.empty()) {
            return {};
        }
        return std::filesystem::path(config.storage_directory) / "server_state.json";
    }

    void initialize_default_channels() {
        channels.clear();
        channels.emplace(
            kLobbyVoiceChannelId,
            ChannelData {
                .id = kLobbyVoiceChannelId,
                .name = "Lobby",
                .kind = std::string {protocol::kChannelKindVoice},
                .permissions = default_channel_permissions(protocol::kChannelKindVoice),
            });
        channels.emplace(
            kGeneralTextChannelId,
            ChannelData {
                .id = kGeneralTextChannelId,
                .name = "general",
                .kind = std::string {protocol::kChannelKindText},
                .permissions = default_channel_permissions(protocol::kChannelKindText),
            });
        next_channel_id = 3;
        next_message_id = 1;
    }

    void save_persistent_state() const {
        const auto path = persistence_path();
        if (path.empty()) {
            return;
        }

        nlohmann::json state;
        {
            std::scoped_lock lock(mutex);
            state["version"] = 2;
            state["server"] = {
                {"name", config.server_name},
                {"bindAddress", config.bind_address},
                {"port", config.port},
                {"password", config.password},
            };
            state["rolesByClientId"] = stored_roles;
            state["bansByClientId"] = banned_clients;
            state["bans"] = banned_nicknames;
            state["channels"] = nlohmann::json::array();
            for (const auto& [channel_id, channel] : channels) {
                state["channels"].push_back({
                    {"id", channel_id},
                    {"name", channel.name},
                    {"kind", channel.kind},
                    {"messages", channel.messages},
                    {"permissions", summarize_channel_permissions(channel)},
                });
            }
        }

        try {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream output(path, std::ios::trunc);
            if (!output.is_open()) {
                return;
            }
            output << state.dump(2);
        } catch (...) {
        }
    }

    bool load_persistent_state() {
        auto path = persistence_path();
        if (path.empty() || !std::filesystem::exists(path)) {
            const auto legacy_path = legacy_persistence_path();
            if (!legacy_path.empty() && std::filesystem::exists(legacy_path)) {
                path = legacy_path;
            }
        }
        if (path.empty() || !std::filesystem::exists(path)) {
            return false;
        }

        try {
            std::ifstream input(path);
            if (!input.is_open()) {
                return false;
            }

            nlohmann::json state;
            input >> state;
            if (state.contains("server")) {
                const auto& server_json = state.at("server");
                if (server_json.contains("name")) {
                    config.server_name = server_json.at("name").get<std::string>();
                }
                if (server_json.contains("bindAddress")) {
                    config.bind_address = server_json.at("bindAddress").get<std::string>();
                }
                if (server_json.contains("port")) {
                    config.port = server_json.at("port").get<std::uint16_t>();
                }
                if (server_json.contains("password")) {
                    config.password = server_json.at("password").get<std::string>();
                }
            } else if (state.contains("serverName")) {
                config.server_name = state.at("serverName").get<std::string>();
            }

            stored_roles.clear();
            if (state.contains("rolesByClientId")) {
                stored_roles = state.at("rolesByClientId").get<std::unordered_map<std::string, std::string>>();
            } else if (state.contains("rolesByAddress")) {
                stored_roles = state.at("rolesByAddress").get<std::unordered_map<std::string, std::string>>();
            } else if (state.contains("roles")) {
                stored_roles = state.at("roles").get<std::unordered_map<std::string, std::string>>();
            }
            if (!stored_roles.empty()) {
                std::unordered_map<std::string, std::string> normalized_roles;
                for (const auto& [client_id, role] : stored_roles) {
                    if (!is_valid_client_id(client_id) || !protocol::is_valid_role(role) || role == protocol::kRoleHost) {
                        continue;
                    }
                    normalized_roles[normalize_client_id(client_id)] = role;
                }
                stored_roles = std::move(normalized_roles);
            }

            banned_clients.clear();
            if (state.contains("bansByClientId")) {
                const auto stored_bans = state.at("bansByClientId").get<std::unordered_map<std::string, std::string>>();
                for (const auto& [client_id, nickname] : stored_bans) {
                    if (!is_valid_client_id(client_id)) {
                        continue;
                    }
                    banned_clients[normalize_client_id(client_id)] = normalize_nickname(nickname);
                }
            }

            banned_nicknames.clear();
            if (state.contains("bans")) {
                banned_nicknames = state.at("bans").get<std::vector<std::string>>();
                for (auto& nickname : banned_nicknames) {
                    nickname = normalize_nickname(nickname);
                }
                std::sort(banned_nicknames.begin(), banned_nicknames.end());
                banned_nicknames.erase(std::unique(banned_nicknames.begin(), banned_nicknames.end()), banned_nicknames.end());
            }
            for (const auto& [_, nickname] : banned_clients) {
                if (!nickname.empty() && !is_banned_nickname_locked(nickname)) {
                    banned_nicknames.push_back(nickname);
                }
            }
            std::sort(banned_nicknames.begin(), banned_nicknames.end());
            banned_nicknames.erase(std::unique(banned_nicknames.begin(), banned_nicknames.end()), banned_nicknames.end());

            channels.clear();
            next_channel_id = 1;
            next_message_id = 1;

            if (state.contains("channels")) {
                for (const auto& channel_json : state.at("channels")) {
                    ChannelData channel;
                    channel.id = channel_json.at("id").get<protocol::ChannelId>();
                    channel.name = channel_json.at("name").get<std::string>();
                    channel.kind = channel_json.at("kind").get<std::string>();
                    channel.permissions = default_channel_permissions(channel.kind);
                    if (channel_json.contains("messages")) {
                        channel.messages = channel_json.at("messages").get<std::vector<protocol::TextMessage>>();
                        for (const auto& message : channel.messages) {
                            next_message_id = std::max(next_message_id, message.id + 1);
                        }
                    }
                    if (channel_json.contains("permissions")) {
                        channel.permissions = normalize_channel_permissions(
                            channel.kind,
                            channel_json.at("permissions").get<std::vector<protocol::ChannelRolePermission>>());
                    }
                    next_channel_id = std::max(next_channel_id, channel.id + 1);
                    channels.emplace(channel.id, std::move(channel));
                }
            }

            if (!channels.contains(kLobbyVoiceChannelId)) {
                channels.emplace(
                    kLobbyVoiceChannelId,
                    ChannelData {
                        .id = kLobbyVoiceChannelId,
                        .name = "Lobby",
                        .kind = std::string {protocol::kChannelKindVoice},
                        .permissions = default_channel_permissions(protocol::kChannelKindVoice),
                    });
                next_channel_id = std::max(next_channel_id, kLobbyVoiceChannelId + 1);
            }
            if (!channels.contains(kGeneralTextChannelId)) {
                channels.emplace(
                    kGeneralTextChannelId,
                    ChannelData {
                        .id = kGeneralTextChannelId,
                        .name = "general",
                        .kind = std::string {protocol::kChannelKindText},
                        .permissions = default_channel_permissions(protocol::kChannelKindText),
                    });
                next_channel_id = std::max(next_channel_id, kGeneralTextChannelId + 1);
            }

            if (channels.empty()) {
                initialize_default_channels();
            }

            return true;
        } catch (...) {
            return false;
        }
    }

    protocol::ServerSnapshot snapshot_for(protocol::SessionId self_session_id) const {
        std::scoped_lock lock(mutex);
        protocol::ServerSnapshot snapshot;
        snapshot.server_name = config.server_name;
        snapshot.password_protected = !config.password.empty();
        snapshot.self_session_id = self_session_id;
        snapshot.banned_nicknames = banned_nicknames;

        const auto self_iterator = sessions.find(self_session_id);
        const auto viewer_role = self_iterator != sessions.end() && self_iterator->second->authenticated
            ? self_iterator->second->role
            : std::string {protocol::kRoleHost};

        for (const auto& [channel_id, channel] : channels) {
            const auto access = channel_permission_locked(channel, viewer_role);
            if (!access.can_read) {
                continue;
            }

            std::size_t member_count = 0;
            if (protocol::is_voice_channel_kind(channel.kind)) {
                for (const auto& [_, session] : sessions) {
                    if (session->authenticated && session->channel_id == channel_id) {
                        ++member_count;
                    }
                }
            }
            snapshot.channels.push_back(protocol::ChannelSummary {
                .id = channel_id,
                .name = channel.name,
                .kind = channel.kind,
                .member_count = member_count,
                .can_read = access.can_read,
                .can_write = access.can_write,
                .permissions = summarize_channel_permissions(channel),
            });

            if (protocol::is_text_channel_kind(channel.kind)) {
                snapshot.messages.insert(snapshot.messages.end(), channel.messages.begin(), channel.messages.end());
            }
        }

        for (const auto& [_, session] : sessions) {
            if (!session->authenticated) {
                continue;
            }

            snapshot.members.push_back(protocol::MemberState {
                .session_id = session->session_id,
                .nickname = session->nickname,
                .role = session->role,
                .channel_id = session->channel_id,
                .muted = session->muted,
                .deafened = session->deafened,
                .speaking = session->speaking,
                .is_admin = session->role == protocol::kRoleHost,
            });
        }

        return snapshot;
    }

    void start(const protocol::ServerConfig& requested_config) {
        if (running) {
            stop();
        }

        config = requested_config;
        sessions.clear();
        stored_roles.clear();
        banned_clients.clear();
        banned_nicknames.clear();
        next_session_id = 1;
        initialize_default_channels();
        (void)load_persistent_state();

        io_context.restart();
        work_guard.emplace(io_context.get_executor());

        const auto address = parse_address(config.bind_address);
        tcp::endpoint tcp_endpoint(address, config.port);
        acceptor = std::make_unique<tcp::acceptor>(io_context);
        acceptor->open(tcp_endpoint.protocol());
        acceptor->set_option(asio::socket_base::reuse_address(true));
        acceptor->bind(tcp_endpoint);
        acceptor->listen();

        config.port = acceptor->local_endpoint().port();

        udp_socket = std::make_unique<udp::socket>(io_context);
        udp_socket->open(address.is_v6() ? udp::v6() : udp::v4());
        udp_socket->bind(udp::endpoint(address, config.port));

        running = true;
        save_persistent_state();
        do_accept();
        start_udp_receive();
        schedule_housekeeping();

        io_thread = std::thread([this]() {
            io_context.run();
        });
    }

    void stop() {
        bool should_stop = false;
        {
            std::scoped_lock lock(mutex);
            if (running) {
                running = false;
                should_stop = true;
            }
        }

        if (!should_stop) {
            return;
        }

        asio::post(io_context, [this]() {
            housekeeping_timer.cancel();

            if (acceptor) {
                std::error_code error;
                acceptor->close(error);
            }

            if (udp_socket) {
                std::error_code error;
                udp_socket->close(error);
            }

            for (auto& [_, session] : sessions) {
                std::error_code error;
                session->socket.close(error);
            }
            sessions.clear();

            if (work_guard.has_value()) {
                work_guard->reset();
                work_guard.reset();
            }
        });

        if (io_thread.joinable()) {
            io_thread.join();
        }

        notify_state_changed();
    }

    void do_accept() {
        if (!acceptor) {
            return;
        }

        auto session = std::make_shared<Session>(io_context);
        acceptor->async_accept(session->socket, [this, session](const std::error_code& error) {
            if (!error) {
                read_next_line(session);
            } else if (running) {
                report_error("TCP accept failed.");
            }

            if (running) {
                do_accept();
            }
        });
    }

    void start_udp_receive() {
        if (!udp_socket) {
            return;
        }

        udp_socket->async_receive_from(
            asio::buffer(udp_buffer),
            udp_remote_endpoint,
            [this](const std::error_code& error, std::size_t bytes) {
                if (!error) {
                    handle_udp_packet(bytes);
                }

                if (running && udp_socket && udp_socket->is_open()) {
                    start_udp_receive();
                }
            });
    }

    void schedule_housekeeping() {
        housekeeping_timer.expires_after(std::chrono::milliseconds(500));
        housekeeping_timer.async_wait([this](const std::error_code& error) {
            if (error || !running) {
                return;
            }

            std::vector<protocol::SessionId> expired_sessions;
            bool speaking_changed = false;
            const auto now = Clock::now();

            {
                std::scoped_lock lock(mutex);
                for (const auto& [session_id, session] : sessions) {
                    if (!session->authenticated) {
                        continue;
                    }
                    if (now - session->last_heartbeat > kHeartbeatTimeout) {
                        expired_sessions.push_back(session_id);
                    }
                    if (session->speaking && now - session->last_voice_activity > kSpeakingTimeout) {
                        session->speaking = false;
                        speaking_changed = true;
                    }
                }
            }

            for (const auto session_id : expired_sessions) {
                remove_session(session_id);
            }

            if (speaking_changed) {
                broadcast_snapshots();
            }

            schedule_housekeeping();
        });
    }

    void read_next_line(const std::shared_ptr<Session>& session) {
        asio::async_read_until(
            session->socket,
            session->read_buffer,
            '\n',
            [this, session](const std::error_code& error, std::size_t) {
                if (error) {
                    if (session->authenticated) {
                        remove_session(session->session_id);
                    }
                    return;
                }

                std::istream stream(&session->read_buffer);
                std::string line;
                std::getline(stream, line);
                if (const auto message = transport::decode_line(line); message.has_value()) {
                    handle_control_message(session, *message);
                } else {
                    send_message(session, protocol::make_message("Error", {{"message", "Invalid control payload."}}));
                }

                read_next_line(session);
            });
    }

    void handle_control_message(const std::shared_ptr<Session>& session, const protocol::ControlMessage& message) {
        if (message.type == "ClientHello") {
            handle_client_hello(session, message.payload);
            return;
        }

        if (!session->authenticated) {
            send_message(session, protocol::make_message("Error", {{"message", "Authenticate first."}}));
            return;
        }

        session->last_heartbeat = Clock::now();

        if (message.type == "Heartbeat") {
            send_message(session, protocol::make_message("Heartbeat", {{"timestamp", std::time(nullptr)}}));
            return;
        }

        if (message.type == "CreateChannel") {
            if (!role_can_manage_channels(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to create channels."}}));
                return;
            }

            const auto name = message.payload.value("name", std::string {});
            const auto kind = message.payload.value("kind", std::string {protocol::kChannelKindVoice});
            if (is_blank(name) || (!protocol::is_voice_channel_kind(kind) && !protocol::is_text_channel_kind(kind))) {
                send_message(session, protocol::make_message("Error", {{"message", "Channel name and kind must be valid."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                channels.emplace(
                    next_channel_id,
                    ChannelData {
                        .id = next_channel_id,
                        .name = name,
                        .kind = kind,
                        .permissions = default_channel_permissions(kind),
                    });
                ++next_channel_id;
            }

            save_persistent_state();
            broadcast_snapshots();
            return;
        }

        if (message.type == "RenameChannel") {
            if (!role_can_manage_channels(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to rename channels."}}));
                return;
            }

            const auto channel_id = message.payload.value("channelId", protocol::ChannelId {});
            const auto name = message.payload.value("name", std::string {});
            if (channel_id == 0 || is_blank(name)) {
                send_message(session, protocol::make_message("Error", {{"message", "Choose a valid channel and name."}}));
                return;
            }

            bool renamed = false;
            {
                std::scoped_lock lock(mutex);
                if (const auto iterator = channels.find(channel_id); iterator != channels.end()) {
                    iterator->second.name = name;
                    renamed = true;
                }
            }

            if (!renamed) {
                send_message(session, protocol::make_message("Error", {{"message", "Unknown channel."}}));
                return;
            }

            save_persistent_state();
            broadcast_snapshots();
            return;
        }

        if (message.type == "SetChannelPermissions") {
            if (!role_can_manage_channels(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to edit channel permissions."}}));
                return;
            }

            const auto channel_id = message.payload.value("channelId", protocol::ChannelId {});
            if (channel_id == 0 || !message.payload.contains("permissions")) {
                send_message(session, protocol::make_message("Error", {{"message", "Choose a valid channel and permission list."}}));
                return;
            }

            std::vector<protocol::ChannelRolePermission> permissions;
            try {
                permissions = message.payload.at("permissions").get<std::vector<protocol::ChannelRolePermission>>();
            } catch (...) {
                send_message(session, protocol::make_message("Error", {{"message", "Invalid channel permissions."}}));
                return;
            }

            std::vector<std::shared_ptr<Session>> moved_sessions;
            bool updated = false;
            {
                std::scoped_lock lock(mutex);
                const auto iterator = channels.find(channel_id);
                if (iterator != channels.end()) {
                    iterator->second.permissions = normalize_channel_permissions(iterator->second.kind, permissions);
                    moved_sessions = normalize_session_channel_access_locked();
                    updated = true;
                }
            }

            if (!updated) {
                send_message(session, protocol::make_message("Error", {{"message", "Unknown channel."}}));
                return;
            }

            save_persistent_state();
            for (const auto& moved_session : moved_sessions) {
                broadcast_member_state(*moved_session);
            }
            broadcast_snapshots();
            return;
        }

        if (message.type == "JoinChannel" || message.type == "LeaveChannel") {
            protocol::ChannelId desired_channel {};
            bool valid = false;
            bool readable = false;
            const bool leaving = message.type == "LeaveChannel";

            {
                std::scoped_lock lock(mutex);
                desired_channel = leaving
                    ? fallback_voice_channel_id_locked(session->role)
                    : message.payload.value("channelId", protocol::ChannelId {});
                const auto channel = channels.find(desired_channel);
                valid = leaving
                    ? desired_channel == 0
                        || (channel != channels.end() && protocol::is_voice_channel_kind(channel->second.kind))
                    : (channel != channels.end() && protocol::is_voice_channel_kind(channel->second.kind));
                readable = leaving
                    ? desired_channel == 0
                        || (channel != channels.end() && channel_can_read_locked(channel->second, session->role))
                    : (channel != channels.end() && channel_can_read_locked(channel->second, session->role));
                if (valid && readable) {
                    session->channel_id = desired_channel;
                }
            }

            if (!valid) {
                send_message(session, protocol::make_message("Error", {{"message", "Unknown voice channel."}}));
                return;
            }
            if (!readable) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have access to that voice channel."}}));
                return;
            }

            broadcast_member_state(*session);
            broadcast_snapshots();
            return;
        }

        if (message.type == "SendTextMessage") {
            const auto channel_id = message.payload.value("channelId", protocol::ChannelId {});
            const auto content = message.payload.value("content", std::string {});
            if (channel_id == 0 || is_blank(content)) {
                send_message(session, protocol::make_message("Error", {{"message", "Text messages need a channel and content."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                const auto channel = channels.find(channel_id);
                if (channel == channels.end() || !protocol::is_text_channel_kind(channel->second.kind)) {
                    send_message(session, protocol::make_message("Error", {{"message", "Unknown text channel."}}));
                    return;
                }
                if (!channel_can_read_locked(channel->second, session->role)) {
                    send_message(session, protocol::make_message("Error", {{"message", "You do not have access to that text channel."}}));
                    return;
                }
                if (!channel_can_write_locked(channel->second, session->role)) {
                    send_message(session, protocol::make_message("Error", {{"message", "This text channel is read-only for your role."}}));
                    return;
                }

                channel->second.messages.push_back(protocol::TextMessage {
                    .id = next_message_id++,
                    .channel_id = channel_id,
                    .author_session_id = session->session_id,
                    .author_nickname = session->nickname,
                    .content = content,
                    .sent_at_ms = now_ms(),
                });

                if (channel->second.messages.size() > 200) {
                    channel->second.messages.erase(channel->second.messages.begin());
                }
            }

            save_persistent_state();
            broadcast_snapshots();
            return;
        }

        if (message.type == "SetServerSettings") {
            if (!role_can_change_server_settings(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "Only the host can change server settings."}}));
                return;
            }

            const auto server_name = message.payload.value("serverName", std::string {});
            const auto password = message.payload.value("password", std::string {});
            if (is_blank(server_name)) {
                send_message(session, protocol::make_message("Error", {{"message", "Server name cannot be empty."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                config.server_name = server_name;
                config.password = password;
            }

            save_persistent_state();
            broadcast_snapshots();
            return;
        }

        if (message.type == "AdminSetMemberState") {
            if (!role_can_manage_members(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to manage members."}}));
                return;
            }

            const auto target_session_id = message.payload.value("targetSessionId", protocol::SessionId {});
            std::shared_ptr<Session> target_session;
            {
                std::scoped_lock lock(mutex);
                const auto iterator = sessions.find(target_session_id);
                if (iterator != sessions.end()) {
                    target_session = iterator->second;
                    if (can_manage_target_role(session->role, target_session->role)) {
                        target_session->muted = message.payload.value("muted", false);
                        target_session->deafened = message.payload.value("deafened", false);
                        if (target_session->deafened) {
                            target_session->muted = true;
                        }
                    } else {
                        target_session.reset();
                    }
                }
            }

            if (!target_session) {
                send_message(session, protocol::make_message("Error", {{"message", "Unknown member."}}));
                return;
            }

            broadcast_member_state(*target_session);
            broadcast_snapshots();
            return;
        }

        if (message.type == "AdminKickMember") {
            if (!role_can_manage_members(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to manage members."}}));
                return;
            }

            const auto target_session_id = message.payload.value("targetSessionId", protocol::SessionId {});
            if (target_session_id == 0 || target_session_id == session->session_id) {
                send_message(session, protocol::make_message("Error", {{"message", "Choose another member to remove."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                const auto iterator = sessions.find(target_session_id);
                if (iterator == sessions.end() || !can_manage_target_role(session->role, iterator->second->role)) {
                    send_message(session, protocol::make_message("Error", {{"message", "You cannot remove that member."}}));
                    return;
                }
            }

            remove_session(target_session_id);
            return;
        }

        if (message.type == "AdminMoveMember") {
            if (!role_can_manage_members(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to move members."}}));
                return;
            }

            const auto target_session_id = message.payload.value("targetSessionId", protocol::SessionId {});
            const auto target_channel_id = message.payload.value("channelId", protocol::ChannelId {});
            std::shared_ptr<Session> target_session;
            bool valid_channel = false;
            {
                std::scoped_lock lock(mutex);
                const auto target_iterator = sessions.find(target_session_id);
                const auto channel_iterator = channels.find(target_channel_id);
                valid_channel = channel_iterator != channels.end() && protocol::is_voice_channel_kind(channel_iterator->second.kind);
                if (target_iterator != sessions.end() && valid_channel && can_manage_target_role(session->role, target_iterator->second->role)) {
                    target_session = target_iterator->second;
                    target_session->channel_id = target_channel_id;
                }
            }

            if (!target_session || !valid_channel) {
                send_message(session, protocol::make_message("Error", {{"message", "Unable to move that member."}}));
                return;
            }

            broadcast_member_state(*target_session);
            broadcast_snapshots();
            return;
        }

        if (message.type == "AdminSetRole") {
            if (!role_can_assign_roles(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "Only the host can assign roles."}}));
                return;
            }

            const auto target_session_id = message.payload.value("targetSessionId", protocol::SessionId {});
            const auto target_role = message.payload.value("role", std::string {});
            if (target_session_id == 0 || !protocol::is_valid_role(target_role) || target_role == protocol::kRoleHost) {
                send_message(session, protocol::make_message("Error", {{"message", "Choose a valid role."}}));
                return;
            }

            std::shared_ptr<Session> target_session;
            std::vector<std::shared_ptr<Session>> moved_sessions;
            {
                std::scoped_lock lock(mutex);
                const auto iterator = sessions.find(target_session_id);
                if (iterator != sessions.end() && iterator->second->role != protocol::kRoleHost) {
                    target_session = iterator->second;
                    target_session->role = target_role;
                    target_session->is_admin = false;
                    persist_role_assignment_locked(target_session->client_id, target_role);
                    moved_sessions = normalize_session_channel_access_locked();
                }
            }

            if (!target_session) {
                send_message(session, protocol::make_message("Error", {{"message", "Unable to update that member's role."}}));
                return;
            }

            save_persistent_state();
            for (const auto& moved_session : moved_sessions) {
                broadcast_member_state(*moved_session);
            }
            broadcast_member_state(*target_session);
            broadcast_snapshots();
            return;
        }

        if (message.type == "AdminBanMember") {
            if (!role_can_manage_members(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to ban members."}}));
                return;
            }

            const auto target_session_id = message.payload.value("targetSessionId", protocol::SessionId {});
            {
                std::scoped_lock lock(mutex);
                const auto iterator = sessions.find(target_session_id);
                if (iterator == sessions.end() || !can_manage_target_role(session->role, iterator->second->role)) {
                    send_message(session, protocol::make_message("Error", {{"message", "You cannot ban that member."}}));
                    return;
                }

                add_ban_locked(iterator->second->nickname, iterator->second->client_id);
                remove_role_assignment_locked(iterator->second->client_id);
            }

            save_persistent_state();
            remove_session(target_session_id);
            return;
        }

        if (message.type == "AdminUnbanNickname") {
            if (!role_can_manage_members(session->role)) {
                send_message(session, protocol::make_message("Error", {{"message", "You do not have permission to unban members."}}));
                return;
            }

            const auto nickname = normalize_nickname(message.payload.value("nickname", std::string {}));
            if (nickname.empty()) {
                send_message(session, protocol::make_message("Error", {{"message", "Choose a valid banned member."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                remove_ban_locked(nickname);
            }

            save_persistent_state();
            broadcast_snapshots();
            return;
        }

        if (message.type == "SetNickname") {
            const auto nickname = message.payload.value("nickname", std::string {});
            if (is_blank(nickname)) {
                send_message(session, protocol::make_message("Error", {{"message", "Nickname cannot be empty."}}));
                return;
            }

            {
                std::scoped_lock lock(mutex);
                if (is_banned_nickname_locked(nickname) && normalize_nickname(session->nickname) != normalize_nickname(nickname)) {
                    send_message(session, protocol::make_message("Error", {{"message", "That nickname is banned on this server."}}));
                    return;
                }
                session->nickname = nickname;
            }

            save_persistent_state();
            broadcast_member_state(*session);
            broadcast_snapshots();
            return;
        }

        if (message.type == "MuteStateChanged") {
            {
                std::scoped_lock lock(mutex);
                session->muted = message.payload.value("muted", false);
                session->deafened = message.payload.value("deafened", false);
            }

            broadcast_member_state(*session);
            broadcast_snapshots();
            return;
        }

        send_message(session, protocol::make_message("Error", {{"message", "Unknown control message."}}));
    }

    void handle_client_hello(const std::shared_ptr<Session>& session, const nlohmann::json& payload) {
        session->nickname = payload.value("nickname", std::string {"Guest"});
        if (is_blank(session->nickname)) {
            session->nickname = "Guest";
        }
        const auto requested_client_id = payload.value("clientId", std::string {});
        session->client_id = is_valid_client_id(requested_client_id) ? normalize_client_id(requested_client_id) : std::string {};
        const auto password = payload.value("password", std::string {});
        if (!config.password.empty() && config.password != password) {
            send_message(session, protocol::make_message("AuthResult", {{"success", false}, {"reason", "Invalid password."}}));
            std::error_code error;
            session->socket.close(error);
            return;
        }

        {
            std::scoped_lock lock(mutex);
            if (is_banned_client_locked(session->client_id)) {
                send_message(session, protocol::make_message("AuthResult", {{"success", false}, {"reason", "This client is banned on this server."}}));
                std::error_code error;
                session->socket.close(error);
                return;
            }
            if (is_banned_nickname_locked(session->nickname)) {
                send_message(session, protocol::make_message("AuthResult", {{"success", false}, {"reason", "This nickname is banned on this server."}}));
                std::error_code error;
                session->socket.close(error);
                return;
            }

            session->session_id = next_session_id++;
            session->role = has_connected_host_locked()
                ? (session->client_id.empty() ? std::string {protocol::kRoleMember} : stored_role_for_client_locked(session->client_id))
                : std::string {protocol::kRoleHost};
            session->is_admin = session->role == protocol::kRoleHost;
            session->channel_id = fallback_voice_channel_id_locked(session->role);
            session->authenticated = true;
            sessions[session->session_id] = session;
        }

        const auto udp_port = payload.value("udpPort", std::uint16_t {});
        if (udp_port != 0) {
            std::error_code error;
            const auto remote_endpoint = session->socket.remote_endpoint(error);
            if (!error) {
                session->voice_endpoint = udp::endpoint(remote_endpoint.address(), udp_port);
                session->voice_endpoint_known = true;
            }
        }

        send_message(
            session,
            protocol::make_message(
                "AuthResult",
                {
                    {"success", true},
                    {"sessionId", session->session_id},
                    {"serverName", config.server_name},
                    {"role", session->role},
                }));

        send_snapshot_to(session);
        broadcast_member_state(*session);
        broadcast_snapshots();
        notify_state_changed();
    }

    void handle_udp_packet(std::size_t bytes) {
        const auto parsed = protocol::parse_voice_packet(std::span<const std::uint8_t>(udp_buffer.data(), bytes));
        if (!parsed.has_value()) {
            return;
        }

        std::shared_ptr<Session> sender;
        std::vector<udp::endpoint> recipients;
        bool speaking_changed = false;

        {
            std::scoped_lock lock(mutex);
            const auto iterator = sessions.find(parsed->sender_session_id);
            if (iterator == sessions.end()) {
                return;
            }

            sender = iterator->second;
            if (!sender->authenticated || sender->channel_id != parsed->channel_id) {
                return;
            }
            const auto channel_iterator = channels.find(sender->channel_id);
            if (channel_iterator == channels.end()
                || !protocol::is_voice_channel_kind(channel_iterator->second.kind)
                || !channel_can_write_locked(channel_iterator->second, sender->role)) {
                return;
            }

            sender->voice_endpoint = udp_remote_endpoint;
            sender->voice_endpoint_known = true;
            sender->last_voice_activity = Clock::now();
            if (!sender->speaking) {
                sender->speaking = true;
                speaking_changed = true;
            }

            for (const auto& [session_id, session] : sessions) {
                if (session_id == sender->session_id) {
                    continue;
                }
                if (!session->authenticated || session->channel_id != sender->channel_id || session->deafened || !session->voice_endpoint_known) {
                    continue;
                }
                recipients.push_back(session->voice_endpoint);
            }
        }

        if (udp_socket) {
            auto payload = std::make_shared<std::vector<std::uint8_t>>(protocol::serialize_voice_packet(*parsed));
            for (const auto& recipient : recipients) {
                udp_socket->async_send_to(
                    asio::buffer(*payload),
                    recipient,
                    [payload](const std::error_code&, std::size_t) {});
            }
        }

        if (speaking_changed) {
            broadcast_member_state(*sender);
            broadcast_snapshots();
        }
    }

    void remove_session(protocol::SessionId session_id) {
        std::shared_ptr<Session> session;
        {
            std::scoped_lock lock(mutex);
            const auto iterator = sessions.find(session_id);
            if (iterator == sessions.end()) {
                return;
            }
            session = iterator->second;
            sessions.erase(iterator);
        }

        std::error_code error;
        session->socket.close(error);

        broadcast_snapshots();
        notify_state_changed();
    }

    void broadcast_snapshots() {
        std::vector<std::shared_ptr<Session>> active_sessions;
        {
            std::scoped_lock lock(mutex);
            for (const auto& [_, session] : sessions) {
                if (session->authenticated) {
                    active_sessions.push_back(session);
                }
            }
        }

        for (const auto& session : active_sessions) {
            send_snapshot_to(session);
        }

        notify_state_changed();
    }

    void broadcast_member_state(const Session& session) {
        protocol::MemberState member_state {
            .session_id = session.session_id,
            .nickname = session.nickname,
            .role = session.role,
            .channel_id = session.channel_id,
            .muted = session.muted,
            .deafened = session.deafened,
            .speaking = session.speaking,
            .is_admin = session.role == protocol::kRoleHost,
        };

        std::vector<std::shared_ptr<Session>> active_sessions;
        {
            std::scoped_lock lock(mutex);
            for (const auto& [_, item] : sessions) {
                if (item->authenticated) {
                    active_sessions.push_back(item);
                }
            }
        }

        for (const auto& item : active_sessions) {
            send_message(item, protocol::make_message("MemberStateChanged", member_state));
        }
    }

    void send_snapshot_to(const std::shared_ptr<Session>& session) {
        send_message(session, protocol::make_message("ServerSnapshot", snapshot_for(session->session_id)));
    }

    void send_message(const std::shared_ptr<Session>& session, const protocol::ControlMessage& message) {
        const auto encoded = transport::encode_line(message);
        const bool write_in_progress = !session->write_queue.empty();
        session->write_queue.push_back(encoded);
        if (!write_in_progress) {
            do_write(session);
        }
    }

    void do_write(const std::shared_ptr<Session>& session) {
        asio::async_write(
            session->socket,
            asio::buffer(session->write_queue.front()),
            [this, session](const std::error_code& error, std::size_t) {
                if (error) {
                    if (session->authenticated) {
                        remove_session(session->session_id);
                    }
                    return;
                }

                session->write_queue.pop_front();
                if (!session->write_queue.empty()) {
                    do_write(session);
                }
            });
    }
};

VoiceServer::VoiceServer()
    : impl_(std::make_unique<Impl>()) {}

VoiceServer::~VoiceServer() = default;

void VoiceServer::set_callbacks(Callbacks callbacks) {
    std::scoped_lock lock(impl_->mutex);
    impl_->callbacks = std::move(callbacks);
}

bool VoiceServer::start(const protocol::ServerConfig& config) {
    try {
        impl_->start(config);
        return true;
    } catch (const std::exception& exception) {
        impl_->report_error(exception.what());
        return false;
    }
}

void VoiceServer::stop() {
    impl_->stop();
}

bool VoiceServer::is_running() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->running;
}

protocol::ServerSnapshot VoiceServer::snapshot() const {
    return impl_->snapshot_for(0);
}

protocol::ServerConfig VoiceServer::config() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->config;
}

}  // namespace harborchat::server
