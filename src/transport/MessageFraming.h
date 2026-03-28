#pragma once

#include <optional>
#include <string>

#include "protocol/Protocol.h"

namespace harborchat::transport {

std::string encode_line(const protocol::ControlMessage& message);
std::optional<protocol::ControlMessage> decode_line(const std::string& line);

}  // namespace harborchat::transport
