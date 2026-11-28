#include "ytmp/config/config.hpp"
#include "ytmp/cache/cache_manager.hpp"
#include "ytmp/playlist/playlist_fetcher.hpp"
#include "ytmp/downloader/downloader.hpp"
#include "ytmp/player/mpv_controller.hpp"
#include "ytmp/ui/ncurses_ui.hpp"
#include "ytmp/common/logger.hpp"
#include <iostream>
#include <csignal>
#include <memory>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

static std::shared_ptr<ytmp::NCursesUI> g_ui;

static void signal_handler(int sig) {
    if (g_ui) {
        g_ui->stop();
    }
}

static void print_usage(const char* prog_name) {
    std::cout << "ytmp - ncmpcpp-style YouTube TUI Music Player\n\n"
              << "Usage: " << prog_name << " [options]\n\n"
              << "Options:\n"
              << "  -c, --config <file>   Use custom configuration file\n"
              << "      --preflight       Run preflight checks and exit\n"
              << "  -h, --help            Show this help message\n"
              << "  -v, --version         Show version information\n";
}

int main(int argc, char* argv[]) {
    std::string config_path;
    bool run_preflight_only = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-c" || arg == "--config") {
            if (i + 1 < argc) {
                config_path = argv[++i];
            } else {
                std::cerr << "Error: --config requires a file path\n";
                return 1;
            }
        } else if (arg == "--preflight") {
            run_preflight_only = true;
        } else if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "-v" || arg == "--version") {
            std::cout << "ytmp version 1.0.0 (C++17 ncurses)\n";
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    // Default config path if not specified
    if (config_path.empty()) {
        config_path = ytmp::ConfigManager::get_default_config_path();
    }

    // Check if config file exists; if not, create example default config
    if (!fs::exists(config_path)) {
        try {
            fs::create_directories(fs::path(config_path).parent_path());
            std::ofstream f(config_path);
            if (f.is_open()) {
                f << ytmp::ConfigManager::generate_default_config();
                std::cout << "Created default configuration file at: " << config_path << "\n";
            }
        } catch (const std::exception& e) {
            std::cerr << "Notice: Could not auto-create config file: " << e.what() << "\n";
        }
    }

    // Load configuration
    ytmp::Config config = ytmp::ConfigManager::load_from_file(config_path);

    // Preflight checks
    auto preflight = ytmp::ConfigManager::run_preflight(config);

    if (run_preflight_only) {
        std::cout << "=== ytmp Preflight Checks ===\n";
        std::cout << "Config file: " << config_path << "\n";
        std::cout << "yt-dlp:      " << (preflight.ytdl_path.empty() ? "MISSING" : preflight.ytdl_path) << "\n";
        std::cout << "mpv:         " << (preflight.mpv_path.empty() ? "MISSING" : preflight.mpv_path) << "\n";
        std::cout << "deno:        " << (preflight.deno_path.empty() ? "MISSING" : preflight.deno_path) << "\n";
        std::cout << "cookies:     " << (config.cookies_file.empty() ? "None (optional)" : (preflight.cookies_valid ? config.cookies_file + " (valid)" : config.cookies_file + " (invalid/missing)")) << "\n";
        std::cout << "cache dir:   " << config.cache_dir << "\n";
        std::cout << "max cache:   " << (config.max_cache_size_bytes / (1024 * 1024)) << " MB\n";

        if (!preflight.warnings.empty()) {
            std::cout << "\nWarnings:\n";
            for (const auto& w : preflight.warnings) {
                std::cout << "  [!] " << w << "\n";
            }
        }

        if (!preflight.errors.empty()) {
            std::cout << "\nErrors:\n";
            for (const auto& e : preflight.errors) {
                std::cout << "  [X] " << e << "\n";
            }
            return 1;
        }

        std::cout << "\nAll required dependencies are satisfied.\n";
        return 0;
    }

    // Setup signal handling
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    // Instantiate core modules
    auto cache_mgr = std::make_shared<ytmp::CacheManager>(config.cache_dir, config.max_cache_size_bytes);
    auto fetcher = std::make_shared<ytmp::PlaylistFetcher>(config);
    auto downloader = std::make_shared<ytmp::Downloader>(config, cache_mgr);
    auto mpv = std::make_shared<ytmp::MpvController>();

    // Start MPV daemon
    if (!mpv->start()) {
        std::cerr << "Warning: Could not immediately connect to mpv. Will retry on playback.\n";
    }

    // Initialize UI
    g_ui = std::make_shared<ytmp::NCursesUI>(config, cache_mgr, fetcher, downloader, mpv);

    // Run UI
    g_ui->run();

    // Clean exit
    if (mpv) {
        mpv->stop();
    }

    return 0;
}
