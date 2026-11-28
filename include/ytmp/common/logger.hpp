#pragma once

#include "ytmp/common/types.hpp"
#include <string>
#include <vector>
#include <mutex>
#include <functional>
#include <deque>

namespace ytmp {

class Logger {
public:
    static Logger& instance();

    void log(const std::string& level, const std::string& msg, ErrorCategory cat = ErrorCategory::None, const std::string& suggestion = "");
    void info(const std::string& msg);
    void warn(const std::string& msg);
    void error(const std::string& msg, ErrorCategory cat = ErrorCategory::None, const std::string& suggestion = "");
    void debug(const std::string& msg);

    // Parses raw stderr from yt-dlp or mpv, extracts diagnostic errors and logs them
    void process_stderr_line(const std::string& origin, const std::string& line);

    std::vector<DiagnosticMessage> get_messages(size_t max_count = 100);
    std::string get_latest_status() const;

    void set_listener(std::function<void(const DiagnosticMessage&)> listener);

    // Sanitize string to remove any potential cookie / token data
    static std::string sanitize(const std::string& text);

private:
    Logger() = default;
    mutable std::mutex mutex_;
    std::deque<DiagnosticMessage> messages_;
    static constexpr size_t kMaxMessages = 500;
    std::function<void(const DiagnosticMessage&)> listener_;
    std::string latest_status_ = "Ready";
};

} // namespace ytmp
