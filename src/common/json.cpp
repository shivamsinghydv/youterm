#include "ytmp/common/json.hpp"
#include <sstream>
#include <cctype>
#include <iomanip>

namespace ytmp {

static const JsonValue kNullValue;

JsonValue::JsonValue() : type_(Type::Null) {}
JsonValue::JsonValue(std::nullptr_t) : type_(Type::Null) {}
JsonValue::JsonValue(bool b) : type_(Type::Boolean), bool_val_(b) {}
JsonValue::JsonValue(int i) : type_(Type::Number), num_val_(i) {}
JsonValue::JsonValue(int64_t i) : type_(Type::Number), num_val_(static_cast<double>(i)) {}
JsonValue::JsonValue(double d) : type_(Type::Number), num_val_(d) {}
JsonValue::JsonValue(const char* s) : type_(Type::String), str_val_(s ? s : "") {}
JsonValue::JsonValue(std::string s) : type_(Type::String), str_val_(std::move(s)) {}
JsonValue::JsonValue(std::vector<JsonValue> arr) : type_(Type::Array), arr_val_(std::move(arr)) {}
JsonValue::JsonValue(std::map<std::string, JsonValue> obj) : type_(Type::Object), obj_val_(std::move(obj)) {}

bool JsonValue::as_bool(bool default_val) const {
    if (type_ == Type::Boolean) return bool_val_;
    return default_val;
}

int64_t JsonValue::as_int64(int64_t default_val) const {
    if (type_ == Type::Number) return static_cast<int64_t>(num_val_);
    return default_val;
}

int JsonValue::as_int(int default_val) const {
    if (type_ == Type::Number) return static_cast<int>(num_val_);
    return default_val;
}

double JsonValue::as_double(double default_val) const {
    if (type_ == Type::Number) return num_val_;
    return default_val;
}

std::string JsonValue::as_string(const std::string& default_val) const {
    if (type_ == Type::String) return str_val_;
    return default_val;
}

const std::vector<JsonValue>& JsonValue::as_array() const {
    static const std::vector<JsonValue> empty_arr;
    if (type_ == Type::Array) return arr_val_;
    return empty_arr;
}

std::vector<JsonValue>& JsonValue::as_array() {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_val_.clear();
    }
    return arr_val_;
}

const std::map<std::string, JsonValue>& JsonValue::as_object() const {
    static const std::map<std::string, JsonValue> empty_obj;
    if (type_ == Type::Object) return obj_val_;
    return empty_obj;
}

std::map<std::string, JsonValue>& JsonValue::as_object() {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_val_.clear();
    }
    return obj_val_;
}

bool JsonValue::contains(const std::string& key) const {
    if (type_ != Type::Object) return false;
    return obj_val_.find(key) != obj_val_.end();
}

const JsonValue& JsonValue::operator[](const std::string& key) const {
    if (type_ != Type::Object) return kNullValue;
    auto it = obj_val_.find(key);
    if (it != obj_val_.end()) return it->second;
    return kNullValue;
}

JsonValue& JsonValue::operator[](const std::string& key) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_val_.clear();
    }
    return obj_val_[key];
}

const JsonValue& JsonValue::operator[](size_t index) const {
    if (type_ != Type::Array || index >= arr_val_.size()) return kNullValue;
    return arr_val_[index];
}

JsonValue& JsonValue::operator[](size_t index) {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_val_.clear();
    }
    if (index >= arr_val_.size()) {
        arr_val_.resize(index + 1);
    }
    return arr_val_[index];
}

size_t JsonValue::size() const {
    if (type_ == Type::Array) return arr_val_.size();
    if (type_ == Type::Object) return obj_val_.size();
    return 0;
}

// Dump / Serialization
static void escape_string(const std::string& s, std::string& out) {
    out.push_back('"');
    for (char c : s) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out.append(buf);
                } else {
                    out.push_back(c);
                }
                break;
        }
    }
    out.push_back('"');
}

void JsonValue::dump_impl(std::string& out, int indent, int current_indent) const {
    switch (type_) {
        case Type::Null:
            out.append("null");
            break;
        case Type::Boolean:
            out.append(bool_val_ ? "true" : "false");
            break;
        case Type::Number: {
            if (num_val_ == static_cast<int64_t>(num_val_)) {
                out.append(std::to_string(static_cast<int64_t>(num_val_)));
            } else {
                std::ostringstream oss;
                oss << std::setprecision(15) << num_val_;
                out.append(oss.str());
            }
            break;
        }
        case Type::String:
            escape_string(str_val_, out);
            break;
        case Type::Array: {
            if (arr_val_.empty()) {
                out.append("[]");
                break;
            }
            out.push_back('[');
            bool first = true;
            for (const auto& item : arr_val_) {
                if (!first) out.append(indent >= 0 ? ", " : ",");
                item.dump_impl(out, indent, current_indent + (indent > 0 ? indent : 0));
                first = false;
            }
            out.push_back(']');
            break;
        }
        case Type::Object: {
            if (obj_val_.empty()) {
                out.append("{}");
                break;
            }
            out.push_back('{');
            if (indent >= 0) out.push_back('\n');
            bool first = true;
            for (const auto& pair : obj_val_) {
                if (!first) {
                    out.push_back(',');
                    if (indent >= 0) out.push_back('\n');
                }
                if (indent >= 0) {
                    out.append(current_indent + indent, ' ');
                }
                escape_string(pair.first, out);
                out.append(indent >= 0 ? ": " : ":");
                pair.second.dump_impl(out, indent, current_indent + (indent > 0 ? indent : 0));
                first = false;
            }
            if (indent >= 0) {
                out.push_back('\n');
                out.append(current_indent, ' ');
            }
            out.push_back('}');
            break;
        }
    }
}

std::string JsonValue::dump(int indent) const {
    std::string out;
    dump_impl(out, indent, 0);
    return out;
}

// Parser
class JsonParser {
public:
    explicit JsonParser(const std::string& str) : src_(str), len_(str.size()) {}

    JsonValue parse() {
        skip_whitespace();
        if (pos_ >= len_) return JsonValue();
        JsonValue val = parse_value();
        skip_whitespace();
        return val;
    }

private:
    const std::string& src_;
    size_t len_ = 0;
    size_t pos_ = 0;

    void skip_whitespace() {
        while (pos_ < len_) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                pos_++;
            } else {
                break;
            }
        }
    }

    char peek() const {
        return pos_ < len_ ? src_[pos_] : '\0';
    }

    char get() {
        return pos_ < len_ ? src_[pos_++] : '\0';
    }

    JsonValue parse_value() {
        skip_whitespace();
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return parse_string();
        if (c == 't' || c == 'f') return parse_boolean();
        if (c == 'n') return parse_null();
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parse_number();
        return JsonValue();
    }

    JsonValue parse_null() {
        if (pos_ + 4 <= len_ && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return JsonValue();
        }
        return JsonValue();
    }

    JsonValue parse_boolean() {
        if (pos_ + 4 <= len_ && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            return JsonValue(true);
        }
        if (pos_ + 5 <= len_ && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            return JsonValue(false);
        }
        return JsonValue(false);
    }

    JsonValue parse_number() {
        size_t start = pos_;
        if (peek() == '-') pos_++;
        while (pos_ < len_ && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            pos_++;
        }
        if (pos_ < len_ && src_[pos_] == '.') {
            pos_++;
            while (pos_ < len_ && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                pos_++;
            }
        }
        if (pos_ < len_ && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            pos_++;
            if (pos_ < len_ && (src_[pos_] == '+' || src_[pos_] == '-')) {
                pos_++;
            }
            while (pos_ < len_ && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                pos_++;
            }
        }
        std::string num_str = src_.substr(start, pos_ - start);
        try {
            double d = std::stod(num_str);
            return JsonValue(d);
        } catch (...) {
            return JsonValue(0.0);
        }
    }

    std::string parse_string_raw() {
        get(); // consume opening quote
        std::string s;
        while (pos_ < len_) {
            char c = get();
            if (c == '"') {
                return s;
            }
            if (c == '\\') {
                if (pos_ >= len_) break;
                char esc = get();
                switch (esc) {
                    case '"': s.push_back('"'); break;
                    case '\\': s.push_back('\\'); break;
                    case '/': s.push_back('/'); break;
                    case 'b': s.push_back('\b'); break;
                    case 'f': s.push_back('\f'); break;
                    case 'n': s.push_back('\n'); break;
                    case 'r': s.push_back('\r'); break;
                    case 't': s.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 <= len_) {
                            std::string hex = src_.substr(pos_, 4);
                            pos_ += 4;
                            try {
                                unsigned int codepoint = std::stoul(hex, nullptr, 16);
                                if (codepoint < 0x80) {
                                    s.push_back(static_cast<char>(codepoint));
                                } else if (codepoint < 0x800) {
                                    s.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
                                    s.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
                                } else {
                                    s.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
                                    s.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
                                    s.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
                                }
                            } catch (...) {}
                        }
                        break;
                    }
                    default:
                        s.push_back(esc);
                        break;
                }
            } else {
                s.push_back(c);
            }
        }
        return s;
    }

    JsonValue parse_string() {
        return JsonValue(parse_string_raw());
    }

    JsonValue parse_array() {
        get(); // consume '['
        std::vector<JsonValue> arr;
        skip_whitespace();
        if (peek() == ']') {
            get();
            return JsonValue(std::move(arr));
        }

        while (pos_ < len_) {
            arr.push_back(parse_value());
            skip_whitespace();
            char c = peek();
            if (c == ']') {
                get();
                break;
            }
            if (c == ',') {
                get();
                skip_whitespace();
            } else {
                break;
            }
        }
        return JsonValue(std::move(arr));
    }

    JsonValue parse_object() {
        get(); // consume '{'
        std::map<std::string, JsonValue> obj;
        skip_whitespace();
        if (peek() == '}') {
            get();
            return JsonValue(std::move(obj));
        }

        while (pos_ < len_) {
            skip_whitespace();
            if (peek() != '"') break;
            std::string key = parse_string_raw();
            skip_whitespace();
            if (peek() != ':') break;
            get(); // consume ':'
            skip_whitespace();
            JsonValue val = parse_value();
            obj[key] = std::move(val);

            skip_whitespace();
            char c = peek();
            if (c == '}') {
                get();
                break;
            }
            if (c == ',') {
                get();
                skip_whitespace();
            } else {
                break;
            }
        }
        return JsonValue(std::move(obj));
    }
};

JsonValue JsonValue::parse(const std::string& json_str) {
    JsonParser parser(json_str);
    return parser.parse();
}

} // namespace ytmp
