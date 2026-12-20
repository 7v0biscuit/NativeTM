/* Lockstep input exchange for two-player online play.

   Each side submits its controller input for frame F; it takes effect at
   frame F + delay on both PCs. A frame can run once both players' input for
   it is known. Packets carry up to 8 frames of input starting at the first
   frame the other side reported missing, so lost packets are made up by the
   next one. Packets also carry the newest memory hash, so both sides notice
   when the games drift apart.

   Packet (little-endian):
     "NTM1" | u32 ack | u32 first | u8 count (1-8) | count x u16 buttons |
     u32 hash_frame (0xFFFFFFFF: none) | u64 hash
   ack is the first frame of the receiver's input the sender doesn't have. */
#ifndef NATIVETM_LOCKSTEP_H
#define NATIVETM_LOCKSTEP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NET_RING 128
#define NET_HISTORY 8
#define NET_TIMEOUT_MS 5000
#define NET_RESEND_MS 16
#define NET_HASHES 8
#define NET_MAX_DELAY 8

/* How packets travel. send and recv never block; recv returns 0 when no
   packet is waiting. */
typedef struct NetTransport {
    void* self;
    int (*send)(void* self, const uint8_t* data, size_t size);
    int (*recv)(void* self, uint8_t* buf, size_t cap);
} NetTransport;

typedef enum NetStatus { NET_OK, NET_DESYNC, NET_LOST } NetStatus;

typedef struct NetHash {
    uint32_t frame;
    uint64_t hash;
} NetHash;

typedef struct Lockstep {
    int local_port; /* 0 = controller 1, 1 = controller 2 */
    int delay;
    uint16_t input[2][NET_RING];
    uint32_t known[2];   /* first frame whose input isn't known yet */
    uint32_t peer_ack;   /* first frame of our input the peer lacks */
    uint64_t last_heard; /* time of the last valid packet (or init) */
    uint64_t last_send;
    NetHash local_hash[NET_HASHES], remote_hash[NET_HASHES];
    int local_hashes, remote_hashes;
    NetStatus status;
    uint32_t desync_frame;
} Lockstep;

/* delay is clamped to 0..NET_MAX_DELAY. */
void lockstep_init(Lockstep* ls, int local_port, int delay, uint64_t now_ms);
/* This player's buttons for `frame` (submitted in order from 0); they take
   effect at frame + delay. Sends a packet. */
void lockstep_local_input(Lockstep* ls, const NetTransport* t, uint32_t frame, uint16_t buttons, uint64_t now_ms);
/* Reads waiting packets, resends after NET_RESEND_MS, and reports whether
   the match can go on. NET_DESYNC and NET_LOST stay once reported. */
NetStatus lockstep_poll(Lockstep* ls, const NetTransport* t, uint64_t now_ms);
/* Whether both players' input for `frame` is known. */
int lockstep_ready(const Lockstep* ls, uint32_t frame);
/* Buttons of controller `port` at `frame`; 0 below the delay. */
uint16_t lockstep_input(const Lockstep* ls, int port, uint32_t frame);
/* This PC's memory hash at `frame`; compared with the other PC's. */
void lockstep_report_hash(Lockstep* ls, uint32_t frame, uint64_t hash);
/* The frame whose hashes differed, once NET_DESYNC was reported. */
uint32_t lockstep_desync_frame(const Lockstep* ls);

#ifdef __cplusplus
}
#endif
#endif
