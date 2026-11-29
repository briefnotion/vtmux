// Session on Windows: the program runs on a pseudo console (ConPTY, Windows 10 1809 or later). Included by session.cpp.
//
// A pseudo console is the Windows counterpart of a pseudo-terminal: the program writes to it as to any console, and the console
// turns what it shows into escape codes on a pipe, which the reader thread feeds to the emulator as on Unix; keys go the other
// way on a second pipe. Two differences matter here:
//   - The console is a terminal of its own in between: it draws what the program wrote and sends that, so the bytes are not
//     exactly the program's (the screen is the same). The system's pseudo console drops Sixel and ReGIS pictures; Windows
//     Terminal's (OpenConsole.exe, used when it can be found: see find_open_console) passes them on.
//   - The pipe does not end when the program does (the console is still there), so a waiter thread waits for the program and
//     then closes the console, which ends the pipe once the last of the screen has been read.
// The program is not told the size of the terminal in pixels: a pseudo console only knows cells.

#include <winternl.h>
#include <tlhelp32.h>

#include <cwchar>
#include <cwctype>

namespace vtmux {

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)std::max(n, 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)std::max(n, 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// What went wrong, in Windows' words, after a call that failed.
std::string windows_error(const char* what, DWORD code = GetLastError()) {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   (LPWSTR)&text, 0, nullptr);
    std::string msg = text ? narrow(text) : "error " + std::to_string(code);
    if (text) LocalFree(text);
    while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r' || msg.back() == ' ' || msg.back() == '.')) msg.pop_back();
    return std::string(what) + ": " + msg;
}

// Add one argument to a command line, quoted so that the C runtime and CommandLineToArgvW read it back as it was.
void append_argument(std::wstring& line, const std::wstring& arg) {
    if (!line.empty()) line += L' ';
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) { line += arg; return; }
    line += L'"';
    for (size_t i = 0;; i++) {
        size_t backslashes = 0;
        while (i < arg.size() && arg[i] == L'\\') { i++; backslashes++; }
        if (i == arg.size()) { line.append(backslashes * 2, L'\\'); break; }       // they come before the closing quote
        if (arg[i] == L'"') { line.append(backslashes * 2 + 1, L'\\'); line += L'"'; }
        else { line.append(backslashes, L'\\'); line += arg[i]; }
    }
    line += L'"';
}

// The program's environment: ours, with TERM, COLORTERM and VTMUX set and LINES and COLUMNS left out, as on Unix.
std::vector<wchar_t> environment_block() {
    std::vector<std::wstring> vars;
    if (wchar_t* env = GetEnvironmentStringsW()) {
        for (const wchar_t* p = env; *p; p += std::wcslen(p) + 1) {
            const std::wstring v = p;
            const size_t eq = v.find(L'=', 1);                   // (the names of the hidden "=C:" variables start with '=')
            std::wstring name = v.substr(0, eq);
            for (wchar_t& c : name) c = (wchar_t)std::towupper(c);
            if (name == L"TERM" || name == L"COLORTERM" || name == L"VTMUX" || name == L"LINES" || name == L"COLUMNS") continue;
            vars.push_back(v);
        }
        FreeEnvironmentStringsW(env);
    }
    vars.push_back(L"TERM=xterm-256color");
    vars.push_back(L"COLORTERM=truecolor");
    vars.push_back(L"VTMUX=1");
    std::sort(vars.begin(), vars.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::vector<wchar_t> block;
    for (const std::wstring& v : vars) { block.insert(block.end(), v.begin(), v.end()); block.push_back(L'\0'); }
    block.push_back(L'\0');
    return block;
}

// The full path of a program on the PATH, or empty.
std::wstring find_program(const wchar_t* name) {
    wchar_t buf[MAX_PATH];
    const DWORD n = SearchPathW(nullptr, name, nullptr, MAX_PATH, buf, nullptr);
    return n > 0 && n < MAX_PATH ? std::wstring(buf, n) : std::wstring();
}

// write all of it; give up on a real error (the console has gone)
void write_fully(HANDLE h, const char* data, size_t size) {
    while (size > 0) {
        DWORD n = 0;
        if (!WriteFile(h, data, (DWORD)std::min<size_t>(size, 1 << 20), &n, nullptr) || n == 0) return;
        data += n;
        size -= n;
    }
}

COORD console_size(int rows, int cols) {
    COORD c;
    c.X = (SHORT)std::min(std::max(cols, 1), 32767);
    c.Y = (SHORT)std::min(std::max(rows, 1), 32767);
    return c;
}

// ---- Windows Terminal's pseudo console (OpenConsole.exe)
//
// The pseudo console built into Windows drops the Sixel a program writes and answers the terminal's questions itself. Windows Terminal
// ships a newer one, OpenConsole.exe, which passes both on: with it, programs in a console can draw pictures. It is started here the way
// Windows Terminal's own conpty.dll starts it (github.com/microsoft/terminal, src/winconpty, MIT licence): headless, given a console
// server handle and a pipe for signals, and the pipes for the screen and the keys as its standard handles. What it returns is the same
// three handles the system's HPCON points to, so CreateProcess takes it as a pseudo console.

struct OwnConsole {                              // the layout of what an HPCON points to
    HANDLE signal = nullptr;                     // our end of the signal pipe (resize; closing it ends the console)
    HANDLE reference = nullptr;                  // a reference to the console server, which CreateProcess attaches the program to
    HANDLE process = nullptr;                    // OpenConsole itself
};

typedef LONG(NTAPI* NtOpenFileFn)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, ULONG, ULONG);

HANDLE open_console_driver(const wchar_t* name, ACCESS_MASK access, HANDLE parent, bool inherit, ULONG options) {
    static const NtOpenFileFn nt_open_file = (NtOpenFileFn)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtOpenFile");
    if (!nt_open_file) return nullptr;
    UNICODE_STRING path;
    path.Buffer = const_cast<PWSTR>(name);
    path.Length = (USHORT)(std::wcslen(name) * sizeof(wchar_t));
    path.MaximumLength = (USHORT)(path.Length + sizeof(wchar_t));
    OBJECT_ATTRIBUTES attrs;
    InitializeObjectAttributes(&attrs, &path, OBJ_CASE_INSENSITIVE | (inherit ? OBJ_INHERIT : 0), parent, nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE h = nullptr;
    if (nt_open_file(&h, access, &attrs, &io, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, options) < 0) return nullptr;
    return h;
}

// OpenConsole.exe to use, or empty for the system's pseudo console: %VTMUX_OPENCONSOLE% (a path; "system" or "0" for the system's),
// else one next to vtmux.exe, else (a copy of) the one beside the Windows Terminal that vtmux runs in. Found once.
std::wstring find_open_console() {
    static const std::wstring found = [] {
        auto is_file = [](const std::wstring& p) {
            const DWORD a = GetFileAttributesW(p.c_str());
            return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
        };
        auto dir_of = [](const std::wstring& p) { const size_t s = p.find_last_of(L"\\/"); return s == std::wstring::npos ? std::wstring() : p.substr(0, s + 1); };
        wchar_t buf[MAX_PATH];
        const DWORD n = GetEnvironmentVariableW(L"VTMUX_OPENCONSOLE", buf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            const std::wstring v(buf, n);
            if (v == L"system" || v == L"0") return std::wstring();
            return is_file(v) ? v : std::wstring();
        }
        if (GetModuleFileNameW(nullptr, buf, MAX_PATH)) {
            const std::wstring mine = dir_of(buf) + L"OpenConsole.exe";
            if (is_file(mine)) return mine;
        }
        // up the chain of parents, looking for Windows Terminal
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return std::wstring();
        std::vector<std::pair<DWORD, DWORD>> parents;           // (process, parent)
        PROCESSENTRY32W e{};
        e.dwSize = sizeof e;
        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) parents.push_back({e.th32ProcessID, e.th32ParentProcessID});
        CloseHandle(snap);
        DWORD pid = GetCurrentProcessId();
        for (int depth = 0; depth < 16; depth++) {
            DWORD parent = 0;
            for (const auto& p : parents) if (p.first == pid) { parent = p.second; break; }
            if (!parent || parent == pid) break;
            pid = parent;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) continue;
            DWORD size = MAX_PATH;
            const BOOL got = QueryFullProcessImageNameW(h, 0, buf, &size);
            CloseHandle(h);
            if (!got) continue;
            const std::wstring image(buf, size);
            const std::wstring name = image.substr(dir_of(image).size());
            if (_wcsicmp(name.c_str(), L"WindowsTerminal.exe") == 0) {
                // A program outside the Windows Terminal package may read OpenConsole.exe but not start it where it is (WindowsApps):
                // it is copied once to %LOCALAPPDATA%\vtmux\openconsole\<Windows Terminal's folder>\, so a new version gets its own.
                const std::wstring theirs = dir_of(image) + L"OpenConsole.exe";
                if (!is_file(theirs)) return std::wstring();
                std::wstring folder = dir_of(image);
                folder.pop_back();
                const std::wstring version = folder.substr(dir_of(folder).size());
                const DWORD m = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
                if (m == 0 || m >= MAX_PATH) return std::wstring();
                std::wstring dir = std::wstring(buf, m) + L"\\vtmux";
                CreateDirectoryW(dir.c_str(), nullptr);
                dir += L"\\openconsole";
                CreateDirectoryW(dir.c_str(), nullptr);
                dir += L"\\" + version;
                CreateDirectoryW(dir.c_str(), nullptr);
                const std::wstring copy = dir + L"\\OpenConsole.exe";
                if (is_file(copy)) return copy;
                const std::wstring part = copy + L"." + std::to_wstring(GetCurrentProcessId()) + L".part";     // (another vtmux may copy too)
                if (!CopyFileW(theirs.c_str(), part.c_str(), FALSE)) return std::wstring();
                if (!MoveFileExW(part.c_str(), copy.c_str(), 0)) DeleteFileW(part.c_str());
                return is_file(copy) ? copy : std::wstring();
            }
        }
        return std::wstring();
    }();
    return found;
}

void close_own_console(OwnConsole* c) {
    if (!c) return;
    if (c->reference) CloseHandle(c->reference);
    if (c->signal) CloseHandle(c->signal);                      // OpenConsole ends when its signal pipe does
    if (c->process) {
        if (WaitForSingleObject(c->process, 2000) != WAIT_OBJECT_0) TerminateProcess(c->process, 1);
        CloseHandle(c->process);
    }
    delete c;
}

// Start OpenConsole headless on the two pipe ends. Null if it cannot be started (the caller then uses the system's pseudo console).
OwnConsole* create_own_console(const std::wstring& exe, COORD size, HANDLE in, HANDLE out) {
    HANDLE server = open_console_driver(L"\\Device\\ConDrv\\Server", GENERIC_ALL, nullptr, true, 0);
    if (!server) return nullptr;
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE signal_theirs = nullptr, signal_ours = nullptr;
    if (!CreatePipe(&signal_theirs, &signal_ours, &inherit, 0)) { CloseHandle(server); return nullptr; }
    SetHandleInformation(signal_ours, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(in, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(out, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    wchar_t args[160];
    swprintf(args, 160, L" --headless --width %hu --height %hu --signal 0x%x --server 0x%x", (unsigned short)size.X, (unsigned short)size.Y,
             (unsigned)(uintptr_t)signal_theirs, (unsigned)(uintptr_t)server);
    std::wstring line;
    append_argument(line, exe);
    line += args;
    std::vector<wchar_t> command_line(line.begin(), line.end());
    command_line.push_back(L'\0');

    HANDLE handles[4] = {server, in, out, signal_theirs};          // only these are inherited
    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    std::vector<unsigned char> attr_buf(attr_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in;
    si.StartupInfo.hStdOutput = out;
    si.StartupInfo.hStdError = out;
    PROCESS_INFORMATION pi{};
    BOOL ok = InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size);
    if (ok) {
        ok = UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles, nullptr, nullptr);
        si.lpAttributeList = attrs;
        if (ok) ok = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | DETACHED_PROCESS,
                                    nullptr, nullptr, &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(attrs);
    }
    SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0);
    CloseHandle(signal_theirs);
    if (!ok) { fprintf(stderr, "DBG CreateProcess %lu\n", GetLastError()); CloseHandle(signal_ours); CloseHandle(server); return nullptr; }
    CloseHandle(pi.hThread);
    HANDLE reference = open_console_driver(L"\\Reference", GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, server, false, FILE_SYNCHRONOUS_IO_NONALERT);
    CloseHandle(server);
    OwnConsole* c = new OwnConsole;
    c->signal = signal_ours;
    c->reference = reference;
    c->process = pi.hProcess;
    if (!reference) { close_own_console(c); return nullptr; }
    return c;
}

void resize_own_console(OwnConsole* c, COORD size) {
    if (!c || !c->signal) return;
    const unsigned short msg[3] = {8, (unsigned short)size.X, (unsigned short)size.Y};      // PTY_SIGNAL_RESIZE_WINDOW, width, height
    DWORD n = 0;
    WriteFile(c->signal, msg, sizeof msg, &n, nullptr);
}

}  // namespace

// Programs on a console can draw pictures only on Windows Terminal's pseudo console (see find_open_console).
bool pictures_pass_through() { return !find_open_console().empty(); }

std::string default_shell() {
    // $SHELL, as on Unix, when it names a program that can be found (a Unix path such as /usr/bin/bash, which some shells set, cannot)
    wchar_t shell[MAX_PATH];
    const DWORD n_shell = GetEnvironmentVariableW(L"SHELL", shell, MAX_PATH);
    if (n_shell > 0 && n_shell < MAX_PATH) {
        if (GetFileAttributesW(shell) != INVALID_FILE_ATTRIBUTES && !(GetFileAttributesW(shell) & FILE_ATTRIBUTE_DIRECTORY))
            return narrow(shell);
        wchar_t buf[MAX_PATH];
        const DWORD n = SearchPathW(nullptr, shell, L".exe", MAX_PATH, buf, nullptr);
        if (n > 0 && n < MAX_PATH) return narrow(std::wstring(buf, n));
    }
    for (const wchar_t* name : {L"pwsh.exe", L"powershell.exe"}) {
        const std::wstring path = find_program(name);
        if (!path.empty()) return narrow(path);
    }
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"ComSpec", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return narrow(std::wstring(buf, n));
    return "cmd.exe";
}

bool Session::start(std::string& error) {
    HANDLE in_read = nullptr, in_write = nullptr, out_read = nullptr, out_write = nullptr;
    if (!CreatePipe(&in_read, &in_write, nullptr, 65536)) { error = windows_error("CreatePipe"); return false; }
    if (!CreatePipe(&out_read, &out_write, nullptr, 65536)) {
        error = windows_error("CreatePipe");
        CloseHandle(in_read); CloseHandle(in_write);
        return false;
    }
    HPCON console = nullptr;
    const std::wstring open_console = find_open_console();
    if (!open_console.empty()) {                                 // Windows Terminal's, which passes pictures on
        console = (HPCON)create_own_console(open_console, console_size(rows_, cols_), in_read, out_write);
        own_console_ = console != nullptr;
    }
    if (!console) {                                              // the system's
        const HRESULT hr = CreatePseudoConsole(console_size(rows_, cols_), in_read, out_write, 0, &console);
        if (FAILED(hr)) {
            error = windows_error("CreatePseudoConsole (Windows 10 1809 or later is needed)", (DWORD)hr);
            CloseHandle(in_read); CloseHandle(out_write); CloseHandle(in_write); CloseHandle(out_read);
            return false;
        }
        if (!open_console.empty()) {                             // OpenConsole was meant but did not start: no pictures after all
            std::lock_guard<std::mutex> lock(mutex_);
            emulator_.set_graphics(cell_w_, cell_h_, false);
        }
    }
    CloseHandle(in_read);                                        // the console has its own copies of its ends
    CloseHandle(out_write);
    {
        std::lock_guard<std::mutex> lock(console_mutex_);
        console_ = console;
    }
    in_write_ = in_write;
    out_read_ = out_read;
    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    thread_ = std::thread([this] { reader(); });                 // read from the start: the console must never wait to write

    // the program, on the console
    std::wstring line;
    if (command_.empty()) append_argument(line, widen(default_shell()));
    else for (const std::string& a : command_) append_argument(line, widen(a));
    std::vector<wchar_t> command_line(line.begin(), line.end());
    command_line.push_back(L'\0');
    std::vector<wchar_t> env = environment_block();

    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    std::vector<unsigned char> attr_buf(attr_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;               // no standard handles of ours: the program's are the console's
    PROCESS_INFORMATION pi{};
    BOOL ok = InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size);
    if (ok) {
        ok = UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console, sizeof(HPCON), nullptr, nullptr);
        si.lpAttributeList = attrs;
        if (ok) ok = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, FALSE,
                                    EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, env.data(), nullptr,
                                    &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(attrs);
    }
    if (ok) {
        // The program and everything it starts go in a job, the Windows counterpart of the terminal's process group: hanging up ends
        // them all, and so does vtmux ending in any way (the job goes with its last handle).
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) ||
                !AssignProcessToJobObject(job, pi.hProcess)) { CloseHandle(job); job = nullptr; }
        }
        job_ = job;                                              // (without a job, hanging up still ends the program itself)
        ResumeThread(pi.hThread);
    }
    if (!ok) {
        // As on Unix, where the child finds out: the console says so, and the program has ended with 127.
        const std::string why = windows_error("vtmux: could not run the program");
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const std::string msg = why + "\r\n";
            emulator_.feed(msg.data(), msg.size());
        }
        exit_status_ = 127;
        close_console();                                         // the reader sees the end, and says the program has exited
        return true;
    }
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    pid_ = (pid_t)pi.dwProcessId;
    waiter_ = std::thread([this] {
        HANDLE objs[2] = {process_, stop_event_};
        if (WaitForMultipleObjects(2, objs, FALSE, INFINITE) == WAIT_OBJECT_0) {           // the program ended by itself
            DWORD code = 0;
            GetExitCodeProcess(process_, &code);
            exit_status_ = (int)code;
            end_programs();                                      // what it left running on the console goes with the console
            close_console();                                     // the rest of the screen is sent, then the pipe ends
        }
    });
    return true;
}

// End every program of the console: the job, or (without one) the program itself.
void Session::end_programs() {
    if (job_) TerminateJobObject((HANDLE)job_, 1);
    else if (process_) TerminateProcess((HANDLE)process_, 1);
}

// Close the pseudo console (once; from either thread). It blocks until the console has gone, which needs the reader to keep reading,
// so it is never called with mutex_ held.
void Session::close_console() {
    HPCON console = nullptr;
    {
        std::lock_guard<std::mutex> lock(console_mutex_);
        console = (HPCON)console_;
        console_ = nullptr;
    }
    if (!console) return;
    if (own_console_) close_own_console((OwnConsole*)console);
    else ClosePseudoConsole(console);
}

void Session::reader() {
    std::vector<char> own(65536);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile((HANDLE)out_read_, own.data(), (DWORD)own.size(), &got, nullptr) || got == 0) break;     // the console closed
        std::string reply;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            emulator_.feed(own.data(), (size_t)got);
            reply = emulator_.take_reply();
            if (emulator_.cols() != told_cols_ || emulator_.rows() != told_rows_) tell_size();      // the program switched to 80 or 132 columns
            if (emulator_.has_clipboard()) clip_flag_ = true;
        }
        if (!reply.empty() && !stopping_.load()) write_fully((HANDLE)in_write_, reply.data(), reply.size());
    }
    if (!stopping_.load()) exited_ = true;                       // (the waiter has set exit_status_ before closing the console)
    reader_done_ = true;
}

// The programs are ended first, all of them (the job), and then the console is closed. Not the other way round, as on Unix (where they
// get SIGHUP and a moment to leave): a program that is still starting when its console goes fails to start, and Windows shows an error
// box for it. Should the pipe still not end, the reader's read is cancelled. Nothing here can wait for ever.
void Session::hang_up() {
    if (!thread_.joinable() && !waiter_.joinable()) return;      // never started
    stopping_ = true;
    if (stop_event_) SetEvent((HANDLE)stop_event_);
    end_programs();
    if (process_) WaitForSingleObject((HANDLE)process_, 1000);
    std::thread closer([this] { close_console(); });             // (closing can wait for the console to go: never on the reader's back)
    closer.join();
    if (waiter_.joinable()) waiter_.join();
    if (thread_.joinable()) {
        for (int i = 0; i < 200 && !reader_done_.load(); i++) Sleep(10);
        while (!reader_done_.load()) {                           // the console has gone but the pipe has not ended: stop the read
            CancelSynchronousIo((HANDLE)thread_.native_handle());
            Sleep(10);
        }
        thread_.join();
    }
    if (process_) { CloseHandle((HANDLE)process_); process_ = nullptr; }
    if (job_) { CloseHandle((HANDLE)job_); job_ = nullptr; }
    if (in_write_) { CloseHandle((HANDLE)in_write_); in_write_ = nullptr; }
    if (out_read_) { CloseHandle((HANDLE)out_read_); out_read_ = nullptr; }
    if (stop_event_) { CloseHandle((HANDLE)stop_event_); stop_event_ = nullptr; }
    pid_ = -1;
}

void Session::write_input(const char* data, size_t size) {
    if (in_write_ && !exited_.load()) write_fully((HANDLE)in_write_, data, size);
}

// Tell the console the size of the screen (it tells the program). With the mutex held (so that this and the reader never tell it out
// of order). The console's lock is only held for the resize, which does not wait for the reader.
void Session::tell_size() {
    told_rows_ = emulator_.rows();
    told_cols_ = emulator_.cols();
    std::lock_guard<std::mutex> lock(console_mutex_);
    if (!console_) return;
    if (own_console_) resize_own_console((OwnConsole*)console_, console_size(told_rows_, told_cols_));
    else ResizePseudoConsole((HPCON)console_, console_size(told_rows_, told_cols_));
}

}  // namespace vtmux
