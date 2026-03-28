#include "config/AppConfig.h"

#include <cstdlib>
#include <fstream>

namespace harborchat::config {

void to_json(nlohmann::json& json, const RecentServer& value) {
    json = {
        {"label", value.label},
        {"host", value.host},
        {"port", value.port},
        {"passwordProtected", value.password_protected},
    };
}

void from_json(const nlohmann::json& json, RecentServer& value) {
    json.at("label").get_to(value.label);
    json.at("host").get_to(value.host);
    json.at("port").get_to(value.port);
    if (json.contains("passwordProtected")) {
        json.at("passwordProtected").get_to(value.password_protected);
    }
}

void to_json(nlohmann::json& json, const StoredAppConfig& value) {
    json = {
        {"nickname", value.nickname},
        {"clientSecret", value.client_secret},
        {"inputDeviceId", value.input_device_id},
        {"outputDeviceId", value.output_device_id},
        {"theme", value.theme},
        {"pushToTalkEnabled", value.push_to_talk_enabled},
        {"pushToTalkKey", value.push_to_talk_key},
        {"setupComplete", value.setup_complete},
        {"recentServers", value.recent_servers},
        {"lastHostPort", value.last_host_port},
        {"lastServerName", value.last_server_name},
        {"lastServerPasswordEnabled", value.last_server_password_enabled},
        {"lastHostProfileId", value.last_host_profile_id},
    };
}

void from_json(const nlohmann::json& json, StoredAppConfig& value) {
    if (json.contains("nickname")) {
        json.at("nickname").get_to(value.nickname);
    }
    if (json.contains("clientSecret")) {
        json.at("clientSecret").get_to(value.client_secret);
    }
    if (json.contains("inputDeviceId")) {
        json.at("inputDeviceId").get_to(value.input_device_id);
    }
    if (json.contains("outputDeviceId")) {
        json.at("outputDeviceId").get_to(value.output_device_id);
    }
    if (json.contains("theme")) {
        json.at("theme").get_to(value.theme);
    }
    if (json.contains("pushToTalkEnabled")) {
        json.at("pushToTalkEnabled").get_to(value.push_to_talk_enabled);
    }
    if (json.contains("pushToTalkKey")) {
        json.at("pushToTalkKey").get_to(value.push_to_talk_key);
    }
    if (json.contains("setupComplete")) {
        json.at("setupComplete").get_to(value.setup_complete);
    }
    if (json.contains("recentServers")) {
        json.at("recentServers").get_to(value.recent_servers);
    }
    if (json.contains("lastHostPort")) {
        json.at("lastHostPort").get_to(value.last_host_port);
    }
    if (json.contains("lastServerName")) {
        json.at("lastServerName").get_to(value.last_server_name);
    }
    if (json.contains("lastServerPasswordEnabled")) {
        json.at("lastServerPasswordEnabled").get_to(value.last_server_password_enabled);
    }
    if (json.contains("lastHostProfileId")) {
        json.at("lastHostProfileId").get_to(value.last_host_profile_id);
    }
}

ConfigStore::ConfigStore(std::filesystem::path base_directory)
    : base_directory_(std::move(base_directory)) {}

StoredAppConfig ConfigStore::load() const {
    StoredAppConfig config;
    const auto path = config_path();
    if (!std::filesystem::exists(path)) {
        return config;
    }

    try {
        std::ifstream input(path);
        if (!input.is_open()) {
            return config;
        }

        nlohmann::json json;
        input >> json;
        config = json.get<StoredAppConfig>();
        if (!json.contains("theme")) {
            config.theme = "discord";
        }
        if (!json.contains("pushToTalkKey")) {
            config.push_to_talk_key = "KeyV";
        }
        if (!json.contains("setupComplete")) {
            config.setup_complete = true;
        }
    } catch (...) {
    }

    return config;
}

bool ConfigStore::save(const StoredAppConfig& config) const {
    try {
        std::filesystem::create_directories(base_directory_);
        std::ofstream output(config_path(), std::ios::trunc);
        if (!output.is_open()) {
            return false;
        }

        output << nlohmann::json(config).dump(2);
        return true;
    } catch (...) {
        return false;
    }
}

const std::filesystem::path& ConfigStore::base_directory() const {
    return base_directory_;
}

std::filesystem::path ConfigStore::config_path() const {
    return base_directory_ / "settings.json";
}

std::filesystem::path ConfigStore::default_config_directory() {
    if (const auto* appdata = std::getenv("APPDATA"); appdata != nullptr && *appdata != '\0') {
        return std::filesystem::path(appdata) / "HarborChat";
    }

    return std::filesystem::current_path() / ".harborchat";
}

}  // namespace harborchat::config
