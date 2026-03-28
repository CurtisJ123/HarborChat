#include "ui_bridge/WebViewApp.h"

#include <atomic>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>
#include <webview/webview.h>
#include <windows.h>

#include "app/PushToTalkBinding.h"

namespace harborchat::ui_bridge {
namespace {

constexpr wchar_t kCloseHookProperty[] = L"HarborChatCloseHook";
constexpr wchar_t kAppIconResourceName[] = L"IDI_APP_ICON";

struct PushToTalkHookState {
    app::AppController* controller {};
    HHOOK keyboard_hook {};
    HHOOK mouse_hook {};
    std::atomic_bool enabled {false};
    std::atomic<UINT> binding_kind {static_cast<UINT>(app::PushToTalkBindingKind::none)};
    std::atomic<UINT> binding_code {0};
    std::atomic<UINT> binding_match_mode {static_cast<UINT>(app::PushToTalkMatchMode::exact)};
    std::atomic_bool pressed {false};
};

PushToTalkHookState* g_push_to_talk_hook_state = nullptr;

struct CloseHookState {
    app::AppController* controller {};
    PushToTalkHookState* push_to_talk {};
    WNDPROC previous_proc {};
    std::atomic_bool shutdown_started {false};
};

bool keyboard_binding_matches(const app::PushToTalkBinding& binding, const KBDLLHOOKSTRUCT& key_info) {
    if (binding.kind != app::PushToTalkBindingKind::keyboard || !binding.valid()) {
        return false;
    }

    const auto vk_code = key_info.vkCode;
    switch (binding.match_mode) {
    case app::PushToTalkMatchMode::exact:
        return vk_code == binding.code;
    case app::PushToTalkMatchMode::any_shift:
        return vk_code == VK_SHIFT || vk_code == VK_LSHIFT || vk_code == VK_RSHIFT;
    case app::PushToTalkMatchMode::any_control:
        return vk_code == VK_CONTROL || vk_code == VK_LCONTROL || vk_code == VK_RCONTROL;
    case app::PushToTalkMatchMode::any_alt:
        return vk_code == VK_MENU || vk_code == VK_LMENU || vk_code == VK_RMENU;
    case app::PushToTalkMatchMode::any_meta:
        return vk_code == VK_LWIN || vk_code == VK_RWIN;
    }

    return false;
}

std::optional<bool> mouse_binding_transition(const app::PushToTalkBinding& binding, WPARAM w_param, const MSLLHOOKSTRUCT& mouse_info) {
    if (binding.kind != app::PushToTalkBindingKind::mouse || !binding.valid()) {
        return std::nullopt;
    }

    switch (binding.code) {
    case 1:
        if (w_param == WM_LBUTTONDOWN) return true;
        if (w_param == WM_LBUTTONUP) return false;
        break;
    case 2:
        if (w_param == WM_RBUTTONDOWN) return true;
        if (w_param == WM_RBUTTONUP) return false;
        break;
    case 3:
        if (w_param == WM_MBUTTONDOWN) return true;
        if (w_param == WM_MBUTTONUP) return false;
        break;
    case 4:
        if (HIWORD(mouse_info.mouseData) == XBUTTON1) {
            if (w_param == WM_XBUTTONDOWN) return true;
            if (w_param == WM_XBUTTONUP) return false;
        }
        break;
    case 5:
        if (HIWORD(mouse_info.mouseData) == XBUTTON2) {
            if (w_param == WM_XBUTTONDOWN) return true;
            if (w_param == WM_XBUTTONUP) return false;
        }
        break;
    default:
        break;
    }

    return std::nullopt;
}

void set_push_to_talk_pressed(app::AppController* controller, bool pressed) {
    if (controller == nullptr) {
        return;
    }

    (void)controller->set_push_to_talk_pressed({{"pressed", pressed}});
}

void update_push_to_talk_hook_state(PushToTalkHookState& hook_state, const nlohmann::json& state) {
    const auto settings = state.value("settings", nlohmann::json::object());
    const auto enabled = settings.value("pushToTalkEnabled", false);
    const auto binding = app::parse_push_to_talk_binding(settings.value("pushToTalkKey", std::string {"KeyV"}));
    const auto previous_enabled = hook_state.enabled.exchange(enabled);
    const auto previous_kind = hook_state.binding_kind.exchange(static_cast<UINT>(binding.kind));
    const auto previous_code = hook_state.binding_code.exchange(binding.code);
    const auto previous_match_mode = hook_state.binding_match_mode.exchange(static_cast<UINT>(binding.match_mode));

    if (hook_state.pressed.load()
        && (!enabled
            || !binding.valid()
            || previous_kind != static_cast<UINT>(binding.kind)
            || previous_code != binding.code
            || previous_match_mode != static_cast<UINT>(binding.match_mode)
            || !previous_enabled)) {
        hook_state.pressed = false;
        set_push_to_talk_pressed(hook_state.controller, false);
    }
}

LRESULT CALLBACK push_to_talk_keyboard_proc(int code, WPARAM w_param, LPARAM l_param) {
    if (code == HC_ACTION && g_push_to_talk_hook_state != nullptr) {
        const auto enabled = g_push_to_talk_hook_state->enabled.load();
        const auto* key_info = reinterpret_cast<KBDLLHOOKSTRUCT*>(l_param);
        const app::PushToTalkBinding binding {
            .kind = static_cast<app::PushToTalkBindingKind>(g_push_to_talk_hook_state->binding_kind.load()),
            .match_mode = static_cast<app::PushToTalkMatchMode>(g_push_to_talk_hook_state->binding_match_mode.load()),
            .code = g_push_to_talk_hook_state->binding_code.load(),
        };
        if (enabled && key_info != nullptr && keyboard_binding_matches(binding, *key_info)) {
            const auto is_key_down = w_param == WM_KEYDOWN || w_param == WM_SYSKEYDOWN;
            const auto is_key_up = w_param == WM_KEYUP || w_param == WM_SYSKEYUP;

            if (is_key_down) {
                if (!g_push_to_talk_hook_state->pressed.exchange(true)) {
                    set_push_to_talk_pressed(g_push_to_talk_hook_state->controller, true);
                }
            } else if (is_key_up) {
                if (g_push_to_talk_hook_state->pressed.exchange(false)) {
                    set_push_to_talk_pressed(g_push_to_talk_hook_state->controller, false);
                }
            }
        }
    }

    return CallNextHookEx(g_push_to_talk_hook_state != nullptr ? g_push_to_talk_hook_state->keyboard_hook : nullptr, code, w_param, l_param);
}

LRESULT CALLBACK push_to_talk_mouse_proc(int code, WPARAM w_param, LPARAM l_param) {
    if (code == HC_ACTION && g_push_to_talk_hook_state != nullptr) {
        const auto enabled = g_push_to_talk_hook_state->enabled.load();
        const auto* mouse_info = reinterpret_cast<MSLLHOOKSTRUCT*>(l_param);
        const app::PushToTalkBinding binding {
            .kind = static_cast<app::PushToTalkBindingKind>(g_push_to_talk_hook_state->binding_kind.load()),
            .match_mode = static_cast<app::PushToTalkMatchMode>(g_push_to_talk_hook_state->binding_match_mode.load()),
            .code = g_push_to_talk_hook_state->binding_code.load(),
        };
        if (enabled && mouse_info != nullptr) {
            const auto transition = mouse_binding_transition(binding, w_param, *mouse_info);
            if (transition.has_value()) {
                if (*transition) {
                    if (!g_push_to_talk_hook_state->pressed.exchange(true)) {
                        set_push_to_talk_pressed(g_push_to_talk_hook_state->controller, true);
                    }
                } else if (g_push_to_talk_hook_state->pressed.exchange(false)) {
                    set_push_to_talk_pressed(g_push_to_talk_hook_state->controller, false);
                }
            }
        }
    }

    return CallNextHookEx(g_push_to_talk_hook_state != nullptr ? g_push_to_talk_hook_state->mouse_hook : nullptr, code, w_param, l_param);
}

void install_push_to_talk_hook(PushToTalkHookState& hook_state) {
    hook_state.keyboard_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &push_to_talk_keyboard_proc, GetModuleHandleW(nullptr), 0);
    hook_state.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, &push_to_talk_mouse_proc, GetModuleHandleW(nullptr), 0);
    if (hook_state.keyboard_hook != nullptr || hook_state.mouse_hook != nullptr) {
        g_push_to_talk_hook_state = &hook_state;
    }
}

void uninstall_push_to_talk_hook(PushToTalkHookState& hook_state) {
    if (hook_state.pressed.exchange(false)) {
        set_push_to_talk_pressed(hook_state.controller, false);
    }

    if (hook_state.keyboard_hook != nullptr) {
        UnhookWindowsHookEx(hook_state.keyboard_hook);
        hook_state.keyboard_hook = nullptr;
    }
    if (hook_state.mouse_hook != nullptr) {
        UnhookWindowsHookEx(hook_state.mouse_hook);
        hook_state.mouse_hook = nullptr;
    }

    hook_state.enabled = false;
    hook_state.binding_kind = static_cast<UINT>(app::PushToTalkBindingKind::none);
    hook_state.binding_code = 0;
    hook_state.binding_match_mode = static_cast<UINT>(app::PushToTalkMatchMode::exact);
    if (g_push_to_talk_hook_state == &hook_state) {
        g_push_to_talk_hook_state = nullptr;
    }
}

std::filesystem::path executable_directory() {
    std::wstring buffer(MAX_PATH, L'\0');
    const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return std::filesystem::path(buffer).parent_path();
}

std::string percent_encode(std::string value) {
    std::string encoded;
    encoded.reserve(value.size());
    for (const char character : value) {
        switch (character) {
        case ' ':
            encoded += "%20";
            break;
        case '\\':
            encoded += '/';
            break;
        default:
            encoded += character;
            break;
        }
    }
    return encoded;
}

std::string file_url(const std::filesystem::path& path) {
    return "file:///" + percent_encode(path.string());
}

nlohmann::json parse_payload(const std::string& request) {
    if (request.empty()) {
        return nlohmann::json::object();
    }

    auto parsed = nlohmann::json::parse(request, nullptr, false);
    if (parsed.is_discarded()) {
        return nlohmann::json::object();
    }

    if (parsed.is_array()) {
        if (parsed.empty()) {
            return nlohmann::json::object();
        }

        if (parsed.size() == 1) {
            parsed = parsed.front();
        }
    }

    if (parsed.is_string()) {
        const auto inner = nlohmann::json::parse(parsed.get<std::string>(), nullptr, false);
        if (!inner.is_discarded()) {
            return inner;
        }
    }

    return parsed;
}

template <typename Handler>
void bind_json(webview::webview& window, const char* name, Handler&& handler) {
    window.bind(name, [handler = std::forward<Handler>(handler)](const std::string& request) {
        return handler(parse_payload(request)).dump();
    });
}

void shutdown_controller_once(CloseHookState* state) {
    if (state == nullptr || state->controller == nullptr) {
        return;
    }

    if (state->shutdown_started.exchange(true)) {
        return;
    }

    if (state->push_to_talk != nullptr) {
        uninstall_push_to_talk_hook(*state->push_to_talk);
    }
    state->controller->clear_ui_callbacks();
    state->controller->shutdown();
}

LRESULT CALLBACK close_hook_wndproc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    auto* state = static_cast<CloseHookState*>(GetPropW(hwnd, kCloseHookProperty));
    if (state == nullptr || state->previous_proc == nullptr) {
        return DefWindowProcW(hwnd, message, w_param, l_param);
    }

    if (message == WM_CLOSE || message == WM_DESTROY) {
        shutdown_controller_once(state);
    }

    const auto result = CallWindowProcW(state->previous_proc, hwnd, message, w_param, l_param);
    if (message == WM_NCDESTROY) {
        RemovePropW(hwnd, kCloseHookProperty);
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(state->previous_proc));
        state->previous_proc = nullptr;
    }
    return result;
}

void install_close_hook(webview::webview& window, app::AppController& controller, PushToTalkHookState& push_to_talk, CloseHookState& state) {
    const auto native_window = window.window();
    if (!native_window.ok()) {
        return;
    }

    auto* hwnd = static_cast<HWND>(native_window.value());
    if (hwnd == nullptr) {
        return;
    }

    state.controller = &controller;
    state.push_to_talk = &push_to_talk;
    SetLastError(ERROR_SUCCESS);
    const auto previous = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&close_hook_wndproc)));
    if (previous == nullptr && GetLastError() != ERROR_SUCCESS) {
        return;
    }

    state.previous_proc = previous;
    SetPropW(hwnd, kCloseHookProperty, &state);
}

void install_window_icon(webview::webview& window) {
    const auto native_window = window.window();
    if (!native_window.ok()) {
        return;
    }

    auto* hwnd = static_cast<HWND>(native_window.value());
    if (hwnd == nullptr) {
        return;
    }

    const auto instance = GetModuleHandleW(nullptr);
    const auto big_icon = static_cast<HICON>(LoadImageW(
        instance,
        kAppIconResourceName,
        IMAGE_ICON,
        GetSystemMetrics(SM_CXICON),
        GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    const auto small_icon = static_cast<HICON>(LoadImageW(
        instance,
        kAppIconResourceName,
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));

    if (big_icon == nullptr && small_icon == nullptr) {
        return;
    }

    if (big_icon != nullptr) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big_icon));
        SetClassLongPtrW(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(big_icon));
    }

    if (small_icon != nullptr) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small_icon));
        SetClassLongPtrW(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(small_icon));
    }
}

}  // namespace

int WebViewApp::run(app::AppController& controller) {
    const auto index_path = executable_directory() / "ui" / "index.html";
    if (!std::filesystem::exists(index_path)) {
        throw std::runtime_error("UI assets are missing next to the executable.");
    }

    webview::webview window(false, nullptr);
    window.set_title("HarborChat");
    window.set_size(1280, 720, WEBVIEW_HINT_NONE);
    install_window_icon(window);
    PushToTalkHookState push_to_talk_hook_state {.controller = &controller};
    CloseHookState close_hook_state;
    install_push_to_talk_hook(push_to_talk_hook_state);
    install_close_hook(window, controller, push_to_talk_hook_state, close_hook_state);

    controller.set_ui_callbacks({
        .state_changed =
            [&window, &push_to_talk_hook_state](const nlohmann::json& state) {
                update_push_to_talk_hook_state(push_to_talk_hook_state, state);
                const auto script = "window.harborchat && window.harborchat.receiveState(" + state.dump() + ");";
                window.dispatch([&window, script]() {
                    window.eval(script);
                });
            },
    });
    update_push_to_talk_hook_state(push_to_talk_hook_state, controller.get_app_state());

    bind_json(window, "hostServer", [&controller](const nlohmann::json& payload) {
        return controller.host_server(payload);
    });
    bind_json(window, "joinServer", [&controller](const nlohmann::json& payload) {
        return controller.join_server(payload);
    });
    bind_json(window, "disconnect", [&controller](const nlohmann::json&) {
        return controller.disconnect();
    });
    bind_json(window, "createVoiceChannel", [&controller](const nlohmann::json& payload) {
        return controller.create_voice_channel(payload);
    });
    bind_json(window, "createTextChannel", [&controller](const nlohmann::json& payload) {
        return controller.create_text_channel(payload);
    });
    bind_json(window, "renameChannel", [&controller](const nlohmann::json& payload) {
        return controller.rename_channel(payload);
    });
    bind_json(window, "setChannelPermissions", [&controller](const nlohmann::json& payload) {
        return controller.set_channel_permissions(payload);
    });
    bind_json(window, "joinVoiceChannel", [&controller](const nlohmann::json& payload) {
        return controller.join_voice_channel(payload);
    });
    bind_json(window, "setNickname", [&controller](const nlohmann::json& payload) {
        return controller.set_nickname(payload);
    });
    bind_json(window, "saveSettings", [&controller](const nlohmann::json& payload) {
        return controller.save_settings(payload);
    });
    bind_json(window, "sendTextMessage", [&controller](const nlohmann::json& payload) {
        return controller.send_text_message(payload);
    });
    bind_json(window, "setMute", [&controller](const nlohmann::json& payload) {
        return controller.set_mute(payload);
    });
    bind_json(window, "setDeafen", [&controller](const nlohmann::json& payload) {
        return controller.set_deafen(payload);
    });
    bind_json(window, "setPushToTalkPressed", [&controller](const nlohmann::json& payload) {
        return controller.set_push_to_talk_pressed(payload);
    });
    bind_json(window, "setMicTest", [&controller](const nlohmann::json& payload) {
        return controller.set_mic_test(payload);
    });
    bind_json(window, "setUserVolume", [&controller](const nlohmann::json& payload) {
        return controller.set_user_volume(payload);
    });
    bind_json(window, "setServerSettings", [&controller](const nlohmann::json& payload) {
        return controller.set_server_settings(payload);
    });
    bind_json(window, "manageHostProfile", [&controller](const nlohmann::json& payload) {
        return controller.manage_host_profile(payload);
    });
    bind_json(window, "adminSetMemberState", [&controller](const nlohmann::json& payload) {
        return controller.admin_set_member_state(payload);
    });
    bind_json(window, "adminMoveMember", [&controller](const nlohmann::json& payload) {
        return controller.admin_move_member(payload);
    });
    bind_json(window, "adminSetMemberRole", [&controller](const nlohmann::json& payload) {
        return controller.admin_set_member_role(payload);
    });
    bind_json(window, "adminKickMember", [&controller](const nlohmann::json& payload) {
        return controller.admin_kick_member(payload);
    });
    bind_json(window, "adminBanMember", [&controller](const nlohmann::json& payload) {
        return controller.admin_ban_member(payload);
    });
    bind_json(window, "adminUnbanNickname", [&controller](const nlohmann::json& payload) {
        return controller.admin_unban_nickname(payload);
    });
    bind_json(window, "listAudioDevices", [&controller](const nlohmann::json&) {
        return controller.list_audio_devices();
    });
    bind_json(window, "setInputDevice", [&controller](const nlohmann::json& payload) {
        return controller.set_input_device(payload);
    });
    bind_json(window, "setOutputDevice", [&controller](const nlohmann::json& payload) {
        return controller.set_output_device(payload);
    });
    bind_json(window, "getLiveAudioState", [&controller](const nlohmann::json&) {
        return controller.get_live_audio_state();
    });
    bind_json(window, "getAppState", [&controller](const nlohmann::json&) {
        return controller.get_app_state();
    });

    window.navigate(file_url(index_path));
    window.run();
    uninstall_push_to_talk_hook(push_to_talk_hook_state);
    controller.clear_ui_callbacks();
    controller.shutdown();
    return 0;
}

}  // namespace harborchat::ui_bridge
