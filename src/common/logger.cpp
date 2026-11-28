#include "ytmp/common/logger.hpp"
#include "ytmp/common/string_utils.hpp"
#include <iostream>
#include <regex>

namespace ytmp {

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

std::string Logger::sanitize(const std::string& text) {
    // Redact cookie headers or parameters if present
    std::string s = text;
    // Replace cookies pattern: cookies?[:=]\s*[^\s]+
    static const std::regex cookie_regex(R"((--cookies\s+)(\S+))", std::regex_constants::icase);
    s = std::regex_replace(s, cookie_regex, "$1[REDACTED]");
    return s;
}

void Logger::log(const std::string& level, const std::string& msg, ErrorCategory cat, const std::string& suggestion) {
    DiagnosticMessage entry;
    entry.timestamp = std::chrono::system_clock::now();
    entry.level = level;
    entry.message = sanitize(msg);
    entry.category = cat;
    entry.suggestion = suggestion;

    std::function<void(const DiagnosticMessage&)> cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (messages_.size() >= kMaxMessages) {
            messages_.pop_front();
        }
        messages_.push_back(entry);
        if (level == "ERROR" || level == "WARN") {
            latest_status_ = "[" + level + "] " + entry.message;
        } else if (level == "INFO") {
            latest_status_ = entry.message;
        }
        cb = listener_;
    }

    if (cb) {
        cb(entry);
    }
}

void Logger::info(const std::string& msg) {
    log("INFO", msg);
}

void Logger::warn(const std::string& msg) {
    log("WARN", msg);
}

void Logger::error(const std::string& msg, ErrorCategory cat, const std::string& suggestion) {
    log("ERROR", msg, cat, suggestion);
}

void Logger::debug(const std::string& msg) {
    log("DEBUG", msg);
}

void Logger::process_stderr_line(const std::string& origin, const std::string& line) {
    std::string trimmed = str_util::trim(line);
    if (trimmed.empty()) return;

    ErrorCategory cat = ErrorCategory::None;
    std::string suggestion;
    std::string level = "WARN";

    // Detect specific failures
    if (trimmed.find("Only images are available") != std::string::npos ||
        trimmed.find("yt-dlp-ejs") != std::string::npos) {
        cat = ErrorCategory::JsRuntimeOrEjs;
        level = "ERROR";
        suggestion = "JS runtime or EJS problem: check deno path and yt-dlp-ejs installation.";
    } else if (trimmed.find("HTTP Error 403") != std::string::npos ||
               trimmed.find("403: Forbidden") != std::string::npos) {
        cat = ErrorCategory::Http403Forbidden;
        level = "ERROR";
        suggestion = "HTTP 403 Forbidden: stream URL blocked or expired. Direct download required.";
    } else if (trimmed.find("cookies") != std::string::npos &&
               (trimmed.find("expired") != std::string::npos ||
                trimmed.find("could not be read") != std::string::npos ||
                trimmed.find("invalid") != std::string::npos)) {
        cat = ErrorCategory::CookiesMissingOrInvalid;
        level = "ERROR";
        suggestion = "Cookies file missing, unreadable, or session expired. Re-export Netscape cookies.";
    } else if (trimmed.find("Private video") != std::string::npos ||
               trimmed.find("Sign in if you've been granted access") != std::string::npos ||
               trimmed.find("This video is private") != std::string::npos) {
        cat = ErrorCategory::PrivateVideo;
        level = "ERROR";
        suggestion = "Private video or login required: requires valid cookies file configured in config.toml.";
    } else if (trimmed.find("ERROR:") != std::string::npos) {
        level = "ERROR";
        cat = ErrorCategory::Other;
    }

    std::string full_msg = "[" + origin + "] " + trimmed;
    log(level, full_msg, cat, suggestion);
}

std::vector<DiagnosticMessage> Logger::get_messages(size_t max_count) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<DiagnosticMessage> res;
    if (messages_.empty()) return res;

    size_t count = std::min(max_count, messages_.size());
    res.reserve(count);
    auto it = messages_.end() - count;
    for (; it != messages_.end(); ++it) {
        res.push_back(*it);
    }
    return res;
}

std::string Logger::get_latest_status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_status_;
}

void Logger::set_listener(std::function<void(const DiagnosticMessage&)> listener) {
    std::lock_guard<std::mutex> lock(mutex_);
    listener_ = std::move(listener);
}

} // namespace ytmp
