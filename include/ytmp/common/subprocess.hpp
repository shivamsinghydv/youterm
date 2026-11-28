#pragma once

#include <string>
#include <vector>
#include <functional>
#include <future>
#include <memory>
#include <atomic>
#include <sys/types.h>

namespace ytmp {

struct ProcessResult {
    int exit_code = -1;
    std::string stdout_data;
    std::string stderr_data;

    bool success() const {
        return exit_code == 0;
    }
};

class Subprocess {
public:
    Subprocess() = default;
    ~Subprocess();

    // Run synchronously, capturing stdout and stderr
    static ProcessResult execute(
        const std::vector<std::string>& args,
        const std::string& input = ""
    );

    // Run asynchronously with stream callbacks
    bool start_async(
        const std::vector<std::string>& args,
        std::function<void(const std::string&)> on_stdout_line = nullptr,
        std::function<void(const std::string&)> on_stderr_line = nullptr,
        std::function<void(int exit_code)> on_exit = nullptr
    );

    // Wait for completion (if async)
    int wait();

    // Kill running process
    void kill(int signal = 9);

    bool is_running() const;
    pid_t pid() const { return pid_; }

private:
    pid_t pid_ = -1;
    std::atomic<bool> is_running_{false};
    int exit_code_ = -1;
    std::unique_ptr<std::thread> thread_;
};

} // namespace ytmp
