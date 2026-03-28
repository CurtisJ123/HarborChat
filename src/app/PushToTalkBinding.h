#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace harborchat::app {

enum class PushToTalkBindingKind : std::uint8_t {
    none = 0,
    keyboard = 1,
    mouse = 2,
};

enum class PushToTalkMatchMode : std::uint8_t {
    exact = 0,
    any_shift = 1,
    any_control = 2,
    any_alt = 3,
    any_meta = 4,
};

struct PushToTalkBinding {
    PushToTalkBindingKind kind {PushToTalkBindingKind::none};
    PushToTalkMatchMode match_mode {PushToTalkMatchMode::exact};
    std::uint32_t code {};

    [[nodiscard]] bool valid() const {
        return kind != PushToTalkBindingKind::none && code != 0;
    }
};

[[nodiscard]] PushToTalkBinding parse_push_to_talk_binding(std::string_view key);
[[nodiscard]] std::string canonical_push_to_talk_key(std::string_view key);
[[nodiscard]] bool is_valid_push_to_talk_key(std::string_view key);

}  // namespace harborchat::app
