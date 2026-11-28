#pragma once

#include "ytmp/common/types.hpp"
#include "ytmp/config/config.hpp"
#include <string>
#include <vector>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>

namespace ytmp {

class PlaylistFetcher {
public:
    PlaylistFetcher(Config config);
    ~PlaylistFetcher();

    // Parse flat playlist JSON output
    static std::vector<Track> parse_playlist_json(const std::string& json_str);

    // Get cache file path for a playlist url
    std::string get_cache_path_for_url(const std::string& url) const;

    // Load playlist from disk cache if exists
    bool load_cached_playlist(const std::string& url, Playlist& out_playlist) const;

    // Save playlist tracks to disk cache
    bool save_cached_playlist(const std::string& url, const std::string& playlist_name, const std::vector<Track>& tracks) const;

    // Fetch asynchronously using yt-dlp --flat-playlist -J [--cookies ...]
    void fetch_async(
        const std::string& name,
        const std::string& url,
        std::function<void(bool success, const std::string& name, const std::string& url, const std::vector<Track>& tracks, const std::string& error)> on_complete
    );

    void refresh_all(
        const std::vector<PlaylistConfig>& playlists,
        std::function<void(const std::string& name, const std::vector<Track>& tracks)> on_playlist_updated
    );

    bool is_fetching() const { return active_fetches_ > 0; }

private:
    Config config_;
    std::string ytdl_binary_;
    std::atomic<int> active_fetches_{0};
    std::mutex worker_mutex_;
    std::vector<std::thread> workers_;
};

} // namespace ytmp
