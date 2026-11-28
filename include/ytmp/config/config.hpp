#pragma once

#include "ytmp/common/types.hpp"
#include <string>
#include <vector>
#include <cstdint>

namespace ytmp {

struct PlaylistConfig {
    std::string name;
    std::string url;
};

struct Config {
    std::vector<PlaylistConfig> playlists;
    std::string cookies_file;
    std::string deno_path;
    std::string cache_dir;
    uint64_t max_cache_size_bytes = 2ULL * 1024 * 1024 * 1024; // 2 GB default
    bool fallback_mode = false;
    std::string config_path;

    // Visualizer configuration
    std::string visualizer_type = "spectrum";
    std::string visualizer_look = "blocks";
    std::string visualizer_fifo;

    std::string get_audio_cache_dir() const;
    std::string get_playlist_cache_dir() const;
};

struct PreflightReport {
    bool ok = true;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    std::string ytdl_path;
    std::string mpv_path;
    std::string deno_path;
    bool cookies_valid = false;
};

class ConfigManager {
public:
    static std::string expand_path(const std::string& path);
    static std::string get_default_config_path();

    static Config load_from_file(const std::string& path);
    static Config load_from_string(const std::string& content, const std::string& source_path = "");

    static PreflightReport run_preflight(const Config& config);

    static std::string generate_default_config();
};

} // namespace ytmp
