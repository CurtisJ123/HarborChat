#include "client/VoiceClient.h"

#include <asio.hpp>

#include <array>
#include <chrono>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "transport/MessageFraming.h"

namespace harborchat::client {
using asio::ip::tcp;
using asio::ip::udp;

namespace {

using Clock = std::chrono::steady_clock;

}  // namespace

struct VoiceClient::Impl {
    mutable std::mutex mutex;
    Callbacks callbacks;

    asio::io_context io_context;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> work_guard;
    std::thread io_thread;

    tcp::socket tcp_socket {io_context};
    tcp::resolver resolver {io_context};
    udp::socket udp_socket {io_context};

    asio::streambuf tcp_read_buffer;
    std::deque<std::string> write_queue;
    asio::steady_timer heartbeat_timer {io_context};

    std::array<std::uint8_t, 65536> udp_buffer {};
    udp::endpoint udp_remote_endpoint;
    udp::endpoint server_udp_endpoint;

    protocol::ClientConfig config;
    protocol::ServerSnapshot snapshot;
    protocol::SessionId self_session_id {};
    std::uint32_t voice_sequence {};
    bool connected {};

    Impl() {
        work_guard.emplace(io_context.get_executor());
        io_thread = std::thread([this]() {
            io_context.run();
        });
    }

    ~Impl() {
        disconnect();
        if (work_guard.has_value()) {
            work_guard->reset();
            work_guard.reset();
        }
        io_context.stop();
        if (io_thread.joinable()) {
            io_thread.join();
        }
    }

    void notify_snapshot(const protocol::ServerSnapshot& new_snapshot) const {
        if (callbacks.snapshot_changed) {
            callbacks.snapshot_changed(new_snapshot);
        }
    }

    void notify_error(const std::string& message) const {
        if (callbacks.error) {
            callbacks.error(message);
        }
    }

    void notify_connection(bool is_connected) const {
        if (callbacks.connection_changed) {
            callbacks.connection_changed(is_connected);
        }
    }

    bool begin_connect(const protocol::ClientConfig& requested_config) {
        asio::post(io_context, [this, requested_config]() {
            {
                std::scoped_lock lock(mutex);
                config = requested_config;
                snapshot = {};
                self_session_id = 0;
                voice_sequence = 0;
                connected = false;
                write_queue.clear();
            }

            std::error_code error;
            heartbeat_timer.cancel();
            tcp_socket.close(error);
            udp_socket.close(error);
            tcp_socket = tcp::socket(io_context);
            udp_socket = udp::socket(io_context);

            resolver.async_resolve(
                requested_config.host,
                std::to_string(requested_config.port),
                [this](const std::error_code& resolve_error, const tcp::resolver::results_type& results) {
                    if (resolve_error || results.empty()) {
                        notify_error("Failed to resolve the requested host.");
                        return;
                    }

                    asio::async_connect(
                        tcp_socket,
                        results,
                        [this](const std::error_code& connect_error, const tcp::endpoint& endpoint) {
                            if (connect_error) {
                                notify_error("Failed to connect to the server.");
                                return;
                            }

                            const auto protocol = endpoint.address().is_v6() ? udp::v6() : udp::v4();
                            udp_socket.open(protocol);
                            udp_socket.bind(udp::endpoint(protocol, 0));
                            {
                                std::scoped_lock lock(mutex);
                                server_udp_endpoint = udp::endpoint(endpoint.address(), config.port);
                            }

                            start_tcp_read();
                            start_udp_receive();
                            send_hello();
                            schedule_heartbeat();
                        });
                });
        });

        return true;
    }

    void send_hello() {
        const auto local_port = udp_socket.local_endpoint().port();
        protocol::ClientConfig current_config;
        {
            std::scoped_lock lock(mutex);
            current_config = config;
        }

        send_control(protocol::make_message(
            "ClientHello",
            {
                {"protocolVersion", protocol::kProtocolVersion},
                {"nickname", current_config.nickname},
                {"clientId", current_config.client_id},
                {"password", current_config.password},
                {"udpPort", local_port},
            }));
    }

    void schedule_heartbeat() {
        heartbeat_timer.expires_after(std::chrono::seconds(2));
        heartbeat_timer.async_wait([this](const std::error_code& error) {
            if (error || !tcp_socket.is_open()) {
                return;
            }

            send_control(protocol::make_message("Heartbeat", {{"sentAt", std::time(nullptr)}}));
            schedule_heartbeat();
        });
    }

    void start_tcp_read() {
        asio::async_read_until(
            tcp_socket,
            tcp_read_buffer,
            '\n',
            [this](const std::error_code& error, std::size_t) {
                if (error) {
                    disconnect_internal();
                    return;
                }

                std::istream stream(&tcp_read_buffer);
                std::string line;
                std::getline(stream, line);
                if (const auto message = transport::decode_line(line); message.has_value()) {
                    handle_control(*message);
                }

                start_tcp_read();
            });
    }

    void start_udp_receive() {
        udp_socket.async_receive_from(
            asio::buffer(udp_buffer),
            udp_remote_endpoint,
            [this](const std::error_code& error, std::size_t bytes) {
                if (!error) {
                    if (const auto packet = protocol::parse_voice_packet(std::span<const std::uint8_t>(udp_buffer.data(), bytes));
                        packet.has_value() && callbacks.voice_packet) {
                        callbacks.voice_packet(*packet);
                    }
                }

                if (udp_socket.is_open()) {
                    start_udp_receive();
                }
            });
    }

    void handle_control(const protocol::ControlMessage& message) {
        if (message.type == "AuthResult") {
            if (!message.payload.value("success", false)) {
                notify_error(message.payload.value("reason", std::string {"Authentication failed."}));
                disconnect_internal();
                return;
            }

            {
                std::scoped_lock lock(mutex);
                self_session_id = message.payload.value("sessionId", protocol::SessionId {});
                connected = true;
            }
            notify_connection(true);
            return;
        }

        if (message.type == "ServerSnapshot") {
            auto next_snapshot = message.payload.get<protocol::ServerSnapshot>();
            {
                std::scoped_lock lock(mutex);
                snapshot = next_snapshot;
            }
            notify_snapshot(next_snapshot);
            return;
        }

        if (message.type == "MemberStateChanged") {
            protocol::ServerSnapshot updated_snapshot;
            {
                std::scoped_lock lock(mutex);
                const auto member = message.payload.get<protocol::MemberState>();
                auto iterator = std::find_if(
                    snapshot.members.begin(),
                    snapshot.members.end(),
                    [&](const protocol::MemberState& current) {
                        return current.session_id == member.session_id;
                    });
                if (iterator != snapshot.members.end()) {
                    *iterator = member;
                } else {
                    snapshot.members.push_back(member);
                }
                updated_snapshot = snapshot;
            }
            notify_snapshot(updated_snapshot);
            return;
        }

        if (message.type == "Error") {
            notify_error(message.payload.value("message", std::string {"Server error."}));
        }
    }

    void send_control(const protocol::ControlMessage& message) {
        const auto encoded = transport::encode_line(message);
        asio::post(io_context, [this, encoded]() {
            const bool writing = !write_queue.empty();
            write_queue.push_back(encoded);
            if (!writing) {
                write_next();
            }
        });
    }

    void write_next() {
        if (write_queue.empty()) {
            return;
        }

        asio::async_write(
            tcp_socket,
            asio::buffer(write_queue.front()),
            [this](const std::error_code& error, std::size_t) {
                if (error) {
                    disconnect_internal();
                    return;
                }

                write_queue.pop_front();
                if (!write_queue.empty()) {
                    write_next();
                }
            });
    }

    void disconnect_internal() {
        std::error_code error;
        heartbeat_timer.cancel();
        tcp_socket.close(error);
        udp_socket.close(error);

        bool was_connected = false;
        {
            std::scoped_lock lock(mutex);
            was_connected = connected;
            connected = false;
            self_session_id = 0;
            snapshot = {};
            write_queue.clear();
        }

        if (was_connected) {
            notify_connection(false);
        }
    }

    void disconnect() {
        asio::post(io_context, [this]() {
            disconnect_internal();
        });
    }

    void send_voice_packet(const std::vector<std::uint8_t>& opus_frame, protocol::ChannelId channel_id) {
        asio::post(io_context, [this, opus_frame, channel_id]() {
            protocol::SessionId local_session_id {};
            udp::endpoint destination;
            bool is_connected = false;
            {
                std::scoped_lock lock(mutex);
                local_session_id = self_session_id;
                destination = server_udp_endpoint;
                is_connected = connected;
            }

            if (!is_connected || local_session_id == 0 || !udp_socket.is_open()) {
                return;
            }

            protocol::VoicePacket packet {
                .sender_session_id = local_session_id,
                .channel_id = channel_id,
                .sequence = voice_sequence++,
                .timestamp = static_cast<std::uint32_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()),
                .opus_payload = opus_frame,
            };

            auto encoded = std::make_shared<std::vector<std::uint8_t>>(protocol::serialize_voice_packet(packet));
            udp_socket.async_send_to(
                asio::buffer(*encoded),
                destination,
                [encoded](const std::error_code&, std::size_t) {});
        });
    }
};

VoiceClient::VoiceClient()
    : impl_(std::make_unique<Impl>()) {}

VoiceClient::~VoiceClient() = default;

void VoiceClient::set_callbacks(Callbacks callbacks) {
    std::scoped_lock lock(impl_->mutex);
    impl_->callbacks = std::move(callbacks);
}

bool VoiceClient::connect(const protocol::ClientConfig& config) {
    return impl_->begin_connect(config);
}

void VoiceClient::disconnect() {
    impl_->disconnect();
}

bool VoiceClient::is_connected() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->connected;
}

protocol::ServerSnapshot VoiceClient::snapshot() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->snapshot;
}

protocol::SessionId VoiceClient::self_session_id() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->self_session_id;
}

protocol::ClientConfig VoiceClient::config() const {
    std::scoped_lock lock(impl_->mutex);
    return impl_->config;
}

void VoiceClient::create_voice_channel(const std::string& name) {
    impl_->send_control(protocol::make_message(
        "CreateChannel",
        {
            {"name", name},
            {"kind", std::string {protocol::kChannelKindVoice}},
        }));
}

void VoiceClient::create_text_channel(const std::string& name) {
    impl_->send_control(protocol::make_message(
        "CreateChannel",
        {
            {"name", name},
            {"kind", std::string {protocol::kChannelKindText}},
        }));
}

void VoiceClient::rename_channel(protocol::ChannelId channel_id, const std::string& name) {
    impl_->send_control(protocol::make_message(
        "RenameChannel",
        {
            {"channelId", channel_id},
            {"name", name},
        }));
}

void VoiceClient::set_channel_permissions(
    protocol::ChannelId channel_id,
    const std::vector<protocol::ChannelRolePermission>& permissions) {
    impl_->send_control(protocol::make_message(
        "SetChannelPermissions",
        {
            {"channelId", channel_id},
            {"permissions", permissions},
        }));
}

void VoiceClient::join_channel(protocol::ChannelId channel_id) {
    impl_->send_control(protocol::make_message("JoinChannel", {{"channelId", channel_id}}));
}

void VoiceClient::leave_channel() {
    impl_->send_control(protocol::make_message("LeaveChannel", nlohmann::json::object()));
}

void VoiceClient::set_nickname(const std::string& nickname) {
    impl_->send_control(protocol::make_message("SetNickname", {{"nickname", nickname}}));
}

void VoiceClient::set_mute(bool muted, bool deafened) {
    impl_->send_control(protocol::make_message("MuteStateChanged", {{"muted", muted}, {"deafened", deafened}}));
}

void VoiceClient::set_server_settings(const std::string& server_name, const std::string& password) {
    impl_->send_control(protocol::make_message(
        "SetServerSettings",
        {
            {"serverName", server_name},
            {"password", password},
        }));
}

void VoiceClient::admin_set_member_state(protocol::SessionId target_session_id, bool muted, bool deafened) {
    impl_->send_control(protocol::make_message(
        "AdminSetMemberState",
        {
            {"targetSessionId", target_session_id},
            {"muted", muted},
            {"deafened", deafened},
        }));
}

void VoiceClient::admin_move_member(protocol::SessionId target_session_id, protocol::ChannelId channel_id) {
    impl_->send_control(protocol::make_message(
        "AdminMoveMember",
        {
            {"targetSessionId", target_session_id},
            {"channelId", channel_id},
        }));
}

void VoiceClient::admin_set_member_role(protocol::SessionId target_session_id, const std::string& role) {
    impl_->send_control(protocol::make_message(
        "AdminSetRole",
        {
            {"targetSessionId", target_session_id},
            {"role", role},
        }));
}

void VoiceClient::admin_kick_member(protocol::SessionId target_session_id) {
    impl_->send_control(protocol::make_message("AdminKickMember", {{"targetSessionId", target_session_id}}));
}

void VoiceClient::admin_ban_member(protocol::SessionId target_session_id) {
    impl_->send_control(protocol::make_message("AdminBanMember", {{"targetSessionId", target_session_id}}));
}

void VoiceClient::admin_unban_nickname(const std::string& nickname) {
    impl_->send_control(protocol::make_message("AdminUnbanNickname", {{"nickname", nickname}}));
}

void VoiceClient::send_text_message(protocol::ChannelId channel_id, const std::string& content) {
    impl_->send_control(protocol::make_message(
        "SendTextMessage",
        {
            {"channelId", channel_id},
            {"content", content},
        }));
}

void VoiceClient::send_voice(const std::vector<std::uint8_t>& opus_frame, protocol::ChannelId channel_id) {
    impl_->send_voice_packet(opus_frame, channel_id);
}

}  // namespace harborchat::client
