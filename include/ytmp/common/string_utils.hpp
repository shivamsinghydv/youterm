#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <sstream>
#include <iomanip>
#include <cstdint>
#include <algorithm>
#include <cctype>

namespace ytmp {
namespace str_util {

inline std::string trim(std::string_view s) {
    auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return "";
    auto end = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(start, end - start + 1));
}

inline bool starts_with(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

inline bool ends_with(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

inline std::string to_lower(std::string_view s) {
    std::string res;
    res.reserve(s.size());
    for (char c : s) {
        res.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return res;
}

inline std::vector<std::string> split(std::string_view s, char delim) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < s.size()) {
        size_t pos = s.find(delim, start);
        if (pos == std::string_view::npos) {
            parts.emplace_back(s.substr(start));
            break;
        }
        parts.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

inline std::string format_time(int64_t total_seconds) {
    if (total_seconds < 0) total_seconds = 0;
    int64_t hours = total_seconds / 3600;
    int64_t minutes = (total_seconds % 3600) / 60;
    int64_t seconds = total_seconds % 60;
    std::ostringstream oss;
    if (hours > 0) {
        oss << hours << ":"
            << std::setw(2) << std::setfill('0') << minutes << ":"
            << std::setw(2) << std::setfill('0') << seconds;
    } else {
        oss << std::setw(2) << std::setfill('0') << minutes << ":"
            << std::setw(2) << std::setfill('0') << seconds;
    }
    return oss.str();
}

inline uint64_t parse_size(std::string_view str, uint64_t default_val = 2ULL * 1024 * 1024 * 1024) {
    std::string s = trim(str);
    if (s.empty()) return default_val;

    // Check suffix
    std::string upper_s;
    upper_s.reserve(s.size());
    for (char c : s) upper_s.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));

    uint64_t multiplier = 1;
    if (ends_with(upper_s, "GB") || ends_with(upper_s, "GIB")) {
        multiplier = 1024ULL * 1024 * 1024;
    } else if (ends_with(upper_s, "MB") || ends_with(upper_s, "MIB")) {
        multiplier = 1024ULL * 1024;
    } else if (ends_with(upper_s, "KB") || ends_with(upper_s, "KIB")) {
        multiplier = 1024ULL;
    } else if (ends_with(upper_s, "G")) {
        multiplier = 1024ULL * 1024 * 1024;
    } else if (ends_with(upper_s, "M")) {
        multiplier = 1024ULL * 1024;
    } else if (ends_with(upper_s, "K")) {
        multiplier = 1024ULL;
    } else if (ends_with(upper_s, "B")) {
        multiplier = 1;
    }

    // Extract numeric part
    size_t i = 0;
    while (i < upper_s.size() && (std::isdigit(static_cast<unsigned char>(upper_s[i])) || upper_s[i] == '.')) {
        i++;
    }
    if (i == 0) return default_val;

    try {
        double val = std::stod(upper_s.substr(0, i));
        return static_cast<uint64_t>(val * static_cast<double>(multiplier));
    } catch (...) {
        return default_val;
    }
}

inline std::string format_size(uint64_t bytes) {
    const double KB = 1024.0;
    const double MB = 1024.0 * KB;
    const double GB = 1024.0 * MB;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (bytes >= GB) {
        oss << (static_cast<double>(bytes) / GB) << " GB";
    } else if (bytes >= MB) {
        oss << (static_cast<double>(bytes) / MB) << " MB";
    } else if (bytes >= KB) {
        oss << (static_cast<double>(bytes) / KB) << " KB";
    } else {
        oss << bytes << " B";
    }
    return oss.str();
}

} // namespace str_util
} // namespace ytmp
