/* What two copies tell each other before a match starts: that they are there
   and have the same game, then notes (which vehicles they bring), one
   exchange at a time. Lost packets are sent again. Packets:
     "NTMH" (hello) or "NTMA" (its answer) | u64 fingerprint
     "NTMX" | u8 exchange | u8 1 if the sender has the receiver's note |
     u16 size | the note
   A copy that has moved on still answers for the exchanges before. */
#ifndef NATIVETM_MEET_H
#define NATIVETM_MEET_H

#include "lockstep.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MEET_NOTES 4
#define MEET_NOTE_MAX 480
#define MEET_RESEND_MS 100

typedef enum { MEET_WAITING, MEET_DONE, MEET_LOST, MEET_OTHER_GAME } MeetStatus;

typedef struct NetMeet {
    int host;             /* waits to be greeted, for as long as it takes */
    uint64_t fingerprint; /* both must have the same */
    int at;               /* 0: greeting, then the exchange under way, from 1 */
    int have_theirs, they_have_ours;
    uint8_t note[MEET_NOTES][MEET_NOTE_MAX];
    size_t note_size[MEET_NOTES];
    uint8_t theirs[MEET_NOTE_MAX];
    size_t their_size;
    uint64_t started, last_send, timeout;
    int sent;
} NetMeet;

/* Starts greeting. A guest gives up after timeout_ms. */
void meet_init(NetMeet* m, int host, uint64_t fingerprint, uint64_t timeout_ms, uint64_t now_ms);
/* Starts the next exchange with this note; -1 when it is too long or there
   have been MEET_NOTES already. */
int meet_exchange(NetMeet* m, const void* note, size_t size, uint64_t timeout_ms, uint64_t now_ms);
/* Reads waiting packets and sends what is due. After MEET_DONE for an
   exchange the other's note is in theirs. */
MeetStatus meet_poll(NetMeet* m, const NetTransport* t, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
