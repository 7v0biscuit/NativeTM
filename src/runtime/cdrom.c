/* CD-ROM controller (0x1F801800-0x1F801803), from the public hardware
   documentation: the index register, parameter and response queues, the
   sector buffer, interrupt flags and enable, and the commands the games' CD
   library sends. Responses are delivered as CD-ROM interrupts after delays
   measured in CPU cycles; the controller holds one interrupt at a time and
   later responses and sectors wait for the game to acknowledge it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "disc_c.h"
#include "psx_io.h"
#include "psx_runtime.h"
#include "spu_internal.h"

#define CYCLES_PER_SECOND 33868800u
#define DELAY_ACK 25000u     /* first response */
#define DELAY_SECOND 30000u  /* second response */
#define DELAY_SEEK 100000u
#define ACK_GAP 10000u     /* an overdue sector waits this long after an acknowledgement */
#define MAX_PENDING 8

void (*rt_xa_sector_hook)(const uint8_t sector[2352]);
void (*rt_cdda_sector_hook)(const uint8_t sector[2352]);

typedef struct {
    uint64_t due;
    uint8_t intr;
    uint8_t bytes[12];
    int n;
} Pending;

static PsxDisc* s_disc;
static int s_index;
static uint8_t s_param[16];
static int s_param_n;
static uint8_t s_resp[16];
static int s_resp_n, s_resp_pos;
static uint8_t s_data[2352];
static int s_data_n, s_data_pos;
static uint8_t s_sector[2352]; /* the last data sector read */
static int s_sector_valid;
static int s_sector_new; /* a sector arrived since the data queue was last loaded */
static uint8_t s_ienable, s_iflag;
static uint8_t s_mode;
static uint8_t s_filter_file, s_filter_chan;
/* Audio volume matrix being set (LL, LR, RL, RR) until the game applies it. */
static uint8_t s_vol_pending[4] = {0x80, 0, 0, 0x80};
static int s_muted, s_xa_muted;
static uint32_t s_setloc;
static int s_setloc_pending;
static uint32_t s_pos;
static int s_motor, s_reading, s_playing, s_busy;
static uint32_t s_play_count;
static uint32_t s_play_from; /* where playback started: its track decides where it ends */
static uint8_t s_ahead[2352];
static uint32_t s_ahead_pos;
static int s_ahead_valid;
static uint64_t s_next_sector;
static uint64_t s_acked_at; /* when the game last acknowledged an interrupt */
static uint8_t s_header[8];
static int s_header_valid;
static Pending s_q[MAX_PENDING];
static int s_qn;

static uint8_t bcd(uint32_t v) { return (uint8_t)((v / 10) << 4 | (v % 10)); }
static uint32_t unbcd(uint8_t v) { return (uint32_t)(v >> 4) * 10 + (v & 15); }

static uint8_t stat(void) {
    if (!s_disc) return 0x10; /* shell open: no disc */
    uint8_t s = 0;
    if (s_motor) s |= 0x02;
    if (s_reading) s |= 0x20;
    if (s_playing) s |= 0x80;
    return s;
}

static uint32_t sector_period(void) {
    return CYCLES_PER_SECOND / ((s_mode & 0x80) ? 150u : 75u);
}

static void queue(uint32_t delay, uint8_t intr, const uint8_t* bytes, int n) {
    if (s_qn == MAX_PENDING) {
        rt_log_once("CD-ROM response queue full (%u)", (uint32_t)MAX_PENDING);
        return;
    }
    uint64_t base = rt_cycles();
    if (s_qn && s_q[s_qn - 1].due > base) base = s_q[s_qn - 1].due;
    Pending* p = &s_q[s_qn++];
    p->due = base + delay;
    p->intr = intr;
    p->n = n > 12 ? 12 : n;
    memcpy(p->bytes, bytes, (size_t)p->n);
}

static void queue_stat(uint32_t delay, uint8_t intr) {
    uint8_t s = stat();
    queue(delay, intr, &s, 1);
}

static void queue_error(uint8_t code) {
    uint8_t b[2] = {(uint8_t)(stat() | 1), code};
    queue(DELAY_ACK, 5, b, 2);
}

static int trace_cd(void) {
    static int on = -1;
    if (on < 0) on = getenv("NATIVETM_TRACE_CD") != NULL;
    return on;
}

static void raise(uint8_t intr, const uint8_t* bytes, int n) {
    if (trace_cd())
        fprintf(stderr, "[cd] int %u stat %02X (sector %u, cycle %llu)\n", intr, bytes[0], (unsigned)s_pos,
                (unsigned long long)rt_cycles());
    memcpy(s_resp, bytes, (size_t)n);
    s_resp_n = n;
    s_resp_pos = 0;
    s_iflag = intr;
    if (s_iflag & s_ienable & 0x1F) irq_raise(IRQ_CDROM);
}

void cdrom_insert(PsxDisc* disc) {
    s_disc = disc;
    s_ahead_valid = 0;
    cdrom_reset();
}

void cdrom_reset(void) {
    s_index = 0;
    s_param_n = s_resp_n = s_resp_pos = s_data_n = s_data_pos = 0;
    s_sector_valid = s_header_valid = s_sector_new = 0;
    s_iflag = 0;
    s_ienable = 0x1F; /* the BIOS boot leaves every CD interrupt enabled */
    s_mode = 0;
    s_filter_file = s_filter_chan = 0;
    s_vol_pending[0] = s_vol_pending[3] = 0x80;
    s_vol_pending[1] = s_vol_pending[2] = 0;
    s_muted = s_xa_muted = 0;
    s_setloc = 0;
    s_setloc_pending = 0;
    s_pos = 0;
    s_acked_at = 0;
    s_motor = s_disc != NULL;
    s_reading = s_playing = s_busy = 0;
    s_qn = 0;
}

/* The track holding s_pos (1-based), or 0 before the first. */
/* The track a sector is in: a track's gap (the silence before its music)
   belongs to it, as the drive's subchannel says. */
static int track_of(uint32_t lba) {
    int n = s_disc ? psx_disc_track_count(s_disc) : 0, t = 0;
    for (int i = 1; i <= n; ++i)
        if (psx_disc_track_gap(s_disc, i) <= lba) t = i;
    return t;
}

/* Where a sector is within its track: index 0 in the gap, with the time
   counting down to the music; index 1 from the music on, counting up. */
static void track_place(uint32_t lba, int* track, int* index, uint32_t* rel) {
    const int t = track_of(lba);
    const uint32_t start = t ? psx_disc_track_start(s_disc, t) : 0;
    *track = t;
    *index = t && lba < start ? 0 : 1;
    *rel = *index ? lba - start : start - lba;
}

/* Stops reading or playing, and with it the sound still on its way. */
static void halt(void) {
    s_reading = s_playing = 0;
    spu_cd_flush();
}

static void start_motion(int reading) {
    halt();
    if (s_setloc_pending) {
        s_pos = s_setloc;
        s_setloc_pending = 0;
    }
    s_reading = reading;
    s_playing = !reading;
    s_motor = 1;
    s_play_count = 0;
    s_play_from = s_pos;
    s_next_sector = rt_cycles() + DELAY_ACK + DELAY_SEEK + sector_period();
}

/* NATIVETM_TRACE_CD=1 prints every drive command, for bringing up a game. */
static void trace_command(uint8_t cmd, const uint8_t* p, int np) {
    if (!trace_cd()) return;
    fprintf(stderr, "[cd] cmd %02X", cmd);
    for (int i = 0; i < np; ++i) fprintf(stderr, " %02X", p[i]);
    fprintf(stderr, " (mode %02X, sector %u, cycle %llu)\n", s_mode, (unsigned)s_pos, (unsigned long long)rt_cycles());
}

static void command(uint8_t cmd) {
    const uint8_t* p = s_param;
    int np = s_param_n;
    trace_command(cmd, p, np);
    s_param_n = 0;
    s_resp_n = s_resp_pos = 0;
    s_busy = 1;
    /* Stopping a read while a sector's INT1 is still unacknowledged: with the
       console's timing that sector would not have arrived yet, and holding
       the command's answer behind it would leave the game waiting forever. */
    if ((cmd == 0x08 || cmd == 0x09 || cmd == 0x0A) && s_iflag == 1) s_iflag = 0;
    if (!s_disc && cmd != 0x01 && cmd != 0x0A && cmd != 0x19 && cmd != 0x1A && cmd != 0x0E && cmd != 0x0B &&
        cmd != 0x0C && cmd != 0x0D && cmd != 0x0F && cmd != 0x02) {
        queue_error(0x80); /* no disc */
        return;
    }
    switch (cmd) {
        case 0x01: queue_stat(DELAY_ACK, 3); break; /* Getstat */
        case 0x02:                                  /* Setloc */
            if (np < 3) { queue_error(0x20); break; }
            s_setloc = (unbcd(p[0]) * 60 + unbcd(p[1])) * 75 + unbcd(p[2]);
            s_setloc = s_setloc >= 150 ? s_setloc - 150 : 0;
            s_setloc_pending = 1;
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x03: /* Play */
            if (np >= 1 && p[0]) {
                int t = (int)unbcd(p[0]);
                if (t >= 1 && t <= psx_disc_track_count(s_disc)) {
                    s_setloc = psx_disc_track_start(s_disc, t);
                    s_setloc_pending = 1;
                }
            }
            start_motion(0);
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x04: /* Forward */
        case 0x05: /* Backward */
            s_pos = cmd == 0x04 ? s_pos + 75 : (s_pos >= 75 ? s_pos - 75 : 0);
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x06: /* ReadN */
        case 0x1B: /* ReadS */
            start_motion(1);
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x07: /* MotorOn */
            queue_stat(DELAY_ACK, 3);
            s_motor = 1;
            queue_stat(DELAY_SECOND, 2);
            break;
        case 0x08: /* Stop */
            halt();
            queue_stat(DELAY_ACK, 3);
            s_motor = 0;
            queue_stat(DELAY_SECOND, 2);
            break;
        case 0x09: /* Pause */
            queue_stat(DELAY_ACK, 3);
            halt();
            queue_stat(DELAY_SECOND, 2);
            break;
        case 0x0A: /* Init */
            s_mode = 0x20;
            halt();
            queue_stat(DELAY_ACK, 3);
            s_motor = s_disc != NULL;
            queue_stat(DELAY_SECOND, 2);
            break;
        case 0x0B: /* Mute */
        case 0x0C: /* Demute */
            s_muted = cmd == 0x0B;
            spu_cd_set_mute(s_muted, s_xa_muted);
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x0D: /* Setfilter */
            if (np >= 2) {
                s_filter_file = p[0];
                s_filter_chan = p[1];
            }
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x0E: /* Setmode */
            if (np >= 1) s_mode = p[0];
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x0F: { /* Getparam */
            uint8_t b[5] = {stat(), s_mode, 0, s_filter_file, s_filter_chan};
            queue(DELAY_ACK, 3, b, 5);
            break;
        }
        case 0x10: /* GetlocL */
            if (!s_header_valid) { queue_error(0x80); break; }
            queue(DELAY_ACK, 3, s_header, 8);
            break;
        case 0x11: { /* GetlocP */
            int t, index;
            uint32_t rel;
            track_place(s_pos, &t, &index, &rel);
            uint32_t abs = s_pos + 150;
            uint8_t b[8] = {bcd((uint32_t)t), bcd((uint32_t)index), bcd(rel / 75 / 60), bcd(rel / 75 % 60), bcd(rel % 75),
                            bcd(abs / 75 / 60), bcd(abs / 75 % 60), bcd(abs % 75)};
            queue(DELAY_ACK, 3, b, 8);
            break;
        }
        case 0x12: /* SetSession */
            queue_stat(DELAY_ACK, 3);
            queue_stat(DELAY_SECOND, 2);
            break;
        case 0x13: { /* GetTN */
            uint8_t b[3] = {stat(), 0x01, bcd((uint32_t)psx_disc_track_count(s_disc))};
            queue(DELAY_ACK, 3, b, 3);
            break;
        }
        case 0x14: { /* GetTD */
            int t = np >= 1 ? (int)unbcd(p[0]) : 0;
            if (t > psx_disc_track_count(s_disc)) { queue_error(0x10); break; }
            uint32_t lba = t == 0 ? psx_disc_sector_count(s_disc) : psx_disc_track_start(s_disc, t);
            uint32_t abs = lba + 150;
            uint8_t b[3] = {stat(), bcd(abs / 75 / 60), bcd(abs / 75 % 60)};
            queue(DELAY_ACK, 3, b, 3);
            break;
        }
        case 0x15: /* SeekL */
        case 0x16: /* SeekP */
            s_reading = s_playing = 0;
            if (s_setloc_pending) {
                s_pos = s_setloc;
                s_setloc_pending = 0;
            }
            s_motor = 1;
            queue_stat(DELAY_ACK, 3);
            /* SeekL leaves the sector header readable with GetlocL. */
            if (cmd == 0x15) {
                uint8_t raw[2352];
                if (psx_disc_read_raw(s_disc, s_pos, raw)) {
                    memcpy(s_header, raw + 12, 8);
                    s_header_valid = 1;
                }
            }
            queue_stat(DELAY_SEEK, 2);
            break;
        case 0x19: /* Test */
            if (np >= 1 && p[0] == 0x20) {
                static const uint8_t version[4] = {0x94, 0x09, 0x19, 0xC0};
                queue(DELAY_ACK, 3, version, 4);
            } else {
                queue_error(0x10);
            }
            break;
        case 0x1A: /* GetID */
            queue_stat(DELAY_ACK, 3);
            if (!s_disc) {
                uint8_t b[8] = {0x08, 0x40, 0, 0, 0, 0, 0, 0};
                queue(DELAY_SECOND, 5, b, 8);
            } else {
                uint8_t raw[2352];
                char region = 'A';
                if (psx_disc_read_raw(s_disc, 4, raw)) {
                    const char* text = (const char*)raw + 24;
                    for (int i = 0; i + 4 <= 2048 - 24; ++i) {
                        if (!memcmp(text + i, "Euro", 4)) { region = 'E'; break; }
                        if (!memcmp(text + i, "Inc.", 4)) { region = 'I'; break; }
                    }
                }
                uint8_t b[8] = {stat(), 0x00, 0x20, 0x00, 'S', 'C', 'E', (uint8_t)region};
                queue(DELAY_SECOND, 2, b, 8);
            }
            break;
        case 0x1C: /* Reset */
            halt();
            queue_stat(DELAY_ACK, 3);
            break;
        case 0x1E: /* ReadTOC */
            queue_stat(DELAY_ACK, 3);
            queue_stat(DELAY_SEEK, 2);
            break;
        default:
            rt_log_once("CD-ROM command %02X not supported", (uint32_t)cmd);
            queue_error(0x40);
            break;
    }
}

/* The sector at s_pos, read from the disc once however often it is looked at. */
static const uint8_t* sector_ahead(void) {
    if (!s_ahead_valid || s_ahead_pos != s_pos) {
        s_ahead_valid = psx_disc_read_raw(s_disc, s_pos, s_ahead);
        s_ahead_pos = s_pos;
    }
    return s_ahead_valid ? s_ahead : NULL;
}

/* Streamed XA audio goes to the sound chip; the game never hears of it. */
static int is_streamed_audio(const uint8_t* raw) {
    return (s_mode & 0x40) && raw[15] == 2 && (raw[18] & 0x24) == 0x24;
}

/* One sector of a read: XA audio goes to the sound hook, data raises INT1. */
static void read_sector(void) {
    const uint8_t* raw = sector_ahead();
    if (!raw) {
        s_reading = 0;
        queue_error(0x04);
        return;
    }
    s_pos++;
    if (is_streamed_audio(raw)) {
        int pass = !(s_mode & 0x08) || (raw[16] == s_filter_file && raw[17] == s_filter_chan);
        if (pass && rt_xa_sector_hook) rt_xa_sector_hook(raw);
        if (pass) spu_cd_xa(raw);
        return; /* streamed audio never reaches the data buffer */
    }
    memcpy(s_sector, raw, sizeof(s_sector));
    s_sector_valid = 1;
    s_sector_new = 1;
    memcpy(s_header, raw + 12, 8);
    s_header_valid = 1;
    uint8_t s = stat();
    raise(1, &s, 1);
}

/* Whether playback has reached the end of its track (in auto-pause mode) or
   of the disc. */
static int at_play_end(void) {
    const int track = track_of(s_play_from), tracks = psx_disc_track_count(s_disc);
    const uint32_t disc_end = psx_disc_sector_count(s_disc);
    if (s_pos >= disc_end) return 1;
    return (s_mode & 0x02) && track < tracks && s_pos >= psx_disc_track_start(s_disc, track + 1);
}

/* One sector of CD audio playback: position, reports and auto-pause. While an
   interrupt waits, playback goes on and its reports are skipped. */
static void play_sector(int may_interrupt) {
    if (at_play_end()) {
        s_playing = 0;
        uint8_t s = stat();
        raise(4, &s, 1);
        return;
    }
    const uint8_t* raw = sector_ahead();
    if (raw) {
        if (rt_cdda_sector_hook) rt_cdda_sector_hook(raw);
        spu_cd_cdda(raw);
    }
    s_pos++;
    /* Reports come at every tenth frame of disc time: frames 00, 20, 40 and
       60 give the time on the disc, frames 10, 30, 50 and 70 the time in the
       track with 0x80 on its seconds. */
    const uint32_t abs = s_pos + 150, frame = abs % 75;
    if ((s_mode & 0x04) && frame % 10 == 0 && may_interrupt) {
        int t, index;
        uint32_t rel;
        track_place(s_pos, &t, &index, &rel);
        const uint32_t at = frame % 20 == 0 ? abs : rel;
        uint8_t b[8] = {stat(), bcd((uint32_t)t), bcd((uint32_t)index), bcd(at / 75 / 60),
                        (uint8_t)(bcd(at / 75 % 60) | (frame % 20 ? 0x80 : 0)), bcd(at % 75), 0, 0};
        raise(1, b, 8);
    }
}

/* Whether the next sector is sound alone, with nothing to tell the game. */
static int next_is_sound(void) {
    if (s_playing) return !at_play_end();
    const uint8_t* raw = sector_ahead();
    return raw && is_streamed_audio(raw);
}

void cdrom_update(void) {
    uint64_t now = rt_cycles();
    const int moving = (s_reading || s_playing) && s_disc;
    /* Sound comes off the disc at the disc's pace whatever the game is doing;
       anything else waits until the game has dealt with the last interrupt. */
    while (moving && (s_reading || s_playing) && now >= s_next_sector && next_is_sound()) {
        const int may_interrupt = !(s_iflag & 0x1F) && !s_qn && now >= s_acked_at + ACK_GAP;
        s_next_sector += sector_period();
        if (s_reading) read_sector();
        else play_sector(may_interrupt);
    }
    if (s_iflag & 0x1F) return; /* waiting for the game to acknowledge */
    if (s_qn && s_q[0].due <= now) {
        Pending p = s_q[0];
        memmove(s_q, s_q + 1, sizeof(Pending) * (size_t)(s_qn - 1));
        s_qn--;
        if (p.intr == 3 || p.intr == 5) s_busy = 0;
        raise(p.intr, p.bytes, p.n);
        return;
    }
    /* A command's answer goes before further sectors, and a sector held up by
       a slow acknowledgement still comes a moment after it, not in the same
       instant: the game's wait loop that acknowledged gets to finish first. */
    if (s_qn || now < s_acked_at + ACK_GAP) return;
    if (moving && now >= s_next_sector) {
        s_next_sector += sector_period();
        /* A drive that was kept waiting carries on at its own pace: the next
           sector comes a full sector time later, never in a burst. */
        if (s_next_sector < now) s_next_sector = now + sector_period();
        if (s_reading) read_sector();
        else play_sector(1);
    }
}

uint8_t cdrom_read(int reg) {
    switch (reg) {
        case 0: {
            uint8_t s = (uint8_t)s_index;
            if (s_param_n == 0) s |= 0x08;
            if (s_param_n < 16) s |= 0x10;
            if (s_resp_pos < s_resp_n) s |= 0x20;
            if (s_data_pos < s_data_n) s |= 0x40;
            if (s_busy) s |= 0x80;
            return s;
        }
        case 1:
            return s_resp_pos < s_resp_n ? s_resp[s_resp_pos++] : 0;
        case 2:
            return s_data_pos < s_data_n ? s_data[s_data_pos++] : 0;
        default:
            if (s_index & 1) return (uint8_t)(0xE0 | s_iflag);
            return (uint8_t)(0xE0 | s_ienable);
    }
}

void cdrom_write(int reg, uint8_t v) {
    if (reg == 0) {
        s_index = v & 3;
        return;
    }
    switch (reg * 4 + s_index) {
        case 1 * 4 + 0: command(v); break;
        case 2 * 4 + 0:
            if (s_param_n < 16) s_param[s_param_n++] = v;
            break;
        case 3 * 4 + 0: /* request: load the sector buffer into the data queue */
            if (v & 0x80) {
                /* A new sector replaces whatever the game left unread of the last one. */
                if (s_sector_valid && (s_sector_new || s_data_pos >= s_data_n)) {
                    s_sector_new = 0;
                    int whole = (s_mode & 0x20) != 0;
                    s_data_n = whole ? 0x924 : 0x800;
                    memcpy(s_data, s_sector + (whole ? 12 : 24), (size_t)s_data_n);
                    s_data_pos = 0;
                }
            } else {
                s_data_n = s_data_pos = 0;
            }
            break;
        case 2 * 4 + 1: s_ienable = v & 0x1F; break;
        case 3 * 4 + 1:
            if (trace_cd()) fprintf(stderr, "[cd] ack %02X (flag %u, cycle %llu)\n", v, s_iflag, (unsigned long long)rt_cycles());
            if (s_iflag & v & 0x1F) s_acked_at = rt_cycles();
            s_iflag &= (uint8_t)~(v & 0x1F);
            if (v & 0x40) s_param_n = 0;
            break;
        case 2 * 4 + 2: s_vol_pending[0] = v; break; /* left to left */
        case 3 * 4 + 2: s_vol_pending[1] = v; break; /* left to right */
        case 1 * 4 + 3: s_vol_pending[3] = v; break; /* right to right */
        case 2 * 4 + 3: s_vol_pending[2] = v; break; /* right to left */
        case 3 * 4 + 3:                              /* apply, XA mute */
            s_xa_muted = v & 1;
            if (v & 0x20) spu_cd_set_volume(s_vol_pending[0], s_vol_pending[1], s_vol_pending[2], s_vol_pending[3]);
            spu_cd_set_mute(s_muted, s_xa_muted);
            break;
        default: break; /* sound map (bank 1, register 3): unused here */
    }
}

uint32_t cdrom_data_word(void) {
    uint32_t w = 0;
    for (int i = 0; i < 4; ++i) w |= (uint32_t)cdrom_read(2) << (8 * i);
    return w;
}
