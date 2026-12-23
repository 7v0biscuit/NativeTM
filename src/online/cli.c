#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "cli.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "proc.h"
#include "protocol.h"
#include "session.h"
#include "password.h"
#include "signin.h"
#include "udp.h"

#ifndef NATIVETM_SERVER
#define NATIVETM_SERVER ""
#endif
#ifndef NATIVETM_VERSION
#define NATIVETM_VERSION "dev"
#endif
#ifndef NATIVETM_SERVER_KEY
#define NATIVETM_SERVER_KEY ""
#endif

static const char* arg_value(int argc, char** argv, const char* name) {
    for (int i = 1; i + 1 < argc; ++i)
        if (strcmp(argv[i], name) == 0) return argv[i + 1];
    return NULL;
}

static int has_arg(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i)
        if (strcmp(argv[i], name) == 0) return i;
    return 0;
}

int online_server_req(OnConn* conn, const OnMsg* req, OnMsg* reply) {
    if (on_request(conn->client, req, reply, net_now_ms, net_sleep_ms) != 0) {
        fprintf(stderr, "[nativetm] online: the NativeTM server didn't answer\n");
        return -2;
    }
    char why[256];
    if (on_get_str(reply, ON_F_ERROR, why, sizeof why)) {
        fprintf(stderr, "[nativetm] online: %s\n", why);
        return -1;
    }
    return 0;
}

static void token_path(const OnConn* c, char* out, size_t cap) { snprintf(out, cap, "%s/online.dat", c->data_dir); }

static int read_token(const OnConn* c, char* token, size_t cap) {
    if (cap < 2) return 0;
    char path[1200];
    token_path(c, path, sizeof path);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char line[512] = "";
    int ok = fgets(line, sizeof line, f) && strncmp(line, "token ", 6) == 0;
    fclose(f);
    if (!ok) return 0;
    line[strcspn(line, "\r\n")] = 0;
    const size_t n = strlen(line + 6);
    if (n == 0 || n >= cap) return 0;
    memcpy(token, line + 6, n + 1);
    return 1;
}

static int write_token(const OnConn* c, const char* token) {
    char path[1200];
    token_path(c, path, sizeof path);
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "token %s\n", token);
    return fclose(f) == 0 ? 0 : -1;
}

static int parse_key(const char* hex, uint8_t key[32]) {
    if (!hex || strlen(hex) < 64) return -1;
    for (int i = 0; i < 32; ++i) {
        unsigned v;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1) return -1;
        key[i] = (uint8_t)v;
    }
    return 0;
}

int online_server_built_in(void) {
    uint8_t key[32];
    return NATIVETM_SERVER[0] != 0 && parse_key(NATIVETM_SERVER_KEY, key) == 0;
}

static void close_connection(OnConn* conn) {
    if (conn->client) on_client_free(conn->client);
    if (conn->sock) udp_close(conn->sock);
    conn->client = NULL;
    conn->sock = NULL;
}

/* Opens a connection to HOST:PORT. 0 = open, 1 = its name can't be found,
   -1 = nothing will work (said why). */
static int open_address(OnConn* conn, const char* address, const uint8_t key[32]) {
    const char* colon = strrchr(address, ':');
    char host[256];
    if (!colon || (size_t)(colon - address) >= sizeof host) {
        fprintf(stderr, "[nativetm] online: the server setting isn't HOST:PORT\n");
        return -1;
    }
    memcpy(host, address, (size_t)(colon - address));
    host[colon - address] = 0;
    char err[256];
    conn->sock = udp_open(0, err, sizeof err);
    if (!conn->sock) {
        fprintf(stderr, "[nativetm] online: %s\n", err);
        return -1;
    }
    /* A failed look-up's error names the host; the caller keeps it out of sight. */
    if (udp_set_peer(conn->sock, host, (uint16_t)strtol(colon + 1, NULL, 10), err, sizeof err) != 0) {
        close_connection(conn);
        return 1;
    }
    conn->t = udp_transport(conn->sock);
    conn->client = on_client_new(&conn->t, key);
    if (conn->client) return 0;
    close_connection(conn);
    return -1;
}

static int answers(OnConn* conn) {
    OnMsg req, reply;
    on_msg_init(&req, ON_HELLO, 0);
    return on_request(conn->client, &req, &reply, net_now_ms, net_sleep_ms) == 0;
}

const char* online_built_in_key(void) { return online_server_built_in() ? NATIVETM_SERVER_KEY : ""; }

/* The next of "HOST:PORT,HOST:PORT", moving *at past it. 0 = no more. */
static int next_address(const char** at, char* one, size_t cap) {
    while (**at == ' ' || **at == ',') ++*at;
    const size_t whole = strcspn(*at, ", "), n = whole < cap ? whole : cap - 1;
    memcpy(one, *at, n);
    one[n] = 0;
    *at += whole;
    return n > 0;
}

int online_server_reach(const char* addresses, const char* key_hex) {
    uint8_t key[32];
    char one[300];
    if (!addresses) addresses = NATIVETM_SERVER;
    if (parse_key(key_hex, key) != 0) return 0;
    while (next_address(&addresses, one, sizeof one)) {
        OnConn conn;
        memset(&conn, 0, sizeof conn);
        if (open_address(&conn, one, key) != 0) continue;
        const int answered = answers(&conn);
        close_connection(&conn);
        if (answered) return 1;
    }
    return 0;
}

int online_server_open(int argc, char** argv, OnConn* conn) {
    memset(conn, 0, sizeof *conn);
    const char* server = arg_value(argc, argv, "--server");
    const char* key_hex = arg_value(argc, argv, "--server-key");
    const char* dir = arg_value(argc, argv, "--online-data");
    if (!server) server = NATIVETM_SERVER;
    if (!key_hex) key_hex = NATIVETM_SERVER_KEY;
    snprintf(conn->data_dir, sizeof conn->data_dir, "%s", dir ? dir : ".");
    uint8_t key[32];
    if (!server[0] || parse_key(key_hex, key) != 0) {
        fprintf(stderr, "[nativetm] online: this build has no NativeTM server set up\n");
        return -1;
    }
    /* A build can hold several addresses for the server ("HOST:PORT,HOST:PORT"),
       so a PC that can't look a name up, or can't reach one of them, still
       gets there: the first that answers is used. */
    const int several = strchr(server, ',') != NULL;
    int found = 0;
    char one[300];
    for (const char* at = server; next_address(&at, one, sizeof one);) {
        const int opened = open_address(conn, one, key);
        if (opened < 0) return -1;
        if (opened > 0) continue;
        found = 1;
        if (!several || answers(conn)) return 0;
        close_connection(conn);
    }
    fprintf(stderr, found ? "[nativetm] online: the NativeTM server didn't answer\n"
                          : "[nativetm] online: couldn't find the NativeTM server\n");
    return -1;
}

void online_server_close(OnConn* conn) {
    on_client_free(conn->client);
    udp_close(conn->sock);
    memset(conn, 0, sizeof *conn);
}

static void print_rows(const OnMsg* m) {
    /* Every ON_F_ROW field, in order. */
    size_t i = 0;
    while (i + 3 <= m->len) {
        const size_t len = (size_t)m->buf[i + 1] | (size_t)m->buf[i + 2] << 8;
        if (m->buf[i] == ON_F_ROW) printf("  %.*s\n", (int)len, (const char*)m->buf + i + 3);
        i += 3 + len;
    }
}

int online_server_auth(OnConn* conn, int quiet) {
    char token[128];
    if (!read_token(conn, token, sizeof token)) {
        if (!quiet) fprintf(stderr, "[nativetm] online: sign in first (--sign-up, or --sign-in name, discord or github)\n");
        return -1;
    }
    OnMsg req, reply;
    on_msg_init(&req, ON_AUTH, 0);
    on_put_str(&req, ON_F_TOKEN, token);
    return online_server_req(conn, &req, &reply);
}

static void url_escape(const char* s, char* out, size_t cap) {
    size_t n = 0;
    for (; *s && n + 4 < cap; ++s) {
        unsigned char ch = (unsigned char)*s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' ||
            ch == '_' || ch == '.' || ch == '~')
            out[n++] = (char)ch;
        else
            n += (size_t)snprintf(out + n, cap - n, "%%%02X", ch);
    }
    out[n] = 0;
}

static void open_browser(const char* url) {
    const char* only = getenv("NATIVETM_SIGNIN_URL_ONLY");
    printf("[nativetm] sign in at: %s\n", url);
    fflush(stdout);
    if (only && *only && strcmp(only, "0") != 0) return;
    char cmd[2600];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "start \"\" \"%s\"", url);
#elif defined(__APPLE__)
    snprintf(cmd, sizeof cmd, "open '%s' >/dev/null 2>&1", url);
#else
    snprintf(cmd, sizeof cmd, "xdg-open '%s' >/dev/null 2>&1 &", url);
#endif
    if (system(cmd) != 0) printf("[nativetm] open that address in your browser to sign in\n");
}

/* Asks for a whole line, so the menu, which reads this through a pipe, sees
   the question and asks the player. A secret isn't shown in a terminal.
   0 = there is no answer. */
static int ask(const char* question, char* line, size_t cap, int secret) {
    printf("[nativetm] %s\n", question);
    fflush(stdout);
    if (secret) on_terminal_echo(0);
    const int got = fgets(line, (int)cap, stdin) != NULL;
    if (secret) on_terminal_echo(1);
    if (!got) return 0;
    line[strcspn(line, "\r\n")] = 0;
    return 1;
}

static const char* const choose_name = "choose a name for your profile: 3 to 16 letters, digits, spaces, - and _";

/* A new password, typed twice. 0 = there is no answer. */
static int ask_new_password(char* password, size_t cap) {
    char again[ON_PASSWORD_MOST + 2];
    for (;;) {
        if (!ask("choose a password: 8 letters or more", password, cap, 1)) return 0;
        if (strlen(password) < ON_PASSWORD_LEAST) {
            fprintf(stderr, "[nativetm] online: a password is 8 letters or more\n");
            continue;
        }
        if (!ask("type the password again", again, sizeof again, 1)) return 0;
        const int same = strcmp(password, again) == 0;
        on_forget(again, sizeof again);
        if (same) return 1;
        fprintf(stderr, "[nativetm] online: the two passwords aren't the same\n");
    }
}

/* Puts the key that stands for the password in the message. */
static int put_key(OnMsg* req, const char* password, const uint8_t salt[ON_SALT_BYTES]) {
    uint8_t key[ON_KEY_BYTES];
    if (on_password_key(password, salt, key) != 0) {
        fprintf(stderr, "[nativetm] online: not enough memory to sign in\n");
        return -1;
    }
    on_put_bytes(req, ON_F_KEY, key, sizeof key);
    on_forget(key, sizeof key);
    return 0;
}

/* Keeps the token a sign-in gave and says who that is. */
static int signed_in_as(OnConn* conn, const OnMsg* reply) {
    char token[128], who[64] = "", code[64];
    if (!on_get_str(reply, ON_F_TOKEN, token, sizeof token) || write_token(conn, token) != 0) {
        fprintf(stderr, "[nativetm] online: couldn't save the sign-in in %s\n", conn->data_dir);
        return 1;
    }
    on_get_str(reply, ON_F_NAME, who, sizeof who);
    printf("[nativetm] signed in as %s\n", who);
    print_rows(reply);
    if (on_get_str(reply, ON_F_RECOVERY, code, sizeof code)) {
        printf("[nativetm] recovery code: %s\n", code);
        printf("[nativetm] keep it: it is the only way back in if you lose the password (--recover)\n");
    }
    return 0;
}

/* A new account of NativeTM's own. */
static int sign_up(OnConn* conn, const char* given) {
    char name[64] = "", password[ON_PASSWORD_MOST + 2];
    OnMsg req, reply;
    for (;;) {
        if (given) snprintf(name, sizeof name, "%s", given);
        else if (!ask(choose_name, name, sizeof name, 0)) return 1;
        /* Whether it is free, before asking for more. */
        on_msg_init(&req, ON_SIGN_UP, 0);
        on_put_str(&req, ON_F_NAME, name);
        int rc = online_server_req(conn, &req, &reply);
        if (rc == 0) {
            uint8_t salt[ON_SALT_BYTES];
            if (on_random(salt, sizeof salt) != 0 || !ask_new_password(password, sizeof password)) return 1;
            on_msg_init(&req, ON_SIGN_UP, 0);
            on_put_str(&req, ON_F_NAME, name);
            on_put_bytes(&req, ON_F_SALT, salt, sizeof salt);
            const int made = put_key(&req, password, salt);
            on_forget(password, sizeof password);
            if (made != 0) return 1;
            rc = online_server_req(conn, &req, &reply);
            if (rc == 0) return signed_in_as(conn, &reply);
        }
        if (rc == -2 || given) return 1;
    }
}

static int name_sign_in(OnConn* conn) {
    char name[64], password[ON_PASSWORD_MOST + 2];
    OnMsg req, reply;
    for (;;) {
        if (!ask("enter your name", name, sizeof name, 0) || !ask("enter your password", password, sizeof password, 1)) return 1;
        on_msg_init(&req, ON_NAME_SIGN_IN, 0);
        on_put_str(&req, ON_F_NAME, name);
        int rc = online_server_req(conn, &req, &reply);
        if (rc == 0) {
            uint8_t salt[ON_SALT_BYTES];
            size_t n = 0;
            if (!on_get_bytes(&reply, ON_F_SALT, salt, sizeof salt, &n) || n != sizeof salt) return 1;
            const int made = put_key(&req, password, salt);
            if (made != 0) return 1;
            rc = online_server_req(conn, &req, &reply);
            if (rc == 0) {
                on_forget(password, sizeof password);
                return signed_in_as(conn, &reply);
            }
        }
        on_forget(password, sizeof password);
        if (rc == -2) return 1;
    }
}

/* A new password for an account, with its recovery code. */
static int recover(OnConn* conn) {
    char name[64], code[64], password[ON_PASSWORD_MOST + 2];
    OnMsg req, reply;
    for (;;) {
        uint8_t salt[ON_SALT_BYTES];
        if (!ask("enter your name", name, sizeof name, 0) || !ask("enter your recovery code", code, sizeof code, 0) ||
            !ask_new_password(password, sizeof password) || on_random(salt, sizeof salt) != 0)
            return 1;
        on_msg_init(&req, ON_RECOVER, 0);
        on_put_str(&req, ON_F_NAME, name);
        on_put_str(&req, ON_F_RECOVERY, code);
        on_put_bytes(&req, ON_F_SALT, salt, sizeof salt);
        const int made = put_key(&req, password, salt);
        on_forget(password, sizeof password);
        if (made != 0) return 1;
        const int rc = online_server_req(conn, &req, &reply);
        if (rc == 0) return signed_in_as(conn, &reply);
        if (rc == -2) return 1;
    }
}

/* What the server signs people in with. */
static int sign_in_ways(OnConn* conn) {
    OnMsg req, reply;
    on_msg_init(&req, ON_HELLO, 0);
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    uint32_t own = 0;
    char discord[128] = "", github[128] = "";
    on_get_u32(&reply, ON_F_SIGN_UP, &own);
    on_get_str(&reply, ON_F_DISCORD, discord, sizeof discord);
    on_get_str(&reply, ON_F_GITHUB, github, sizeof github);
    printf("[nativetm] sign-in: name %s, discord %s, github %s\n", own ? "yes" : "no", discord[0] ? "yes" : "no",
           github[0] ? "yes" : "no");
    return 0;
}

static int sign_in(OnConn* conn, const char* provider, const char* name) {
    if (strcmp(provider, "name") == 0) return name_sign_in(conn);
    if (strcmp(provider, "discord") != 0 && strcmp(provider, "github") != 0) {
        fprintf(stderr, "[nativetm] online: --sign-in takes name, discord or github\n");
        return 2;
    }
    OnMsg req, reply;
    on_msg_init(&req, ON_HELLO, 0);
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    char app[128] = "", auth[512] = "";
    on_get_str(&reply, strcmp(provider, "discord") == 0 ? ON_F_DISCORD : ON_F_GITHUB, app, sizeof app);
    on_get_str(&reply, strcmp(provider, "discord") == 0 ? ON_F_DISCORD_AUTH : ON_F_GITHUB_AUTH, auth, sizeof auth);
    if (!app[0] || !auth[0]) {
        fprintf(stderr, "[nativetm] online: the NativeTM server can't sign in with %s yet\n",
                strcmp(provider, "discord") == 0 ? "Discord" : "GitHub");
        return 1;
    }
    char err[256];
    OnCallback* cb = on_callback_listen(ON_CALLBACK_PORT, err, sizeof err);
    if (!cb) {
        fprintf(stderr, "[nativetm] online: %s\n", err);
        return 1;
    }
    uint8_t r[16];
    char state[40] = "";
    on_random(r, sizeof r);
    for (int i = 0; i < 16; ++i) snprintf(state + 2 * i, 3, "%02x", r[i]);
    char redirect[64], esc_redirect[192], esc_app[384], url[2048];
    snprintf(redirect, sizeof redirect, "http://127.0.0.1:%d/callback", ON_CALLBACK_PORT);
    url_escape(redirect, esc_redirect, sizeof esc_redirect);
    url_escape(app, esc_app, sizeof esc_app);
    snprintf(url, sizeof url, "%s?client_id=%s&response_type=code&redirect_uri=%s&state=%s%s", auth, esc_app,
             esc_redirect, state, strcmp(provider, "discord") == 0 ? "&scope=identify" : "");
    open_browser(url);
    char code[512], got_state[64];
    const int came_back = on_callback_wait(cb, code, sizeof code, got_state, sizeof got_state, 5 * 60 * 1000);
    on_callback_close(cb);
    if (!came_back) {
        fprintf(stderr, "[nativetm] online: sign-in timed out\n");
        return 1;
    }
    if (strcmp(got_state, state) != 0) {
        fprintf(stderr, "[nativetm] online: the sign-in page came back from somewhere else; try again\n");
        return 1;
    }
    on_msg_init(&req, ON_SIGN_IN, 0);
    on_put_str(&req, ON_F_PROVIDER, provider);
    on_put_str(&req, ON_F_CODE, code);
    on_put_str(&req, ON_F_REDIRECT, redirect);
    if (name) on_put_str(&req, ON_F_NAME, name);
    for (;;) {
        if (online_server_req(conn, &req, &reply) != 0) {
            if (name) return 1;
        } else {
            uint32_t need = 0;
            if (!on_get_u32(&reply, ON_F_NEED_NAME, &need) || !need) break;
        }
        char line[64];  /* a new account */
        if (!ask(choose_name, line, sizeof line, 0)) return 1;
        on_msg_init(&req, ON_SIGN_IN, 0);
        on_put_str(&req, ON_F_NAME, line);
        name = NULL;
    }
    return signed_in_as(conn, &reply);
}

static int profile(OnConn* conn, const char* name) {
    if (!name && online_server_auth(conn, 0) != 0) return 1;
    OnMsg req, reply;
    on_msg_init(&req, ON_PROFILE_GET, 0);
    if (name) on_put_str(&req, ON_F_NAME, name);
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    print_rows(&reply);
    return 0;
}

/* Public: no sign-in needed. */
static int leaderboard(OnConn* conn, const char* board, const char* season, const char* page) {
    OnMsg req, reply;
    on_msg_init(&req, ON_LEADERBOARD, 0);
    on_put_str(&req, ON_F_BOARD, board);
    if (season) on_put_u32(&req, ON_F_SEASON, (uint32_t)strtoul(season, NULL, 10));
    if (page) on_put_u32(&req, ON_F_PAGE, (uint32_t)strtoul(page, NULL, 10));
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    uint32_t s = 0, p = 1;
    on_get_u32(&reply, ON_F_SEASON, &s);
    on_get_u32(&reply, ON_F_PAGE, &p);
    printf("[nativetm] leaderboard %s, %s %u, page %u\n", board, s ? "season" : "preseason", (unsigned)s, (unsigned)p);
    print_rows(&reply);
    return 0;
}

static int profile_set(OnConn* conn, const char* spec) {
    if (online_server_auth(conn, 0) != 0) return 1;
    OnMsg req, reply;
    on_msg_init(&req, ON_PROFILE_SET, 0);
    char copy[256];
    snprintf(copy, sizeof copy, "%s", spec);
    for (char* part = strtok(copy, ","); part; part = strtok(NULL, ",")) {
        char* eq = strchr(part, '=');
        if (!eq) {
            fprintf(stderr, "[nativetm] online: --profile-set takes name=..,icon=N,colour=N,title=N\n");
            return 2;
        }
        *eq = 0;
        const char* v = eq + 1;
        if (strcmp(part, "name") == 0) on_put_str(&req, ON_F_NAME, v);
        else if (strcmp(part, "icon") == 0) on_put_u32(&req, ON_F_ICON, (uint32_t)atoi(v));
        else if (strcmp(part, "colour") == 0 || strcmp(part, "color") == 0) on_put_u32(&req, ON_F_COLOUR, (uint32_t)atoi(v));
        else if (strcmp(part, "title") == 0) on_put_u32(&req, ON_F_TITLE, (uint32_t)atoi(v));
        else {
            fprintf(stderr, "[nativetm] online: unknown profile setting %s\n", part);
            return 2;
        }
    }
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    print_rows(&reply);
    return 0;
}

static int sign_out(OnConn* conn, int delete_account) {
    if (online_server_auth(conn, 0) != 0) return 1;
    OnMsg req, reply;
    on_msg_init(&req, delete_account ? ON_DELETE_ACCOUNT : ON_SIGN_OUT, 0);
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    char path[1200];
    token_path(conn, path, sizeof path);
    remove(path);
    printf(delete_account ? "[nativetm] your NativeTM account is deleted\n" : "[nativetm] signed out\n");
    return 0;
}

/* ---- Ranked play ---------------------------------------------------------

   This process keeps the session with the server for the whole lobby, and
   runs each match as a fresh copy of the game from boot (the same program,
   started with --net-host or --net-join on this computer). The copy's
   lockstep packets come here over local UDP and go to the server, which
   passes them to the opponent's NativeTM; the copy writes the result to a
   file and exits when the game shows it. */

/* The games this PC can be drawn into, from the file --ranked-pool names.
   For each: how a match copy is started, and its way through the game's menus.
     game tm1
     title Twisted Metal
     disc 0123456789abcdef     identifies the release both players need
     levels Warehouse, Freeway
     menu wait 100, cross, right xlevel, cross
     arg /path/to/program      the whole command line, the disc last
     arg ... */
#define POOL_GAMES 16
#define POOL_ARGS 64

typedef struct PoolGame {
    char *id, *title, *disc, *levels, *menu;
    char* args[POOL_ARGS];
    int arg_count;
} PoolGame;

typedef struct Pool {
    char* text; /* what the entries point into */
    PoolGame game[POOL_GAMES];
    int count;
} Pool;

/* Walks a level list. "-" stands for one in the game's list that can't be
   played (locked): it is never drawn, but the menu still passes it. Finds the
   nth level that can (counted from 0): its place in the game's list, or -1. */
static int find_level(const char* levels, uint32_t nth, char* name, size_t cap) {
    for (int place = 0;; ++place) {
        while (*levels == ' ') ++levels;
        const int len = (int)strcspn(levels, ",");
        if (!(len == 1 && *levels == '-') && nth-- == 0) {
            if (name) snprintf(name, cap, "%.*s", len, levels);
            return place;
        }
        levels += len;
        if (*levels++ != ',') return -1;
    }
}

static int level_count(const char* levels) {
    int n = 0;
    while (find_level(levels, (uint32_t)n, NULL, 0) >= 0) ++n;
    return n;
}

static int pool_read(const char* path, Pool* p) {
    memset(p, 0, sizeof *p);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    const size_t cap = 256 * 1024;
    p->text = (char*)malloc(cap + 1);
    const size_t n = p->text ? fread(p->text, 1, cap, f) : 0;
    fclose(f);
    if (n == 0) return 0;
    p->text[n] = 0;
    PoolGame* g = NULL;
    for (char* line = p->text; line && *line;) {
        char* next = strchr(line, '\n');
        if (next) *next++ = 0;
        const size_t len = strlen(line);
        if (len && line[len - 1] == '\r') line[len - 1] = 0;
        char* v = strchr(line, ' ');
        if (v) {
            *v++ = 0;
            if (strcmp(line, "game") == 0) {
                if (p->count == POOL_GAMES) return 0;
                g = &p->game[p->count++];
                g->id = g->title = v;
            } else if (!g) {
                return 0;
            } else if (strcmp(line, "title") == 0) {
                g->title = v;
            } else if (strcmp(line, "disc") == 0) {
                g->disc = v;
            } else if (strcmp(line, "levels") == 0) {
                g->levels = v;
            } else if (strcmp(line, "menu") == 0) {
                g->menu = v;
            } else if (strcmp(line, "arg") == 0) {
                if (g->arg_count == POOL_ARGS) return 0;
                g->args[g->arg_count++] = v;
            }
        }
        line = next;
    }
    for (int i = 0; i < p->count; ++i) {
        const PoolGame* e = &p->game[i];
        if (!e->disc || !e->levels || !e->menu || e->arg_count < 2) return 0;
    }
    return p->count > 0;
}

typedef struct Match {
    OnProc* child;
    uint32_t id, attempt;
    int port;            /* 1 = controller 1 (hosts the copy's lockstep), 2 = controller 2 */
    UdpAddr copy;        /* where the copy's packets come from */
    int copy_known;
    const PoolGame* game;
    uint32_t level;
    char result_file[1200];
} Match;

static int start_copy(Match* m, UdpSocket* local) {
    char net[64], port_text[16], level_text[16];
    char* args[POOL_ARGS + 12];
    const PoolGame* g = m->game;
    int n = 0;
    for (int i = 0; i + 1 < g->arg_count; ++i) args[n++] = g->args[i];
    snprintf(level_text, sizeof level_text, "%d", find_level(g->levels, m->level, NULL, 0));
    args[n++] = (char*)"--menu";
    args[n++] = g->menu;
    args[n++] = (char*)"--level";
    args[n++] = level_text;
    args[n++] = (char*)"--exit-on-result";
    args[n++] = (char*)"--result-file";
    args[n++] = m->result_file;
    const uint8_t loopback[4] = {127, 0, 0, 1};
    memcpy(&m->copy.ip, loopback, 4);
    if (m->port == 1) {
        /* The copy hosts on a free port; its packets are sent to it there. */
        char err[256];
        UdpSocket* probe = udp_open(0, err, sizeof err);
        if (!probe) return -1;
        m->copy.port = udp_local_port(probe);
        udp_close(probe);
        m->copy_known = 1;
        snprintf(port_text, sizeof port_text, "%u", (unsigned)m->copy.port);
        args[n++] = (char*)"--net-host";
        args[n++] = port_text;
    } else {
        m->copy_known = 0;
        snprintf(net, sizeof net, "127.0.0.1:%u", (unsigned)udp_local_port(local));
        args[n++] = (char*)"--net-join";
        args[n++] = net;
    }
    args[n++] = g->args[g->arg_count - 1]; /* the disc */
    args[n] = NULL;
    remove(m->result_file);
    m->child = on_proc_start(args);
    return m->child ? 0 : -1;
}

static int read_result(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    int w = 0;
    if (fscanf(f, "%d", &w) != 1 || (w != 1 && w != 2)) w = 0;
    fclose(f);
    remove(path);
    return w;
}

static void print_rows_prefixed(const OnMsg* m) {
    size_t i = 0;
    while (i + 3 <= m->len) {
        const size_t len = (size_t)m->buf[i + 1] | (size_t)m->buf[i + 2] << 8;
        if (m->buf[i] == ON_F_ROW) printf("[nativetm] ranked: %.*s\n", (int)len, (const char*)m->buf + i + 3);
        i += 3 + len;
    }
    fflush(stdout);
}

/* How a player gets into a match: the ranked queue, by inviting someone to a
   friendly match, or by saying yes to an invitation. */
typedef struct Way {
    const char *invite, *join; /* a name, or NULL */
} Way;

/* Signs in with the saved token and joins the ranked queue, or invites or
   joins one player. */
static int ranked_join(OnConn* conn, const Pool* pool, const Way* way) {
    if (online_server_auth(conn, 0) != 0) return 1;
    OnMsg req, reply;
    char games[500] = "";
    for (int i = 0; i < pool->count; ++i) {
        const size_t used = strlen(games);
        snprintf(games + used, sizeof games - used, "%s%s %s %d", i ? ";" : "", pool->game[i].id, pool->game[i].disc,
                 level_count(pool->game[i].levels));
    }
    on_msg_init(&req, way->invite ? ON_INVITE : way->join ? ON_INVITE_ANSWER : ON_QUEUE_JOIN, 0);
    if (way->invite || way->join) on_put_str(&req, ON_F_NAME, way->invite ? way->invite : way->join);
    if (way->join) on_put_u32(&req, ON_F_ANSWER, 1);
    on_put_str(&req, ON_F_POOL, games);
    on_put_str(&req, ON_F_BUILD, NATIVETM_VERSION);
    if (on_request(conn->client, &req, &reply, net_now_ms, net_sleep_ms) != 0) {
        fprintf(stderr, "[nativetm] online: the NativeTM server didn't answer\n");
        return 1;
    }
    char why[256];
    /* Still in a lobby the server kept (the connection only dropped for a moment): carry on in it. */
    if (on_get_str(&reply, ON_F_ERROR, why, sizeof why) && strcmp(why, "you're already in a ranked lobby") != 0) {
        fprintf(stderr, "[nativetm] online: %s\n", why);
        return 1;
    }
    if (way->invite) printf("[nativetm] ranked: waiting for %s to answer\n", way->invite);
    else printf("[nativetm] ranked: waiting for %s\n", way->join ? "the match" : "players");
    fflush(stdout);
    return 0;
}

/* How long the server may say nothing (it answers keep-alives every second). */
#define RANKED_SERVER_LOST_MS 10000
#define RANKED_RECONNECTS 5

static int ranked(OnConn* conn, int argc, char** argv, const Pool* pool, const Way* way) {
    if (ranked_join(conn, pool, way) != 0) return 1;
    OnMsg req, reply, ev;
    int reconnects = 0;
    char err[256];
    UdpSocket* local = udp_open(0, err, sizeof err);
    if (!local) {
        fprintf(stderr, "[nativetm] online: %s\n", err);
        return 1;
    }
    Match m;
    memset(&m, 0, sizeof m);
    snprintf(m.result_file, sizeof m.result_file, "%s/ranked-result-%ld.txt", conn->data_dir, (long)net_process_id());
    uint64_t last_sent = net_now_ms();
    int rc = -1;
    while (rc < 0) {
        const uint64_t now = net_now_ms();
        while (rc < 0 && on_poll_event(conn->client, &ev, now)) {
            uint32_t id = 0, attempt = 0, port = 0;
            on_get_u32(&ev, ON_F_MATCH, &id);
            on_get_u32(&ev, ON_F_ATTEMPT, &attempt);
            if (ev.type == ON_RAW) {
                uint8_t data[ON_MSG_MAX];
                size_t n = 0;
                if (m.child && id == m.id && attempt == m.attempt && m.copy_known &&
                    on_get_bytes(&ev, ON_F_DATA, data, sizeof data, &n))
                    udp_send_to(local, &m.copy, data, n);
            } else if (ev.type == ON_EV_LOBBY || ev.type == ON_EV_SEARCH) {
                print_rows_prefixed(&ev);
            } else if (ev.type == ON_EV_MATCH) {
                char opponent[64] = "";
                on_get_u32(&ev, ON_F_PORT, &port);
                on_get_str(&ev, ON_F_OPPONENT, opponent, sizeof opponent);
                if (m.child) on_proc_free(m.child);
                m.child = NULL;
                m.id = id;
                m.attempt = attempt;
                m.port = port == 1 ? 1 : 2;
                char game[32] = "", level[64] = "";
                on_get_str(&ev, ON_F_GAME, game, sizeof game);
                on_get_u32(&ev, ON_F_LEVEL_DRAWN, &m.level);
                m.game = NULL;
                for (int i = 0; i < pool->count; ++i)
                    if (strcmp(pool->game[i].id, game) == 0) m.game = &pool->game[i];
                if (m.game && find_level(m.game->levels, m.level, level, sizeof level) < 0) m.game = NULL;
                printf("[nativetm] ranked: match %u against %s (controller %d)%s\n", id, opponent, m.port,
                       attempt > 1 ? ", replayed" : "");
                printf("[nativetm] ranked: the draw: %s, %s\n", m.game ? m.game->title : game, level);
                fflush(stdout);
                if (!m.game || start_copy(&m, local) != 0) {
                    fprintf(stderr, "[nativetm] online: couldn't start the game for the match\n");
                    rc = 1;
                }
            } else if (ev.type == ON_EV_MATCH_END) {
                print_rows_prefixed(&ev);
                if (m.child && id == m.id) {
                    on_proc_free(m.child);
                    m.child = NULL;
                }
            } else if (ev.type == ON_EV_STANDINGS) {
                print_rows_prefixed(&ev);
                rc = 0;
            } else if (ev.type == ON_EV_ERROR) {
                char why[256] = "";
                on_get_str(&ev, ON_F_ERROR, why, sizeof why);
                fprintf(stderr, "[nativetm] online: %s\n", why);
                rc = 1;
            }
        }
        if (rc >= 0) break;
        /* The copy's packets, to the server. */
        uint8_t buf[512];
        UdpAddr from;
        int n;
        while ((n = udp_recv_from(local, buf, sizeof buf, &from)) > 0) {
            if (!m.child) continue;
            if (!m.copy_known) {
                m.copy = from;
                m.copy_known = 1;
            }
            if (from.ip != m.copy.ip || from.port != m.copy.port) continue;
            OnMsg raw;
            on_msg_init(&raw, ON_RAW, 0);
            on_put_u32(&raw, ON_F_MATCH, m.id);
            on_put_u32(&raw, ON_F_ATTEMPT, m.attempt);
            on_put_bytes(&raw, ON_F_DATA, buf, (size_t)n);
            on_client_send_raw(conn->client, &raw);
            last_sent = now;
        }
        /* The copy finished: report what it saw (0 = no result: it lost the other player or went out of sync). */
        int code = 0;
        if (m.child && on_proc_poll(m.child, &code)) {
            const int winner = code == 0 ? read_result(m.result_file) : 0;
            on_proc_free(m.child);
            m.child = NULL;
            if (winner == 0) printf("[nativetm] ranked: the match ended without a result\n");
            on_msg_init(&req, ON_MATCH_RESULT, 0);
            on_put_u32(&req, ON_F_MATCH, m.id);
            on_put_u32(&req, ON_F_ATTEMPT, m.attempt);
            on_put_u32(&req, ON_F_WINNER, (uint32_t)winner);
            if (online_server_req(conn, &req, &reply) != 0) rc = 1;
            last_sent = net_now_ms();
        }
        const uint64_t later = net_now_ms();
        if (later - last_sent >= 1000 && later >= last_sent) {
            OnMsg ping;
            on_msg_init(&ping, ON_RAW, 0);
            on_client_send_raw(conn->client, &ping);
            last_sent = later;
        }
        const uint64_t heard = on_client_last_heard(conn->client);
        if (heard < later && later - heard > RANKED_SERVER_LOST_MS) {
            /* The server restarted, or the connection dropped: any lobby is
               over, so start a new session and wait in the queue again. */
            if (m.child) on_proc_free(m.child);
            m.child = NULL;
            /* An invitation doesn't outlive its connection. */
            if (way->invite || way->join || ++reconnects > RANKED_RECONNECTS) {
                fprintf(stderr, "[nativetm] online: lost the NativeTM server\n");
                rc = 1;
                break;
            }
            printf("[nativetm] ranked: lost the NativeTM server (it may have restarted); joining the queue again\n");
            fflush(stdout);
            online_server_close(conn);
            while (rc < 0) {
                if (online_server_open(argc, argv, conn) == 0 && ranked_join(conn, pool, way) == 0) break;
                online_server_close(conn);
                if (++reconnects > RANKED_RECONNECTS) {
                    fprintf(stderr, "[nativetm] online: lost the NativeTM server\n");
                    rc = 1;
                    break;
                }
                net_sleep_ms(2000);
            }
            if (rc >= 0) break;
            last_sent = net_now_ms();
        }
        net_sleep_ms(1);
    }
    if (m.child) on_proc_free(m.child);
    remove(m.result_file);
    udp_close(local);
    return rc;
}

int online_cli(int argc, char** argv) {
    int i;
    enum { NONE, SIGN_IN, PROFILE, PROFILE_SET, SIGN_OUT, DELETE, RANKED, BOARD, SIGN_UP, RECOVER, WAYS } cmd = NONE;
    const char* value = NULL;
    if ((i = has_arg(argc, argv, "--leaderboard"))) {
        cmd = BOARD;
        value = i + 1 < argc ? argv[i + 1] : "";
    } else if ((i = has_arg(argc, argv, "--ranked-pool"))) {
        cmd = RANKED;
        value = i + 1 < argc ? argv[i + 1] : "";
    } else if (has_arg(argc, argv, "--sign-up")) {
        cmd = SIGN_UP;
    } else if (has_arg(argc, argv, "--recover")) {
        cmd = RECOVER;
    } else if (has_arg(argc, argv, "--sign-in-ways")) {
        cmd = WAYS;
    } else if ((i = has_arg(argc, argv, "--sign-in"))) {
        cmd = SIGN_IN;
        value = i + 1 < argc ? argv[i + 1] : "";
    } else if ((i = has_arg(argc, argv, "--profile-set"))) {
        cmd = PROFILE_SET;
        value = i + 1 < argc ? argv[i + 1] : "";
    } else if ((i = has_arg(argc, argv, "--profile"))) {
        cmd = PROFILE;
        value = i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0 ? argv[i + 1] : NULL;
    } else if (has_arg(argc, argv, "--sign-out")) {
        cmd = SIGN_OUT;
    } else if (has_arg(argc, argv, "--delete-account")) {
        cmd = DELETE;
    }
    if (cmd == NONE && has_arg(argc, argv, "--online-check")) {
        /* Says only whether there is one: the address stays private. */
        printf(online_server_built_in() ? "[nativetm] online: a NativeTM server is built in\n"
                                        : "[nativetm] online: no NativeTM server is built into this build\n");
        return 0;
    }
    if (cmd == NONE) return -1;
    Pool pool;
    memset(&pool, 0, sizeof pool);
    if (cmd == RANKED && !pool_read(value, &pool)) {
        fprintf(stderr, "[nativetm] online: %s doesn't list any games for ranked play\n", value);
        free(pool.text);
        return 2;
    }
    OnConn conn;
    if (online_server_open(argc, argv, &conn) != 0) {
        free(pool.text);
        return 1;
    }
    int rc = 1;
    switch (cmd) {
        case SIGN_IN: rc = sign_in(&conn, value, arg_value(argc, argv, "--name")); break;
        case SIGN_UP: rc = sign_up(&conn, arg_value(argc, argv, "--name")); break;
        case RECOVER: rc = recover(&conn); break;
        case WAYS: rc = sign_in_ways(&conn); break;
        case PROFILE: rc = profile(&conn, value); break;
        case PROFILE_SET: rc = profile_set(&conn, value); break;
        case SIGN_OUT: rc = sign_out(&conn, 0); break;
        case DELETE: rc = sign_out(&conn, 1); break;
        case RANKED: {
            const Way way = {arg_value(argc, argv, "--invite"), arg_value(argc, argv, "--join")};
            rc = ranked(&conn, argc, argv, &pool, &way);
            break;
        }
        case BOARD:
            rc = leaderboard(&conn, value, arg_value(argc, argv, "--season"), arg_value(argc, argv, "--page"));
            break;
        default: break;
    }
    online_server_close(&conn);
    free(pool.text);
    fflush(stdout);
    return rc;
}
