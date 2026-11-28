#pragma once

#include "ytmp/common/types.hpp"
#include "ytmp/config/config.hpp"
#include "ytmp/cache/cache_manager.hpp"
#include <string>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <unordered_map>
#include <functional>
#include <thread>
#include <deque>
#include <condition_variable>
#include <atomic>

namespace ytmp {

class Downloader {
public:
    Downloader(Config config, std::shared_ptr<CacheManager> cache_mgr);
    ~Downloader();

    struct DownloadResult {
        bool success = false;
        std::string filepath;
        std::string error_message;
        bool used_auth = false;
        bool fallback_stream = false;
    };

    // Download track synchronously
    DownloadResult download_sync(const Track& track);

    // Download track asynchronously
    void download_async(
        const Track& track,
        std::function<void(const DownloadResult& res)> on_complete
    );

    // Prefetch next track in queue (lower priority)
    void prefetch_async(const Track& track);

    // Check if a track is currently downloading
    bool is_downloading(const std::string& track_id) const;

    // Active download count
    size_t active_downloads() const;

    // Create a fallback streaming pipe if file caching fails and fallback_mode is enabled
    // Returns the named pipe path or fd suitable for mpv to play
    std::string start_fallback_stream(const Track& track, pid_t& out_pid);

private:
    Config config_;
    std::shared_ptr<CacheManager> cache_mgr_;
    std::string ytdl_binary_;

    mutable std::mutex mutex_;
    std::unordered_set<std::string> active_track_ids_;

    std::atomic<bool> stop_flag_{false};
    std::condition_variable cv_;
    std::thread worker_thread_;
    std::vector<std::thread> async_workers_;

    // Internal download implementation
    DownloadResult download_internal(const Track& track, bool use_cookies);
};

} // namespace ytmp
