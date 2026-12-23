#include "password.h"

#include <stdlib.h>
#include <string.h>

#include "monocypher.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

void on_terminal_echo(int on) {
#ifdef _WIN32
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    if (!GetConsoleMode(in, &mode)) return;
    SetConsoleMode(in, on ? mode | ENABLE_ECHO_INPUT : mode & ~(DWORD)ENABLE_ECHO_INPUT);
#else
    struct termios t;
    if (!isatty(0) || tcgetattr(0, &t) != 0) return;
    if (on) t.c_lflag |= ECHO;
    else t.c_lflag &= ~(tcflag_t)ECHO;
    tcsetattr(0, TCSANOW, &t);
#endif
}

int on_password_key(const char* password, const uint8_t salt[ON_SALT_BYTES], uint8_t key[ON_KEY_BYTES]) {
    const crypto_argon2_config config = {CRYPTO_ARGON2_ID, 64 * 1024, 3, 1};
    void* work = malloc((size_t)config.nb_blocks * 1024);
    if (!work) return -1;
    const crypto_argon2_inputs in = {(const uint8_t*)password, salt, (uint32_t)strlen(password), ON_SALT_BYTES};
    crypto_argon2(key, ON_KEY_BYTES, work, config, in, crypto_argon2_no_extras);
    free(work);
    return 0;
}

void on_forget(void* p, unsigned long n) { crypto_wipe(p, n); }
