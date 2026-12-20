#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "cli.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protocol.h"
#include "session.h"
#include "signin.h"
#include "udp.h"

#ifndef NATIVETM_SERVER
#define NATIVETM_SERVER ""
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
        return -1;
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
    const char* colon = strrchr(server, ':');
    char host[256];
    if (!colon || (size_t)(colon - server) >= sizeof host) {
        fprintf(stderr, "[nativetm] online: the server setting isn't HOST:PORT\n");
        return -1;
    }
    memcpy(host, server, (size_t)(colon - server));
    host[colon - server] = 0;
    const long port = strtol(colon + 1, NULL, 10);
    char err[256];
    conn->sock = udp_open(0, err, sizeof err);
    if (!conn->sock) {
        fprintf(stderr, "[nativetm] online: %s\n", err);
        return -1;
    }
    if (udp_set_peer(conn->sock, host, (uint16_t)port, err, sizeof err) != 0) {
        /* The error names the host; keep the server's address out of sight. */
        fprintf(stderr, "[nativetm] online: couldn't find the NativeTM server\n");
        return -1;
    }
    conn->t = udp_transport(conn->sock);
    conn->client = on_client_new(&conn->t, key);
    return conn->client ? 0 : -1;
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
        if (!quiet) fprintf(stderr, "[nativetm] online: sign in first (--sign-in discord or --sign-in github)\n");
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

static int sign_in(OnConn* conn, const char* provider, const char* name) {
    if (strcmp(provider, "discord") != 0 && strcmp(provider, "github") != 0) {
        fprintf(stderr, "[nativetm] online: --sign-in takes discord or github\n");
        return 2;
    }
    OnMsg req, reply;
    on_msg_init(&req, ON_HELLO, 0);
    if (online_server_req(conn, &req, &reply) != 0) return 1;
    char app[128] = "", auth[512] = "";
    on_get_str(&reply, strcmp(provider, "discord") == 0 ? ON_F_DISCORD : ON_F_GITHUB, app, sizeof app);
    on_get_str(&reply, strcmp(provider, "discord") == 0 ? ON_F_DISCORD_AUTH : ON_F_GITHUB_AUTH, auth, sizeof auth);
    if (!app[0] || !auth[0]) {
        fprintf(stderr, "[nativetm] online: the NativeTM server can't sign in with %s yet\n", provider);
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
        /* A new account: ask for a name. */
        char line[64];
        printf("Choose a name for your NativeTM profile (3 to 16 letters, digits, spaces, - and _): ");
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin)) return 1;
        line[strcspn(line, "\r\n")] = 0;
        on_msg_init(&req, ON_SIGN_IN, 0);
        on_put_str(&req, ON_F_NAME, line);
        name = NULL;
    }
    char token[128], who[64] = "";
    if (!on_get_str(&reply, ON_F_TOKEN, token, sizeof token) || write_token(conn, token) != 0) {
        fprintf(stderr, "[nativetm] online: couldn't save the sign-in in %s\n", conn->data_dir);
        return 1;
    }
    on_get_str(&reply, ON_F_NAME, who, sizeof who);
    printf("[nativetm] signed in as %s\n", who);
    print_rows(&reply);
    return 0;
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

int online_cli(int argc, char** argv) {
    int i;
    enum { NONE, SIGN_IN, PROFILE, PROFILE_SET, SIGN_OUT, DELETE } cmd = NONE;
    const char* value = NULL;
    if ((i = has_arg(argc, argv, "--sign-in"))) {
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
    if (cmd == NONE) return -1;
    OnConn conn;
    if (online_server_open(argc, argv, &conn) != 0) return 1;
    int rc = 1;
    switch (cmd) {
        case SIGN_IN: rc = sign_in(&conn, value, arg_value(argc, argv, "--name")); break;
        case PROFILE: rc = profile(&conn, value); break;
        case PROFILE_SET: rc = profile_set(&conn, value); break;
        case SIGN_OUT: rc = sign_out(&conn, 0); break;
        case DELETE: rc = sign_out(&conn, 1); break;
        default: break;
    }
    online_server_close(&conn);
    fflush(stdout);
    return rc;
}
