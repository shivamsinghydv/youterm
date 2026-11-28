#include "ytmp/config/config.hpp"
#include "ytmp/config/toml.hpp"
#include "ytmp/common/string_utils.hpp"
#include <cassert>
#include <iostream>
#include <functional>

void register_test(const std::string& name, std::function<void()> func);

static void test_toml_parsing() {
    std::string toml_data = R"(
# Sample TOML config
cookies_file = "/tmp/test_cookies.txt"
deno_path = "/usr/bin/deno"
cache_dir = "/tmp/ytmp_cache"
max_cache_size = "1.5GB"
fallback_mode = true

[[playlists]]
name = "Synthwave"
url = "https://www.youtube.com/playlist?list=PL12345"

[[playlists]]
name = "Lo-Fi"
url = "https://www.youtube.com/playlist?list=PL67890"
)";

    ytmp::Config cfg = ytmp::ConfigManager::load_from_string(toml_data, "/tmp/config.toml");

    assert(cfg.cookies_file == "/tmp/test_cookies.txt");
    assert(cfg.deno_path == "/usr/bin/deno");
    assert(cfg.cache_dir == "/tmp/ytmp_cache");
    assert(cfg.fallback_mode == true);
    // 1.5 GB = 1.5 * 1024 * 1024 * 1024
    uint64_t expected_size = static_cast<uint64_t>(1.5 * 1024 * 1024 * 1024);
    assert(cfg.max_cache_size_bytes == expected_size);

    assert(cfg.playlists.size() == 2);
    assert(cfg.playlists[0].name == "Synthwave");
    assert(cfg.playlists[0].url == "https://www.youtube.com/playlist?list=PL12345");
    assert(cfg.playlists[1].name == "Lo-Fi");
    assert(cfg.playlists[1].url == "https://www.youtube.com/playlist?list=PL67890");
}

static void test_size_parsing() {
    assert(ytmp::str_util::parse_size("2GB") == 2ULL * 1024 * 1024 * 1024);
    assert(ytmp::str_util::parse_size("500MB") == 500ULL * 1024 * 1024);
    assert(ytmp::str_util::parse_size("1024KB") == 1024ULL * 1024);
    assert(ytmp::str_util::parse_size("100B") == 100ULL);
}

struct AutoRegisterConfig {
    AutoRegisterConfig() {
        register_test("Config: TOML Parsing & Values", test_toml_parsing);
        register_test("Config: Size String Parsing", test_size_parsing);
    }
} g_auto_register_config;
