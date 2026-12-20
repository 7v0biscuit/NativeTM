/* Reliable requests and server-pushed events over an encrypted session.

   Message types: 1-0x3F requests (the reply has the same type and id),
   0x40-0x7E events from the server (id = sequence number, acknowledged and
   applied once, in order), ON_RAW unreliable messages either way (relayed
   game input), ON_EVENT_ACK the client's acknowledgement.

   Requests resend every ON_RESEND_MS until answered or ON_GIVE_UP_MS pass;
   the server answers a resent request from its cache instead of running it
   again. Unacknowledged events resend every ON_RESEND_MS. */
#ifndef NATIVETM_REQUEST_H
#define NATIVETM_REQUEST_H

#include <stddef.h>
#include <stdint.h>

#include "lockstep.h"
#include "wire.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ON_EVENT_MIN 0x40
#define ON_RAW 0x7F
#define ON_EVENT_ACK 0xFF
#define ON_RESEND_MS 250
#define ON_GIVE_UP_MS 5000
#define ON_DATAGRAM_MAX 1200

typedef struct OnClient OnClient;
OnClient* on_client_new(const NetTransport* t, const uint8_t server_public[32]);
/* Sends req (its id is set here) until the reply arrives. 0 = answered,
   -1 = no answer in ON_GIVE_UP_MS. Events arriving meanwhile are kept. */
int on_request(OnClient* c, const OnMsg* req, OnMsg* reply, uint64_t (*now_ms)(void), void (*sleep_ms)(unsigned));
/* 1 = an event or raw message was waiting and is now in *ev. */
int on_poll_event(OnClient* c, OnMsg* ev, uint64_t now_ms);
/* Sends an unreliable message (type ON_RAW) to the server. */
void on_client_send_raw(OnClient* c, const OnMsg* m);
/* When the server was last heard from. */
uint64_t on_client_last_heard(const OnClient* c);
void on_client_free(OnClient* c);

/* The server's side of one client. */
typedef struct OnPeer OnPeer;
OnPeer* on_peer_accept(const uint8_t server_secret[32], const uint8_t* in, size_t n);
/* Tells a newly accepted client its session is open (message type 0). Send
   it right after on_peer_accept; on_peer_receive repeats it when the client
   resends its opening. */
void on_peer_welcome(OnPeer* p, const NetTransport* t);
/* Whether `in` is this client's own opening datagram again. */
int on_peer_same_opening(const OnPeer* p, const uint8_t* in, size_t n);
/* 1 = a new request or raw message is in *req; 0 = nothing new (a resent
   request was answered from the cache, or an acknowledgement); -1 = not a
   valid datagram for this session. */
int on_peer_receive(OnPeer* p, const NetTransport* t, const uint8_t* in, size_t n, OnMsg* req, uint64_t now_ms);
void on_peer_reply(OnPeer* p, const NetTransport* t, const OnMsg* reply);
/* Queues an event (its id becomes the next sequence number) and sends it.
   0 = ok, -1 = 64 events are already waiting for acknowledgement. */
int on_peer_push(OnPeer* p, const NetTransport* t, const OnMsg* ev, uint64_t now_ms);
void on_peer_send_raw(OnPeer* p, const NetTransport* t, const OnMsg* m);
/* Resends unacknowledged events. Call often. */
void on_peer_tick(OnPeer* p, const NetTransport* t, uint64_t now_ms);
uint64_t on_peer_last_heard(const OnPeer* p);
void on_peer_free(OnPeer* p);

#ifdef __cplusplus
}
#endif
#endif
