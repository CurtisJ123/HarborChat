#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace harborchat::config {

struct RecentServer {
    std::string label;
    std::string host;
    std::uint16_t port {41000};
    bool password_protected {};
};

struct StoredAppConfig {
    std::string nickname {"Guest"};
    std::string client_secret;
    std::string input_device_id;
    std::string output_device_id;
    std::string theme {"discord"};
    bool push_to_talk_enabled {};
    std::string push_to_talk_key {"KeyV"};
    bool setup_complete {};
    std::vector<RecentServer> recent_servers;
    std::uint16_t last_host_port {41000};
    std::string last_server_name {"HarborChat"};
    bool last_server_password_enabled {};
    std::string last_host_profile_id;
};

void to_json(nlohmann::json& json, const RecentServer& value);
void from_json(const nlohmann::json& json, RecentServer& value);

void to_json(nlohmann::json& json, const StoredAppConfig& value);
void from_json(const nlohmann::json& json, StoredAppConfig& value);

class ConfigStore {
  public:
    explicit ConfigStore(std::filesystem::path base_directory = default_config_directory());

    [[nodiscard]] StoredAppConfig load() const;
    [[nodiscard]] bool save(const StoredAppConfig& config) const;

    [[nodiscard]] const std::filesystem::path& base_directory() const;
    [[nodiscard]] std::filesystem::path config_path() const;

    static std::filesystem::path default_config_directory();

  private:
    std::filesystem::path base_directory_;
};

}  // namespace harborchat::config
