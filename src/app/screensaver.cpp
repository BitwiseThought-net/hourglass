#include "screensaver.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace hg {

namespace fs = std::filesystem;

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}
}  // namespace

SaverRequest parse_saver_request(const std::string& arg) {
    const std::string a = lower(arg);
    if (a == "/s") return SaverRequest::Run;
    if (a == "/c" || a.compare(0, 3, "/c:") == 0) return SaverRequest::Configure;
    if (a == "/p" || a.compare(0, 3, "/p:") == 0) return SaverRequest::Preview;
    return SaverRequest::None;
}

bool is_window_handle_arg(const std::string& arg) {
    return !arg.empty() && std::all_of(arg.begin(), arg.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

bool DismissDetector::on_motion(int dx, int dy, double now) {
    if (dismissed_) return true;
    if (in_grace(now)) return false;
    moved_ += std::abs(dx) + std::abs(dy);
    if (moved_ >= threshold_) dismissed_ = true;
    return dismissed_;
}

bool DismissDetector::on_activity(double now) {
    if (dismissed_) return true;
    if (in_grace(now)) return false;
    dismissed_ = true;
    return true;
}

std::string user_config_dir() {
#if defined(_WIN32)
    const std::string appdata = env("APPDATA");
    return appdata.empty() ? "" : (fs::path(appdata) / "Hourglass").string();
#else
    const std::string xdg = env("XDG_CONFIG_HOME");
    if (!xdg.empty()) return (fs::path(xdg) / "hourglass").string();
    const std::string home = env("HOME");
    return home.empty() ? "" : (fs::path(home) / ".config" / "hourglass").string();
#endif
}

std::string executable_dir() {
    std::error_code ec;
#if defined(_WIN32)
    char buf[MAX_PATH * 2] = {0};
    const DWORD n = GetModuleFileNameA(nullptr, buf, static_cast<DWORD>(sizeof buf - 1));
    if (n == 0) return "";
    return fs::path(std::string(buf, n)).parent_path().string();
#else
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return "";
    return p.parent_path().string();
#endif
}

std::vector<std::string> config_candidates(const std::string& from_env, const std::string& user_dir,
                                           const std::string& exe_dir) {
    std::vector<std::string> out;
    if (!from_env.empty()) out.push_back(from_env);
    if (!user_dir.empty()) out.push_back((fs::path(user_dir) / "config.json").string());
    if (!exe_dir.empty()) out.push_back((fs::path(exe_dir) / "config.json").string());
    out.push_back("config.json");
    return out;
}

std::string first_existing(const std::vector<std::string>& paths) {
    std::error_code ec;
    for (const std::string& p : paths)
        if (!p.empty() && fs::is_regular_file(p, ec)) return p;
    return "";
}

std::string find_saver_config() {
    return first_existing(config_candidates(env("HOURGLASS_CONFIG"), user_config_dir(), executable_dir()));
}

std::string ensure_user_config(const std::string& user_dir, const std::string& source) {
    if (user_dir.empty()) return "";
    std::error_code ec;
    const fs::path target = fs::path(user_dir) / "config.json";
    if (fs::is_regular_file(target, ec)) return target.string();
    if (source.empty() || !fs::is_regular_file(source, ec)) return "";
    fs::create_directories(user_dir, ec);
    if (ec) return "";
    fs::copy_file(source, target, fs::copy_options::skip_existing, ec);
    return ec ? "" : target.string();
}

std::vector<std::string> editor_argv(const std::string& path) {
    if (path.empty()) return {};
    return {"xdg-open", path[0] == '-' ? "./" + path : path};
}

bool open_in_editor(const std::string& path) {
    if (!env("HOURGLASS_NO_EDITOR").empty()) return true;
#if defined(_WIN32)
    const HINSTANCE r = ShellExecuteA(nullptr, "open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(r) > 32;
#else
    const std::vector<std::string> argv = editor_argv(path);
    if (argv.empty()) return false;
    // Start the program directly (no shell, so the file name is never interpreted) and detach it.
    const pid_t child = fork();  // coverage-exempt: starts a real program
    if (child < 0) return false;  // coverage-exempt
    if (child == 0) {  // coverage-exempt
        if (fork() != 0) _exit(0);  // coverage-exempt: the grandchild is adopted by init, no zombie
        const int null = open("/dev/null", O_RDWR);  // coverage-exempt
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); }  // coverage-exempt
        execlp(argv[0].c_str(), argv[0].c_str(), argv[1].c_str(), static_cast<char*>(nullptr));  // coverage-exempt
        _exit(127);  // coverage-exempt
    }
    int status = 0;  // coverage-exempt
    waitpid(child, &status, 0);  // coverage-exempt
    return true;  // coverage-exempt
#endif
}

std::string embedded_window_id() { return env("XSCREENSAVER_WINDOW"); }

void adopt_embedded_window(const std::string& id) {
    if (id.empty()) return;
#if defined(_WIN32)
    _putenv_s("SDL_VIDEO_X11_WINDOWID", id.c_str());
#else
    setenv("SDL_VIDEO_X11_WINDOWID", id.c_str(), 1);
#endif
}

}  // namespace hg
