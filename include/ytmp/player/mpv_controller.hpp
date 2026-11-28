#pragma once

#include "ytmp/common/types.hpp"
#include <string>
#include <memory>
#include <functional>
#include <atomic>
#include <thread>
#include <mutex>
#include <sys/types.h>

namespace ytmp {

struct PlayerStatus {
    PlaybackState state = PlaybackState::Stopped;
    double time_pos = 0.0;
    double duration = 0.0;
    double volume = 100.0;
    bool is_paused = false;
    bool is_seeking_disabled = false;
    std::string current_title;
    std::string current_uploader;
    std::string current_track_id;
};

class MpvController {
public:
    MpvController();
    ~MpvController();

    // Start mpv process and connect to IPC socket
    bool start();

    // Stop mpv process and cleanup socket
    void stop();

    // Playback control
    bool play_file(const std::string& filepath, const Track& track, bool seeking_disabled = false);
    bool pause();
    bool resume();
    bool toggle_pause();
    bool stop_playback();
    bool seek(double relative_seconds);
    bool set_volume(double volume_percent);
    bool adjust_volume(double delta_percent);

    // Get current status
    PlayerStatus get_status() const;

    // Callbacks
    void set_on_track_end(std::function<void(const std::string& reason)> cb) {
        on_track_end_ = std::move(cb);
    }
    void set_on_status_change(std::function<void(const PlayerStatus&)> cb) {
        on_status_change_ = std::move(cb);
    }

    bool is_running() const { return mpv_pid_ > 0 && is_connected_; }

private:
    std::string socket_path_;
    pid_t mpv_pid_ = -1;
    int socket_fd_ = -1;
    std::atomic<bool> is_connected_{false};
    std::atomic<bool> stop_flag_{false};

    mutable std::mutex status_mutex_;
    PlayerStatus status_;

    std::thread reader_thread_;
    std::function<void(const std::string& reason)> on_track_end_;
    std::function<void(const PlayerStatus&)> on_status_change_;

    bool send_command(const std::vector<std::string>& command_args);
    bool send_raw(const std::string& json_str);
    void read_loop();
    void process_ipc_message(const std::string& msg);
};

} // namespace ytmp
