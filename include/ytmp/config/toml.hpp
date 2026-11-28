#pragma once

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <optional>

namespace ytmp {

class TomlValue {
public:
    enum class Type {
        String,
        Integer,
        Float,
        Boolean,
        Array,
        Table
    };

    TomlValue() : type_(Type::String), str_val_("") {}
    TomlValue(std::string s) : type_(Type::String), str_val_(std::move(s)) {}
    TomlValue(const char* s) : type_(Type::String), str_val_(s ? s : "") {}
    TomlValue(int64_t i) : type_(Type::Integer), int_val_(i) {}
    TomlValue(long long int i) : type_(Type::Integer), int_val_(static_cast<int64_t>(i)) {}
    TomlValue(int i) : type_(Type::Integer), int_val_(i) {}
    TomlValue(double d) : type_(Type::Float), float_val_(d) {}
    TomlValue(bool b) : type_(Type::Boolean), bool_val_(b) {}
    TomlValue(std::vector<TomlValue> arr) : type_(Type::Array), arr_val_(std::move(arr)) {}
    TomlValue(std::map<std::string, TomlValue> tbl) : type_(Type::Table), table_val_(std::move(tbl)) {}

    Type type() const { return type_; }
    bool is_string() const { return type_ == Type::String; }
    bool is_integer() const { return type_ == Type::Integer; }
    bool is_float() const { return type_ == Type::Float; }
    bool is_bool() const { return type_ == Type::Boolean; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_table() const { return type_ == Type::Table; }

    std::string as_string(const std::string& def = "") const;
    int64_t as_int64(int64_t def = 0) const;
    int as_int(int def = 0) const;
    double as_double(double def = 0.0) const;
    bool as_bool(bool def = false) const;
    const std::vector<TomlValue>& as_array() const;
    std::vector<TomlValue>& as_array();
    const std::map<std::string, TomlValue>& as_table() const;
    std::map<std::string, TomlValue>& as_table();

    bool contains(const std::string& key) const;
    const TomlValue& operator[](const std::string& key) const;
    TomlValue& operator[](const std::string& key);

    static TomlValue parse_string(const std::string& toml_content);
    static TomlValue parse_file(const std::string& filepath);

private:
    Type type_;
    std::string str_val_;
    int64_t int_val_ = 0;
    double float_val_ = 0.0;
    bool bool_val_ = false;
    std::vector<TomlValue> arr_val_;
    std::map<std::string, TomlValue> table_val_;
};

} // namespace ytmp
