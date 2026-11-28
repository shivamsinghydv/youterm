#include "ytmp/config/config.hpp"
#include "ytmp/config/toml.hpp"
#include "ytmp/common/string_utils.hpp"
#include "ytmp/common/logger.hpp"
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace ytmp {

std::string Config::get_audio_cache_dir() const {
    return (fs::path(cache_dir) / "audio").string();
}

std::string Config::get_playlist_cache_dir() const {
    return (fs::path(cache_dir) / "playlists").string();
}

std::string ConfigManager::expand_path(const std::string& path) {
    if (path.empty()) return "";
    if (path[0] == '~') {
        const char* home = std::getenv("HOME");
        if (home) {
            if (path.size() == 1) return std::string(home);
            if (path[1] == '/') return std::string(home) + path.substr(1);
        }
    }
    return path;
}

std::string ConfigManager::get_default_config_path() {
    const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
    if (xdg_config && *xdg_config) {
        return (fs::path(xdg_config) / "ytmp" / "config.toml").string();
    }
    return expand_path("~/.config/ytmp/config.toml");
}

static std::string find_executable_in_path(const std::string& name) {
    // Check direct path if contains slash
    if (name.find('/') != std::string::npos) {
        if (access(name.c_str(), X_OK) == 0) {
            return name;
        }
        return "";
    }

    // Common search dirs
    std::vector<std::string> search_dirs;
    const char* home = std::getenv("HOME");
    if (home) {
        search_dirs.push_back(std::string(home) + "/.local/bin");
        search_dirs.push_back(std::string(home) + "/.deno/bin");
    }

    const char* path_env = std::getenv("PATH");
    if (path_env) {
        auto parts = str_util::split(path_env, ':');
        search_dirs.insert(search_dirs.end(), parts.begin(), parts.end());
    }

    for (const auto& dir : search_dirs) {
        if (dir.empty()) continue;
        fs::path p = fs::path(dir) / name;
        if (access(p.c_str(), X_OK) == 0) {
            return p.string();
        }
    }
    return "";
}

Config ConfigManager::load_from_string(const std::string& content, const std::string& source_path) {
    Config cfg;
    cfg.config_path = source_path;
    cfg.cache_dir = expand_path("~/.cache/ytmp");

    // Detect deno default
    std::string default_deno = find_executable_in_path("deno");
    if (default_deno.empty()) {
        default_deno = expand_path("~/.deno/bin/deno");
    }
    cfg.deno_path = default_deno;

    TomlValue toml = TomlValue::parse_string(content);

    if (toml.contains("cookies_file")) {
        cfg.cookies_file = expand_path(toml["cookies_file"].as_string());
    }
    if (toml.contains("deno_path")) {
        cfg.deno_path = expand_path(toml["deno_path"].as_string());
    }
    if (toml.contains("cache_dir")) {
        cfg.cache_dir = expand_path(toml["cache_dir"].as_string());
    }
    if (toml.contains("max_cache_size")) {
        cfg.max_cache_size_bytes = str_util::parse_size(toml["max_cache_size"].as_string(), cfg.max_cache_size_bytes);
    }
    if (toml.contains("fallback_mode")) {
        cfg.fallback_mode = toml["fallback_mode"].as_bool(false);
    }
    if (toml.contains("visualizer_type")) {
        cfg.visualizer_type = toml["visualizer_type"].as_string("spectrum");
    }
    if (toml.contains("visualizer_look")) {
        cfg.visualizer_look = toml["visualizer_look"].as_string("blocks");
    }
    if (toml.contains("visualizer_fifo")) {
        cfg.visualizer_fifo = expand_path(toml["visualizer_fifo"].as_string(""));
    }

    // Playlists
    if (toml.contains("playlists") && toml["playlists"].is_array()) {
        for (const auto& item : toml["playlists"].as_array()) {
            if (item.is_table()) {
                PlaylistConfig p;
                p.name = item["name"].as_string();
                p.url = item["url"].as_string();
                if (!p.url.empty()) {
                    if (p.name.empty()) p.name = "Playlist " + std::to_string(cfg.playlists.size() + 1);
                    cfg.playlists.push_back(p);
                }
            }
        }
    }

    return cfg;
}

Config ConfigManager::load_from_file(const std::string& path) {
    std::string expanded = expand_path(path.empty() ? get_default_config_path() : path);
    if (!fs::exists(expanded)) {
        // Return default config
        Config cfg = load_from_string(generate_default_config(), expanded);
        return cfg;
    }

    std::ifstream file(expanded);
    if (!file.is_open()) {
        Logger::instance().error("Could not open config file: " + expanded);
        return load_from_string(generate_default_config(), expanded);
    }

    std::stringstream ss;
    ss << file.rdbuf();
    return load_from_string(ss.str(), expanded);
}

PreflightReport ConfigManager::run_preflight(const Config& config) {
    PreflightReport report;

    // 1. Check yt-dlp
    report.ytdl_path = find_executable_in_path("yt-dlp");
    if (report.ytdl_path.empty()) {
        report.ok = false;
        report.errors.push_back("yt-dlp not found in PATH or ~/.local/bin. Please install yt-dlp.");
    }

    // 2. Check mpv
    report.mpv_path = find_executable_in_path("mpv");
    if (report.mpv_path.empty()) {
        report.ok = false;
        report.errors.push_back("mpv not found in PATH. Please install mpv.");
    }

    // 3. Check deno
    std::string deno_check = config.deno_path;
    if (deno_check.empty() || access(deno_check.c_str(), X_OK) != 0) {
        deno_check = find_executable_in_path("deno");
    }
    if (deno_check.empty() || access(deno_check.c_str(), X_OK) != 0) {
        report.ok = false;
        report.errors.push_back("Deno binary not found at '" + config.deno_path + "'. Stream fetching requires Deno for YouTube JS challenges.");
    } else {
        report.deno_path = deno_check;
    }

    // 4. Check cookies file
    if (!config.cookies_file.empty()) {
        struct stat st;
        if (stat(config.cookies_file.c_str(), &st) != 0) {
            report.warnings.push_back("Cookies file configured at '" + config.cookies_file + "' does not exist or is unreadable.");
        } else {
            report.cookies_valid = true;
            // Security check: permissions wider than 0600
            if ((st.st_mode & 0077) != 0) {
                char mode_str[16];
                snprintf(mode_str, sizeof(mode_str), "%04o", st.st_mode & 0777);
                report.warnings.push_back("SECURITY WARNING: Cookies file '" + config.cookies_file +
                                         "' is group- or world-readable (mode " + mode_str +
                                         "). Run 'chmod 600 " + config.cookies_file + "' to secure it.");
                Logger::instance().warn("Cookies file has permissive permissions (" + std::string(mode_str) + "). Recommend chmod 600.");
            }
        }
    }

    // 5. Ensure cache directories exist
    try {
        fs::create_directories(config.get_audio_cache_dir());
        fs::create_directories(config.get_playlist_cache_dir());
    } catch (const std::exception& e) {
        report.warnings.push_back("Failed to create cache directory: " + std::string(e.what()));
    }

    return report;
}

std::string ConfigManager::generate_default_config() {
    return R"(# ytmp configuration file
# Default location: ~/.config/ytmp/config.toml

# Path to Netscape-format cookies file (optional, used for private playlists and fallback auth)
# cookies_file = "~/.config/ytmp/cookies.txt"

# Path to the deno binary (required for yt-dlp stream fetching)
deno_path = "/home/shivam/.deno/bin/deno"

# Cache directory and max cache size (default 2 GB with LRU eviction)
cache_dir = "~/.cache/ytmp"
max_cache_size = "2GB"

# Fallback mode: pipe yt-dlp -o - into mpv for tracks that fail to cache
fallback_mode = false

# YouTube Playlists
[[playlists]]
name = "Lofi Hip Hop Radio"
url = "https://www.youtube.com/playlist?list=PLofht4PTcKYnaH8w5zyJoiCTPBpXx7hCx"

[[playlists]]
name = "Synthwave / Chillwave"
url = "https://www.youtube.com/playlist?list=PLzcxunOM5WFI5S2_3r7wBydh5r_a-Jd1A"
)";
}

} // namespace ytmp
