#include "session.h"

#include <algorithm>

namespace vtmux {

Session::Session(int rows, int cols, std::vector<std::string> command, size_t scrollback_lines)
    : rows_(rows), cols_(cols), command_(std::move(command)), emulator_(rows, cols, scrollback_lines) { told_rows_ = rows; told_cols_ = cols; }

Session::~Session() {
    hang_up();
}

void Session::set_graphics(int cell_w, int cell_h, bool sixel) {
    std::lock_guard<std::mutex> lock(mutex_);
    cell_w_ = cell_w > 0 && cell_h > 0 ? cell_w : 0;
    cell_h_ = cell_w_ > 0 ? cell_h : 0;
#ifdef _WIN32
    // The system's pseudo console drops the Sixel (and ReGIS) a program writes, and answers "what are you" itself, without them; only
    // some of the other questions reach the emulator, and late. On it the program is told no pictures, always: it draws letters, never
    // into nothing. Windows Terminal's pseudo console passes them on (see pictures_pass_through).
    if (!pictures_pass_through()) sixel = false;
#endif
    emulator_.set_graphics(cell_w, cell_h, sixel);
    if (has_terminal()) tell_size();                // a program that is already running learns the pixel size too
}

void Session::resize(int rows, int cols) {
    std::lock_guard<std::mutex> lock(mutex_);
    rows_ = rows; cols_ = cols;
    emulator_.resize(rows, cols);
    painter_.invalidate();
    tell_size();
}

bool Session::publish(vtscreen::Picture& pic, bool show_cursor, const Theme& theme) {
    std::lock_guard<std::mutex> lock(mutex_);
    const size_t history = emulator_.scrollback_size();
    if (scroll_back_ > 0 && history > last_history_) scroll_back_ += history - last_history_;       // the lines on the screen stay put
    last_history_ = history;
    scroll_back_ = std::min(scroll_back_, history);
    return painter_.paint(emulator_, pic, show_cursor && scroll_back_ == 0, theme, scroll_back_) > 0;
}

bool Session::alt_screen() {
    std::lock_guard<std::mutex> lock(mutex_);
    return emulator_.alt_screen();
}

size_t Session::scroll_by(long lines, size_t* history) {
    std::lock_guard<std::mutex> lock(mutex_);
    const size_t total = emulator_.scrollback_size();
    long now = (long)scroll_back_ + lines;
    now = std::max(0L, std::min(now, (long)total));
    scroll_back_ = (size_t)now;
    if (history) *history = total;
    return scroll_back_;
}

void Session::scroll_reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    scroll_back_ = 0;
}

size_t Session::scroll_back(size_t* history) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (history) *history = emulator_.scrollback_size();
    return scroll_back_;
}

InputModes Session::modes() {
    std::lock_guard<std::mutex> lock(mutex_);
    InputModes m;
    m.application_cursor_keys = emulator_.application_cursor_keys();
    m.application_keypad = emulator_.application_keypad();
    m.bracketed_paste = emulator_.bracketed_paste();
    m.focus_reporting = emulator_.focus_reporting();
    m.mouse_tracking = emulator_.mouse_tracking();
    m.mouse_sgr = emulator_.mouse_sgr();
    return m;
}

std::vector<std::string> Session::take_clipboard() {
    std::lock_guard<std::mutex> lock(mutex_);
    clip_flag_ = false;
    return emulator_.take_clipboard();
}

std::string Session::title() {
    std::lock_guard<std::mutex> lock(mutex_);
    return emulator_.title();
}

int Session::rows() { std::lock_guard<std::mutex> lock(mutex_); return rows_; }
int Session::cols() { std::lock_guard<std::mutex> lock(mutex_); return cols_; }

}  // namespace vtmux

// Starting, feeding and ending the program: a pseudo-terminal on Unix, a pseudo console (ConPTY) on Windows.
#ifdef _WIN32
#include "session_win.inc"
#else
#include "session_posix.inc"
#endif
