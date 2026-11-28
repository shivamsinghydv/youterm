#pragma once

#include <string>
#include <vector>
#include <chrono>
#include <cstdint>
#include <optional>
#include <memory>

namespace ytmp {

struct Track {
    std::string id;
    std::string title;
    std::string uploader;
    int64_t duration = 0; // seconds
    std::string url;      // video url
    bool needs_auth = false;
    std::string local_filepath; // if downloaded

    bool is_valid() const {
        return !id.empty();
    }
};

struct Playlist {
    std::string name;
    std::string url;
    std::vector<Track> tracks;
    bool is_loading = false;
    std::string last_error;
    std::chrono::system_clock::time_point last_fetched;
};

enum class PlaybackState {
    Stopped,
    Playing,
    Paused
};

enum class RepeatMode {
    Off,
    Track,
    Playlist
};

enum class ErrorCategory {
    None,
    JsRuntimeOrEjs,        // "Only images are available"
    Http403Forbidden,      // HTTP 403
    CookiesMissingOrInvalid,
    PrivateVideo,
    NetworkError,
    ProcessExecutionError,
    Other
};

struct DiagnosticMessage {
    std::chrono::system_clock::time_point timestamp;
    std::string level; // "INFO", "WARN", "ERROR", "DEBUG"
    std::string message;
    ErrorCategory category = ErrorCategory::None;
    std::string suggestion;
};

struct CacheItem {
    std::string track_id;
    std::string filepath;
    uint64_t file_size = 0;
    std::chrono::system_clock::time_point last_accessed;
    bool needs_auth = false;
};

} // namespace ytmp
