#include "transport/MessageFraming.h"

namespace harborchat::transport {

std::string encode_line(const protocol::ControlMessage& message) {
    return protocol::serialize_control_message(message);
}

std::optional<protocol::ControlMessage> decode_line(const std::string& line) {
    return protocol::parse_control_message(line);
}

}  // namespace harborchat::transport
