#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include "signin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "udp.h" /* net_now_ms */

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define close_sock closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define close_sock close
#endif

struct OnCallback {
    sock_t fd;
};

OnCallback* on_callback_listen(uint16_t port, char* err, size_t cap) {
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    sock_t fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == BAD_SOCK) {
        snprintf(err, cap, "couldn't make a socket for the sign-in page");
        return NULL;
    }
#ifndef _WIN32
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(0x7F000001u); /* 127.0.0.1: sign-in only ever comes from this computer */
    a.sin_port = htons(port);
    if (bind(fd, (struct sockaddr*)&a, sizeof a) != 0 || listen(fd, 4) != 0) {
        snprintf(err, cap, "port %u on this PC is busy, so the sign-in page can't come back to NativeTM", port);
        close_sock(fd);
        return NULL;
    }
    OnCallback* cb = (OnCallback*)calloc(1, sizeof *cb);
    if (!cb) {
        close_sock(fd);
        return NULL;
    }
    cb->fd = fd;
    return cb;
}

/* Copies the value of `key` from a query string, %-decoded. */
static int query_value(const char* q, const char* key, char* out, size_t cap) {
    const size_t k = strlen(key);
    for (const char* p = q; p && *p;) {
        if (strncmp(p, key, k) == 0 && p[k] == '=') {
            p += k + 1;
            size_t n = 0;
            while (*p && *p != '&' && *p != ' ' && n + 1 < cap) {
                if (*p == '%' && p[1] && p[2]) {
                    char hex[3] = {p[1], p[2], 0};
                    out[n++] = (char)strtol(hex, NULL, 16);
                    p += 3;
                } else {
                    out[n++] = *p == '+' ? ' ' : *p;
                    ++p;
                }
            }
            out[n] = 0;
            return 1;
        }
        p = strchr(p, '&');
        if (p) ++p;
    }
    return 0;
}

static void answer(sock_t c, const char* status, const char* body) {
    char head[256];
    snprintf(head, sizeof head,
             "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
             status, (unsigned)strlen(body));
    send(c, head, (int)strlen(head), 0);
    send(c, body, (int)strlen(body), 0);
}

int on_callback_wait(OnCallback* cb, char* code, size_t code_cap, char* state, size_t state_cap, unsigned timeout_ms) {
    const uint64_t end = net_now_ms() + timeout_ms;
    for (;;) {
        const uint64_t now = net_now_ms();
        if (now >= end) return 0;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(cb->fd, &set);
        struct timeval tv = {0, 200000};
        if (select((int)cb->fd + 1, &set, NULL, NULL, &tv) <= 0) continue;
        sock_t c = accept(cb->fd, NULL, NULL);
        if (c == BAD_SOCK) continue;
        char req[4096];
        int got = 0;
        while (got < (int)sizeof req - 1) {
            int n = recv(c, req + got, (int)sizeof req - 1 - got, 0);
            if (n <= 0) break;
            got += n;
            req[got] = 0;
            if (strstr(req, "\r\n\r\n")) break;
        }
        req[got > 0 ? got : 0] = 0;
        const char* path = strncmp(req, "GET ", 4) == 0 ? req + 4 : NULL;
        if (path && strncmp(path, "/callback?", 10) == 0 && query_value(path + 10, "code", code, code_cap)) {
            if (!query_value(path + 10, "state", state, state_cap)) state[0] = 0;
            answer(c, "200 OK",
                   "<!doctype html><title>NativeTM</title><body style=\"font-family:sans-serif\">"
                   "<h1>Signed in</h1><p>You can close this tab and go back to NativeTM.</p></body>");
            close_sock(c);
            return 1;
        }
        answer(c, "404 Not Found", "<!doctype html><title>NativeTM</title><p>Nothing here.</p>");
        close_sock(c);
    }
}

void on_callback_close(OnCallback* cb) {
    if (!cb) return;
    close_sock(cb->fd);
    free(cb);
}
