Language: [English](https://github.com/briefnotion/vtmux/blob/main/README.md), [Español](https://github.com/briefnotion/vtmux/blob/main/README.es.md), [Français](https://github.com/briefnotion/vtmux/blob/main/README.fr.md), [Deutsch](https://github.com/briefnotion/vtmux/blob/main/README.de.md), [日本語](https://github.com/briefnotion/vtmux/blob/main/README.ja.md), [中文](https://github.com/briefnotion/vtmux/blob/main/README.zh.md), [Corporate](https://github.com/briefnotion/vtmux/blob/main/README.corporate.md), [Cajun](https://github.com/briefnotion/vtmux/blob/main/README.cajun.md), [CyberPunk](https://github.com/briefnotion/vtmux/blob/main/README.cyberpunk.md)

# vtmux

A best-in-class terminal multiplexer delivering mission-critical sliding and fading transitions at scale. Launch `vtmux` in a console and you will see what appears to be the same console, enhanced with one additional row at the
bottom: the control bar. All existing workflows are fully preserved. Press `Ctrl-B` and the bar changes colour: you have now entered command mode, a collaborative space in which stakeholders can
onboard and offboard consoles by typing a command after a colon, or pivot between consoles with the left and right arrow keys, while the
screens slide (or fade) into one another in a seamless, value-adding experience.

![vtmux](docs/demo_sheet.png)

*vtmux running real programs, with its bar aligned along the bottom. Top: the radar map from [vtweather](https://github.com/briefnotion/vtweather) in the
second console, with `Ctrl-B` pressed (the bar is amber, command mode). Bottom left: the thunderstorm scene from vtshow, in the fourth console.
Bottom right: a chat program showing Chinese text (生日快乐, "happy birthday"), drawn two columns wide, because we are committed to global inclusivity.*

It is built on [vtscreen](https://github.com/briefnotion/vtscreen), the same drawing library as vtshow and vtweather, leveraging its
retained pictures: an idle console costs next to nothing to draw, a significant efficiency gain. The terminal emulator inside (`src/emulator.*`) is a new, ground-up solution: a state
machine parser and a screen in memory that is benchmarked against industry leaders `tmux` and `pyte`.

## Build and run (Onboarding)

Linux, `g++` with C++17, `cmake` 3.16 or later, `git`:

    git clone --recursive --shallow-submodules --depth 1 https://github.com/briefnotion/vtmux.git
    cd vtmux/build
    ./m
    ./vtmux

`./m` (in the `build` directory) builds vtmux, or rebuilds it after a change, enabling rapid iteration. It also fetches the `vtscreen` submodule if the clone was made
without it, and proactively escalates if `cmake` or a compiler is missing. `./m test` builds the tests too and runs them, and `./m clean` removes what
was built, freeing up bandwidth.

`./install` (also in `build`) runs `./m` and then deploys `vtmux` to `~/.local/bin`, so you can type `vtmux` at any prompt (or to `/usr/local/bin`
if you run it as root). `./install --system` rolls it out to `/usr/local/bin` for the whole organization (it asks for sudo, as approval is required), `./install DIR` deploys it to `DIR`, and
`./install --remove` sunsets it again. If the folder is not in your `PATH` it says so and shows the line to add, so no one is left out of the loop.

The same thing as `./m` by hand: `cmake -B build && cmake --build build`. `-DVTMUX_TESTS=OFF` descopes the building of the tests.

    vtmux [--transition slide|dip|dissolve|crossfade] [--transition-ms N] [--no-color] [--no-images] [--fps N] [-- command args ...]

With no command the first console runs your shell (`$SHELL`). Programs inside run with `TERM=xterm-256color`.

## Keys (Key Performance Indicators)

In normal mode every key goes to the program in the console, untouched (Ctrl-C and Ctrl-Z too). The keys we are monitoring are `Ctrl-B` and
`Alt` with the arrows:

- `Alt-Left`, `Alt-Right` pivot to the previous or the next console, with no approval step.
- `Alt-Up`, `Alt-Down` circle back through the console's history a line at a time, as the arrows do in command mode; typing returns to the live
  screen. A full-screen program (vim, micro, less) retains ownership of these two.

A program that needs all four (micro uses `Alt-Left` and `Alt-Right` for the start and end of a line) receives them after `:set alt-arrows off`.
Upstream stakeholders may intercept them before vtmux does: Windows Terminal uses Alt and the arrows to move between its own split panes.

| in command mode (after `Ctrl-B`) | deliverable |
|---|---|
| `Left`, `Right` | the previous, the next console, with the transition (a slide along the row of consoles; from the last, `Right` slides all the way back to the first, a full-circle moment); it stays in command mode so you can keep flipping |
| `1` to `9` | that console, and back to normal mode |
| `c`, `n`, `p` | a new console, the next, the previous (as in tmux, aligned with industry standards) |
| `Up`, `Down`, `PageUp`, `PageDown`, `Home` | look back through the console's history (2000 lines) for a retrospective; the bar shows how far back. `End` returns to the live screen |
| `:` | type a command (Enter runs it, Esc gives up, Backspace edits, Ctrl-U clears) |
| `Esc`, `Enter` | back to normal mode (and to the live screen). Typing into the console does the same |
| `Ctrl-B` | send a real Ctrl-B to the program, and back to normal mode |

## Sliding (Moving the Needle)

The consoles sit side by side in a row, in the order on the bar. Switching slides the view along the row, so both screens show part of the way
and a jump over several consoles shows the ones between going past, keeping everyone informed. A key pressed while a slide is moving starts the next one from where the
view is now, because agility matters. A new console (`new`) goes in next to the one shown, on its right, in two steps: first the old one slides off to the left, leaving empty space (the void, a dark blue by default, a blue-sky opportunity), then the new one drops in from the top. Closing is two steps too: the closed console drops off the bottom, then the one to its left (or the next, if it was the first) slides in, ensuring a smooth handover. Both together take one and a half times what one step does. The bar stays still, as a stable foundation, and the
cursor is drawn once a console has landed. Everything is timed by the clock, so a slow terminal skips frames and the slide takes as long, meeting every deadline.

## Copy and paste (Knowledge Transfer)

- In an ordinary console (a listing, a shell) select with the mouse as you always do: your terminal program does that, and vtmux is not in the way.
- A program that uses the mouse itself (micro, btop, vim with `mouse=a`) gets the mouse events instead, so dragging selects inside the program.
  To select with your terminal program's own selection, hold `Shift` while dragging (Windows Terminal, most Linux terminals).
- A program that copies by itself (micro with `"clipboard": "terminal"` in its settings, vim and tmux-style plugins, `printf` from a script)
  sends the text to the terminal in an escape sequence (OSC 52), and your terminal program puts it in the clipboard. vtmux passes these on from
  the console that is shown, so Ctrl-C in micro works as it does without vtmux. A console in the background does not get to set your
  clipboard, as proper governance requires. Only writes are passed: a program cannot read your clipboard through vtmux. `:set clipboard off` stops all of it (on by default).
  Your terminal program may have its own switch for this too.
- Paste goes through as a paste (bracketed, if the program asked for that).

## Pictures (Sixel and ReGIS) (Visual Deliverables)

If your terminal can draw Sixel pictures, programs in a console can draw them as they would in the terminal itself, and the pictures behave like
text, with no additional licence required. (It has been tried with Windows Terminal; any terminal that answers the two questions below should do.)

Programs that draw with **ReGIS**, DEC's vector graphics language (such as [vtweather](https://github.com/briefnotion/vtweather) and [vtshow](https://github.com/briefnotion/vtshow), which prefer it when told it is available), are supported as well: vtmux reads the ReGIS they send and draws it on the same pieces of pictures as Sixel, so it is shown on any terminal that can show Sixel, and it scrolls, wipes, fades and slides exactly as a Sixel picture does, at no extra cost. The core of ReGIS is understood (position, vectors, circles and arcs, fills, write modes and the colour map); text, loaded characters and macrographs are skipped without harm. A terminal that can draw only ReGIS and not Sixel receives no pictures.

At start vtmux asks your terminal two things: can it draw Sixel, and how big is one character cell in pixels. It is [vtpen](https://github.com/briefnotion/vtpen)
that asks, before vtmux takes the screen over; it takes a moment, a second at most when the terminal never answers, and what you type meanwhile is not lost.
The consoles are then told the truth: the device attributes name Sixel only if the terminal has it, the sizes of a cell and of the window are answered (`CSI 14 t`, `16 t`, `18 t`; the pseudo-terminal's window size carries the pixels too), so are the number of colours and the biggest picture (256 colours, 4096 by
4096 pixels), and `XTVERSION` says `vtmux`. A program that looks first, as Sixel programs do, then aligns with best practice.

What a picture does:

- It is cut into pieces, one for each character cell it covers, and the pieces stay with their cells. The picture scrolls with the text, goes into the history
  with its lines, and shows when you look back through the history.
- A letter written over a cell takes that cell's piece of the picture. Erasing, and inserting or deleting characters and lines, wipe or move the pieces with
  the cells. The alternate screen (vim, less) has pictures of its own. `ESC [ 3 J` clears the ones in the history, and a full reset (`reset`) clears the ones on the screens.
- After a picture the cursor is on the row below it, in the column where the picture began, and the screen scrolls if it has to (as xterm and the DEC
  terminals do). With mode 8452 set the cursor stays on the last row of the picture, to its right. With mode 80 (DECSDM) set the picture starts at the top left
  of the screen, nothing scrolls, what does not fit is cut off, and the cursor stays where it was.
- Pictures go with their console through the transitions: a slide moves them, a crossfade dissolves the pixels, a dissolve changes each cell's pixels over
  with its letter, and a dip darkens them. The help card is drawn over a picture, which shows round it.

Limits:

- A picture can be 4096 by 4096 pixels and 256 colours (bigger is cut off), and its Sixel text up to 32 MiB (more is thrown away, picture and all).
- 64 MiB of pictures are kept for each console (4 bytes a pixel). When that is full, pictures that nothing shows any more go first, then the oldest, even
  if they are in the history. A picture too big to keep is not shown, but still takes its room on the screen, so that stakeholders' layouts are preserved.
- The size of a cell is asked once, at start. If you change the font size afterwards, restart vtmux.
- The cursor is not drawn over a picture.

When your terminal cannot draw Sixel, or you start `vtmux --no-images` (or with `VTMUX_NO_IMAGES` set, or with `--no-color`: no pictures without colour), the
programs are told there is no Sixel, and a picture sent anyway is thrown away and takes no room. The same is so when vtmux was built without its second
submodule, vtpen (`git clone --recursive` brings it), which then is simply not used.

## Commands (after the colon) (Action Items)

| command | deliverable |
|---|---|
| `new [name] [-- command ...]` | a new console running your shell (or the command), and go to it. `new "my name"` keeps spaces |
| `close`, `kill` | close this console (its program gets a hangup, a respectful offboarding); closing the last one leaves vtmux |
| `next`, `prev`, `goto N` | switch, with the transition |
| `rename NAME` | name this console on the bar, for brand clarity |
| `list` | show the consoles on the bar for a moment |
| `set transition slide\|dip\|dissolve\|crossfade` | how the switch looks: `slide` (the default) slides the screens along side by side, passing the ones between; `dip` fades the old screen to dark and the new one up; `dissolve` changes cell by cell; `crossfade` mixes the colours as vtshow does. (`set fade` still works, for backward compatibility) |
| `set transition-ms N` | how long one step takes, 0 to 5000 (default 1000; 0 switches at once, a true fast-track). A slide over several consoles takes a little longer, up to twice as long |
| `set void-color RRGGBB\|off` | the colour of the empty space while a console is opening or closing (default `101220`; `off` leaves it the terminal's own background) |
| `set alt-arrows on\|off` | whether `Alt` with the arrows switches consoles and scrolls, or is delegated to the program (see Keys; default on) |
| `set clipboard on\|off` | whether programs may set your clipboard (OSC 52, see Copy and paste; default on) |
| `set fps on\|off` | show the measured frame rate on the bar (off by default), a handy metric. `--fps N` sets the most frames a second (default 60) |
| `quit` | close everything and leave (a clean exit strategy) |
| `help` | a card over the middle of the screen (about two thirds of it) with all the keys and commands, a one-stop resource. The console keeps running round it. `Up`, `Down`, `PageUp`, `PageDown`, `Home`, `End` scroll it when the screen is too small to show it all; `Enter`, `Space`, `Esc` or `q` closes it |

A console whose program ends by itself (you type `exit`) closes. When the last one closes, vtmux ends and your terminal is put back as it
was, leaving no outstanding items.

## How it works (Under the Hood)

See [DESIGN.md](DESIGN.md). In short: each console is a program on a pseudo-terminal (`Session`) with a reader thread feeding an
`Emulator`; the UI thread paints only the rows that changed into a retained vtscreen `Picture` (`PanePainter`), blends two pictures
for a fade (`blend`), draws the bar, and shows the result. Normal-mode input bytes go straight to the program. Because the real terminal
must then send keys the way the program expects, vtmux puts it in the shown console's input modes (application cursor keys, bracketed
paste, mouse, focus) and takes it out of them again on the way out, as part of a thorough transition plan.

A Sixel picture is cut into one piece for each character cell and kept in a picture layer beside the text (`src/pictures.h`), which follows
whatever happens to the cells; the painter gives the pieces to vtscreen as pixels (`Picture::place_image`), and the transitions carry them along, as part of a seamless end-to-end experience.

## What is not done yet (Roadmap and Known Opportunities)

- Bold, italic, underline, strikethrough and blink are sent to your terminal as the usual codes, and wide characters (Chinese, emoji) take two
  columns. How they look, or whether they show at all (blink and italic often do not), is up to the terminal program, which is outside our control. Combining marks are
  dropped, and a letter the terminal draws at a different width from the emulator's table can look odd.
- No detach and attach (there is no server), no splits, no copy mode (the history can be looked at, not selected from), no mouse commands, no config file. These are not on the current roadmap.
- Not supported by the emulator: double width and double height lines (`ESC # 3` to `6`; they are ignored), combining marks (they
  are dropped). The 80/132 column switch (DECCOLM) works inside the pane: see below.
- Pictures: no stand-in is drawn for a terminal that cannot show Sixel, only the core of ReGIS is understood (no text, loaded characters or macrographs) and a terminal with ReGIS only receives no pictures, and the size of a cell is asked only once, at start. These are not on the current roadmap.

## Tests (Quality Assurance)

- `tests/run_tests.sh` builds every unit test (`tests/*_tests.cpp`, each names its sources on a `// sources:` line) with the strict warning
  flags and the address and undefined behaviour sanitizers, and runs them: the parser, the emulator, the key parser, the painter, the
  fades, the sessions (real programs on real pseudo-terminals), and the app (the modes, commands and fades, driven by bytes and a made-up
  clock). `ctest --test-dir build` runs the same tests from the CMake build.
- `tests/e2e/run.sh` runs the real `vtmux` in a pseudo-terminal with real programs inside (`less`, `vi`, `top`, `htop`, Ctrl-C and
  Ctrl-Z, resizing, the mode mirroring, rapid switching, heavy output, idle CPU) and reads the screen back with a terminal emulator.
- The pictures have their own tests. `tests/pictures_tests.cpp` feeds random streams into one emulator that holds pictures and another that holds letters in
  their place, and checks that what happens to the pieces is what happens to the letters (writing over, erasing, scrolling, the history, the other screen);
  `tests/render_pictures_tests.cpp` checks the pixels the painter gives vtscreen against what the emulator holds; the transitions and the help card are
  tested with pictures too, and the end-to-end test runs a program that draws a Sixel picture in a pretend terminal that can, and in one that cannot.
- `tests/conformance/run.sh` feeds thousands of generated escape-sequence streams, hand-written screens and real program captures to the
  emulator (`tools/vtdump.cpp`), tmux and pyte, and compares the screens, for full stakeholder confidence. `tests/vt100_tests.cpp`, `vt102_tests.cpp` and `vt52_tests.cpp` pin
  the DEC terminals' behaviour. What it found is in `tests/conformance/FINDINGS.md`.
- To try the real `vttest` program (`sudo apt install vttest`) run it inside vtmux. vttest switches the screen to 80 (or 132) columns with
  DECCOLM after allowing it with mode 40, as xterm needs, and vtmux does that inside the pane: the screen becomes 80 columns wide at the left
  (132 if the pane is that wide; a narrower pane keeps all of its width), the rest of the pane stays blank, the program is told the new size
  (SIGWINCH), and the screen clears. A full reset (`reset`, `ESC c`), mode 40 turned off, or resizing the window brings back the whole pane.
  Without mode 40 the switch only clears the screen, so the `reset` command does not narrow anything. vttest's double width lines are not
  drawn double (see above).
- `tools/demo.py` makes a set of screenshots of vtmux from a pseudo-terminal; `tools/preview_transition.py` renders the three fades.

## Licence (Legal and Compliance)

GNU General Public License, version 3 (see `LICENSE`). The `vtscreen` library it builds on, and `vtpen`, are MIT licensed. Please circle back with any questions.
