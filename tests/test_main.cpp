#include <iostream>
#include <vector>
#include <string>
#include <functional>

struct TestCase {
    std::string name;
    std::function<void()> func;
};

static std::vector<TestCase>& get_test_cases() {
    static std::vector<TestCase> cases;
    return cases;
}

void register_test(const std::string& name, std::function<void()> func) {
    get_test_cases().push_back({name, std::move(func)});
}

int main() {
    std::cout << "Running ytmp unit tests...\n";
    std::cout << "==========================\n";

    int passed = 0;
    int failed = 0;

    for (const auto& tc : get_test_cases()) {
        std::cout << "  RUN:  " << tc.name << "\n";
        try {
            tc.func();
            std::cout << "  PASS: " << tc.name << "\n";
            passed++;
        } catch (const std::exception& e) {
            std::cout << "  FAIL: " << tc.name << " (" << e.what() << ")\n";
            failed++;
        } catch (...) {
            std::cout << "  FAIL: " << tc.name << " (Unknown exception)\n";
            failed++;
        }
    }

    std::cout << "==========================\n";
    std::cout << "Tests passed: " << passed << ", Failed: " << failed << "\n";
    return failed == 0 ? 0 : 1;
}
