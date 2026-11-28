#include "ytmp/downloader/downloader.hpp"
#include "ytmp/common/subprocess.hpp"
#include "ytmp/common/logger.hpp"
#include "ytmp/common/string_utils.hpp"
#include <filesystem>
#include <iostream>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace ytmp {

Downloader::Downloader(Config config, std::shared_ptr<CacheManager> cache_mgr)
    : config_(std::move(config)), cache_mgr_(std::move(cache_mgr)) {
    auto report = ConfigManager::run_preflight(config_);
    ytdl_binary_ = report.ytdl_path.empty() ? "yt-dlp" : report.ytdl_path;
}

Downloader::~Downloader() {
    stop_flag_ = true;
    cv_.notify_all();

    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& t : async_workers_) {
        if (t.joinable()) {
            t.join();
        }
    }
}

bool Downloader::is_downloading(const std::string& track_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_track_ids_.find(track_id) != active_track_ids_.end();
}

size_t Downloader::active_downloads() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_track_ids_.size();
}

Downloader::DownloadResult Downloader::download_internal(const Track& track, bool use_cookies) {
    DownloadResult res;
    std::string video_url = track.url.empty() ? ("https://www.youtube.com/watch?v=" + track.id) : track.url;
    std::string out_pattern = (fs::path(cache_mgr_->get_audio_dir()) / "%(id)s.%(ext)s").string();

    std::vector<std::string> args = {
        ytdl_binary_,
        "--no-config",
        "--js-runtimes", "deno:" + config_.deno_path,
        "-f", "bestaudio",
        "-o", out_pattern
    };

    if (use_cookies && !config_.cookies_file.empty() && fs::exists(config_.cookies_file)) {
        args.push_back("--cookies");
        args.push_back(config_.cookies_file);
        res.used_auth = true;
    }

    args.push_back(video_url);

    Logger::instance().info("Downloading: " + track.title + " [" + track.id + "]" + (use_cookies ? " (with cookies)" : ""));

    ProcessResult proc_res = Subprocess::execute(args);

    if (!proc_res.stderr_data.empty()) {
        auto lines = str_util::split(proc_res.stderr_data, '\n');
        for (const auto& l : lines) {
            Logger::instance().process_stderr_line("yt-dlp [audio]", l);
        }
    }

    if (proc_res.exit_code == 0) {
        // Find created file
        for (const auto& entry : fs::directory_iterator(cache_mgr_->get_audio_dir())) {
            if (entry.is_regular_file() && entry.path().stem().string() == track.id) {
                res.success = true;
                res.filepath = entry.path().string();
                cache_mgr_->register_track(track.id, res.filepath, use_cookies);
                cache_mgr_->enforce_lru({track.id});
                Logger::instance().info("Downloaded successfully: " + track.title);
                return res;
            }
        }
    }

    res.success = false;
    res.error_message = proc_res.stderr_data.empty() ? "yt-dlp returned code " + std::to_string(proc_res.exit_code) : proc_res.stderr_data;
    return res;
}

Downloader::DownloadResult Downloader::download_sync(const Track& track) {
    // Check if already in cache
    auto cached = cache_mgr_->get_cached_track_path(track.id);
    if (cached.has_value()) {
        DownloadResult r;
        r.success = true;
        r.filepath = cached.value();
        return r;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        active_track_ids_.insert(track.id);
    }

    DownloadResult result;
    bool needs_auth = cache_mgr_->get_needs_auth(track.id);

    if (needs_auth && !config_.cookies_file.empty()) {
        // Prior knowledge: needs cookies
        result = download_internal(track, true);
    } else {
        // First attempt WITHOUT cookies by default
        result = download_internal(track, false);
        if (!result.success && !config_.cookies_file.empty() && fs::exists(config_.cookies_file)) {
            Logger::instance().info("Download failed without cookies, retrying with cookies for: " + track.title);
            result = download_internal(track, true);
            if (result.success) {
                cache_mgr_->set_needs_auth(track.id, true);
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        active_track_ids_.erase(track.id);
    }

    return result;
}

void Downloader::download_async(
    const Track& track,
    std::function<void(const DownloadResult& res)> on_complete
) {
    // Check if already cached
    auto cached = cache_mgr_->get_cached_track_path(track.id);
    if (cached.has_value()) {
        DownloadResult r;
        r.success = true;
        r.filepath = cached.value();
        if (on_complete) on_complete(r);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    active_track_ids_.insert(track.id);

    async_workers_.emplace_back([this, track, on_complete]() {
        DownloadResult res;
        bool needs_auth = cache_mgr_->get_needs_auth(track.id);

        if (needs_auth && !config_.cookies_file.empty()) {
            res = download_internal(track, true);
        } else {
            res = download_internal(track, false);
            if (!res.success && !config_.cookies_file.empty() && fs::exists(config_.cookies_file)) {
                Logger::instance().info("Retrying with cookies: " + track.title);
                res = download_internal(track, true);
                if (res.success) {
                    cache_mgr_->set_needs_auth(track.id, true);
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            active_track_ids_.erase(track.id);
        }

        if (on_complete) {
            on_complete(res);
        }
    });
}

void Downloader::prefetch_async(const Track& track) {
    if (track.id.empty()) return;
    if (cache_mgr_->get_cached_track_path(track.id).has_value()) return;
    if (is_downloading(track.id)) return;

    download_async(track, [](const DownloadResult& res) {
        if (res.success) {
            Logger::instance().info("Prefetched track into cache.");
        }
    });
}

std::string Downloader::start_fallback_stream(const Track& track, pid_t& out_pid) {
    std::string fifo_path = "/tmp/ytmp_stream_" + track.id + "_" + std::to_string(getpid()) + ".fifo";
    unlink(fifo_path.c_str());

    if (mkfifo(fifo_path.c_str(), 0600) != 0) {
        Logger::instance().error("Failed to create FIFO for fallback stream: " + fifo_path);
        return "";
    }

    std::string video_url = track.url.empty() ? ("https://www.youtube.com/watch?v=" + track.id) : track.url;
    std::vector<std::string> args = {
        ytdl_binary_,
        "--no-config",
        "--js-runtimes", "deno:" + config_.deno_path,
        "-f", "bestaudio",
        "-o", "-",
        video_url
    };

    pid_t pid = fork();
    if (pid < 0) {
        unlink(fifo_path.c_str());
        return "";
    }

    if (pid == 0) {
        // Child
        int fd = open(fifo_path.c_str(), O_WRONLY);
        if (fd < 0) _exit(1);

        dup2(fd, STDOUT_FILENO);
        close(fd);

        int null_fd = open("/dev/null", O_RDWR);
        dup2(null_fd, STDERR_FILENO);
        close(null_fd);

        std::vector<char*> c_args;
        for (const auto& a : args) c_args.push_back(const_cast<char*>(a.c_str()));
        c_args.push_back(nullptr);

        execvp(c_args[0], c_args.data());
        _exit(127);
    }

    out_pid = pid;
    Logger::instance().info("Fallback streaming pipe started for: " + track.title);
    return fifo_path;
}

} // namespace ytmp
