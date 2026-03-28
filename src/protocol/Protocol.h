#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace harborchat::protocol {

inline constexpr std::uint32_t kProtocolVersion = 1;
inline constexpr std::uint32_t kSamplesPerFrame = 960;
inline constexpr std::uint32_t kSampleRate = 48000;
inline constexpr std::uint32_t kChannels = 1;
inline constexpr std::uint32_t kMaxOpusPacketBytes = 4000;
inline constexpr std::string_view kChannelKindVoice = "voice";
inline constexpr std::string_view kChannelKindText = "text";
inline constexpr std::string_view kRoleHost = "host";
inline constexpr std::string_view kRoleModerator = "moderator";
inline constexpr std::string_view kRoleMember = "member";
inline constexpr std::string_view kRoleGuest = "guest";

using ProtocolVersion = std::uint32_t;
using SessionId = std::uint64_t;
using ChannelId = std::uint64_t;
using MessageId = std::uint64_t;

struct ChannelRolePermission {
    std::string role {std::string {kRoleMember}};
    bool can_read {true};
    bool can_write {true};
};

struct ChannelSummary {
    ChannelId id {};
    std::string name;
    std::string kind {std::string {kChannelKindVoice}};
    std::size_t member_count {};
    bool can_read {true};
    bool can_write {true};
    std::vector<ChannelRolePermission> permissions;
};

struct TextMessage {
    MessageId id {};
    ChannelId channel_id {};
    SessionId author_session_id {};
    std::string author_nickname;
    std::string content;
    std::uint64_t sent_at_ms {};
};

struct MemberState {
    SessionId session_id {};
    std::string nickname;
    std::string role {std::string {kRoleMember}};
    ChannelId channel_id {};
    bool muted {};
    bool deafened {};
    bool speaking {};
    bool is_admin {};
};

struct ServerSnapshot {
    std::string server_name;
    bool password_protected {};
    SessionId self_session_id {};
    std::vector<ChannelSummary> channels;
    std::vector<MemberState> members;
    std::vector<TextMessage> messages;
    std::vector<std::string> banned_nicknames;
};

struct ServerConfig {
    std::string server_name {"HarborChat"};
    std::string bind_address {"0.0.0.0"};
    std::uint16_t port {41000};
    std::string password;
    std::string storage_directory;
};

struct ClientConfig {
    std::string host {"127.0.0.1"};
    std::uint16_t port {41000};
    std::string nickname {"Guest"};
    std::string client_id;
    std::string password;
    std::uint16_t udp_port {};
};

struct ControlMessage {
    std::string type;
    nlohmann::json payload;
};

struct VoicePacket {
    SessionId sender_session_id {};
    ChannelId channel_id {};
    std::uint32_t sequence {};
    std::uint32_t timestamp {};
    std::vector<std::uint8_t> opus_payload;
};

void to_json(nlohmann::json& json, const ChannelSummary& value);
void from_json(const nlohmann::json& json, ChannelSummary& value);

void to_json(nlohmann::json& json, const ChannelRolePermission& value);
void from_json(const nlohmann::json& json, ChannelRolePermission& value);

void to_json(nlohmann::json& json, const TextMessage& value);
void from_json(const nlohmann::json& json, TextMessage& value);

void to_json(nlohmann::json& json, const MemberState& value);
void from_json(const nlohmann::json& json, MemberState& value);

void to_json(nlohmann::json& json, const ServerSnapshot& value);
void from_json(const nlohmann::json& json, ServerSnapshot& value);

void to_json(nlohmann::json& json, const ServerConfig& value);
void from_json(const nlohmann::json& json, ServerConfig& value);

void to_json(nlohmann::json& json, const ClientConfig& value);
void from_json(const nlohmann::json& json, ClientConfig& value);

void to_json(nlohmann::json& json, const ControlMessage& value);
void from_json(const nlohmann::json& json, ControlMessage& value);

ControlMessage make_message(std::string type, nlohmann::json payload = {});
std::string serialize_control_message(const ControlMessage& message);
std::optional<ControlMessage> parse_control_message(const std::string& line);

std::vector<std::uint8_t> serialize_voice_packet(const VoicePacket& packet);
std::optional<VoicePacket> parse_voice_packet(std::span<const std::uint8_t> data);

[[nodiscard]] bool is_voice_channel_kind(const std::string& kind);
[[nodiscard]] bool is_text_channel_kind(const std::string& kind);
[[nodiscard]] bool is_valid_role(const std::string& role);

}  // namespace harborchat::protocol
