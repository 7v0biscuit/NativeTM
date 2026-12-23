#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "udp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define close_sock closesocket
static int sock_error(void) { return WSAGetLastError(); }
static int would_block(int e) { return e == WSAEWOULDBLOCK || e == WSAECONNRESET; }
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define close_sock close
static int sock_error(void) { return errno; }
static int would_block(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == ECONNREFUSED || e == EINTR; }
#endif

struct UdpSocket {
    sock_t fd;
    struct sockaddr_in peer;
    int has_peer;
};

static void set_err(char* err, size_t cap, const char* what) {
    if (err && cap) snprintf(err, cap, "%s (error %d)", what, sock_error());
}

static int net_start(void) {
#ifdef _WIN32
    static int started;
    if (!started) {
        WSADATA w;
        if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return 0;
        started = 1;
    }
#endif
    return 1;
}

UdpSocket* udp_open(uint16_t port, char* err, size_t cap) {
    if (err && cap) err[0] = 0;
    if (!net_start()) {
        set_err(err, cap, "couldn't start networking");
        return NULL;
    }
    sock_t fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == BAD_SOCK) {
        set_err(err, cap, "couldn't create a UDP socket");
        return NULL;
    }
#ifdef _WIN32
    /* Two sockets must never share a port; Windows would otherwise allow it. */
    BOOL excl = TRUE;
    setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
#endif
    /* Room for a burst of packets, such as part of a profile picture. */
    int room = 1 << 20;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, (const char*)&room, sizeof room);
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, (const char*)&room, sizeof room);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (bind(fd, (struct sockaddr*)&a, sizeof a) != 0) {
        if (err && cap) snprintf(err, cap, "UDP port %u is already in use or not allowed (error %d)", port, sock_error());
        close_sock(fd);
        return NULL;
    }
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
#else
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
#endif
    UdpSocket* s = (UdpSocket*)calloc(1, sizeof *s);
    if (!s) {
        close_sock(fd);
        return NULL;
    }
    s->fd = fd;
    return s;
}

uint16_t udp_local_port(const UdpSocket* s) {
    struct sockaddr_in a;
    socklen_t n = sizeof a;
    if (getsockname(s->fd, (struct sockaddr*)&a, &n) != 0) return 0;
    return ntohs(a.sin_port);
}

int udp_set_peer(UdpSocket* s, const char* host, uint16_t port, char* err, size_t cap) {
    if (err && cap) err[0] = 0;
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    const int rc = getaddrinfo(host, NULL, &hints, &res);
    if (rc != 0 || !res) {
        if (err && cap) snprintf(err, cap, "couldn't find the address of %s", host);
        if (res) freeaddrinfo(res);
        return -1;
    }
    memcpy(&s->peer, res->ai_addr, sizeof s->peer);
    s->peer.sin_port = htons(port);
    s->has_peer = 1;
    freeaddrinfo(res);
    return 0;
}

int udp_send(UdpSocket* s, const uint8_t* data, size_t size) {
    if (!s->has_peer) return -1;
    const int n = (int)sendto(s->fd, (const char*)data, (int)size, 0, (const struct sockaddr*)&s->peer, sizeof s->peer);
    return n < 0 ? -1 : n;
}

static int same_addr(const struct sockaddr_in* a, const struct sockaddr_in* b) {
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

int udp_recv(UdpSocket* s, uint8_t* buf, size_t cap) {
    for (;;) {
        struct sockaddr_in from;
        socklen_t n = sizeof from;
        const int got = (int)recvfrom(s->fd, (char*)buf, (int)cap, 0, (struct sockaddr*)&from, &n);
        if (got < 0) return would_block(sock_error()) ? 0 : -1;
        if (from.sin_family != AF_INET) continue;
        if (!s->has_peer) {
            s->peer = from;
            s->has_peer = 1;
        } else if (!same_addr(&from, &s->peer)) {
            continue; /* a stranger: dropped */
        }
        return got;
    }
}

int udp_recv_from(UdpSocket* s, uint8_t* buf, size_t cap, UdpAddr* from) {
    for (;;) {
        struct sockaddr_in a;
        socklen_t n = sizeof a;
        const int got = (int)recvfrom(s->fd, (char*)buf, (int)cap, 0, (struct sockaddr*)&a, &n);
        if (got < 0) return would_block(sock_error()) ? 0 : -1;
        if (a.sin_family != AF_INET) continue;
        from->ip = a.sin_addr.s_addr;
        from->port = ntohs(a.sin_port);
        return got;
    }
}

int udp_send_to(UdpSocket* s, const UdpAddr* to, const uint8_t* data, size_t size) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = to->ip;
    a.sin_port = htons(to->port);
    const int n = (int)sendto(s->fd, (const char*)data, (int)size, 0, (const struct sockaddr*)&a, sizeof a);
    return n < 0 ? -1 : n;
}

static int t_send(void* self, const uint8_t* data, size_t size) { return udp_send((UdpSocket*)self, data, size); }
static int t_recv(void* self, uint8_t* buf, size_t cap) {
    const int n = udp_recv((UdpSocket*)self, buf, cap);
    return n < 0 ? 0 : n;
}

NetTransport udp_transport(UdpSocket* s) {
    NetTransport t = {s, t_send, t_recv};
    return t;
}

uint64_t net_now_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)(t.tv_nsec / 1000000);
#endif
}

void net_sleep_ms(unsigned ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec t = {(time_t)(ms / 1000), (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}

long net_process_id(void) {
#ifdef _WIN32
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

void udp_close(UdpSocket* s) {
    if (!s) return;
    close_sock(s->fd);
    free(s);
}
