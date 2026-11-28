#include "ytmp/player/mpv_controller.hpp"
#include "ytmp/common/json.hpp"
#include "ytmp/common/logger.hpp"
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <poll.h>
#include <chrono>
#include <thread>
#include <iostream>

namespace ytmp {

MpvController::MpvController() {
    socket_path_ = "/tmp/ytmp_mpv_" + std::to_string(getpid()) + "_" +
                   std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".sock";
}

MpvController::~MpvController() {
    stop();
}

bool MpvController::start() {
    if (is_connected_) return true;

    unlink(socket_path_.c_str());

    pid_t pid = fork();
    if (pid < 0) {
        Logger::instance().error("Failed to fork mpv process");
        return false;
    }

    if (pid == 0) {
        // Child: mpv --no-video --idle --input-ipc-server=<socket>
        int null_fd = open("/dev/null", O_RDWR);
        if (null_fd >= 0) {
            dup2(null_fd, STDIN_FILENO);
            dup2(null_fd, STDOUT_FILENO);
            dup2(null_fd, STDERR_FILENO);
            close(null_fd);
        }

        std::string ipc_arg = "--input-ipc-server=" + socket_path_;
        const char* args[] = {
            "mpv",
            "--no-video",
            "--idle",
            ipc_arg.c_str(),
            nullptr
        };

        execvp(args[0], const_cast<char**>(args));
        _exit(127);
    }

    mpv_pid_ = pid;

    // Wait for socket to become available
    socket_fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (socket_fd_ < 0) {
        Logger::instance().error("Failed to create UNIX domain socket");
        return false;
    }

    struct sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);

    bool connected = false;
    for (int i = 0; i < 40; ++i) { // try for up to 2 seconds
        if (connect(socket_fd_, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
            connected = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (!connected) {
        Logger::instance().error("Timed out connecting to mpv IPC socket: " + socket_path_);
        close(socket_fd_);
        socket_fd_ = -1;
        return false;
    }

    is_connected_ = true;
    stop_flag_ = false;

    // Observe properties
    send_raw("{\"command\": [\"observe_property\", 1, \"time-pos\"]}\n");
    send_raw("{\"command\": [\"observe_property\", 2, \"duration\"]}\n");
    send_raw("{\"command\": [\"observe_property\", 3, \"pause\"]}\n");
    send_raw("{\"command\": [\"observe_property\", 4, \"volume\"]}\n");

    reader_thread_ = std::thread(&MpvController::read_loop, this);
    Logger::instance().info("Connected to mpv IPC successfully");
    return true;
}

void MpvController::stop() {
    stop_flag_ = true;
    if (socket_fd_ >= 0) {
        // Send quit command to mpv
        send_raw("{\"command\": [\"quit\"]}\n");
        shutdown(socket_fd_, SHUT_RDWR);
        close(socket_fd_);
        socket_fd_ = -1;
    }

    is_connected_ = false;

    if (reader_thread_.joinable()) {
        reader_thread_.join();
    }

    if (mpv_pid_ > 0) {
        kill(mpv_pid_, SIGTERM);
        int status = 0;
        waitpid(mpv_pid_, &status, 0);
        mpv_pid_ = -1;
    }

    unlink(socket_path_.c_str());
}

bool MpvController::send_raw(const std::string& json_str) {
    if (!is_connected_ || socket_fd_ < 0) return false;
    ssize_t n = write(socket_fd_, json_str.data(), json_str.size());
    return n == static_cast<ssize_t>(json_str.size());
}

bool MpvController::send_command(const std::vector<std::string>& command_args) {
    std::vector<JsonValue> arr;
    for (const auto& arg : command_args) {
        arr.push_back(JsonValue(arg));
    }
    std::map<std::string, JsonValue> obj;
    obj["command"] = JsonValue(std::move(arr));
    std::string msg = JsonValue(std::move(obj)).dump() + "\n";
    return send_raw(msg);
}

bool MpvController::play_file(const std::string& filepath, const Track& track, bool seeking_disabled) {
    if (!is_connected_) {
        if (!start()) return false;
    }

    {
        std::lock_guard<std::mutex> lock(status_mutex_);
        status_.state = PlaybackState::Playing;
        status_.is_paused = false;
        status_.time_pos = 0.0;
        status_.duration = static_cast<double>(track.duration);
        status_.current_title = track.title;
        status_.current_uploader = track.uploader;
        status_.current_track_id = track.id;
        status_.is_seeking_disabled = seeking_disabled;
    }

    std::vector<JsonValue> arr;
    arr.push_back(JsonValue("loadfile"));
    arr.push_back(JsonValue(filepath));
    arr.push_back(JsonValue("replace"));

    std::map<std::string, JsonValue> obj;
    obj["command"] = JsonValue(std::move(arr));
    std::string msg = JsonValue(std::move(obj)).dump() + "\n";

    return send_raw(msg);
}

bool MpvController::pause() {
    return send_raw("{\"command\": [\"set_property\", \"pause\", true]}\n");
}

bool MpvController::resume() {
    return send_raw("{\"command\": [\"set_property\", \"pause\", false]}\n");
}

bool MpvController::toggle_pause() {
    return send_raw("{\"command\": [\"cycle\", \"pause\"]}\n");
}

bool MpvController::stop_playback() {
    {
        std::lock_guard<std::mutex> lock(status_mutex_);
        status_.state = PlaybackState::Stopped;
        status_.time_pos = 0.0;
    }
    return send_raw("{\"command\": [\"stop\"]}\n");
}

bool MpvController::seek(double relative_seconds) {
    {
        std::lock_guard<std::mutex> lock(status_mutex_);
        if (status_.is_seeking_disabled) {
            Logger::instance().warn("Seeking is disabled in fallback streaming mode");
            return false;
        }
    }

    std::vector<JsonValue> arr;
    arr.push_back(JsonValue("seek"));
    arr.push_back(JsonValue(relative_seconds));
    arr.push_back(JsonValue("relative"));

    std::map<std::string, JsonValue> obj;
    obj["command"] = JsonValue(std::move(arr));
    return send_raw(JsonValue(std::move(obj)).dump() + "\n");
}

bool MpvController::set_volume(double volume_percent) {
    if (volume_percent < 0.0) volume_percent = 0.0;
    if (volume_percent > 130.0) volume_percent = 130.0;

    std::vector<JsonValue> arr;
    arr.push_back(JsonValue("set_property"));
    arr.push_back(JsonValue("volume"));
    arr.push_back(JsonValue(volume_percent));

    std::map<std::string, JsonValue> obj;
    obj["command"] = JsonValue(std::move(arr));
    return send_raw(JsonValue(std::move(obj)).dump() + "\n");
}

bool MpvController::adjust_volume(double delta_percent) {
    std::vector<JsonValue> arr;
    arr.push_back(JsonValue("add"));
    arr.push_back(JsonValue("volume"));
    arr.push_back(JsonValue(delta_percent));

    std::map<std::string, JsonValue> obj;
    obj["command"] = JsonValue(std::move(arr));
    return send_raw(JsonValue(std::move(obj)).dump() + "\n");
}

PlayerStatus MpvController::get_status() const {
    std::lock_guard<std::mutex> lock(status_mutex_);
    return status_;
}

void MpvController::read_loop() {
    char buf[2048];
    std::string accumulator;

    struct pollfd pfd;
    pfd.fd = socket_fd_;
    pfd.events = POLLIN;

    while (!stop_flag_ && is_connected_) {
        int r = poll(&pfd, 1, 100);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) continue;

        if (pfd.revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(socket_fd_, buf, sizeof(buf));
            if (n <= 0) {
                break;
            }
            accumulator.append(buf, n);

            size_t pos;
            while ((pos = accumulator.find('\n')) != std::string::npos) {
                std::string line = accumulator.substr(0, pos);
                accumulator.erase(0, pos + 1);
                if (!line.empty()) {
                    process_ipc_message(line);
                }
            }
        }
    }
}

void MpvController::process_ipc_message(const std::string& msg) {
    try {
        JsonValue val = JsonValue::parse(msg);
        if (!val.is_object()) return;

        if (val.contains("event")) {
            std::string event = val["event"].as_string();
            if (event == "property-change") {
                std::string name = val["name"].as_string();
                std::lock_guard<std::mutex> lock(status_mutex_);

                if (name == "time-pos") {
                    status_.time_pos = val["data"].as_double();
                } else if (name == "duration") {
                    double dur = val["data"].as_double();
                    if (dur > 0) status_.duration = dur;
                } else if (name == "pause") {
                    status_.is_paused = val["data"].as_bool();
                    status_.state = status_.is_paused ? PlaybackState::Paused : PlaybackState::Playing;
                } else if (name == "volume") {
                    status_.volume = val["data"].as_double();
                }
            } else if (event == "end-file") {
                std::string reason = val["reason"].as_string();
                {
                    std::lock_guard<std::mutex> lock(status_mutex_);
                    status_.state = PlaybackState::Stopped;
                }
                if (on_track_end_) {
                    on_track_end_(reason);
                }
            }
        }
    } catch (...) {}
}

} // namespace ytmp
