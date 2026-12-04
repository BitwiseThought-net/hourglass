// Screensaver support: the Windows command line (/s /c /p), when to end the saver on input,
// and where to look for the configuration when the program is started by the system.
#pragma once
#include <string>
#include <vector>

namespace hg {

// What the operating system asked for.  Windows starts a screensaver (.scr) with:
//   /s  run it            /c or /c:HWND  show its settings            /p HWND or /p:HWND  preview
enum class SaverRequest { None, Run, Configure, Preview };
SaverRequest parse_saver_request(const std::string& arg);
// True for the window handle that follows "/p" or "/c" as a separate argument.
bool is_window_handle_arg(const std::string& arg);

// Decides when input should end the screensaver.  Anything in the first moments is ignored (the
// system often sends a stray mouse event as the saver starts), small mouse movements are
// ignored, and any key press or click ends it.
class DismissDetector {
public:
    explicit DismissDetector(double grace_seconds = 0.5, long threshold_pixels = 12)
        : grace_(grace_seconds), threshold_(threshold_pixels) {}
    void start(double now) { start_ = now; moved_ = 0; dismissed_ = false; }
    bool on_motion(int dx, int dy, double now);
    bool on_activity(double now);  // key press, click, touch
    bool dismissed() const { return dismissed_; }

private:
    bool in_grace(double now) const { return now - start_ < grace_; }
    double grace_, start_ = 0;
    long threshold_, moved_ = 0;
    bool dismissed_ = false;
};

// Folder of the per-user configuration: %APPDATA%\Hourglass on Windows,
// $XDG_CONFIG_HOME/hourglass or ~/.config/hourglass elsewhere.  Empty if it cannot be found.
std::string user_config_dir();
// Folder that holds the running program (empty if unknown).
std::string executable_dir();
// Config files to try, best first: `from_env` (HOURGLASS_CONFIG), the per-user folder, the folder
// of the program, the current folder.  Empty entries are skipped.
std::vector<std::string> config_candidates(const std::string& from_env, const std::string& user_dir,
                                           const std::string& exe_dir);
// The first candidate that exists, or "".
std::string first_existing(const std::vector<std::string>& paths);
// The config the screensaver should use when none was named on the command line.
std::string find_saver_config();

// Makes sure `user_dir`/config.json exists, copying `source` there when it does not.  Returns the
// path (empty when it cannot be created).
std::string ensure_user_config(const std::string& user_dir, const std::string& source);
// The program and arguments that open `path` in the default editor (Linux): never a shell line.
// Empty when `path` is empty.  A leading "-" is shielded so it cannot be read as an option.
std::vector<std::string> editor_argv(const std::string& path);
// Opens a file in the system's default editor.  Returns false when that is not possible.
// Does nothing (and returns true) when HOURGLASS_NO_EDITOR is set, which the tests use.
bool open_in_editor(const std::string& path);

// XScreenSaver (and compatible) run a saver inside a window they own and name it in
// $XSCREENSAVER_WINDOW.  Returns that id as text, or "" when not embedded.
std::string embedded_window_id();
// Tells SDL to draw into that window.
void adopt_embedded_window(const std::string& id);

}  // namespace hg
