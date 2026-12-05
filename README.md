Language: [English](https://github.com/briefnotion/vtmux/blob/main/README.md), [Español](https://github.com/briefnotion/vtmux/blob/main/README.es.md), [Français](https://github.com/briefnotion/vtmux/blob/main/README.fr.md), [Deutsch](https://github.com/briefnotion/vtmux/blob/main/README.de.md), [日本語](https://github.com/briefnotion/vtmux/blob/main/README.ja.md), [中文](https://github.com/briefnotion/vtmux/blob/main/README.zh.md), [Corporate](https://github.com/briefnotion/vtmux/blob/main/README.corporate.md), [Cajun](https://github.com/briefnotion/vtmux/blob/main/README.cajun.md), [CyberPunk](https://github.com/briefnotion/vtmux/blob/main/README.cyberpunk.md)

# vtmux

A terminal multiplexer with sliding and fading transitions. Run `vtmux` in a console and you get what looks like the same console, with one extra row at the
bottom: the control bar. Everything works as it did. Press `Ctrl-B` and the bar changes colour: you are in command mode, where you can
make and close consoles by typing a command after a colon, or flip between consoles with the left and right arrow keys, and the
screens slide (or fade) into each other.

![vtmux](docs/demo_sheet.png)

*vtmux running real programs, with its bar along the bottom. Top: the radar map from [vtweather](https://github.com/briefnotion/vtweather) in the
second console, with `Ctrl-B` pressed (the bar is amber, command mode). Bottom left: the thunderstorm scene from vtshow, in the fourth console.
Bottom right: a chat program showing Chinese text (生日快乐, "happy birthday"), drawn two columns wide.*

It is built on [vtscreen](https://github.com/briefnotion/vtscreen), the same drawing library as vtshow and vtweather, with its
retained pictures: an idle console costs next to nothing to draw. The terminal emulator inside (`src/emulator.*`) is new, a state
machine parser and a screen in memory that is tested against `tmux` and `pyte`.

## Build and run

Linux, `g++` with C++17, `cmake` 3.16 or later, `git`:

    git clone --recursive --shallow-submodules --depth 1 https://github.com/briefnotion/vtmux.git
    cd vtmux/build
    ./m
    ./vtmux

`./m` (in the `build` directory) builds vtmux, or rebuilds it after a change. It also fetches the `vtscreen` submodule if the clone was made
without it, and tells you if `cmake` or a compiler is missing. `./m test` builds the tests too and runs them, and `./m clean` removes what
was built.

`./install` (also in `build`) runs `./m` and then copies `vtmux` to `~/.local/bin`, so you can type `vtmux` at any prompt (or to `/usr/local/bin`
if you run it as root). `./install --system` puts it in `/usr/local/bin` for everyone (it asks for sudo), `./install DIR` puts it in `DIR`, and
`./install --remove` takes it away again. If the folder is not in your `PATH` it says so and shows the line to add.
`./m` also builds **vtview**, a picture viewer (see [vtview](#vtview-look-at-pictures)), and `./install` installs it next to `vtmux` (and `--remove` takes both away). vtview is left out on Windows and when the `vtpen` submodule is missing; vtmux itself does not need it.

The same thing as `./m` by hand: `cmake -B build && cmake --build build`. `-DVTMUX_TESTS=OFF` skips building the tests.

**Windows** (10 version 1809 or later, best run in Windows Terminal): Visual Studio 2019 or later with "Desktop development with C++",
which brings CMake and Ninja too, and `git`. From a normal prompt:

    git clone --recursive --shallow-submodules --depth 1 https://github.com/briefnotion/vtmux.git
    cd vtmux\build
    .\m.bat
    .\vtmux.exe

`m.bat` finds Visual Studio itself; `m.bat test` and `m.bat clean` work as on Linux. `.\install.bat` (also in `build`) runs `m.bat` and
copies `vtmux.exe` to `%LOCALAPPDATA%\Programs\vtmux`, and puts that folder on your own PATH (open a new terminal, then type `vtmux`);
`install.bat DIR` installs into `DIR` instead, and `install.bat --remove` takes it away again, PATH entry included. Installing again while
vtmux runs is fine. Each console is a Windows pseudo console (ConPTY), and
with no command it runs `%SHELL%` if that names a program it can find (`set SHELL=bash`, say), else PowerShell (`pwsh` if it is installed,
else Windows PowerShell), else `%ComSpec%` (cmd). Closing a console ends everything that runs on it (it is a Windows job).

**Pictures on Windows.** A pseudo console is a terminal of its own in between, and the one built into Windows drops the Sixel and ReGIS
pictures a program draws and answers the program's questions about the terminal itself. Windows Terminal ships a newer one,
`OpenConsole.exe`, which passes both on, so when vtmux runs in Windows Terminal it uses that one: it copies it once to
`%LOCALAPPDATA%\vtmux\openconsole\<Windows Terminal's version>\` (Windows does not let other programs start it where it is installed) and
starts each console on it, the way Windows Terminal itself does. Programs inside (vtshow's scenes, or a Linux program over ssh) then
draw their pictures as they do on Linux. `VTMUX_OPENCONSOLE` names another `OpenConsole.exe` (one next to `vtmux.exe` is used too), and
`VTMUX_OPENCONSOLE=system` keeps the built-in one, on which vtmux tells programs that there are no pictures, so they draw letters.
Either way programs are not told the size of the terminal in pixels.

    vtmux [--transition slide|dip|dissolve|crossfade] [--transition-ms N] [--no-color] [--no-images] [--fps N] [-- command args ...]

With no command the first console runs your shell (`$SHELL`; on Windows, PowerShell). Programs inside run with `TERM=xterm-256color`.

## Keys

In normal mode every key goes to the program in the console, untouched (Ctrl-C and Ctrl-Z too). The keys watched are `Ctrl-B`, and
`Alt` with the arrows:

- `Alt-Left`, `Alt-Right` switch to the previous or the next console straight away.
- `Alt-Up`, `Alt-Down` look back through the console's history a line at a time, as the arrows do in command mode; typing returns to the live
  screen. A full-screen program (vim, micro, less) keeps these two for itself.

A program that wants all four (micro uses `Alt-Left` and `Alt-Right` for the start and end of a line) gets them after `:set alt-arrows off`.
Your terminal or desktop may take them before vtmux sees them: Windows Terminal uses Alt and the arrows to move between its own split panes.

| in command mode (after `Ctrl-B`) | does |
|---|---|
| `Left`, `Right` | the previous, the next console, with the transition (a slide along the row of consoles; from the last, `Right` slides all the way back to the first); it stays in command mode so you can keep flipping |
| `1` to `9` | that console, and back to normal mode |
| `c`, `n`, `p` | a new console, the next, the previous (as in tmux) |
| `Up`, `Down`, `PageUp`, `PageDown`, `Home` | look back through the console's history (2000 lines); the bar shows how far back. `End` returns to the live screen |
| `:` | type a command (Enter runs it, Esc gives up, Backspace edits, Ctrl-U clears) |
| `Esc`, `Enter` | back to normal mode (and to the live screen). Typing into the console does the same |
| `Ctrl-B` | send a real Ctrl-B to the program, and back to normal mode |

## Sliding

The consoles sit side by side in a row, in the order on the bar. Switching slides the view along the row, so both screens show part of the way
and a jump over several consoles shows the ones between going past. A key pressed while a slide is moving starts the next one from where the
view is now. A new console (`new`) goes in next to the one shown, on its right, in two steps: first the old one slides off to the left, leaving empty space (the void, a dark blue by default), then the new one drops in from the top. Closing is two steps too: the closed console drops off the bottom, then the one to its left (or the next, if it was the first) slides in. Both together take one and a half times what one step does. The bar stays still, and the
cursor is drawn once a console has landed. Everything is timed by the clock, so a slow terminal skips frames and the slide takes as long.

## Copy and paste

- In an ordinary console (a listing, a shell) select with the mouse as you always do: your terminal program does that, and vtmux is not in the way.
- A program that uses the mouse itself (micro, btop, vim with `mouse=a`) gets the mouse events instead, so dragging selects inside the program.
  To select with your terminal program's own selection, hold `Shift` while dragging (Windows Terminal, most Linux terminals).
- A program that copies by itself (micro with `"clipboard": "terminal"` in its settings, vim and tmux-style plugins, `printf` from a script)
  sends the text to the terminal in an escape sequence (OSC 52), and your terminal program puts it in the clipboard. vtmux passes these on from
  the console that is shown, so Ctrl-C in micro works as it does without vtmux. A console in the background does not get to set your
  clipboard. Only writes are passed: a program cannot read your clipboard through vtmux. `:set clipboard off` stops all of it (on by default).
  Your terminal program may have its own switch for this too.
- Paste goes through as a paste (bracketed, if the program asked for that).

## Pictures (Sixel and ReGIS)

If your terminal can draw Sixel pictures, programs in a console can draw them as they would in the terminal itself, and the pictures behave like
text. (It has been tried with Windows Terminal; any terminal that answers the two questions below should do.) Programs that draw with **ReGIS**, DEC's vector
graphics language (like [vtweather](https://github.com/briefnotion/vtweather) and [vtshow](https://github.com/briefnotion/vtshow), which prefer it when they are told it is there),
work too: vtmux reads the ReGIS they send and draws it on the same pieces of pictures as Sixel, so it is shown on any terminal that can show Sixel, and it scrolls, wipes, fades and
slides exactly as a Sixel picture does.

At start vtmux asks your terminal two things: can it draw Sixel, and how big is one character cell in pixels. It is [vtpen](https://github.com/briefnotion/vtpen)
that asks, before vtmux takes the screen over; it takes a moment, a second at most when the terminal never answers, and what you type meanwhile is not lost.
The consoles are then told the truth: the device attributes name Sixel and ReGIS only if the terminal can show pictures, the sizes of a cell and of the window are answered (`CSI 14 t`, `16 t`, `18 t`; the pseudo-terminal's window size carries the pixels too), so are the number of colours and the biggest picture (256 colours, 4096 by
4096 pixels, for Sixel and for ReGIS), and `XTVERSION` says `vtmux`. A program that looks first, as Sixel programs do, then does the right thing.

What a picture does:

- It is cut into pieces, one for each character cell it covers, and the pieces stay with their cells. The picture scrolls with the text, goes into the history
  with its lines, and shows when you look back through the history.
- A letter written over a cell takes that cell's piece of the picture. Erasing, and inserting or deleting characters and lines, wipe or move the pieces with
  the cells. The alternate screen (vim, less) has pictures of its own. `ESC [ 3 J` clears the ones in the history, and a full reset (`reset`) clears the ones on the screens.
- ReGIS (`ESC P p ... ST`) draws on the screen at the pixel positions it names, from the top left of the console, and does not move the text cursor or scroll anything. What it draws
  goes onto the pieces of the cells it falls in, over what they hold (a Sixel picture, or earlier ReGIS), and what it erases (`W(E)`, `S(E)`) is taken off them; a drawing that changes nothing changes nothing.
  Every console keeps its own ReGIS state (position, write mode, colour map), which `ESC P 1 p` and a reset start over.
- After a Sixel picture the cursor is on the row below it, in the column where the picture began, and the screen scrolls if it has to (as xterm and the DEC
  terminals do). With mode 8452 set the cursor stays on the last row of the picture, to its right. With mode 80 (DECSDM) set the picture starts at the top left
  of the screen, nothing scrolls, what does not fit is cut off, and the cursor stays where it was.
- Pictures go with their console through the transitions: a slide moves them, a crossfade dissolves the pixels, a dissolve changes each cell's pixels over
  with its letter, and a dip darkens them. The help card is drawn over a picture, which shows round it.

Limits:

- A picture can be 4096 by 4096 pixels and 256 colours (bigger is cut off), and its Sixel text up to 32 MiB (more is thrown away, picture and all). ReGIS draws on at most the same 4096 by 4096.
- ReGIS is understood in its core: position (`P`, absolute and relative), vectors and dots (`V`), circles and arcs (`C`), filled polygons and circles (`F`), write modes (`W`: draw, erase, a colour
  by number or letter; lines are always solid), and the screen commands (`S`: erase, the colour map in HLS, RGB or a letter). Text (`T`), loaded characters (`L`), macrographs (`@`)
  and reports (`R`) are skipped without harm, and so is anything else it does not know. Coordinates are pixels, and what is off the console is not drawn.
- 64 MiB of pictures are kept for each console (4 bytes a pixel). When that is full, pictures that nothing shows any more go first, then the oldest, even
  if they are in the history. A picture too big to keep is not shown, but still takes its room on the screen.
- The size of a cell is asked once, at start. If you change the font size afterwards, restart vtmux.
- The cursor is not drawn over a picture.

When your terminal cannot draw Sixel, or you start `vtmux --no-images` (or with `VTMUX_NO_IMAGES` set, or with `--no-color`: no pictures without colour), the
programs are told there is no Sixel and no ReGIS, and a picture or a ReGIS string sent anyway is thrown away and takes no room. (A terminal that can draw only ReGIS and not Sixel gets no pictures: what vtmux keeps are pixels, and it shows them as Sixel.) The same is so when vtmux was built without its second
submodule, vtpen (`git clone --recursive` brings it), which then is simply not used.

## vtview: look at pictures

`vtview photo.jpg other.png ...` shows pictures in a terminal that can draw Sixel, with zoom and pan. It does not need vtmux (it works in any
terminal with Sixel, in vtmux or not), but it is built and installed with it.

| Key | |
|---|---|
| arrows, `h` `j` `k` `l` | pan |
| `+` `-` | zoom in, out |
| `0` | fit the picture to the window |
| `1` | show it at its real size |
| `n`, space, Page Down | next picture |
| `p`, Backspace, Page Up | the picture before |
| `q`, Esc | quit |

The bottom row shows the file, which one of how many, the picture's size and the zoom. A picture is never made bigger than it is to fit the window:
zoom in for that. It reads PNG, JPEG, BMP, GIF (the first frame), TGA, PSD, PNM and more with [stb_image](https://github.com/nothings/stb) (public domain,
`tools/stb_image.h`). The parts of a picture that are see-through are shown over black.

Like vtmux it asks the terminal (with vtpen) whether it can draw Sixel and how big a character cell is, and says so and stops if it cannot. Every key makes a
new picture: the visible part is cut out and scaled to the window (`src/image.h`: shrinking averages every pixel it covers, enlarging blends the four
nearest), the colours are cut to 255 by median cut with dithering, and vtscreen writes the Sixel. A photograph filling the window is about 400 KB each
time, which is slow over a poor ssh link. When the window is resized it asks again and fits the picture. Not done: animation, rotating, the mouse, and
keeping the zoom from one picture to the next.

## Commands (after the colon)

| command | does |
|---|---|
| `new [name] [-- command ...]` | a new console running your shell (or the command), and go to it. `new "my name"` keeps spaces |
| `close`, `kill` | close this console (its program gets a hangup); closing the last one leaves vtmux |
| `next`, `prev`, `goto N` | switch, with the transition |
| `rename NAME` | name this console on the bar |
| `list` | show the consoles on the bar for a moment |
| `set transition slide\|dip\|dissolve\|crossfade` | how the switch looks: `slide` (the default) slides the screens along side by side, passing the ones between; `dip` fades the old screen to dark and the new one up; `dissolve` changes cell by cell; `crossfade` mixes the colours as vtshow does. (`set fade` still works) |
| `set transition-ms N` | how long one step takes, 0 to 5000 (default 1000; 0 switches at once). A slide over several consoles takes a little longer, up to twice as long |
| `set void-color RRGGBB\|off` | the colour of the empty space while a console is opening or closing (default `101220`; `off` leaves it the terminal's own background) |
| `set alt-arrows on\|off` | whether `Alt` with the arrows switches consoles and scrolls, or goes to the program (see Keys; default on) |
| `set clipboard on\|off` | whether programs may set your clipboard (OSC 52, see Copy and paste; default on) |
| `set fps on\|off` | show the measured frame rate on the bar (off by default). `--fps N` sets the most frames a second (default 60) |
| `quit` | close everything and leave |
| `help` | a card over the middle of the screen (about two thirds of it) with all the keys and commands. The console keeps running round it. `Up`, `Down`, `PageUp`, `PageDown`, `Home`, `End` scroll it when the screen is too small to show it all; `Enter`, `Space`, `Esc` or `q` closes it |

A console whose program ends by itself (you type `exit`) closes. When the last one closes, vtmux ends and your terminal is put back as it
was.

## How it works

See [DESIGN.md](DESIGN.md). In short: each console is a program on a pseudo-terminal (`Session`) with a reader thread feeding an
`Emulator`; the UI thread paints only the rows that changed into a retained vtscreen `Picture` (`PanePainter`), blends two pictures
for a fade (`blend`), draws the bar, and shows the result. Normal-mode input bytes go straight to the program. Because the real terminal
must then send keys the way the program expects, vtmux puts it in the shown console's input modes (application cursor keys, bracketed
paste, mouse, focus) and takes it out of them again on the way out.

A Sixel picture (or what a ReGIS string draws) is cut into one piece for each character cell and kept in a picture layer beside the text (`src/pictures.h`), which follows
whatever happens to the cells; the painter gives the pieces to vtscreen as pixels (`Picture::place_image`), and the transitions carry them along.

## What is not done yet

- Bold, italic, underline, strikethrough and blink are sent to your terminal as the usual codes, and wide characters (Chinese, emoji) take two
  columns. How they look, or whether they show at all (blink and italic often do not), is up to the terminal program. Combining marks are
  dropped, and a letter the terminal draws at a different width from the emulator's table can look odd.
- No detach and attach (there is no server), no splits, no copy mode (the history can be looked at, not selected from), no mouse commands, no config file.
- Not supported by the emulator: double width and double height lines (`ESC # 3` to `6`; they are ignored), combining marks (they
  are dropped). The 80/132 column switch (DECCOLM) works inside the pane: see below.
- Pictures: no stand-in is drawn for a terminal that cannot show Sixel (and a terminal with ReGIS only is not given pictures either), only the core of ReGIS is understood (no text, loaded characters, macrographs or reports), and the size of a cell is asked only once, at start.

## Tests

- `tests/run_tests.sh` builds every unit test (`tests/*_tests.cpp`, each names its sources on a `// sources:` line) with the strict warning
  flags and the address and undefined behaviour sanitizers, and runs them: the parser, the emulator, the key parser, the painter, the
  fades, the sessions (real programs on real pseudo-terminals), and the app (the modes, commands and fades, driven by bytes and a made-up
  clock). `ctest --test-dir build` runs the same tests from the CMake build.
- On Windows `build\m.bat test` builds and runs them with Visual C++ (warnings as errors). The session tests there are
  `tests/session_win_tests.cpp`: cmd and ping on real pseudo consoles (output, exit codes, keys, Ctrl-C, resizing, the environment,
  quoting, hanging up a whole process tree, heavy output, and, run in Windows Terminal or with `VTMUX_OPENCONSOLE`, Sixel and ReGIS
  pictures coming through). The app tests run sh and its tools, so they need a Unix toolset on the PATH (Git for Windows' `usr\bin`), and
  say they are skipped without one; their tests of pictures and of what the real terminal can do are left out there. The scripts in
  `tests/e2e` and `tests/conformance` are Linux only.
- `tests/e2e/run.sh` runs the real `vtmux` in a pseudo-terminal with real programs inside (`less`, `vi`, `top`, `htop`, Ctrl-C and
  Ctrl-Z, resizing, the mode mirroring, rapid switching, heavy output, idle CPU) and reads the screen back with a terminal emulator.
- The pictures have their own tests. `tests/pictures_tests.cpp` feeds random streams into one emulator that holds pictures and another that holds letters in
  their place, and checks that what happens to the pieces is what happens to the letters (writing over, erasing, scrolling, the history, the other screen);
  it also draws ReGIS on the pieces (lines, erasing, over Sixel, scrolling, the state between strings). vtscreen's `tests/regis_tests.cpp` tests the ReGIS reader itself, against the commands by hand, hostile strings, and what vtpen writes;
  `tests/render_pictures_tests.cpp` checks the pixels the painter gives vtscreen against what the emulator holds; the transitions and the help card are
  tested with pictures too, and the end-to-end test runs a program that draws a Sixel picture in a pretend terminal that can, and in one that cannot.
- `tests/conformance/run.sh` feeds thousands of generated escape-sequence streams, hand-written screens and real program captures to the
  emulator (`tools/vtdump.cpp`), tmux and pyte, and compares the screens. `tests/vt100_tests.cpp`, `vt102_tests.cpp` and `vt52_tests.cpp` pin
  the DEC terminals' behaviour. What it found is in `tests/conformance/FINDINGS.md`.
- To try the real `vttest` program (`sudo apt install vttest`) run it inside vtmux. vttest switches the screen to 80 (or 132) columns with
  DECCOLM after allowing it with mode 40, as xterm needs, and vtmux does that inside the pane: the screen becomes 80 columns wide at the left
  (132 if the pane is that wide; a narrower pane keeps all of its width), the rest of the pane stays blank, the program is told the new size
  (SIGWINCH), and the screen clears. A full reset (`reset`, `ESC c`), mode 40 turned off, or resizing the window brings back the whole pane.
  Without mode 40 the switch only clears the screen, so the `reset` command does not narrow anything. vttest's double width lines are not
  drawn double (see above).
- `tools/vtview.cpp` is the picture viewer above; `src/image.h` (cutting out, scaling and colour reduction) has its own tests, `tests/image_tests.cpp`.
- `tools/demo.py` makes a set of screenshots of vtmux from a pseudo-terminal; `tools/preview_transition.py` renders the three fades.

## Licence

GNU General Public License, version 3 (see `LICENSE`). The `vtscreen` library it builds on, and `vtpen`, are MIT licensed. `tools/stb_image.h` is Sean Barrett's stb_image (public domain, or MIT, as its end says).
