#include "app/PushToTalkBinding.h"

#include <array>
#include <cctype>

#include <windows.h>

namespace harborchat::app {
namespace {

constexpr std::uint32_t kMouseLeftButton = 1;
constexpr std::uint32_t kMouseRightButton = 2;
constexpr std::uint32_t kMouseMiddleButton = 3;
constexpr std::uint32_t kMouseX1Button = 4;
constexpr std::uint32_t kMouseX2Button = 5;

struct NamedBinding {
    std::string_view name;
    std::string_view canonical;
    PushToTalkBindingKind kind;
    PushToTalkMatchMode match_mode;
    std::uint32_t code;
};

constexpr auto kNamedBindings = std::to_array<NamedBinding>({
    {"Space", "Space", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_SPACE},
    {"Enter", "Enter", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_RETURN},
    {"NumpadEnter", "Enter", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_RETURN},
    {"Tab", "Tab", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_TAB},
    {"Backspace", "Backspace", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_BACK},
    {"Insert", "Insert", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_INSERT},
    {"Delete", "Delete", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_DELETE},
    {"Home", "Home", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_HOME},
    {"End", "End", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_END},
    {"PageUp", "PageUp", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_PRIOR},
    {"PageDown", "PageDown", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_NEXT},
    {"ArrowUp", "ArrowUp", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_UP},
    {"ArrowDown", "ArrowDown", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_DOWN},
    {"ArrowLeft", "ArrowLeft", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_LEFT},
    {"ArrowRight", "ArrowRight", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_RIGHT},
    {"Minus", "Minus", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_MINUS},
    {"Equal", "Equal", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_PLUS},
    {"BracketLeft", "BracketLeft", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_4},
    {"BracketRight", "BracketRight", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_6},
    {"Backslash", "Backslash", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_5},
    {"Semicolon", "Semicolon", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_1},
    {"Quote", "Quote", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_7},
    {"Comma", "Comma", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_COMMA},
    {"Period", "Period", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_PERIOD},
    {"Slash", "Slash", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_2},
    {"Backquote", "Backquote", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_OEM_3},
    {"CapsLock", "CapsLock", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_CAPITAL},
    {"NumLock", "NumLock", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_NUMLOCK},
    {"ScrollLock", "ScrollLock", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_SCROLL},
    {"PrintScreen", "PrintScreen", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_SNAPSHOT},
    {"Pause", "Pause", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_PAUSE},
    {"ContextMenu", "ContextMenu", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_APPS},
    {"Shift", "Shift", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_shift, VK_SHIFT},
    {"ShiftLeft", "Shift", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_shift, VK_SHIFT},
    {"ShiftRight", "Shift", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_shift, VK_SHIFT},
    {"Control", "Control", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_control, VK_CONTROL},
    {"ControlLeft", "Control", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_control, VK_CONTROL},
    {"ControlRight", "Control", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_control, VK_CONTROL},
    {"Alt", "Alt", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_alt, VK_MENU},
    {"AltLeft", "Alt", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_alt, VK_MENU},
    {"AltRight", "Alt", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_alt, VK_MENU},
    {"Meta", "Meta", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_meta, VK_LWIN},
    {"MetaLeft", "Meta", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_meta, VK_LWIN},
    {"MetaRight", "Meta", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::any_meta, VK_LWIN},
    {"NumpadAdd", "NumpadAdd", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_ADD},
    {"NumpadSubtract", "NumpadSubtract", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_SUBTRACT},
    {"NumpadMultiply", "NumpadMultiply", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_MULTIPLY},
    {"NumpadDivide", "NumpadDivide", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_DIVIDE},
    {"NumpadDecimal", "NumpadDecimal", PushToTalkBindingKind::keyboard, PushToTalkMatchMode::exact, VK_DECIMAL},
    {"MouseLeft", "MouseLeft", PushToTalkBindingKind::mouse, PushToTalkMatchMode::exact, kMouseLeftButton},
    {"MouseRight", "MouseRight", PushToTalkBindingKind::mouse, PushToTalkMatchMode::exact, kMouseRightButton},
    {"MouseMiddle", "MouseMiddle", PushToTalkBindingKind::mouse, PushToTalkMatchMode::exact, kMouseMiddleButton},
    {"Mouse4", "Mouse4", PushToTalkBindingKind::mouse, PushToTalkMatchMode::exact, kMouseX1Button},
    {"Mouse5", "Mouse5", PushToTalkBindingKind::mouse, PushToTalkMatchMode::exact, kMouseX2Button},
});

bool is_upper_alpha(char value) {
    return value >= 'A' && value <= 'Z';
}

bool is_lower_alpha(char value) {
    return value >= 'a' && value <= 'z';
}

char to_upper_ascii(char value) {
    return static_cast<char>(std::toupper(static_cast<unsigned char>(value)));
}

bool parse_positive_number(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }

    value = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        value = (value * 10) + (character - '0');
    }
    return true;
}

}  // namespace

PushToTalkBinding parse_push_to_talk_binding(std::string_view key) {
    for (const auto& binding : kNamedBindings) {
        if (binding.name == key) {
            return {
                .kind = binding.kind,
                .match_mode = binding.match_mode,
                .code = binding.code,
            };
        }
    }

    if (key.size() == 4 && key.starts_with("Key") && (is_upper_alpha(key[3]) || is_lower_alpha(key[3]))) {
        return {
            .kind = PushToTalkBindingKind::keyboard,
            .match_mode = PushToTalkMatchMode::exact,
            .code = static_cast<std::uint32_t>(to_upper_ascii(key[3])),
        };
    }

    if (key.size() == 6 && key.starts_with("Digit") && key[5] >= '0' && key[5] <= '9') {
        return {
            .kind = PushToTalkBindingKind::keyboard,
            .match_mode = PushToTalkMatchMode::exact,
            .code = static_cast<std::uint32_t>(key[5]),
        };
    }

    if (key.size() == 7 && key.starts_with("Numpad") && key[6] >= '0' && key[6] <= '9') {
        return {
            .kind = PushToTalkBindingKind::keyboard,
            .match_mode = PushToTalkMatchMode::exact,
            .code = static_cast<std::uint32_t>(VK_NUMPAD0 + (key[6] - '0')),
        };
    }

    if (!key.empty() && key[0] == 'F') {
        int function_index = 0;
        if (parse_positive_number(key.substr(1), function_index) && function_index >= 1 && function_index <= 24) {
            return {
                .kind = PushToTalkBindingKind::keyboard,
                .match_mode = PushToTalkMatchMode::exact,
                .code = static_cast<std::uint32_t>(VK_F1 + (function_index - 1)),
            };
        }
    }

    return {};
}

std::string canonical_push_to_talk_key(std::string_view key) {
    for (const auto& binding : kNamedBindings) {
        if (binding.name == key) {
            return std::string {binding.canonical};
        }
    }

    if (key.size() == 4 && key.starts_with("Key") && (is_upper_alpha(key[3]) || is_lower_alpha(key[3]))) {
        return std::string {"Key"} + to_upper_ascii(key[3]);
    }

    if (key.size() == 6 && key.starts_with("Digit") && key[5] >= '0' && key[5] <= '9') {
        return std::string {key};
    }

    if (key.size() == 7 && key.starts_with("Numpad") && key[6] >= '0' && key[6] <= '9') {
        return std::string {key};
    }

    if (!key.empty() && key[0] == 'F') {
        int function_index = 0;
        if (parse_positive_number(key.substr(1), function_index) && function_index >= 1 && function_index <= 24) {
            return std::string {key};
        }
    }

    return {};
}

bool is_valid_push_to_talk_key(std::string_view key) {
    return !canonical_push_to_talk_key(key).empty();
}

}  // namespace harborchat::app
