/* Goes through a game's own menus for a ranked match: presses the buttons,
   turns to the chosen level, and lets the players through only where they
   pick a car and in the match. It runs on the input both PCs agreed on, by
   frames and game memory alone, so the two stay in step.

   Steps, separated by commas:
     wait N                    N frames with nothing pressed
     [p2] BUTTON [xN|xlevel]   press it, N times or once per level number
     until COND                nothing pressed until it is true
     players BUTTON... until COND
                               the players' own input, only these buttons.
                               Each has MENU_PICK_FRAMES, then the car shown
                               is taken (some games leave the screen when
                               nobody presses anything for longer)
   COND is TYPE ADDRESS OP VALUE, as in a config's [result]:
     u8 0x80012345 == 3
   After the last step the players have everything except Start: a ranked
   match can't be paused or left through the game's menu. */
#ifndef NATIVETM_MENU_SCRIPT_H
#define NATIVETM_MENU_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MENU_STEPS = 64, MENU_PRESS = 8, MENU_GAP = 32, MENU_PICK_FRAMES = 30 * 60, MENU_STUCK_FRAMES = 120 * 60 };

typedef struct {
    uint8_t kind; /* wait, press, until, players */
    uint8_t port;
    uint16_t buttons;
    uint32_t count; /* frames to wait, or presses */
    uint8_t bytes, is_signed, op;
    uint32_t addr;
    int32_t value;
} MenuStep;

typedef struct {
    MenuStep step[MENU_STEPS];
    int steps, at;
    uint32_t frame; /* since this step began */
    uint32_t pick_frames; /* a player's time to pick, MENU_PICK_FRAMES */
    int picked;     /* one of them pressed Cross: the other's time starts */
} MenuScript;

/* 1 = ok; otherwise err names the step. level counts from 0. */
int menu_script_parse(const char* text, uint32_t level, MenuScript* m, char* err, size_t err_size);
/* Once a frame: buttons[0..1] is what the players hold and becomes what the
   game gets. Returns 0, or -1 when a step waited MENU_STUCK_FRAMES in vain. */
int menu_script_frame(MenuScript* m, uint16_t buttons[2]);
/* 1 while it is pressing or waiting by itself: nothing for a player to do. */
int menu_script_busy(const MenuScript* m);

#ifdef __cplusplus
}
#endif
#endif
