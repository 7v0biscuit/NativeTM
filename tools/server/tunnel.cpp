#include "tunnel.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

static std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Its window and tray icon can be open while the part that carries the
// connections is stopped.
static bool carries(const std::string& process) {
    const std::string n = lower(process);
    return n.rfind("playit", 0) == 0 && n.rfind("playit-gui", 0) != 0 && n.rfind("playitd-tray", 0) != 0;
}

#ifdef _WIN32
// Names of programs are compared in English letters only.
static std::string plain(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c < 128 ? char(c) : '?';
    return s;
}

static bool running() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p = {};
    p.dwSize = sizeof p;
    bool found = false;
    for (BOOL more = Process32FirstW(all, &p); more && !found; more = Process32NextW(all, &p))
        found = carries(plain(p.szExeFile));
    CloseHandle(all);
    return found;
}

static bool start(const fs::path& program) {
    std::wstring line = L"\"" + program.wstring() + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr,
                        program.parent_path().c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
#else
static bool running() {
    FILE* ps = popen("ps -A -o stat= -o comm= 2>/dev/null", "r");
    if (!ps) return false;
    char line[1024];
    bool found = false;
    while (std::fgets(line, sizeof line, ps)) {
        std::string s = line;
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        const size_t name = s.find_first_not_of(' ', std::min(s.find(' '), s.size()));
        if (name == std::string::npos || s[0] == 'Z') continue;  // Z: it has ended
        found = found || carries(fs::path(s.substr(name)).filename().string());
    }
    pclose(ps);
    return found;
}

static bool start(const fs::path& program) {
    const std::string path = program.string();
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        // Once more, so that it isn't ours to wait for, and outlives us.
        if (fork() != 0) _exit(0);
        setsid();
        const int none = open("/dev/null", O_RDWR);
        for (int fd = 0; none >= 0 && fd < 3; ++fd) dup2(none, fd);
        for (int fd = 3; fd < 256; ++fd) close(fd);
        execl(path.c_str(), path.c_str(), static_cast<char*>(nullptr));
        _exit(1);
    }
    int status;
    waitpid(child, &status, 0);
    return true;
}
#endif

static bool is_program(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return false;
#ifdef _WIN32
    return lower(plain(p.extension().wstring())) == ".exe";
#else
    return access(p.c_str(), X_OK) == 0;
#endif
}

// The playit program directly in this folder, whatever its download was called.
static fs::path in_folder(const fs::path& dir) {
#ifdef _WIN32
    // This one also starts playit's background service when that is stopped.
    for (const wchar_t* name : {L"playit-gui.exe", L"playit.exe"})
        if (is_program(dir / name)) return dir / name;
#endif
    std::error_code ec;
    int seen = 0;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && seen < 5000;
         it.increment(ec), ++seen) {
        const fs::path name = it->path().filename();
#ifdef _WIN32
        const std::string n = plain(name.wstring());
#else
        const std::string n = name.string();
#endif
        if (carries(n) && lower(n).find("setup") == std::string::npos && lower(n).find("install") == std::string::npos &&
            is_program(it->path()))
            return it->path();
    }
    return {};
}

static fs::path find_program(const std::vector<std::string>& beside) {
    std::vector<fs::path> dirs(beside.begin(), beside.end());
#ifdef _WIN32
    for (const wchar_t* name : {L"ProgramFiles", L"ProgramFiles(x86)", L"LOCALAPPDATA"})
        if (const wchar_t* base = _wgetenv(name))
            for (const wchar_t* folder : {L"playit_gg\\bin", L"playit_gg", L"playit\\bin", L"playit"}) dirs.push_back(fs::path(base) / folder);
    if (const wchar_t* home = _wgetenv(L"USERPROFILE"))
        for (const wchar_t* folder : {L"Desktop", L"Downloads", L"OneDrive\\Desktop"}) dirs.push_back(fs::path(home) / folder);
#endif
    for (const fs::path& d : dirs)
        if (const fs::path p = in_folder(d); !p.empty()) return p;
#ifdef _WIN32
    wchar_t found[MAX_PATH * 4];
    const DWORD n = SearchPathW(nullptr, L"playit.exe", nullptr, MAX_PATH * 4, found, nullptr);
    if (n > 0 && n < MAX_PATH * 4) return found;
#else
    if (const char* path = std::getenv("PATH")) {
        const std::string all = path;
        for (size_t i = 0; i <= all.size();) {
            const size_t j = std::min(all.find(':', i), all.size());
            if (j > i && is_program(fs::path(all.substr(i, j - i)) / "playit")) return fs::path(all.substr(i, j - i)) / "playit";
            i = j + 1;
        }
    }
#endif
    return {};
}

Tunnel start_tunnel(const std::vector<std::string>& beside) {
    if (running()) return Tunnel::running;
#ifdef _WIN32
    DWORD session = 0;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &session) && session == 0 && !std::getenv("NATIVETM_TEST_TUNNEL")) return Tunnel::left;
#endif
    const fs::path program = find_program(beside);
    if (program.empty() || !start(program)) return Tunnel::missing;
    return Tunnel::started;
}
