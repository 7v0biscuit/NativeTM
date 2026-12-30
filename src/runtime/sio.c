/* Controller and memory card port (SIO0, 0x1F801040-0x1F80104F) and the
   BIOS pad functions, from the public hardware documentation. Controllers
   behave like a DualShock: digital until the game switches them to analog.
   Memory cards are 128 KB files, written through as the game saves. */
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"

#define IRQ_SIO 7
#define ACK_DELAY 1000u
/* A controller's acknowledge comes about 1 400 cycles after each byte on a
   console. Time here moves 2 000 cycles at a safe point, and games that poll
   the port pass one (a root counter read starting a timeout) in the few
   instructions before they clear stale interrupts and check that the
   acknowledge line is free. An acknowledge landing on that first safe point
   is taken for a stale one and the poll is dropped (Twisted Metal III), so
   it lands on the second. */
#define PAD_ACK_DELAY 3000u
#define CARD_SIZE 131072
#define CARD_FRAMES 1024

typedef struct {
    RtPad state;
    int analog, config;
    /* Vibration (DualShock): which of the six bytes after a read's first
       drives which motor (0x00 small, 0x01 large, 0xFF none), set by
       command 0x4D, and the motors as the game last left them. */
    uint8_t motor_map[6], new_map[6];
    uint8_t small_motor, large_motor;
} Pad;

static void forget_motors(Pad* p) {
    memset(p->motor_map, 0xFF, sizeof p->motor_map);
    p->small_motor = p->large_motor = 0;
}

typedef struct {
    uint8_t* data; /* NULL: no card */
    char* path;
    uint8_t flag;
    int copied; /* the .bak copy is up to date for this session */
} Card;

static Pad s_pads[2];
static Card s_cards[2];

/* Port registers and the transfer in progress. */
static uint16_t s_ctrl, s_mode, s_baud;
static uint32_t s_stat_irq, s_stat_ack;
static uint8_t s_rx;
static int s_rx_full;
static uint64_t s_ack_due;
static int s_ack_pending;
static int s_step, s_device; /* device: 0 none, 1 pad, 2 card */
static uint8_t s_cmd;
static uint8_t s_reply[8];
static int s_reply_n;
static uint16_t s_sector;
static uint8_t s_buf[128], s_sum, s_prev;

/* BIOS pad buffers (InitPad/StartPad). */
static uint32_t s_bios_buf[2];
static int s_bios_active;
/* OutdatedPadInitAndStart: a word that gets both pads' inverted buttons
   (port 1 in the low half, each in the old library's byte order) every frame. */
static uint32_t s_old_dest;

void rt_set_pad(int port, const RtPad* pad) {
    if (port < 0 || port > 1) return;
    s_pads[port].state = *pad;
    if (!pad->connected) {
        s_pads[port].analog = s_pads[port].config = 0;
        forget_motors(&s_pads[port]);
    }
}

void rt_pad_rumble(int port, uint8_t* small_motor, uint8_t* large_motor) {
    *small_motor = *large_motor = 0;
    if (port < 0 || port > 1 || !s_pads[port].state.connected) return;
    *small_motor = s_pads[port].small_motor;
    *large_motor = s_pads[port].large_motor;
}

static void format_card(uint8_t* d) {
    memset(d, 0, CARD_SIZE);
    for (int f = 0; f < 64; ++f) {
        uint8_t* fr = d + f * 128;
        if (f == 0 || f == 63) {
            fr[0] = 'M';
            fr[1] = 'C';
        } else if (f < 16) {
            fr[0] = 0xA0; /* free directory entry */
            fr[8] = fr[9] = 0xFF;
        } else if (f < 36) {
            memset(fr, 0xFF, 4); /* no broken sectors */
            fr[8] = fr[9] = 0xFF;
        } else {
            continue;
        }
        uint8_t x = 0;
        for (int i = 0; i < 127; ++i) x ^= fr[i];
        fr[127] = x;
    }
}

/* 1: read, 0: there but not a whole card, -1: not there. */
static int read_card(const char* path, uint8_t* data) {
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    const size_t n = fread(data, 1, CARD_SIZE, f);
    fclose(f);
    return n == CARD_SIZE;
}

/* Writes a card file whole or not at all. */
static int write_card(const char* path, const uint8_t* data) {
    char part[4200];
    snprintf(part, sizeof part, "%s.part", path);
    FILE* f = fopen(part, "wb");
    if (!f) return -1;
    const size_t n = fwrite(data, 1, CARD_SIZE, f);
    if (fclose(f) != 0 || n != CARD_SIZE) {
        remove(part);
        return -1;
    }
#ifdef _WIN32
    /* rename() won't replace a file there; this does, in one step, so a
       crash never leaves the card without either version. */
    if (MoveFileExA(part, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0;
#else
    if (rename(part, path) == 0) return 0;
#endif
    remove(part);
    return -1;
}

int rt_memcard_attach(int slot, const char* path) {
    if (slot < 0 || slot > 1) return -1;
    Card* c = &s_cards[slot];
    free(c->data);
    free(c->path);
    c->data = NULL;
    c->path = NULL;
    if (!path) return 0;
    c->data = (uint8_t*)malloc(CARD_SIZE);
    c->path = (char*)malloc(strlen(path) + 1);
    if (!c->data || !c->path) return -1;
    strcpy(c->path, path);
    c->flag = 0x08; /* "not written since power on" */
    c->copied = 0;
    const int found = read_card(path, c->data);
    if (found > 0) return 0;
    if (found == 0) {
        /* Not a whole card: put it aside and use the copy made before it was
           last written. */
        char aside[4200], copy[4200];
        snprintf(aside, sizeof aside, "%s.damaged", path);
        snprintf(copy, sizeof copy, "%s.bak", path);
        remove(aside);
        if (rename(path, aside) != 0) {
            printf("[nativetm] the memory card %s is damaged and cannot be put aside\n", path);
            return -1;
        }
        const int back = read_card(copy, c->data) > 0;
        printf("[nativetm] the memory card %s was damaged: %s (the damaged file is kept as %s)\n", path,
               back ? "using its last copy" : "starting a new one", aside);
        if (back) return write_card(path, c->data);
    }
    format_card(c->data);
    c->copied = 1; /* nothing on it to copy */
    if (write_card(path, c->data) != 0) {
        printf("[nativetm] cannot create the memory card %s\n", path);
        return -1;
    }
    return 0;
}

static void save_frame(Card* c, uint16_t frame) {
    FILE* f = fopen(c->path, "r+b");
    if (!f) {
        rt_log_once("cannot write the memory card (frame %u)", frame);
        return;
    }
    fseek(f, (long)frame * 128, SEEK_SET);
    fwrite(c->data + (size_t)frame * 128, 1, 128, f);
    fclose(f);
}

/* The first write of a session: keep what the card held until now. */
static void keep_copy(Card* c) {
    if (c->copied) return;
    c->copied = 1;
    char copy[4200];
    snprintf(copy, sizeof copy, "%s.bak", c->path);
    if (write_card(copy, c->data) != 0) rt_log_once("cannot copy the memory card before writing it (slot %u)", (unsigned)(c - s_cards));
}

/* The BIOS memory card functions (bios_card.c) work on the same cards. */
uint8_t* sio_card_data(int slot) { return slot >= 0 && slot < 2 ? s_cards[slot].data : NULL; }

uint8_t sio_card_flag(int slot) { return slot >= 0 && slot < 2 ? s_cards[slot].flag : 0; }

void sio_card_store(int slot, uint16_t frame, const uint8_t* src) {
    Card* c = &s_cards[slot];
    if (!c->data || frame >= CARD_FRAMES) return;
    keep_copy(c);
    memcpy(c->data + (size_t)frame * 128, src, 128);
    save_frame(c, frame);
    c->flag = 0x00;
}

void sio_card_format(int slot) {
    Card* c = &s_cards[slot];
    if (!c->data) return;
    keep_copy(c);
    format_card(c->data);
    for (uint16_t f = 0; f < 64; ++f) save_frame(c, f);
    c->flag = 0x00;
}

void sio_reset(void) {
    s_ctrl = s_mode = s_baud = 0;
    s_stat_irq = s_stat_ack = 0;
    s_rx = 0xFF;
    s_rx_full = 0;
    s_ack_pending = 0;
    s_step = s_device = 0;
    s_bios_buf[0] = s_bios_buf[1] = 0;
    s_bios_active = 0;
    s_old_dest = 0;
    for (int i = 0; i < 2; ++i) forget_motors(&s_pads[i]);
}

/* NATIVETM_TRACE_PAD=1 prints every controller and memory card port access. */
static int trace_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("NATIVETM_TRACE_PAD") != NULL;
    return on;
}

static int port(void) { return (s_ctrl >> 13) & 1; }

/* Pad: prepares the bytes that follow the ID for command s_cmd. */
static void pad_command(Pad* p) {
    uint16_t b = (uint16_t)~p->state.buttons;
    memset(s_reply, 0, sizeof(s_reply));
    s_reply[0] = 0x5A;
    if (!p->config && (s_cmd == 0x42 || s_cmd == 0x43)) {
        s_reply[1] = (uint8_t)b;
        s_reply[2] = (uint8_t)(b >> 8);
        s_reply_n = 3;
        if (p->analog) {
            s_reply[3] = p->state.rx;
            s_reply[4] = p->state.ry;
            s_reply[5] = p->state.lx;
            s_reply[6] = p->state.ly;
            s_reply_n = 7;
        }
        return;
    }
    s_reply_n = 7;
    if (!p->config) { /* configuration commands outside config mode */
        s_reply_n = 0;
        return;
    }
    switch (s_cmd) {
        case 0x42: /* read in config mode: always the full analog report */
            s_reply[1] = (uint8_t)b;
            s_reply[2] = (uint8_t)(b >> 8);
            s_reply[3] = p->state.rx;
            s_reply[4] = p->state.ry;
            s_reply[5] = p->state.lx;
            s_reply[6] = p->state.ly;
            break;
        case 0x45: {
            static const uint8_t st[6] = {0x01, 0x02, 0x00, 0x02, 0x01, 0x00};
            memcpy(s_reply + 1, st, 6);
            s_reply[3] = (uint8_t)p->analog;
            break;
        }
        case 0x46: {
            static const uint8_t t[6] = {0x00, 0x00, 0x01, 0x02, 0x00, 0x0A};
            memcpy(s_reply + 1, t, 6);
            break;
        }
        case 0x47: {
            static const uint8_t t[6] = {0x00, 0x00, 0x02, 0x00, 0x01, 0x00};
            memcpy(s_reply + 1, t, 6);
            break;
        }
        case 0x4C: s_reply[4] = 0x04; break;
        case 0x4D: memcpy(s_reply + 1, p->motor_map, 6); break; /* the mapping before */
        default: break; /* 0x43, 0x44 and the rest: zeros */
    }
}

/* One byte exchanged with the selected device; returns the reply and sets
   *ack when the device acknowledges it. */
static uint8_t exchange(uint8_t b, int* ack) {
    int step = s_step++;
    *ack = 0;
    if (step == 0) {
        s_device = 0;
        if (b == 0x01 && s_pads[port()].state.connected) s_device = 1;
        if (b == 0x81 && s_cards[port()].data) s_device = 2;
        *ack = s_device != 0;
        return 0xFF;
    }
    if (s_device == 1) {
        Pad* p = &s_pads[port()];
        if (step == 1) {
            s_cmd = b;
            uint8_t id = p->config ? 0xF3 : (p->analog ? 0x73 : 0x41);
            pad_command(p);
            *ack = s_reply_n > 0;
            return id;
        }
        int k = step - 2;
        if (k == 1 && s_cmd == 0x43) p->config = b == 0x01; /* takes effect from the next command */
        if (k == 1 && s_cmd == 0x44 && p->config) p->analog = b == 0x01;
        if (k >= 1 && k <= 6 && s_cmd == 0x4D && p->config) {
            p->new_map[k - 1] = b;
            if (k == 6) {
                static int told;
                memcpy(p->motor_map, p->new_map, 6);
                for (int i = 0; i < 6 && !told; ++i)
                    if (p->motor_map[i] <= 0x01) {
                        printf("[nativetm] the game uses vibration\n");
                        told = 1;
                    }
            }
        }
        if (k >= 1 && k <= 6 && s_cmd == 0x42 && k < s_reply_n) {
            const uint8_t m = p->motor_map[k - 1];
            if (m == 0x00) p->small_motor = (b & 1) ? 255 : 0;
            else if (m == 0x01) p->large_motor = b;
            static int ran;
            if (!ran && (p->small_motor || p->large_motor)) {
                printf("[nativetm] vibration: the game ran a motor\n");
                ran = 1;
            }
        }
        if (k >= s_reply_n) return 0xFF;
        *ack = k < s_reply_n - 1;
        return s_reply[k];
    }
    if (s_device == 2) {
        Card* c = &s_cards[port()];
        if (step == 1) {
            s_cmd = b;
            *ack = b == 'R' || b == 'W' || b == 'S';
            return c->flag;
        }
        if (s_cmd == 'S') {
            static const uint8_t id[8] = {0x5A, 0x5D, 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80};
            int k = step - 2;
            if (k > 7) return 0xFF;
            *ack = k < 7;
            return id[k];
        }
        *ack = 1;
        switch (step) {
            case 2: return 0x5A;
            case 3: return 0x5D;
            case 4:
                s_sector = (uint16_t)(b << 8);
                s_prev = b;
                return 0x00;
            case 5:
                s_sector |= b;
                if (s_cmd == 'W') {
                    s_sum = (uint8_t)((s_sector >> 8) ^ (s_sector & 0xFF));
                    uint8_t r = s_prev;
                    s_prev = b;
                    return r;
                }
                return (uint8_t)(s_sector >> 8);
            default: break;
        }
        int frame_ok = s_sector < CARD_FRAMES;
        if (s_cmd == 'R') {
            const uint8_t* fr = c->data + (size_t)(frame_ok ? s_sector : 0) * 128;
            if (step == 6) return 0x5C;
            if (step == 7) return 0x5D;
            if (step == 8) return (uint8_t)(s_sector >> 8);
            if (step == 9) {
                s_sum = (uint8_t)((s_sector >> 8) ^ (s_sector & 0xFF));
                return (uint8_t)s_sector;
            }
            if (step < 10 + 128) {
                uint8_t d = fr[step - 10];
                s_sum ^= d;
                return d;
            }
            if (step == 138) return s_sum;
            *ack = 0;
            return frame_ok ? 0x47 : 0xFF;
        }
        /* 'W': data 6..133, checksum 134, then 0x5C 0x5D and the result. */
        if (step < 134) {
            s_buf[step - 6] = b;
            s_sum ^= b;
            uint8_t r = s_prev;
            s_prev = b;
            return r;
        }
        if (step == 134) {
            uint8_t r = s_prev;
            s_prev = (uint8_t)(b == s_sum);
            return r;
        }
        if (step == 135) return 0x5C;
        if (step == 136) return 0x5D;
        *ack = 0;
        if (!frame_ok) return 0xFF;
        if (!s_prev) return 0x4E; /* bad checksum */
        keep_copy(c);
        memcpy(c->data + (size_t)s_sector * 128, s_buf, 128);
        save_frame(c, s_sector);
        c->flag = 0x00;
        return 0x47;
    }
    return 0xFF;
}

void sio_update(void) {
    if (s_ack_pending && rt_cycles() >= s_ack_due) {
        s_ack_pending = 0;
        s_stat_ack = 1;
        if (s_ctrl & 0x1000) {
            s_stat_irq = 1;
            irq_raise(IRQ_SIO);
            if (trace_on())
                printf("[pad] c%llu irq raised, I_STAT %X I_MASK %X\n", (unsigned long long)rt_cycles(),
                       (unsigned)irq_read(0x1F801070u), (unsigned)irq_read(0x1F801074u));
        }
    }
}

static uint32_t stat(void) {
    return 0x05u | (s_rx_full ? 0x02u : 0) | (s_stat_ack ? 0x80u : 0) | (s_stat_irq ? 0x200u : 0);
}

static uint32_t sio_read_inner(uint32_t phys, int width);

uint32_t sio_read(uint32_t phys, int width) {
    uint32_t v = sio_read_inner(phys, width);
    static uint32_t last_reg = 0xFF, last_v;
    /* Repeated identical reads (status polling) are shown once. */
    if (trace_on() && !((phys & 0xF) == last_reg && v == last_v))
        printf("[pad] c%llu read %X = %X\n", (unsigned long long)rt_cycles(), (unsigned)(phys & 0xF), (unsigned)v);
    last_reg = phys & 0xF;
    last_v = v;
    return v;
}

static uint32_t sio_read_inner(uint32_t phys, int width) {
    switch (phys & 0xF) {
        case 0x0: {
            uint8_t v = s_rx;
            s_rx_full = 0;
            if (width == 1) return v;
            return v | 0xFFFFFF00u;
        }
        case 0x4: return stat();
        case 0x8: return s_mode | ((uint32_t)s_ctrl << 16);
        case 0xA: return s_ctrl;
        case 0xE: return s_baud;
        default: return 0;
    }
}

void sio_write(uint32_t phys, uint32_t v, int width) {
    switch (phys & 0xF) {
        case 0x0: {
            int ack = 0;
            s_stat_ack = 0;
            int sel = (s_ctrl & 0x0002) != 0, step = s_step;
            s_rx = sel ? exchange((uint8_t)v, &ack) : 0xFF;
            s_rx_full = 1;
            if (trace_on())
                printf("[pad] c%llu port %d sel %d step %d tx %02X rx %02X ack %d\n", (unsigned long long)rt_cycles(), port(),
                       sel, step, (unsigned)(v & 0xFF), s_rx, ack);
            if (ack) {
                s_ack_pending = 1;
                s_ack_due = rt_cycles() + (s_device == 1 ? PAD_ACK_DELAY : ACK_DELAY);
            }
            break;
        }
        case 0x8:
            s_mode = (uint16_t)v;
            if (width == 4) goto ctrl_hi;
            break;
        case 0xA:
            v &= 0xFFFF;
            goto ctrl;
        ctrl_hi:
            v >>= 16;
        ctrl:
            if (v & 0x40) { /* reset */
                s_stat_irq = s_stat_ack = 0;
                s_ack_pending = 0;
                s_rx_full = 0;
            }
            if (v & 0x10) s_stat_irq = 0; /* acknowledge */
            if (trace_on())
                printf("[pad] c%llu ctrl %04X\n", (unsigned long long)rt_cycles(), (unsigned)v);
            if (!(v & 0x0002) || ((v ^ s_ctrl) & 0x2000)) s_step = 0; /* deselected */
            s_ctrl = (uint16_t)(v & ~0x50u);
            break;
        case 0xE: s_baud = (uint16_t)v; break;
        default: break;
    }
}

/* ---- BIOS pad functions ---------------------------------------------- */

static uint32_t old_buttons(void) {
    uint32_t v = 0;
    for (int i = 0; i < 2; ++i) {
        uint16_t b = s_pads[i].state.connected ? (uint16_t)~s_pads[i].state.buttons : 0xFFFF;
        /* The packet's first button byte goes in the high half. */
        b = (uint16_t)((b << 8) | (b >> 8));
        v |= (uint32_t)b << (16 * i);
    }
    return v;
}

void sio_vblank(void) {
    if (s_old_dest) mem_write32(s_old_dest, old_buttons());
    if (!s_bios_active) return;
    for (int i = 0; i < 2; ++i) {
        uint32_t a = s_bios_buf[i];
        if (!a) continue;
        const Pad* p = &s_pads[i];
        if (!p->state.connected) {
            mem_write8(a, 0xFF);
            continue;
        }
        uint16_t b = (uint16_t)~p->state.buttons;
        mem_write8(a, 0x00);
        mem_write8(a + 1, p->analog ? 0x73 : 0x41);
        mem_write8(a + 2, (uint8_t)b);
        mem_write8(a + 3, (uint8_t)(b >> 8));
        if (p->analog) {
            mem_write8(a + 4, p->state.rx);
            mem_write8(a + 5, p->state.ry);
            mem_write8(a + 6, p->state.lx);
            mem_write8(a + 7, p->state.ly);
        }
    }
}

int sio_bios_b0(CPUContext* ctx, uint32_t fn) {
    switch (fn) {
        case 0x12: /* InitPad(buf1, size1, buf2, size2) */
            s_bios_buf[0] = ctx->r[4];
            s_bios_buf[1] = ctx->r[6];
            ctx->r[2] = 1;
            return 1;
        case 0x15: /* OutdatedPadInitAndStart(type, dest, -, -) */
            s_old_dest = ctx->r[5];
            ctx->r[2] = 1;
            return 1;
        case 0x16: /* OutdatedPadGetButtons */
            ctx->r[2] = s_old_dest ? mem_read32(s_old_dest) : old_buttons();
            return 1;
        case 0x5B: /* ChangeClearPad: the kernel's pad interrupt handling */
            ctx->r[2] = 0;
            return 1;
        case 0x13: /* StartPad */
            s_bios_active = 1;
            ctx->r[2] = 1;
            return 1;
        case 0x14: /* StopPad */
            s_bios_active = 0;
            ctx->r[2] = 1;
            return 1;
        default: return 0;
    }
}
