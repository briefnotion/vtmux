// Session: one console. A program (the shell, or a command) running on a pseudo-terminal, and the Emulator that keeps the screen
// its output makes. A reader thread feeds the emulator as the program writes; the UI thread writes the keys, resizes, and publishes
// what changed into a Picture. Everything the two threads share is behind one lock, held only for a feed or for a publish.
// On Windows the pseudo-terminal is a pseudo console (ConPTY, Windows 10 1809 or later); see session_win.inc.
#pragma once

#include <sys/types.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "emulator.h"
#include "render.h"
#include "vtscreen/vtscreen.h"

namespace vtmux {

#if defined(_WIN32) && !defined(__MINGW32__)
using pid_t = int;                               // Visual C++ has no pid_t: a Windows process id
#endif

// The program a console runs when it is given none: $SHELL (or /bin/sh) on Unix; on Windows $SHELL if it names a program that can be
// found (on the PATH, say: bash, pwsh), else PowerShell (pwsh, else Windows PowerShell), else %ComSpec% (cmd.exe).
std::string default_shell();

#ifdef _WIN32
// Whether programs on a console can draw Sixel pictures: only on Windows Terminal's pseudo console (OpenConsole.exe), which vtmux
// uses when it runs in Windows Terminal or finds one beside itself; the one built into Windows drops them.
bool pictures_pass_through();
#endif

// The input modes of the program in a session, which the real terminal must be put in so that it sends keys the way the program
// expects (see DESIGN.md: Input).
struct InputModes {
    bool application_cursor_keys = false;
    bool application_keypad = false;
    bool bracketed_paste = false;
    bool focus_reporting = false;
    int mouse_tracking = 0;
    bool mouse_sgr = false;
    bool operator==(const InputModes& o) const {
        return application_cursor_keys == o.application_cursor_keys && application_keypad == o.application_keypad &&
               bracketed_paste == o.bracketed_paste && focus_reporting == o.focus_reporting &&
               mouse_tracking == o.mouse_tracking && mouse_sgr == o.mouse_sgr;
    }
    bool operator!=(const InputModes& o) const { return !(*this == o); }
};

class Session {
public:
    // rows x cols is the size of the program's screen. command is the program and its arguments; empty means the user's shell.
    Session(int rows, int cols, std::vector<std::string> command = {}, size_t scrollback_lines = 2000);
    ~Session();                                  // hangs the program up, and waits for it and the reader thread
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // What the real terminal can do (see Emulator::set_graphics): the size of one of its cells in pixels, and Sixel. Say it before start(),
    // so the program is told the pixel size of its terminal from its first moment; later is fine too (the size is told again).
    void set_graphics(int cell_w, int cell_h, bool sixel);

    // Start the program. False, with the reason, if it could not be started.
    bool start(std::string& error);

    // ---- from the UI thread
    void write_input(const char* data, size_t size);
    void write_input(const std::string& s) { write_input(s.data(), s.size()); }
    void resize(int rows, int cols);             // the screen, and the program is told (SIGWINCH)

    // Write what changed on the screen into pic (a retained Picture, rows + 1 by cols); see PanePainter. True if any row was written.
    bool publish(vtscreen::Picture& pic, bool show_cursor, const Theme& theme);
    void invalidate() { std::lock_guard<std::mutex> lock(mutex_); painter_.invalidate(); }

    // The view into the history. 0 is the live screen. scroll_by moves it back (positive) or forward (negative) by lines and says
    // where it is now; scroll_reset goes back to live. New output while scrolled back keeps the lines on the screen where they were.
    bool alt_screen();                  // a full-screen program (vim, micro, less) is on the alternate screen
    size_t scroll_by(long lines, size_t* history = nullptr);
    void scroll_reset();
    size_t scroll_back(size_t* history = nullptr);

    InputModes modes();
    std::string title();
    // Clipboard writes (OSC 52) the program made since last asked, as sequences for the real terminal. has_clipboard() is a cheap look.
    bool has_clipboard() const { return clip_flag_.load(); }
    std::vector<std::string> take_clipboard();
    int rows();
    int cols();

    // ---- the program's end
    bool exited() const { return exited_.load(); }
    // Once exited() is true: as waitpid gives it (see WIFEXITED) on Unix, the process's exit code on Windows.
    int exit_status() const { return exit_status_.load(); }
    pid_t pid() const { return pid_; }

    // ---- for tests
    template <class F> auto with_emulator(F f) { std::lock_guard<std::mutex> lock(mutex_); return f(emulator_); }

    std::string name;                            // what the bar calls it

private:
    void reader();
    void hang_up();
    void tell_size();
    int cell_w_ = 0, cell_h_ = 0;                // the real terminal's cell in pixels (0: not known), told to the program with the size

    int rows_, cols_;
    std::vector<std::string> command_;
    pid_t pid_ = -1;
#ifdef _WIN32
    void close_console();
    void end_programs();
    bool has_terminal() const { return in_write_ != nullptr; }
    void* job_ = nullptr;                        // the program and all it starts (a job object): ended together
    std::atomic<bool> reader_done_{false};
    void* console_ = nullptr;                    // the pseudo console (HPCON), guarded by console_mutex_
    bool own_console_ = false;                   // it is Windows Terminal's OpenConsole, started by us (see session_win.inc)
    std::mutex console_mutex_;
    void* process_ = nullptr;                    // the program (a process handle)
    void* in_write_ = nullptr;                   // our end of the pipe the console reads the keys from
    void* out_read_ = nullptr;                   // our end of the pipe the console writes the screen to
    void* stop_event_ = nullptr;                 // wakes the waiter thread when it is to stop
    std::thread waiter_;                         // waits for the program to end, then closes the console
#else
    bool has_terminal() const { return master_ >= 0; }
    int master_ = -1;
    int wake_[2] = {-1, -1};                     // a pipe to wake the reader thread when it is to stop
#endif
    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<bool> exited_{false};
    std::atomic<bool> clip_flag_{false};
    std::atomic<int> exit_status_{0};

    std::mutex mutex_;                           // guards the emulator and the painter
    Emulator emulator_;
    PanePainter painter_;
    size_t scroll_back_ = 0;                     // lines scrolled back (guarded by the mutex)
    int told_rows_ = 0, told_cols_ = 0;          // the size the program was last told (guarded by the mutex)
    size_t last_history_ = 0;                    // the history's size when last published
};

}  // namespace vtmux
