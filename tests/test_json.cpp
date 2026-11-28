#include "ytmp/common/json.hpp"
#include <cassert>
#include <iostream>
#include <functional>

void register_test(const std::string& name, std::function<void()> func);

static void test_json_basic() {
    std::string json_str = R"({
        "string_val": "hello world",
        "int_val": 42,
        "float_val": 3.1415,
        "bool_true": true,
        "bool_false": false,
        "null_val": null,
        "arr": [1, 2, "three", false]
    })";

    ytmp::JsonValue root = ytmp::JsonValue::parse(json_str);
    assert(root.is_object());
    assert(root.contains("string_val"));
    assert(root["string_val"].as_string() == "hello world");
    assert(root["int_val"].as_int() == 42);
    assert(root["int_val"].as_int64() == 42);
    assert(root["float_val"].as_double() > 3.14);
    assert(root["bool_true"].as_bool() == true);
    assert(root["bool_false"].as_bool() == false);
    assert(root["null_val"].is_null());

    assert(root["arr"].is_array());
    assert(root["arr"].size() == 4);
    assert(root["arr"][0].as_int() == 1);
    assert(root["arr"][1].as_int() == 2);
    assert(root["arr"][2].as_string() == "three");
    assert(root["arr"][3].as_bool() == false);
}

static void test_json_nested_dump() {
    ytmp::JsonValue obj;
    obj["name"] = "test";
    obj["count"] = 10;

    std::string dumped = obj.dump();
    ytmp::JsonValue parsed = ytmp::JsonValue::parse(dumped);
    assert(parsed["name"].as_string() == "test");
    assert(parsed["count"].as_int() == 10);
}

struct AutoRegisterJson {
    AutoRegisterJson() {
        register_test("JSON: Basic Types & Parsing", test_json_basic);
        register_test("JSON: Serialization & Roundtrip", test_json_nested_dump);
    }
} g_auto_register_json;
