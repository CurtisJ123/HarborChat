#include "protocol/Protocol.h"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace harborchat::protocol {
namespace {

template <typename Integer>
void append_big_endian(std::vector<std::uint8_t>& output, Integer value) {
    for (int shift = static_cast<int>(sizeof(Integer) * 8) - 8; shift >= 0; shift -= 8) {
        output.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFF));
    }
}

template <typename Integer>
std::optional<Integer> read_big_endian(std::span<const std::uint8_t> data, std::size_t offset) {
    if (offset + sizeof(Integer) > data.size()) {
        return std::nullopt;
    }

    Integer value {};
    for (std::size_t index = 0; index < sizeof(Integer); ++index) {
        value = static_cast<Integer>((value << 8) | data[offset + index]);
    }

    return value;
}

}  // namespace

void to_json(nlohmann::json& json, const ChannelRolePermission& value) {
    json = {
        {"role", value.role},
        {"canRead", value.can_read},
        {"canWrite", value.can_write},
    };
}

void from_json(const nlohmann::json& json, ChannelRolePermission& value) {
    if (json.contains("role")) {
        json.at("role").get_to(value.role);
    }
    value.can_read = json.value("canRead", true);
    value.can_write = json.value("canWrite", value.can_read);
}

void to_json(nlohmann::json& json, const ChannelSummary& value) {
    json = {
        {"id", value.id},
        {"name", value.name},
        {"kind", value.kind},
        {"memberCount", value.member_count},
        {"canRead", value.can_read},
        {"canWrite", value.can_write},
        {"permissions", value.permissions},
    };
}

void from_json(const nlohmann::json& json, ChannelSummary& value) {
    json.at("id").get_to(value.id);
    json.at("name").get_to(value.name);
    if (json.contains("kind")) {
        json.at("kind").get_to(value.kind);
    }
    json.at("memberCount").get_to(value.member_count);
    value.can_read = json.value("canRead", true);
    value.can_write = json.value("canWrite", value.can_read);
    if (json.contains("permissions")) {
        json.at("permissions").get_to(value.permissions);
    }
}

void to_json(nlohmann::json& json, const TextMessage& value) {
    json = {
        {"id", value.id},
        {"channelId", value.channel_id},
        {"authorSessionId", value.author_session_id},
        {"authorNickname", value.author_nickname},
        {"content", value.content},
        {"sentAtMs", value.sent_at_ms},
    };
}

void from_json(const nlohmann::json& json, TextMessage& value) {
    json.at("id").get_to(value.id);
    json.at("channelId").get_to(value.channel_id);
    json.at("authorSessionId").get_to(value.author_session_id);
    json.at("authorNickname").get_to(value.author_nickname);
    json.at("content").get_to(value.content);
    json.at("sentAtMs").get_to(value.sent_at_ms);
}

void to_json(nlohmann::json& json, const MemberState& value) {
    json = {
        {"sessionId", value.session_id},
        {"nickname", value.nickname},
        {"role", value.role},
        {"channelId", value.channel_id},
        {"muted", value.muted},
        {"deafened", value.deafened},
        {"speaking", value.speaking},
        {"isAdmin", value.is_admin},
    };
}

void from_json(const nlohmann::json& json, MemberState& value) {
    json.at("sessionId").get_to(value.session_id);
    json.at("nickname").get_to(value.nickname);
    if (json.contains("role")) {
        json.at("role").get_to(value.role);
    } else {
        value.role = json.value("isAdmin", false) ? std::string {kRoleHost} : std::string {kRoleMember};
    }
    json.at("channelId").get_to(value.channel_id);
    json.at("muted").get_to(value.muted);
    json.at("deafened").get_to(value.deafened);
    json.at("speaking").get_to(value.speaking);
    if (json.contains("isAdmin")) {
        json.at("isAdmin").get_to(value.is_admin);
    }
}

void to_json(nlohmann::json& json, const ServerSnapshot& value) {
    json = {
        {"serverName", value.server_name},
        {"passwordProtected", value.password_protected},
        {"selfSessionId", value.self_session_id},
        {"channels", value.channels},
        {"members", value.members},
        {"messages", value.messages},
        {"bannedNicknames", value.banned_nicknames},
    };
}

void from_json(const nlohmann::json& json, ServerSnapshot& value) {
    json.at("serverName").get_to(value.server_name);
    json.at("passwordProtected").get_to(value.password_protected);
    json.at("selfSessionId").get_to(value.self_session_id);
    json.at("channels").get_to(value.channels);
    json.at("members").get_to(value.members);
    if (json.contains("messages")) {
        json.at("messages").get_to(value.messages);
    }
    if (json.contains("bannedNicknames")) {
        json.at("bannedNicknames").get_to(value.banned_nicknames);
    }
}

void to_json(nlohmann::json& json, const ServerConfig& value) {
    json = {
        {"serverName", value.server_name},
        {"bindAddress", value.bind_address},
        {"port", value.port},
        {"password", value.password},
        {"storageDirectory", value.storage_directory},
    };
}

void from_json(const nlohmann::json& json, ServerConfig& value) {
    json.at("serverName").get_to(value.server_name);
    json.at("bindAddress").get_to(value.bind_address);
    json.at("port").get_to(value.port);
    if (json.contains("password")) {
        json.at("password").get_to(value.password);
    }
    if (json.contains("storageDirectory")) {
        json.at("storageDirectory").get_to(value.storage_directory);
    }
}

void to_json(nlohmann::json& json, const ClientConfig& value) {
    json = {
        {"host", value.host},
        {"port", value.port},
        {"nickname", value.nickname},
        {"clientId", value.client_id},
        {"password", value.password},
        {"udpPort", value.udp_port},
    };
}

void from_json(const nlohmann::json& json, ClientConfig& value) {
    json.at("host").get_to(value.host);
    json.at("port").get_to(value.port);
    json.at("nickname").get_to(value.nickname);
    if (json.contains("clientId")) {
        json.at("clientId").get_to(value.client_id);
    }
    if (json.contains("password")) {
        json.at("password").get_to(value.password);
    }
    if (json.contains("udpPort")) {
        json.at("udpPort").get_to(value.udp_port);
    }
}

void to_json(nlohmann::json& json, const ControlMessage& value) {
    json = {
        {"type", value.type},
        {"payload", value.payload},
    };
}

void from_json(const nlohmann::json& json, ControlMessage& value) {
    json.at("type").get_to(value.type);
    if (json.contains("payload")) {
        value.payload = json.at("payload");
    } else {
        value.payload = nlohmann::json::object();
    }
}

ControlMessage make_message(std::string type, nlohmann::json payload) {
    return ControlMessage {std::move(type), std::move(payload)};
}

std::string serialize_control_message(const ControlMessage& message) {
    nlohmann::json json = message;
    return json.dump() + "\n";
}

std::optional<ControlMessage> parse_control_message(const std::string& line) {
    if (line.empty()) {
        return std::nullopt;
    }

    try {
        const auto trimmed = std::string_view(line).substr(0, line.find_last_not_of("\r\n") + 1);
        auto json = nlohmann::json::parse(trimmed);
        return json.get<ControlMessage>();
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::uint8_t> serialize_voice_packet(const VoicePacket& packet) {
    std::vector<std::uint8_t> output;
    output.reserve(32 + packet.opus_payload.size());

    append_big_endian<std::uint64_t>(output, packet.sender_session_id);
    append_big_endian<std::uint64_t>(output, packet.channel_id);
    append_big_endian<std::uint32_t>(output, packet.sequence);
    append_big_endian<std::uint32_t>(output, packet.timestamp);
    append_big_endian<std::uint16_t>(output, static_cast<std::uint16_t>(packet.opus_payload.size()));
    output.insert(output.end(), packet.opus_payload.begin(), packet.opus_payload.end());

    return output;
}

std::optional<VoicePacket> parse_voice_packet(std::span<const std::uint8_t> data) {
    constexpr std::size_t kHeaderSize = sizeof(std::uint64_t) * 2 + sizeof(std::uint32_t) * 2 + sizeof(std::uint16_t);
    if (data.size() < kHeaderSize) {
        return std::nullopt;
    }

    VoicePacket packet;
    packet.sender_session_id = *read_big_endian<std::uint64_t>(data, 0);
    packet.channel_id = *read_big_endian<std::uint64_t>(data, 8);
    packet.sequence = *read_big_endian<std::uint32_t>(data, 16);
    packet.timestamp = *read_big_endian<std::uint32_t>(data, 20);

    const auto payload_size = *read_big_endian<std::uint16_t>(data, 24);
    if (kHeaderSize + payload_size != data.size()) {
        return std::nullopt;
    }

    packet.opus_payload.assign(data.begin() + static_cast<std::ptrdiff_t>(kHeaderSize), data.end());
    return packet;
}

bool is_voice_channel_kind(const std::string& kind) {
    return kind == kChannelKindVoice;
}

bool is_text_channel_kind(const std::string& kind) {
    return kind == kChannelKindText;
}

bool is_valid_role(const std::string& role) {
    return role == kRoleHost || role == kRoleModerator || role == kRoleMember || role == kRoleGuest;
}

}  // namespace harborchat::protocol
