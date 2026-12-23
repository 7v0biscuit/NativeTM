/* Scripted controller input for headless runs.

   A text file of lines "FRAME [p2] BUTTON..." (or "none"). From that frame
   on, the port holds exactly those buttons until its next line. Blank lines
   and lines starting with '#' are ignored; frames must not go backwards. */
#ifndef NATIVETM_INPUT_SCRIPT_H
#define NATIVETM_INPUT_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t frame;
    int port;
    uint16_t buttons;
} InputStep;

typedef struct {
    InputStep* steps;
    size_t count;
} InputScript;

/* Returns 1 on success; on failure writes a message naming the line. */
int input_script_load(const char* path, InputScript* s, char* err, size_t err_size);
/* The buttons a port holds on a frame (RT_PAD_* bits). */
uint16_t input_script_buttons(const InputScript* s, int port, uint32_t frame);
/* A button by its name ("cross"), or 0. */
uint16_t input_script_button(const char* name);
void input_script_free(InputScript* s);

#ifdef __cplusplus
}
#endif

#endif
