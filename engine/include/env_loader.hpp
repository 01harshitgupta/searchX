#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

#include "url.hpp"

namespace searchx {

/**
 * Minimal .env file loader (KEY=VALUE, ignores blank lines and # comments).
 * Existing process environment variables take precedence over .env values.
 * Never logs or prints secret values.
 */
class EnvConfig {
public:
    static EnvConfig load(const std::filesystem::path& env_path) {
        EnvConfig cfg;
        std::ifstream in(env_path);
        if (!in) return cfg;

        std::string line;
        while (std::getline(in, line)) {
            std::string trimmed = url::trim_ascii(line);
            if (trimmed.empty() || trimmed.front() == '#') continue;
            const auto eq = trimmed.find('=');
            if (eq == std::string::npos) continue;
            std::string key = url::trim_ascii(std::string_view(trimmed).substr(0, eq));
            std::string val = url::trim_ascii(std::string_view(trimmed).substr(eq + 1));
            if (val.size() >= 2 &&
                ((val.front() == '"' && val.back() == '"') ||
                 (val.front() == '\'' && val.back() == '\''))) {
                val = val.substr(1, val.size() - 2);
            }
            if (!key.empty()) {
                cfg.values_[std::move(key)] = std::move(val);
            }
        }
        return cfg;
    }

    [[nodiscard]] std::string get(const std::string& key, const std::string& fallback = "") const {
        if (const char* env_val = std::getenv(key.c_str()); env_val && *env_val != '\0') {
            return std::string(env_val);
        }
        if (auto it = values_.find(key); it != values_.end()) {
            return it->second;
        }
        return fallback;
    }

private:
    std::unordered_map<std::string, std::string> values_;
};

} // namespace searchx
