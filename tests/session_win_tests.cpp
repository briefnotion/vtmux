// sources: ../src/session.cpp ../src/render.cpp ../src/emulator.cpp ../src/vtparser.cpp ../src/width.cpp
// Tests for Session on Windows: real programs (cmd, ping) on a real pseudo console (ConPTY), read back through the emulator.
// The Unix counterpart is session_tests.cpp. On other systems this program only says it has nothing to do.
#include "check.h"

#ifdef _WIN32

#include <chrono>
#include <functional>
#include <string>
#include <thread>

#include "../src/session.h"

#include <tlhelp32.h>

using namespace vtmux;

namespace {

std::string row_text(Emulator& e, int row) {
    std::string s;
    for (int c = 0; c < e.cols(); c++) {
        const Cell& k = e.cell(row, c);
        if (k.attrs & ATTR_WIDE_TAIL) continue;
        if (k.ch < 0x80) s += (char)k.ch; else s += '?';
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

std::string all_text(Session& s) {
    return s.with_emulator([](Emulator& e) {
        std::string out;
        for (int r = 0; r < e.rows(); r++) out += row_text(e, r) + "\n";
        return out;
    });
}

bool wait_for(const std::function<bool()>& pred, int ms = 8000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

bool contains(Session& s, const std::string& what) { return all_text(s).find(what) != std::string::npos; }

int count(Session& s, const std::string& what) {
    const std::string t = all_text(s);
    int n = 0;
    for (size_t at = t.find(what); at != std::string::npos; at = t.find(what, at + 1)) n++;
    return n;
}

bool process_gone(pid_t pid) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!h) return true;
    const bool gone = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
    CloseHandle(h);
    return gone;
}

// the processes whose parent is pid
std::vector<pid_t> children_of(pid_t pid) {
    std::vector<pid_t> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ParentProcessID == (DWORD)pid && _wcsicmp(e.szExeFile, L"conhost.exe") != 0) out.push_back((pid_t)e.th32ProcessID);
    CloseHandle(snap);
    return out;
}

const std::vector<std::string> CMD_PROMPT = {"cmd", "/q", "/k", "prompt $G"};      // an interactive cmd, prompt ">"

}  // namespace

int main() {
    std::string error;

    // ---- the program a console runs by default is there
    {
        const std::string shell = default_shell();
        CHECK(!shell.empty());
        CHECK(GetFileAttributesA(shell.c_str()) != INVALID_FILE_ATTRIBUTES || shell == "cmd.exe");
    }

    // ---- a program that prints and ends: its output is on the screen, and how it ended is known
    {
        Session s(5, 30, {"cmd", "/c", "echo hello& exit /b 3"});
        CHECK(s.start(error));
        CHECK(s.pid() > 0);
        CHECK(wait_for([&] { return s.exited(); }));
        CHECK(contains(s, "hello"));
        CHECK_EQ(s.exit_status(), 3);
    }

    // ---- the environment: TERM, COLORTERM and VTMUX, as on Unix
    {
        Session s(5, 50, {"cmd", "/c", "echo %TERM% %COLORTERM% %VTMUX%"});
        CHECK(s.start(error));
        CHECK(wait_for([&] { return s.exited(); }));
        CHECK(wait_for([&] { return contains(s, "xterm-256color truecolor 1"); }));
        CHECK_EQ(s.exit_status(), 0);
    }

    // ---- arguments with spaces and quotes reach the program as they were
    {
        Session s(5, 60, {"cmd", "/c", "echo", "two words"});
        CHECK(s.start(error));
        CHECK(wait_for([&] { return s.exited(); }));
        CHECK(wait_for([&] { return contains(s, "\"two words\""); }));          // (cmd's echo shows the quotes it was given)
    }

    // ---- keys go to the program; Enter runs a command, and the program ends when told to
    {
        Session s(8, 60, CMD_PROMPT);
        CHECK(s.start(error));
        CHECK(wait_for([&] { return contains(s, ">"); }));
        s.write_input("echo typed_in\r");
        CHECK(wait_for([&] { return count(s, "typed_in") == 2; }));         // the command as typed, and what it printed
        s.write_input("exit 5\r");
        CHECK(wait_for([&] { return s.exited(); }));
        CHECK_EQ(s.exit_status(), 5);
    }

    // ---- Ctrl-C is a key, and stops the program that runs in the console, not the console
    {
        Session s(8, 70, CMD_PROMPT);
        CHECK(s.start(error));
        CHECK(wait_for([&] { return contains(s, ">"); }));
        s.write_input("ping -n 100 127.0.0.1\r");
        CHECK(wait_for([&] { return contains(s, "127.0.0.1:"); }));               // a reply has come
        s.write_input("\x03");
        s.write_input("echo after_ctrl_c\r");
        CHECK(wait_for([&] { return count(s, "after_ctrl_c") == 2; }));     // cmd took the next command: the ping was stopped
        CHECK(!s.exited());
    }

    // ---- resizing: the program is told the new size
    {
        Session s(10, 50, CMD_PROMPT);
        CHECK(s.start(error));
        CHECK(wait_for([&] { return contains(s, ">"); }));
        s.resize(14, 72);
        CHECK(s.rows() == 14 && s.cols() == 72);
        s.write_input("mode con\r");
        CHECK(wait_for([&] { return contains(s, "Columns:") && contains(s, "72"); }));
    }

    // ---- closing hangs the program up, and leaves nothing behind
    {
        pid_t pid;
        {
            Session s(5, 40, {"ping", "-n", "1000", "127.0.0.1"});
            CHECK(s.start(error));
            pid = s.pid();
            CHECK(!process_gone(pid));
        }
        CHECK(wait_for([&] { return process_gone(pid); }, 3000));
    }
    {   // and the programs it started: an interactive shell running a pipeline of two, all ended
        std::vector<pid_t> children;
        {
            Session s(8, 60, CMD_PROMPT);
            CHECK(s.start(error));
            CHECK(wait_for([&] { return contains(s, ">"); }));
            s.write_input("ping -n 1000 127.0.0.1 | findstr x\r");
            CHECK(wait_for([&] { children = children_of(s.pid()); return children.size() >= 2; }));
        }
        CHECK(!children.empty());
        CHECK(wait_for([&] { for (pid_t c : children) if (!process_gone(c)) return false; return true; }, 3000));
    }
    {   // a console that was never started can be closed too
        Session s(5, 40, {"cmd"});
    }

    // ---- a program that is not there
    {
        Session s(5, 60, {"C:\\nonexistent\\program.exe"});
        CHECK(s.start(error));
        CHECK(wait_for([&] { return s.exited(); }));
        CHECK_EQ(s.exit_status(), 127);
        CHECK(wait_for([&] { return contains(s, "could not run"); }));
    }

    // ---- a lot of output: nothing blocks or is lost, and the scrollback fills
    {
        Session s(10, 30, {"cmd", "/c", "for /l %i in (1,1,3000) do @echo %i"}, 500);
        CHECK(s.start(error));
        CHECK(wait_for([&] { return s.exited(); }, 30000));
        CHECK(wait_for([&] { return contains(s, "3000"); }));
        CHECK(s.with_emulator([](Emulator& e) { return e.scrollback_size() == 500; }));
    }

    // ---- the input modes a program sets are known (through the console, which passes them on)
    {
        Session s(5, 30, {"cmd", "/c", "echo \x1b[?2004h\x1b[?1h& ping -n 5 127.0.0.1 >nul"});
        CHECK(s.start(error));
        CHECK(wait_for([&] { return s.modes().bracketed_paste; }));
    }

    // ---- on Windows Terminal's pseudo console (in Windows Terminal, or VTMUX_OPENCONSOLE), pictures come through: Sixel and ReGIS
    if (pictures_pass_through()) {
        char dir[MAX_PATH];
        GetTempPathA(MAX_PATH, dir);
        const std::string sixel_file = std::string(dir) + "vtmux_test_" + std::to_string(GetCurrentProcessId()) + ".six";
        const std::string regis_file = std::string(dir) + "vtmux_test_" + std::to_string(GetCurrentProcessId()) + ".regis";
        auto write = [](const std::string& path, const std::string& s) {
            FILE* f = std::fopen(path.c_str(), "wb");
            if (f) { std::fwrite(s.data(), 1, s.size(), f); std::fclose(f); }
        };
        write(sixel_file, "\x1bPq\"1;1;40;12#1;2;100;0;0#1!40~-!40~\x1b\\");                       // 40 x 12 pixels of red
        write(regis_file, "\x1bP0pS(E)W(I(R))P[20,20]V[200,20]V[200,100]V[20,100]V[20,20]\x1b\\");   // a box
        for (const std::string& file : {sixel_file, regis_file}) {
            Session s(10, 40, {"cmd", "/c", "type " + file + " & ping -n 3 127.0.0.1 >nul"});
            s.set_graphics(10, 20, true);
            CHECK(s.start(error));
            CHECK(wait_for([&] { return s.with_emulator([](Emulator& e) { return e.has_pictures(); }); }));
        }
        DeleteFileA(sixel_file.c_str());
        DeleteFileA(regis_file.c_str());
    } else {
        std::printf("(not in Windows Terminal and no VTMUX_OPENCONSOLE: the test of pictures through the console is skipped)\n");
    }

    if (failures == 0) std::printf("all session tests (Windows) passed\n");
    return failures == 0 ? 0 : 1;
}

#else

int main() {
    std::printf("session_win_tests: Windows only, nothing to do here\n");
    return 0;
}

#endif
