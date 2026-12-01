// vtview: look at pictures in a terminal that can show Sixel, with zoom and pan.
//
//   vtview photo.jpg other.png ...
//
// Keys: arrows or h j k l pan, + and - zoom, 0 fits the picture to the window,
// 1 shows it at its real size, n / space / Page Down next picture, p / Backspace /
// Page Up the one before, q or Esc quits.
//
// Pictures are read with stb_image (PNG, JPEG, BMP, GIF (first frame), TGA, PSD, PNM, ...).
// It is built with vtmux (build/m) and installed with it (build/install). Needs tools/stb_image.h (public domain)
// and the vtpen submodule (for the terminal probe). Unix only.

#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS 32768
#include <stb_image.h>

#include "src/image.h"
#include "vtpen_probe_posix.h"   // from the vtpen submodule: asks the terminal what it can do

using namespace vtmux;
using vtpen::Capabilities;
using vtpen::probe_terminal;

// ---- terminal ------------------------------------------------------------------------

static termios saved_termios;
static bool raw_on = false;
static bool screen_on = false;
static volatile sig_atomic_t resized = 0, quit_signal = 0;

static void put(const std::string& s) {
  for (size_t done = 0; done < s.size();) {
    const ssize_t n = write(STDOUT_FILENO, s.data() + done, s.size() - done);
    if (n > 0) done += static_cast<size_t>(n);
    else if (n < 0 && errno == EINTR) continue;
    else return;
  }
}

static void restore() {
  if (screen_on) {
    put("\x1b[0m\x1b[?25h\x1b[?1049l");
    screen_on = false;
  }
  if (raw_on) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_termios);
    raw_on = false;
  }
}

static void on_winch(int) { resized = 1; }
static void on_term(int) { quit_signal = 1; }

// ---- keys ----------------------------------------------------------------------------

enum Key { NONE = 0, K_UP = 1000, K_DOWN, K_LEFT, K_RIGHT, K_PGUP, K_PGDN, K_HOME, K_END, K_ESC, K_RESIZE };

static std::string inbuf;

// Wait up to ms for input and add it to inbuf. False when nothing came.
static bool fill(int ms) {
  pollfd p{STDIN_FILENO, POLLIN, 0};
  const int r = poll(&p, 1, ms);
  if (r <= 0) return false;
  char buf[256];
  const ssize_t n = read(STDIN_FILENO, buf, sizeof buf);
  if (n <= 0) return false;
  inbuf.append(buf, static_cast<size_t>(n));
  return true;
}

// The next key, or NONE after about 100 ms with nothing typed. K_RESIZE when the window changed.
static int next_key() {
  if (inbuf.empty()) {
    if (resized) return K_RESIZE;
    fill(100);
    if (inbuf.empty()) return resized ? K_RESIZE : NONE;
  }
  const unsigned char c = static_cast<unsigned char>(inbuf[0]);
  if (c != 27) {
    inbuf.erase(0, 1);
    return c;
  }
  if (inbuf.size() == 1) fill(40);                  // a lone Esc, or the start of an arrow key?
  if (inbuf.size() == 1) { inbuf.clear(); return K_ESC; }
  if (inbuf[1] != '[' && inbuf[1] != 'O') { inbuf.erase(0, 2); return NONE; }  // Alt + a key: ignored
  size_t end = 2;                                    // up to the final byte (0x40 - 0x7e)
  for (;;) {
    while (end < inbuf.size() && (static_cast<unsigned char>(inbuf[end]) < 0x40 || static_cast<unsigned char>(inbuf[end]) > 0x7e)) end++;
    if (end < inbuf.size()) break;
    if (inbuf.size() > 32 || !fill(40)) { inbuf.clear(); return NONE; }
  }
  const std::string seq = inbuf.substr(2, end - 1);  // parameters and the final byte
  inbuf.erase(0, end + 1);
  const char f = seq.back();
  switch (f) {
    case 'A': return K_UP;
    case 'B': return K_DOWN;
    case 'C': return K_RIGHT;
    case 'D': return K_LEFT;
    case 'H': return K_HOME;
    case 'F': return K_END;
    case '~':
      if (seq[0] == '5') return K_PGUP;
      if (seq[0] == '6') return K_PGDN;
      if (seq[0] == '1' || seq[0] == '7') return K_HOME;
      if (seq[0] == '4' || seq[0] == '8') return K_END;
      return NONE;
    default: return NONE;
  }
}

// ---- pictures ------------------------------------------------------------------------

// Reads a file. On failure img is empty and `why` says what went wrong.
static bool load(const std::string& path, Image& img, std::string& why) {
  img = Image();
  int w = 0, h = 0, comp = 0;
  if (!stbi_info(path.c_str(), &w, &h, &comp)) {
    why = stbi_failure_reason() ? stbi_failure_reason() : "not a picture I can read";
    return false;
  }
  if (w <= 0 || h <= 0 || static_cast<unsigned long long>(w) * static_cast<unsigned long long>(h) > 120000000ull) {
    why = "picture is too big (" + std::to_string(w) + "x" + std::to_string(h) + ")";
    return false;
  }
  unsigned char* data = stbi_load(path.c_str(), &w, &h, &comp, 4);
  if (!data) {
    why = stbi_failure_reason() ? stbi_failure_reason() : "could not decode";
    return false;
  }
  img.w = w;
  img.h = h;
  img.pix.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (size_t i = 0; i < img.pix.size(); i++) {  // see-through parts are shown over black
    const unsigned char* p = data + i * 4;
    const int a = p[3];
    img.pix[i] = rgb(static_cast<unsigned>(p[0] * a / 255), static_cast<unsigned>(p[1] * a / 255), static_cast<unsigned>(p[2] * a / 255));
  }
  stbi_image_free(data);
  return true;
}

// A file name that is safe to print: control characters (which could do things to the
// terminal) become '?', and it is cut to at most `max` characters, never inside one.
static std::string printable(const std::string& path, size_t max) {
  const size_t slash = path.find_last_of('/');
  std::string s = slash == std::string::npos ? path : path.substr(slash + 1);
  for (char& c : s) if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = '?';
  size_t chars = 0, i = 0;
  for (; i < s.size(); i++) {
    if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
      if (chars == max) break;
      chars++;
    }
  }
  return s.substr(0, i);
}

// ---- the viewer ----------------------------------------------------------------------

struct Screen {
  int cols = 0, rows = 0, cell_w = 0, cell_h = 0;
  int max_w = 0, max_h = 0;  // 0: no limit stated
  bool sync = false;
};

static bool measure(Screen& s, const Capabilities& cap) {
  winsize ws{};
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0 || ws.ws_row == 0) {
    s.cols = cap.cols;
    s.rows = cap.rows;
  } else {
    s.cols = ws.ws_col;
    s.rows = ws.ws_row;
  }
  s.cell_w = cap.cell_w;
  s.cell_h = cap.cell_h;
  s.max_w = cap.max_width;
  s.max_h = cap.max_height;
  s.sync = cap.supports_sync_output();
  return s.cols >= 1 && s.rows >= 2 && s.cell_w >= 1 && s.cell_h >= 1;
}

int main(int argc, char** argv) {
  if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
    printf("usage: vtview picture [picture ...]\n"
           "  arrows or h j k l  pan          + -  zoom\n"
           "  0  fit to the window            1    real size\n"
           "  n space PageDown   next         p Backspace PageUp  previous\n"
           "  q or Esc           quit\n"
           "Needs a terminal that can show Sixel pictures.\n");
    return argc < 2 ? 2 : 0;
  }
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
    fprintf(stderr, "vtview: needs a terminal on standard input and output\n");
    return 2;
  }
  std::vector<std::string> files(argv + 1, argv + argc);

  std::string typed;
  Capabilities cap = probe_terminal(STDIN_FILENO, STDOUT_FILENO, 1000, false, &typed);
  if (!cap.usable()) {
    fprintf(stderr, "vtview: this terminal cannot show Sixel pictures, or did not say how big a character is.\n%s\n", cap.summary().c_str());
    return 1;
  }
  inbuf = typed;
  Screen sc;
  if (!measure(sc, cap)) {
    fprintf(stderr, "vtview: the window is too small\n");
    return 1;
  }

  if (tcgetattr(STDIN_FILENO, &saved_termios) != 0) return 1;
  termios t = saved_termios;
  cfmakeraw(&t);
  if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &t) != 0) return 1;
  raw_on = true;
  atexit(restore);
  struct sigaction sa{};
  sa.sa_handler = on_winch;
  sigaction(SIGWINCH, &sa, nullptr);  // no SA_RESTART: a resize wakes the wait for a key
  sa.sa_handler = on_term;
  sigaction(SIGTERM, &sa, nullptr);
  sigaction(SIGHUP, &sa, nullptr);
  put("\x1b[?1049h\x1b[?25l");
  screen_on = true;

  size_t index = 0;
  Image img;
  std::string problem;
  bool loaded = false;
  double zoom = 1, cx = 0, cy = 0;   // screen pixels per picture pixel; the picture point in the middle
  bool redraw = true, refit = true;

  while (!quit_signal) {
    if (!loaded) {
      loaded = true;
      if (!load(files[index], img, problem)) problem = "cannot show: " + problem;
      else problem.clear();
      refit = true;
      redraw = true;
    }
    const double W = static_cast<double>(std::min(sc.cols * sc.cell_w, sc.max_w > 0 ? sc.max_w : 1 << 30));
    const double H = static_cast<double>(std::min((sc.rows - 1) * sc.cell_h, sc.max_h > 0 ? sc.max_h : 1 << 30));
    const double fit = img.valid() ? std::min(1.0, std::min(W / img.w, H / img.h)) : 1.0;
    if (refit && img.valid()) {
      zoom = fit;
      cx = img.w / 2.0;
      cy = img.h / 2.0;
      refit = false;
    }

    if (redraw) {
      redraw = false;
      std::string out = sc.sync ? "\x1b[?2026h" : "";
      out += "\x1b[0m\x1b[2J";
      std::string info = problem;
      if (img.valid()) {
        zoom = std::clamp(zoom, fit, 64.0);
        const double vw = std::min<double>(img.w, W / zoom), vh = std::min<double>(img.h, H / zoom);
        cx = std::clamp(cx, vw / 2, img.w - vw / 2);
        cy = std::clamp(cy, vh / 2, img.h - vh / 2);
        const int dw = std::clamp(static_cast<int>(std::lround(vw * zoom)), 1, static_cast<int>(W));
        const int dh = std::clamp(static_cast<int>(std::lround(vh * zoom)), 1, static_cast<int>(H));
        std::vector<Rgb> part = resample(img, cx - vw / 2, cy - vh / 2, vw, vh, dw, dh);
        const std::string sixel = sixel_of(reduce_colours(part, dw, dh), dw, dh);
        const int cells_w = (dw + sc.cell_w - 1) / sc.cell_w, cells_h = (dh + sc.cell_h - 1) / sc.cell_h;
        const int col = std::max(0, (sc.cols - cells_w) / 2), row = std::max(0, (sc.rows - 1 - cells_h) / 2);
        out += "\x1b[" + std::to_string(row + 1) + ";" + std::to_string(col + 1) + "H" + sixel;
        char buf[160];
        snprintf(buf, sizeof buf, "%zu/%zu  %dx%d  %d%%  arrows pan  +/- zoom  0 fit  1 real  n/p next/prev  q quit",
                 index + 1, files.size(), img.w, img.h, static_cast<int>(std::lround(zoom * 100)));
        info = buf;
      }
      std::string line = " " + printable(files[index], static_cast<size_t>(std::max(8, sc.cols / 3))) + "  " + info;
      size_t chars = 0, cut = 0;
      for (; cut < line.size(); cut++)
        if ((static_cast<unsigned char>(line[cut]) & 0xC0) != 0x80) {
          if (chars == static_cast<size_t>(sc.cols)) break;
          chars++;
        }
      line.resize(cut);
      line.append(static_cast<size_t>(sc.cols) - chars, ' ');
      out += "\x1b[" + std::to_string(sc.rows) + ";1H\x1b[7m" + line + "\x1b[0m";
      if (sc.sync) out += "\x1b[?2026l";
      put(out);
    }

    const int k = next_key();
    if (k == NONE) continue;
    const double vw = img.valid() ? std::min<double>(img.w, W / zoom) : 0, vh = img.valid() ? std::min<double>(img.h, H / zoom) : 0;
    const double step_x = std::max(1.0, vw / 8), step_y = std::max(1.0, vh / 8);
    auto go = [&](size_t to) { index = to; loaded = false; };
    switch (k) {
      case 'q': case 'Q': case K_ESC: case 3: case 4: quit_signal = 1; break;
      case 'n': case ' ': case K_PGDN: case 'N': if (index + 1 < files.size()) go(index + 1); break;
      case 'p': case 'P': case 127: case 8: case K_PGUP: if (index > 0) go(index - 1); break;
      case K_LEFT: case 'h': cx -= step_x; redraw = true; break;
      case K_RIGHT: case 'l': cx += step_x; redraw = true; break;
      case K_UP: case 'k': cy -= step_y; redraw = true; break;
      case K_DOWN: case 'j': cy += step_y; redraw = true; break;
      case '+': case '=': case 'i': zoom *= 1.25; redraw = true; break;
      case '-': case '_': case 'o': zoom /= 1.25; redraw = true; break;
      case '0': case K_HOME: refit = true; redraw = true; break;
      case '1': zoom = 1; redraw = true; break;
      case K_RESIZE: {
        resized = 0;
        std::string more;
        Capabilities c2 = probe_terminal(STDIN_FILENO, STDOUT_FILENO, 500, false, &more);
        inbuf += more;
        if (c2.usable()) cap = c2;
        if (measure(sc, cap)) { redraw = true; refit = true; }
        break;
      }
      default: break;
    }
  }
  return 0;
}
