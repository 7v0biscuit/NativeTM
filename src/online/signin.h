/* The browser's return trip after signing in: a one-page web server on
   127.0.0.1 that waits for GET /callback?code=...&state=... */
#ifndef NATIVETM_SIGNIN_H
#define NATIVETM_SIGNIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ON_CALLBACK_PORT 47632

typedef struct OnCallback OnCallback;
OnCallback* on_callback_listen(uint16_t port, char* err, size_t cap);
/* 1 = the browser came back with a code (and state); 0 = timed out. */
int on_callback_wait(OnCallback* cb, char* code, size_t code_cap, char* state, size_t state_cap, unsigned timeout_ms);
void on_callback_close(OnCallback* cb);

#ifdef __cplusplus
}
#endif
#endif
