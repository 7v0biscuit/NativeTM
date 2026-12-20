/* Non-blocking UDP sockets for online play (IPv4).

   A socket with no peer adopts the address of the first packet it
   receives; after that, packets from any other address are dropped. */
#ifndef NATIVETM_UDP_H
#define NATIVETM_UDP_H

#include <stddef.h>
#include <stdint.h>

#include "lockstep.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct UdpSocket UdpSocket;

/* port 0 picks any free port. Returns NULL with a message in err. */
UdpSocket* udp_open(uint16_t port, char* err, size_t cap);
uint16_t udp_local_port(const UdpSocket* s);
/* Looks up host and sends to it from now on. 0 = ok. */
int udp_set_peer(UdpSocket* s, const char* host, uint16_t port, char* err, size_t cap);
/* Returns bytes sent, or -1. Fails before a peer is known. */
int udp_send(UdpSocket* s, const uint8_t* data, size_t size);
/* Returns the packet size, 0 when none is waiting, or -1 on an error. */
int udp_recv(UdpSocket* s, uint8_t* buf, size_t cap);
NetTransport udp_transport(UdpSocket* s);

/* For a server talking to many players on one socket. */
typedef struct UdpAddr {
    uint32_t ip;   /* network byte order */
    uint16_t port; /* host byte order */
} UdpAddr;
/* Like udp_recv but from anyone, saying who sent it. */
int udp_recv_from(UdpSocket* s, uint8_t* buf, size_t cap, UdpAddr* from);
int udp_send_to(UdpSocket* s, const UdpAddr* to, const uint8_t* data, size_t size);
void udp_close(UdpSocket* s);

/* Milliseconds on a clock that never goes backwards. */
uint64_t net_now_ms(void);
void net_sleep_ms(unsigned ms);
/* This process's id, for naming temporary files. */
long net_process_id(void);

#ifdef __cplusplus
}
#endif
#endif
