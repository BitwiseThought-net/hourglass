#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iostream>

#include "test_framework.hpp"

namespace hg_test {

namespace {
int g_failures_in_case = 0;
long g_checks = 0;
}  // namespace

std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}

Registrar::Registrar(const char* name, const char* file, std::function<void()> fn) {
    registry().push_back({name, file, std::move(fn)});
}

void report_failure(const char* file, int line, const std::string& message) {
    ++g_failures_in_case;
    std::printf("    FAIL %s:%d  %s\n", file, line, message.c_str());
}

void note_check() { ++g_checks; }

WarnCapture::WarnCapture() {
    hg::set_warn_sink([this](const std::string& m) { messages.push_back(m); });
}
WarnCapture::~WarnCapture() { hg::set_warn_sink({}); }
bool WarnCapture::contains(const std::string& text) const {
    for (const auto& m : messages)
        if (m.find(text) != std::string::npos) return true;
    return false;
}

}  // namespace hg_test

int main(int argc, char** argv) {
    using namespace hg_test;
    std::string filter;
    bool list = false, quiet = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--list")) list = true;
        else if (!std::strcmp(argv[i], "-q")) quiet = true;
        else filter = argv[i];
    }
    auto& cases = registry();
    std::stable_sort(cases.begin(), cases.end(),
                     [](const Case& a, const Case& b) { return a.file < b.file; });
    if (list) {
        for (const auto& c : cases) std::printf("%s\n", c.name.c_str());
        return 0;
    }
    int ran = 0, failed = 0;
    for (const auto& c : cases) {
        if (!filter.empty() && c.name.find(filter) == std::string::npos) continue;
        ++ran;
        g_failures_in_case = 0;
        if (!quiet) std::printf("[ RUN  ] %s\n", c.name.c_str());
        std::fflush(stdout);
        try {
            c.fn();
        } catch (const RequireFailed&) {
        } catch (const std::exception& e) {
            report_failure(c.file.c_str(), 0, std::string("unexpected exception: ") + e.what());
        } catch (...) {
            report_failure(c.file.c_str(), 0, "unexpected unknown exception");
        }
        if (g_failures_in_case) {
            ++failed;
            std::printf("[ FAIL ] %s\n", c.name.c_str());
        }
    }
    std::printf("\n%d tests, %ld checks, %d failed\n", ran, g_checks, failed);
    return failed ? 1 : 0;
}
