// A tiny dependency-free unit test framework.
//
//   TEST(name) { CHECK(x == 1); CHECK_NEAR(a, b, 1e-9); CHECK_THROWS(f(), hg::ConfigError); }
//
// CHECK records a failure and continues; REQUIRE aborts the current test.
#pragma once
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "../src/core/common.hpp"

namespace hg_test {

struct Case {
    std::string name, file;
    std::function<void()> fn;
};

std::vector<Case>& registry();
struct Registrar {
    Registrar(const char* name, const char* file, std::function<void()> fn);
};

struct RequireFailed {};
void report_failure(const char* file, int line, const std::string& message);
void note_check();

// Captures hg::warn() output for the lifetime of the object.
class WarnCapture {
public:
    WarnCapture();
    ~WarnCapture();
    std::vector<std::string> messages;
    bool contains(const std::string& text) const;
};

template <class T>
std::string show(const T& v) {
    std::ostringstream o;
    o << v;
    return o.str();
}

}  // namespace hg_test

#define HG_CAT2(a, b) a##b
#define HG_CAT(a, b) HG_CAT2(a, b)

#define TEST(name)                                                                  \
    static void name();                                                             \
    static hg_test::Registrar HG_CAT(reg_, name)(#name, __FILE__, name);            \
    static void name()

#define CHECK(cond)                                                                 \
    do {                                                                            \
        hg_test::note_check();                                                      \
        if (!(cond)) hg_test::report_failure(__FILE__, __LINE__, "CHECK(" #cond ")"); \
    } while (0)

#define REQUIRE(cond)                                                               \
    do {                                                                            \
        hg_test::note_check();                                                      \
        if (!(cond)) {                                                              \
            hg_test::report_failure(__FILE__, __LINE__, "REQUIRE(" #cond ")");      \
            throw hg_test::RequireFailed();                                         \
        }                                                                           \
    } while (0)

#define CHECK_EQ(a, b)                                                              \
    do {                                                                            \
        hg_test::note_check();                                                      \
        const auto va_ = (a);                                                       \
        const auto vb_ = (b);                                                       \
        if (!(va_ == vb_))                                                          \
            hg_test::report_failure(__FILE__, __LINE__,                             \
                                    std::string("CHECK_EQ(" #a ", " #b ") got ") +  \
                                        hg_test::show(va_) + " vs " + hg_test::show(vb_)); \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                       \
    do {                                                                            \
        hg_test::note_check();                                                      \
        const double va_ = (a), vb_ = (b);                                          \
        if (!(std::fabs(va_ - vb_) <= (tol)))                                       \
            hg_test::report_failure(__FILE__, __LINE__,                             \
                                    std::string("CHECK_NEAR(" #a ", " #b ") got ") + \
                                        hg_test::show(va_) + " vs " + hg_test::show(vb_)); \
    } while (0)

// Expression must throw `type`; the message must contain `needle` (use "" to skip).
#define CHECK_THROWS_MSG(expr, type, needle)                                        \
    do {                                                                            \
        hg_test::note_check();                                                      \
        bool threw_ = false;                                                        \
        try {                                                                       \
            (void)(expr);                                                           \
        } catch (const type& e_) {                                                  \
            threw_ = true;                                                          \
            if (std::string(e_.what()).find(needle) == std::string::npos)           \
                hg_test::report_failure(__FILE__, __LINE__,                         \
                                        std::string("exception text '") + e_.what() + \
                                            "' lacks '" + (needle) + "' in " #expr); \
        } catch (...) {                                                             \
            threw_ = true;                                                          \
            hg_test::report_failure(__FILE__, __LINE__, "wrong exception type from " #expr); \
        }                                                                           \
        if (!threw_) hg_test::report_failure(__FILE__, __LINE__, "no exception from " #expr); \
    } while (0)

#define CHECK_THROWS(expr, type) CHECK_THROWS_MSG(expr, type, "")
