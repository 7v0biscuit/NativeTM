#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE /* _NSGetExecutablePath */
#endif
#include "proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

struct OnProc {
    PROCESS_INFORMATION pi;
    int done, code;
};

/* Quotes one argument the way the C runtime splits a command line. */
static size_t quote(const char* a, char* out, size_t cap) {
    size_t n = 0;
    if (n < cap) out[n++] = '"';
    for (const char* s = a;; ++s) {
        size_t slashes = 0;
        while (*s == '\\') ++s, ++slashes;
        if (!*s) {
            for (size_t i = 0; i < slashes * 2 && n < cap; ++i) out[n++] = '\\';
            break;
        }
        if (*s == '"') {
            for (size_t i = 0; i < slashes * 2 + 1 && n < cap; ++i) out[n++] = '\\';
        } else {
            for (size_t i = 0; i < slashes && n < cap; ++i) out[n++] = '\\';
        }
        if (n < cap) out[n++] = *s;
    }
    if (n < cap) out[n++] = '"';
    return n;
}

OnProc* on_proc_start(char* const argv[]) {
    size_t cap = 32768, n = 0;
    char* cmd = (char*)malloc(cap);
    if (!cmd) return NULL;
    for (int i = 0; argv[i]; ++i) {
        if (i && n < cap) cmd[n++] = ' ';
        n += quote(argv[i], cmd + n, cap - n);
    }
    if (n >= cap) {
        free(cmd);
        return NULL;
    }
    cmd[n] = 0;
    OnProc* p = (OnProc*)calloc(1, sizeof *p);
    STARTUPINFOA si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!p || !CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &p->pi)) {
        free(p);
        free(cmd);
        return NULL;
    }
    free(cmd);
    return p;
}

int on_proc_poll(OnProc* p, int* code) {
    if (!p->done && WaitForSingleObject(p->pi.hProcess, 0) == WAIT_OBJECT_0) {
        DWORD c = 1;
        GetExitCodeProcess(p->pi.hProcess, &c);
        p->code = (int)c;
        p->done = 1;
    }
    if (p->done && code) *code = p->code;
    return p->done;
}

void on_proc_kill(OnProc* p) {
    if (!on_proc_poll(p, NULL)) {
        TerminateProcess(p->pi.hProcess, 1);
        WaitForSingleObject(p->pi.hProcess, 5000);
        on_proc_poll(p, NULL);
    }
}

void on_proc_free(OnProc* p) {
    if (!p) return;
    on_proc_kill(p);
    CloseHandle(p->pi.hProcess);
    CloseHandle(p->pi.hThread);
    free(p);
}

void on_self_path(const char* argv0, char* out, size_t cap) {
    DWORD n = GetModuleFileNameA(NULL, out, (DWORD)cap);
    if (n == 0 || n >= cap) snprintf(out, cap, "%s", argv0);
}

#else
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

struct OnProc {
    pid_t pid;
    int done, code;
};

OnProc* on_proc_start(char* const argv[]) {
    OnProc* p = (OnProc*)calloc(1, sizeof *p);
    if (!p) return NULL;
    fflush(stdout);
    fflush(stderr);
    p->pid = fork();
    if (p->pid < 0) {
        free(p);
        return NULL;
    }
    if (p->pid == 0) {
        execv(argv[0], argv);
        _exit(127);
    }
    return p;
}

int on_proc_poll(OnProc* p, int* code) {
    if (!p->done) {
        int st = 0;
        if (waitpid(p->pid, &st, WNOHANG) == p->pid) {
            p->done = 1;
            p->code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
        }
    }
    if (p->done && code) *code = p->code;
    return p->done;
}

void on_proc_kill(OnProc* p) {
    if (on_proc_poll(p, NULL)) return;
    kill(p->pid, SIGKILL);
    int st = 0;
    if (waitpid(p->pid, &st, 0) == p->pid) {
        p->done = 1;
        p->code = 128 + SIGKILL;
    }
}

void on_proc_free(OnProc* p) {
    if (!p) return;
    on_proc_kill(p);
    free(p);
}

void on_self_path(const char* argv0, char* out, size_t cap) {
#if defined(__APPLE__)
    uint32_t size = (uint32_t)cap;
    if (_NSGetExecutablePath(out, &size) == 0) return;
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n > 0) {
        out[n] = 0;
        return;
    }
#endif
    snprintf(out, cap, "%s", argv0);
}
#endif

int on_self_args(const char* argv0, char** out, char* self, size_t cap) {
    on_self_path(argv0, self, cap);
    out[0] = self;
#ifdef _WIN32
    /* The player sets it through the system, which the C library's getenv
       doesn't always see on Windows. */
    static char value[1200];
    const DWORD n = GetEnvironmentVariableA("NATIVETM_PLAY_PLUGIN", value, (DWORD)sizeof value);
    char* plugin = n > 0 && n < sizeof value ? value : getenv("NATIVETM_PLAY_PLUGIN");
#else
    char* plugin = getenv("NATIVETM_PLAY_PLUGIN");
#endif
    if (!plugin || !*plugin) return 1;
    out[1] = (char*)"--play-plugin";
    out[2] = plugin;
    return 3;
}
