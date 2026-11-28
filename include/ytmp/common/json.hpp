#pragma once

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <cstdint>

namespace ytmp {

class JsonValue {
public:
    enum class Type {
        Null,
        Boolean,
        Number,
        String,
        Array,
        Object
    };

    JsonValue();
    JsonValue(std::nullptr_t);
    JsonValue(bool b);
    JsonValue(int i);
    JsonValue(int64_t i);
    JsonValue(double d);
    JsonValue(const char* s);
    JsonValue(std::string s);
    JsonValue(std::vector<JsonValue> arr);
    JsonValue(std::map<std::string, JsonValue> obj);

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Boolean; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool(bool default_val = false) const;
    int64_t as_int64(int64_t default_val = 0) const;
    int as_int(int default_val = 0) const;
    double as_double(double default_val = 0.0) const;
    std::string as_string(const std::string& default_val = "") const;

    const std::vector<JsonValue>& as_array() const;
    std::vector<JsonValue>& as_array();

    const std::map<std::string, JsonValue>& as_object() const;
    std::map<std::string, JsonValue>& as_object();

    bool contains(const std::string& key) const;
    const JsonValue& operator[](const std::string& key) const;
    JsonValue& operator[](const std::string& key);

    const JsonValue& operator[](size_t index) const;
    JsonValue& operator[](size_t index);

    size_t size() const;

    std::string dump(int indent = -1) const;

    static JsonValue parse(const std::string& json_str);

private:
    Type type_ = Type::Null;
    bool bool_val_ = false;
    double num_val_ = 0.0;
    std::string str_val_;
    std::vector<JsonValue> arr_val_;
    std::map<std::string, JsonValue> obj_val_;

    void dump_impl(std::string& out, int indent, int current_indent) const;
};

} // namespace ytmp
