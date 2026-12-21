/* Starting and watching a child process (one copy of the game per ranked
   match). */
#ifndef NATIVETM_PROC_H
#define NATIVETM_PROC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OnProc OnProc;

/* argv[0] is the program; argv ends with NULL. NULL if it couldn't start. */
OnProc* on_proc_start(char* const argv[]);
/* 1 = it has exited (its code in *code), 0 = still running. */
int on_proc_poll(OnProc* p, int* code);
void on_proc_kill(OnProc* p);
/* Frees p; kills it first if it is still running. */
void on_proc_free(OnProc* p);

/* This program's own path, or argv0 when the system can't say. */
void on_self_path(const char* argv0, char* out, size_t cap);
/* The start of a copy's command line: this program (its path written into
   self), then "--play-plugin" and the game when NATIVETM_PLAY_PLUGIN names
   one (the player runs games that way). Fills out[0..2]; returns how many. */
int on_self_args(const char* argv0, char** out, char* self, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
