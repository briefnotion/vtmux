// Session on Windows: the program runs on a pseudo console (ConPTY, Windows 10 1809 or later). Included by session.cpp.
//
// A pseudo console is the Windows counterpart of a pseudo-terminal: the program writes to it as to any console, and the console
// turns what it shows into escape codes on a pipe, which the reader thread feeds to the emulator as on Unix; keys go the other
// way on a second pipe. Two differences matter here:
//   - The console is a terminal of its own in between: it draws what the program wrote and sends that, so the bytes are not
//     exactly the program's (the screen is the same). Sixel and ReGIS pictures from the program do not come through it.
//   - The pipe does not end when the program does (the console is still there), so a waiter thread waits for the program and
//     then closes the console, which ends the pipe once the last of the screen has been read.
// The program is not told the size of the terminal in pixels: a pseudo console only knows cells.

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

}  // namespace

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
    const HRESULT hr = CreatePseudoConsole(console_size(rows_, cols_), in_read, out_write, 0, &console);
    CloseHandle(in_read);                                        // the console has its own copies of its ends
    CloseHandle(out_write);
    if (FAILED(hr)) {
        error = windows_error("CreatePseudoConsole (Windows 10 1809 or later is needed)", (DWORD)hr);
        CloseHandle(in_write); CloseHandle(out_read);
        return false;
    }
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
    if (console) ClosePseudoConsole(console);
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
    if (console_) ResizePseudoConsole((HPCON)console_, console_size(told_rows_, told_cols_));
}

}  // namespace vtmux
