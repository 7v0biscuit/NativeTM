/* NativeTM's own accounts: what stands in for a password online. */
#ifndef NATIVETM_PASSWORD_H
#define NATIVETM_PASSWORD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ON_SALT_BYTES 16
#define ON_KEY_BYTES 32
#define ON_PASSWORD_LEAST 8
#define ON_PASSWORD_MOST 128

/* Argon2id over 64 MB: slow on purpose, so a stolen server file can't be
   guessed through quickly. 0 = ok, -1 = out of memory. */
int on_password_key(const char* password, const uint8_t salt[ON_SALT_BYTES], uint8_t key[ON_KEY_BYTES]);

/* Whether what is typed in a terminal is shown. Nothing when input isn't one. */
void on_terminal_echo(int on);

/* Clears memory in a way the compiler can't leave out. */
void on_forget(void* p, unsigned long n);

#ifdef __cplusplus
}
#endif
#endif
