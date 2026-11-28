#include "ytmp/config/toml.hpp"
#include "ytmp/common/string_utils.hpp"
#include <fstream>
#include <sstream>
#include <cctype>

namespace ytmp {

static const TomlValue kNullToml;

std::string TomlValue::as_string(const std::string& def) const {
    if (type_ == Type::String) return str_val_;
    return def;
}

int64_t TomlValue::as_int64(int64_t def) const {
    if (type_ == Type::Integer) return int_val_;
    if (type_ == Type::Float) return static_cast<int64_t>(float_val_);
    return def;
}

int TomlValue::as_int(int def) const {
    if (type_ == Type::Integer) return static_cast<int>(int_val_);
    if (type_ == Type::Float) return static_cast<int>(float_val_);
    return def;
}

double TomlValue::as_double(double def) const {
    if (type_ == Type::Float) return float_val_;
    if (type_ == Type::Integer) return static_cast<double>(int_val_);
    return def;
}

bool TomlValue::as_bool(bool def) const {
    if (type_ == Type::Boolean) return bool_val_;
    return def;
}

const std::vector<TomlValue>& TomlValue::as_array() const {
    static const std::vector<TomlValue> empty_arr;
    if (type_ == Type::Array) return arr_val_;
    return empty_arr;
}

std::vector<TomlValue>& TomlValue::as_array() {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_val_.clear();
    }
    return arr_val_;
}

const std::map<std::string, TomlValue>& TomlValue::as_table() const {
    static const std::map<std::string, TomlValue> empty_tbl;
    if (type_ == Type::Table) return table_val_;
    return empty_tbl;
}

std::map<std::string, TomlValue>& TomlValue::as_table() {
    if (type_ != Type::Table) {
        type_ = Type::Table;
        table_val_.clear();
    }
    return table_val_;
}

bool TomlValue::contains(const std::string& key) const {
    if (type_ != Type::Table) return false;
    return table_val_.find(key) != table_val_.end();
}

const TomlValue& TomlValue::operator[](const std::string& key) const {
    if (type_ != Type::Table) return kNullToml;
    auto it = table_val_.find(key);
    if (it != table_val_.end()) return it->second;
    return kNullToml;
}

TomlValue& TomlValue::operator[](const std::string& key) {
    if (type_ != Type::Table) {
        type_ = Type::Table;
        table_val_.clear();
    }
    return table_val_[key];
}

static TomlValue parse_toml_val(std::string_view val_str) {
    std::string s = str_util::trim(val_str);
    if (s.empty()) return TomlValue("");

    if (s == "true") return TomlValue(true);
    if (s == "false") return TomlValue(false);

    // String: starts and ends with " or '
    if ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')) {
        if (s.size() >= 2) {
            std::string content = s.substr(1, s.size() - 2);
            // Handle basic escapes if double quoted
            if (s.front() == '"') {
                std::string unesc;
                for (size_t i = 0; i < content.size(); ++i) {
                    if (content[i] == '\\' && i + 1 < content.size()) {
                        i++;
                        switch (content[i]) {
                            case 'n': unesc.push_back('\n'); break;
                            case 't': unesc.push_back('\t'); break;
                            case 'r': unesc.push_back('\r'); break;
                            case '"': unesc.push_back('"'); break;
                            case '\\': unesc.push_back('\\'); break;
                            default: unesc.push_back(content[i]); break;
                        }
                    } else {
                        unesc.push_back(content[i]);
                    }
                }
                return TomlValue(unesc);
            }
            return TomlValue(content);
        }
    }

    // Number
    bool has_dot = false;
    bool is_num = true;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (start == s.size()) is_num = false;
    for (size_t i = start; i < s.size(); ++i) {
        if (s[i] == '.') {
            if (has_dot) { is_num = false; break; }
            has_dot = true;
        } else if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
            is_num = false;
            break;
        }
    }

    if (is_num) {
        try {
            if (has_dot) {
                return TomlValue(std::stod(s));
            } else {
                return TomlValue(static_cast<int64_t>(std::stoll(s)));
            }
        } catch (...) {}
    }

    // Fallback as raw string
    return TomlValue(s);
}

TomlValue TomlValue::parse_string(const std::string& toml_content) {
    TomlValue root(std::map<std::string, TomlValue>{});
    std::istringstream stream(toml_content);
    std::string line;

    enum class TargetType { Root, Table, ArrayOfTables };
    TargetType current_target = TargetType::Root;
    std::string current_table_name;

    while (std::getline(stream, line)) {
        // Strip comments
        size_t comment_pos = line.find('#');
        // Check if inside quote
        if (comment_pos != std::string::npos) {
            bool in_quote = false;
            char q = 0;
            for (size_t i = 0; i < comment_pos; ++i) {
                if (line[i] == '"' || line[i] == '\'') {
                    if (!in_quote) { in_quote = true; q = line[i]; }
                    else if (line[i] == q && (i == 0 || line[i - 1] != '\\')) { in_quote = false; }
                }
            }
            if (!in_quote) {
                line = line.substr(0, comment_pos);
            }
        }

        std::string trimmed = str_util::trim(line);
        if (trimmed.empty()) continue;

        // Array of tables: [[name]]
        if (str_util::starts_with(trimmed, "[[") && str_util::ends_with(trimmed, "]]")) {
            current_table_name = str_util::trim(trimmed.substr(2, trimmed.size() - 4));
            current_target = TargetType::ArrayOfTables;

            // Ensure root has an array for current_table_name
            if (!root.contains(current_table_name) || !root[current_table_name].is_array()) {
                root[current_table_name] = TomlValue(std::vector<TomlValue>{});
            }
            // Add a new table entry to the array
            root[current_table_name].as_array().push_back(TomlValue(std::map<std::string, TomlValue>{}));
            continue;
        }

        // Table: [name]
        if (str_util::starts_with(trimmed, "[") && str_util::ends_with(trimmed, "]")) {
            current_table_name = str_util::trim(trimmed.substr(1, trimmed.size() - 2));
            current_target = TargetType::Table;
            if (!root.contains(current_table_name) || !root[current_table_name].is_table()) {
                root[current_table_name] = TomlValue(std::map<std::string, TomlValue>{});
            }
            continue;
        }

        // Key = Value
        size_t eq_pos = trimmed.find('=');
        if (eq_pos != std::string::npos) {
            std::string key = str_util::trim(trimmed.substr(0, eq_pos));
            std::string val_part = str_util::trim(trimmed.substr(eq_pos + 1));
            TomlValue val = parse_toml_val(val_part);

            if (current_target == TargetType::Root) {
                root[key] = val;
            } else if (current_target == TargetType::Table) {
                root[current_table_name][key] = val;
            } else if (current_target == TargetType::ArrayOfTables) {
                auto& arr = root[current_table_name].as_array();
                if (!arr.empty()) {
                    arr.back()[key] = val;
                }
            }
        }
    }

    return root;
}

TomlValue TomlValue::parse_file(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        return TomlValue(std::map<std::string, TomlValue>{});
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    return parse_string(buffer.str());
}

} // namespace ytmp
