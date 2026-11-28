#include "ytmp/playlist/playlist_fetcher.hpp"
#include "ytmp/common/json.hpp"
#include "ytmp/common/subprocess.hpp"
#include "ytmp/common/logger.hpp"
#include "ytmp/common/string_utils.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <functional>

namespace fs = std::filesystem;

namespace ytmp {

PlaylistFetcher::PlaylistFetcher(Config config) : config_(std::move(config)) {
    // Locate yt-dlp
    auto report = ConfigManager::run_preflight(config_);
    ytdl_binary_ = report.ytdl_path.empty() ? "yt-dlp" : report.ytdl_path;
}

PlaylistFetcher::~PlaylistFetcher() {
    std::lock_guard<std::mutex> lock(worker_mutex_);
    for (auto& t : workers_) {
        if (t.joinable()) {
            t.join();
        }
    }
}

std::vector<Track> PlaylistFetcher::parse_playlist_json(const std::string& json_str) {
    std::vector<Track> tracks;
    if (json_str.empty()) return tracks;

    try {
        JsonValue root = JsonValue::parse(json_str);
        if (!root.is_object()) return tracks;

        // Check entries array
        if (root.contains("entries") && root["entries"].is_array()) {
            const auto& entries = root["entries"].as_array();
            for (const auto& item : entries) {
                if (!item.is_object()) continue;

                Track t;
                t.id = item["id"].as_string();
                if (t.id.empty()) continue;

                t.title = item["title"].as_string();
                if (t.title.empty()) t.title = "Untitled Video";

                t.uploader = item["uploader"].as_string();
                if (t.uploader.empty()) {
                    t.uploader = item["channel"].as_string();
                }
                if (t.uploader.empty()) {
                    t.uploader = item["uploader_id"].as_string();
                }
                if (t.uploader.empty()) {
                    t.uploader = "Unknown Artist";
                }

                if (item.contains("duration")) {
                    t.duration = item["duration"].as_int64();
                }

                if (item.contains("url")) {
                    std::string u = item["url"].as_string();
                    if (str_util::starts_with(u, "http://") || str_util::starts_with(u, "https://")) {
                        t.url = u;
                    }
                }
                if (t.url.empty()) {
                    t.url = "https://www.youtube.com/watch?v=" + t.id;
                }

                tracks.push_back(t);
            }
        } else if (root.contains("id")) {
            // Single entry
            Track t;
            t.id = root["id"].as_string();
            t.title = root["title"].as_string();
            t.uploader = root["uploader"].as_string();
            if (t.uploader.empty()) t.uploader = root["channel"].as_string();
            t.duration = root["duration"].as_int64();
            t.url = "https://www.youtube.com/watch?v=" + t.id;
            if (!t.id.empty()) {
                tracks.push_back(t);
            }
        }
    } catch (const std::exception& e) {
        Logger::instance().error("Failed to parse playlist JSON: " + std::string(e.what()));
    }

    return tracks;
}

std::string PlaylistFetcher::get_cache_path_for_url(const std::string& url) const {
    size_t hash_val = std::hash<std::string>{}(url);
    std::ostringstream ss;
    ss << "pl_" << std::hex << hash_val << ".json";
    return (fs::path(config_.get_playlist_cache_dir()) / ss.str()).string();
}

bool PlaylistFetcher::load_cached_playlist(const std::string& url, Playlist& out_playlist) const {
    std::string path = get_cache_path_for_url(url);
    if (!fs::exists(path)) return false;

    try {
        std::ifstream file(path);
        if (!file.is_open()) return false;

        std::stringstream ss;
        ss << file.rdbuf();
        JsonValue root = JsonValue::parse(ss.str());

        if (root.is_object()) {
            if (out_playlist.name.empty() && root.contains("name")) {
                out_playlist.name = root["name"].as_string();
            }
            out_playlist.url = url;
            out_playlist.tracks = parse_playlist_json(ss.str());
            out_playlist.last_fetched = fs::last_write_time(path).time_since_epoch().count() > 0 ?
                std::chrono::system_clock::now() : std::chrono::system_clock::now();
            return !out_playlist.tracks.empty();
        }
    } catch (...) {}

    return false;
}

bool PlaylistFetcher::save_cached_playlist(const std::string& url, const std::string& playlist_name, const std::vector<Track>& tracks) const {
    std::string path = get_cache_path_for_url(url);
    try {
        fs::create_directories(fs::path(path).parent_path());

        std::map<std::string, JsonValue> root;
        root["name"] = playlist_name;
        root["url"] = url;

        std::vector<JsonValue> entries;
        for (const auto& t : tracks) {
            std::map<std::string, JsonValue> entry;
            entry["id"] = t.id;
            entry["title"] = t.title;
            entry["uploader"] = t.uploader;
            entry["duration"] = t.duration;
            entry["url"] = t.url;
            entries.push_back(JsonValue(std::move(entry)));
        }
        root["entries"] = JsonValue(std::move(entries));

        std::string json_str = JsonValue(std::move(root)).dump(2);
        std::ofstream file(path);
        if (file.is_open()) {
            file << json_str;
            return true;
        }
    } catch (const std::exception& e) {
        Logger::instance().warn("Failed to save playlist cache: " + std::string(e.what()));
    }
    return false;
}

void PlaylistFetcher::fetch_async(
    const std::string& name,
    const std::string& url,
    std::function<void(bool success, const std::string& name, const std::string& url, const std::vector<Track>& tracks, const std::string& error)> on_complete
) {
    active_fetches_++;

    std::lock_guard<std::mutex> lock(worker_mutex_);
    workers_.emplace_back([this, name, url, on_complete]() {
        Logger::instance().info("Fetching playlist: " + name);

        // Command: yt-dlp --no-config --flat-playlist -J [--cookies COOKIEFILE] URL
        std::vector<std::string> args = {
            ytdl_binary_,
            "--no-config",
            "--flat-playlist",
            "-J"
        };

        if (!config_.cookies_file.empty() && fs::exists(config_.cookies_file)) {
            args.push_back("--cookies");
            args.push_back(config_.cookies_file);
        }

        args.push_back(url);

        ProcessResult res = Subprocess::execute(args);

        if (!res.stderr_data.empty()) {
            auto lines = str_util::split(res.stderr_data, '\n');
            for (const auto& l : lines) {
                Logger::instance().process_stderr_line("yt-dlp [playlist]", l);
            }
        }

        if (res.exit_code == 0) {
            std::vector<Track> tracks = parse_playlist_json(res.stdout_data);
            if (!tracks.empty()) {
                save_cached_playlist(url, name, tracks);
                Logger::instance().info("Playlist '" + name + "' loaded with " + std::to_string(tracks.size()) + " tracks.");
                if (on_complete) {
                    on_complete(true, name, url, tracks, "");
                }
            } else {
                std::string err = "No tracks found in playlist: " + name;
                Logger::instance().warn(err);
                if (on_complete) {
                    on_complete(false, name, url, {}, err);
                }
            }
        } else {
            std::string err = "yt-dlp failed (exit " + std::to_string(res.exit_code) + ") for playlist: " + name;
            Logger::instance().error(err);
            if (on_complete) {
                on_complete(false, name, url, {}, err);
            }
        }

        active_fetches_--;
    });
}

void PlaylistFetcher::refresh_all(
    const std::vector<PlaylistConfig>& playlists,
    std::function<void(const std::string& name, const std::vector<Track>& tracks)> on_playlist_updated
) {
    for (const auto& p : playlists) {
        fetch_async(p.name, p.url, [on_playlist_updated](bool success, const std::string& name, const std::string&, const std::vector<Track>& tracks, const std::string&) {
            if (success && on_playlist_updated) {
                on_playlist_updated(name, tracks);
            }
        });
    }
}

} // namespace ytmp
