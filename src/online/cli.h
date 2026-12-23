/* The launcher's online commands that don't run a game:
     --sign-up [--name NAME]          (asks for a name and a password)
     --sign-in name                   (asks for them)
     --sign-in discord|github [--name NAME]
     --recover                        (a new password, with the recovery code)
     --sign-in-ways                   (which of these the server takes)
     --profile [NAME]
     --profile-set name=..,icon=N,colour=N,title=N
     --sign-out
     --delete-account
     --ranked-pool FILE [--invite NAME | --join NAME]
   with --server HOST:PORT and --server-key HEX (built in for releases) and
   --online-data DIR (where online.dat, the sign-in token, is kept). */
#ifndef NATIVETM_CLI_H
#define NATIVETM_CLI_H

#include <stddef.h>
#include <stdint.h>

#include "request.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Whether this build has a NativeTM server built in (release builds). */
int online_server_built_in(void);

/* The key that server has, in hex, or "". */
const char* online_built_in_key(void);
/* Whether a server with this key answers at one of the addresses
   ("HOST:PORT,HOST:PORT"; NULL for the built-in ones). Prints nothing. */
int online_server_reach(const char* addresses, const char* key_hex);

/* -1 when argv has no such command; otherwise runs it and returns the exit code. */
int online_cli(int argc, char** argv);

/* Shared with the ranked mode in the launcher. */
typedef struct OnConn {
    struct UdpSocket* sock;
    NetTransport t;
    OnClient* client;
    char data_dir[1024];
} OnConn;
/* Reads --server, --server-key and --online-data from argv (or the built-in
   server), and connects. 0 = connected; otherwise prints why. */
int online_server_open(int argc, char** argv, OnConn* conn);
/* Sends the saved token. 0 = signed in. */
int online_server_auth(OnConn* conn, int quiet);
int online_server_req(OnConn* conn, const OnMsg* req, OnMsg* reply); /* 0 = answered without an error, -1 = refused, -2 = no answer */
void online_server_close(OnConn* conn);

#ifdef __cplusplus
}
#endif
#endif
