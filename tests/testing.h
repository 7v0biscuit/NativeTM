// Minimal test helper: no external dependencies.
//
//   TEST(name) { CHECK(x); CHECK_EQ(a, b); }
//   int main() { return run_all_tests(); }
#pragma once
#include <cstdio>
#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace testing {

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

template <typename T>
std::string show(const T& v) {
    std::ostringstream os;
    if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char>) {
        os << v << " (0x" << std::hex << static_cast<unsigned long long>(v) << ")";
    } else {
        os << v;
    }
    return os.str();
}

inline void fail(const char* file, int line, const std::string& msg) {
    std::printf("  FAIL %s:%d: %s\n", file, line, msg.c_str());
    ++failures();
}

}  // namespace testing

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2(a, b)
#define TEST(name)                                                              \
    static void name();                                                         \
    static testing::Registrar TEST_CONCAT(registrar_, name)(#name, name);       \
    static void name()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) testing::fail(__FILE__, __LINE__, "CHECK(" #cond ")");      \
    } while (0)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        auto check_a_ = (a);                                                    \
        auto check_b_ = (b);                                                    \
        if (!(check_a_ == check_b_))                                            \
            testing::fail(__FILE__, __LINE__,                                   \
                          std::string(#a " == " #b ": ") + testing::show(check_a_) + \
                              " vs " + testing::show(check_b_));                \
    } while (0)

inline int run_all_tests() {
    int failed_cases = 0;
    for (auto& c : testing::registry()) {
        int before = testing::failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            testing::fail(c.name, 0, std::string("stopped: ") + e.what());
        }
        bool ok = testing::failures() == before;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", c.name);
        if (!ok) ++failed_cases;
    }
    std::printf("%zu tests, %d failed\n", testing::registry().size(), failed_cases);
    return failed_cases == 0 ? 0 : 1;
}
