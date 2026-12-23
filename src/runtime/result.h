/* A match's result, read from game memory for ranked play. */
#ifndef NATIVETM_RESULT_H
#define NATIVETM_RESULT_H

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { RT_RESULT_NONE = 0, RT_RESULT_P1 = 1, RT_RESULT_P2 = 2 };

/* The reader to use (copied); NULL or an all-zero reader means none. */
void rt_result_set_reader(const RecompResultReader* r);
int rt_result_has_reader(void);
/* Both cars have been seen in the match, so a result can come. */
int rt_result_started(void);
/* RT_RESULT_P1 or RT_RESULT_P2 once the match is over, else RT_RESULT_NONE. */
int rt_result_poll(void);
/* Call once a frame with that frame's rt_result_poll(): returns the winner
   once the same one has been read RT_RESULT_HOLD frames in a row, so a value
   the game sets a frame late doesn't read as a result. */
enum { RT_RESULT_HOLD = 3 };
int rt_result_settle(int verdict);

#ifdef __cplusplus
}
#endif
#endif
