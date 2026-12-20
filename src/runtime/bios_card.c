/* The BIOS memory card functions, done at a high level on the same 128 KB
   cards the controller port reads and writes (sio.c).

   Two layers, as in the console's kernel:
   - Sector calls: InitCARD, StartCARD, _card_info, _card_load, _card_read,
     _card_write, _new_card. They return at once and report the result a
     little later through card events: HwCARD (F4000001h) for sector reads
     and writes, SwCARD (F0000011h) for _card_info and _card_load, each with
     spec 0004h done, 8000h error, 0100h no card (timeout) or 2000h new card.
   - Files on the "bu" device ("bu00:" slot 1, "bu10:" slot 2): open, read,
     write, lseek, close, firstfile, nextfile, rename, erase and format.

   Card layout: frame 0 is the header, frames 1-15 the directory (one entry
   per 8 KB block), blocks 1-15 the data. A directory entry holds the state
   (51h first block of a file, 52h middle, 53h last, A0h free, A1h-A3h
   deleted), the file size, the next block (0-14, FFFFh for none), the file
   name at 0Ah and an XOR checksum in its last byte. */
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"

#define V0 2
#define A0 4
#define A1 5
#define A2 6

#define EV_HWCARD 0xF4000001u
#define EV_SWCARD 0xF0000011u
#define SP_IOE 0x0004u
#define SP_ERROR 0x8000u
#define SP_TIMEOUT 0x0100u
#define SP_NEW 0x2000u

#define BLOCKS 15
#define BLOCK_BYTES 8192u
#define FRAMES_PER_BLOCK 64u

/* A sector transfer takes a few milliseconds on the console. */
#define CARD_DELAY 100000u

#define MAX_FILES 4
#define FIRST_FD 2 /* 0 and 1 are the console's tty */

#define F_READ 0x0001u
#define F_WRITE 0x0002u
#define F_CREATE 0x0200u
#define F_ASYNC 0x8000u

/* Kernel error numbers (_get_errno). */
#define E_NOENT 2
#define E_BADF 9
#define E_BUSY 16
#define E_EXIST 17
#define E_NODEV 19
#define E_INVAL 22
#define E_NOSPC 28

typedef struct {
    int used, slot, async;
    uint32_t mode;
    int first;    /* directory index of the first block */
    uint32_t pos; /* bytes from the start */
    uint32_t size;
    int error;
} File;

static File s_files[MAX_FILES];
static int s_errno;
static int s_skip_new; /* _new_card: the next access ignores the new-card flag */

/* Operations finishing later: their event is delivered at `due`. */
#define MAX_PENDING 8
static struct {
    uint64_t due;
    uint32_t cls, spec;
} s_pending[MAX_PENDING];
static int s_npending;

/* firstfile/nextfile: where the search is. */
static int s_find_slot = -1, s_find_next;
static char s_find_pattern[24];

void bios_card_reset(void) {
    memset(s_files, 0, sizeof s_files);
    s_errno = 0;
    s_skip_new = 0;
    s_npending = 0;
    s_find_slot = -1;
}

static void later(uint32_t cls, uint32_t spec) {
    if (s_npending == MAX_PENDING) {
        /* Never more than a few at once; deliver the oldest now. */
        rt_deliver_event(s_pending[0].cls, s_pending[0].spec);
        memmove(s_pending, s_pending + 1, sizeof s_pending[0] * (MAX_PENDING - 1));
        --s_npending;
    }
    s_pending[s_npending].due = rt_cycles() + CARD_DELAY;
    s_pending[s_npending].cls = cls;
    s_pending[s_npending].spec = spec;
    ++s_npending;
}

void bios_card_update(void) {
    while (s_npending && rt_cycles() >= s_pending[0].due) {
        uint32_t cls = s_pending[0].cls, spec = s_pending[0].spec;
        memmove(s_pending, s_pending + 1, sizeof s_pending[0] * (size_t)(s_npending - 1));
        --s_npending;
        rt_deliver_event(cls, spec);
    }
}

/* Port numbers: 00h slot 1, 10h slot 2 (the low digit is the multitap). */
static int port_slot(uint32_t port) {
    if (port & 0x0F) return -1;
    if (port == 0x00) return 0;
    if (port == 0x10) return 1;
    return -1;
}

/* What the card answers before a transfer: no card, a new card, or ready. */
static uint32_t access_result(int slot) {
    if (slot < 0 || !sio_card_data(slot)) return SP_TIMEOUT;
    if ((sio_card_flag(slot) & 0x08) && !s_skip_new) return SP_NEW;
    return SP_IOE;
}

/* ---- directory -------------------------------------------------------- */

static uint8_t* dir_entry(int slot, int i) { return sio_card_data(slot) + 128u * (uint32_t)(i + 1); }

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void store_entry(int slot, int i, const uint8_t* e) {
    uint8_t fr[128];
    memcpy(fr, e, 127);
    uint8_t x = 0;
    for (int k = 0; k < 127; ++k) x ^= fr[k];
    fr[127] = x;
    sio_card_store(slot, (uint16_t)(i + 1), fr);
}

static int entry_next(const uint8_t* e) {
    int n = e[8] | e[9] << 8;
    return n < BLOCKS ? n : -1;
}

static int is_free(const uint8_t* e) { return (e[0] & 0xF0) == 0xA0; }

static int find_file(int slot, const char* name) {
    for (int i = 0; i < BLOCKS; ++i) {
        const uint8_t* e = dir_entry(slot, i);
        if (e[0] == 0x51 && strncmp((const char*)e + 10, name, 20) == 0) return i;
    }
    return -1;
}

/* The directory index of block `n` (counting from 0) of the file starting at
   index `first`, or -1. */
static int nth_block(int slot, int first, uint32_t n) {
    int i = first;
    for (uint32_t k = 0; k < n && i >= 0; ++k) i = entry_next(dir_entry(slot, i));
    return i;
}

/* ---- names ------------------------------------------------------------ */

static void guest_string(uint32_t p, char* out, size_t cap) {
    size_t i = 0;
    for (; i + 1 < cap; ++i)
        if ((out[i] = (char)mem_read8(p + (uint32_t)i)) == 0) return;
    out[i] = 0;
}

/* "bu00:NAME" / "bu10:NAME": the slot and the name after the colon. */
static int parse_path(uint32_t p, char* name, size_t cap) {
    char s[64];
    guest_string(p, s, sizeof s);
    if ((s[0] != 'b' && s[0] != 'B') || (s[1] != 'u' && s[1] != 'U')) return -1;
    if (s[2] != '0' && s[2] != '1') return -1;
    int slot = s[2] - '0';
    const char* colon = strchr(s, ':');
    if (!colon) return -1;
    size_t n = strlen(colon + 1);
    if (n >= cap) n = cap - 1;
    memcpy(name, colon + 1, n);
    name[n] = 0;
    return slot;
}

/* Name patterns: '?' matches any one character, '*' the rest. */
static int name_matches(const char* pat, const char* name) {
    for (;; ++pat, ++name) {
        if (*pat == '*') return 1;
        if (!*pat) return !*name;
        if (!*name) return 0;
        if (*pat != '?' && *pat != *name) return 0;
    }
}

/* ---- files ------------------------------------------------------------ */

static File* file_from_fd(uint32_t fd) {
    if (fd < FIRST_FD || fd >= FIRST_FD + MAX_FILES) return NULL;
    File* f = &s_files[fd - FIRST_FD];
    return f->used ? f : NULL;
}

static uint32_t fail(int err) {
    s_errno = err;
    return 0xFFFFFFFFu;
}

static uint32_t create_file(int slot, const char* name, uint32_t blocks) {
    if (blocks == 0) blocks = 1;
    if (blocks > BLOCKS) return fail(E_NOSPC);
    int pick[BLOCKS], n = 0;
    for (int i = 0; i < BLOCKS && (uint32_t)n < blocks; ++i)
        if (is_free(dir_entry(slot, i))) pick[n++] = i;
    if ((uint32_t)n < blocks) return fail(E_NOSPC);
    for (int k = 0; k < n; ++k) {
        uint8_t e[128];
        memset(e, 0, sizeof e);
        e[0] = (uint8_t)(k == 0 ? 0x51 : (k == n - 1 ? 0x53 : 0x52));
        if (k == 0) {
            wr32(e + 4, blocks * BLOCK_BYTES);
            strncpy((char*)e + 10, name, 20);
        }
        uint16_t next = k + 1 < n ? (uint16_t)pick[k + 1] : 0xFFFF;
        e[8] = (uint8_t)next;
        e[9] = (uint8_t)(next >> 8);
        store_entry(slot, pick[k], e);
    }
    return (uint32_t)pick[0];
}

static uint32_t file_open(uint32_t path, uint32_t mode) {
    char name[24];
    int slot = parse_path(path, name, sizeof name);
    if (slot < 0) return fail(E_NODEV);
    if (!sio_card_data(slot)) return fail(E_NODEV);
    if (!name[0]) return fail(E_INVAL);
    int first = find_file(slot, name);
    if (mode & F_CREATE) {
        if (first >= 0) return fail(E_EXIST);
        uint32_t r = create_file(slot, name, mode >> 16);
        if (r == 0xFFFFFFFFu) return r;
        first = (int)r;
    } else if (first < 0) {
        return fail(E_NOENT);
    }
    for (int i = 0; i < MAX_FILES; ++i) {
        File* f = &s_files[i];
        if (f->used) continue;
        memset(f, 0, sizeof *f);
        f->used = 1;
        f->slot = slot;
        f->mode = mode;
        f->async = (mode & F_ASYNC) != 0;
        f->first = first;
        f->size = rd32(dir_entry(slot, first) + 4);
        return (uint32_t)(FIRST_FD + i);
    }
    return fail(E_BUSY);
}

/* Reads or writes whole 128-byte frames at the file position. */
static uint32_t file_transfer(File* f, uint32_t buf, uint32_t len, int writing) {
    if ((len & 127) || (f->pos & 127)) return fail(E_INVAL);
    if (!sio_card_data(f->slot)) return fail(E_NODEV);
    uint32_t done = 0;
    while (done < len && f->pos < f->size) {
        int blk = nth_block(f->slot, f->first, f->pos / BLOCK_BYTES);
        if (blk < 0) break;
        uint32_t frame = (uint32_t)(blk + 1) * FRAMES_PER_BLOCK + (f->pos % BLOCK_BYTES) / 128;
        uint8_t* data = sio_card_data(f->slot) + frame * 128;
        if (writing) {
            uint8_t fr[128];
            for (uint32_t k = 0; k < 128; ++k) fr[k] = mem_read8(buf + done + k);
            sio_card_store(f->slot, (uint16_t)frame, fr);
        } else {
            for (uint32_t k = 0; k < 128; ++k) mem_write8(buf + done + k, data[k]);
        }
        done += 128;
        f->pos += 128;
    }
    /* Asynchronous access reports the finished transfer as a card event. */
    if (f->async) later(EV_SWCARD, SP_IOE);
    return done;
}

static uint32_t find_from(uint32_t dirent) {
    for (; s_find_slot >= 0 && s_find_next < BLOCKS; ++s_find_next) {
        const uint8_t* e = dir_entry(s_find_slot, s_find_next);
        char name[21];
        memcpy(name, e + 10, 20);
        name[20] = 0;
        if (e[0] != 0x51 || !name_matches(s_find_pattern, name)) continue;
        /* struct DIRENTRY: name[20], attr, size, next, head, system[4]. */
        for (uint32_t k = 0; k < 20; ++k) mem_write8(dirent + k, (uint8_t)name[k]);
        mem_write32(dirent + 20, e[0]);
        mem_write32(dirent + 24, rd32(e + 4));
        mem_write32(dirent + 28, 0);
        mem_write32(dirent + 32, (uint32_t)s_find_next + 1);
        mem_write32(dirent + 36, 0);
        ++s_find_next;
        return dirent;
    }
    s_find_slot = -1;
    return 0;
}

static uint32_t file_erase(uint32_t path) {
    char name[24];
    int slot = parse_path(path, name, sizeof name);
    if (slot < 0 || !sio_card_data(slot)) return 0;
    int i = find_file(slot, name);
    if (i < 0) {
        s_errno = E_NOENT;
        return 0;
    }
    for (int guard = 0; i >= 0 && guard < BLOCKS; ++guard) {
        uint8_t e[128];
        memcpy(e, dir_entry(slot, i), 128);
        int next = entry_next(e);
        e[0] = (uint8_t)(0xA0 | (e[0] & 0x0F));
        store_entry(slot, i, e);
        i = next;
    }
    return 1;
}

static uint32_t file_rename(uint32_t from, uint32_t to) {
    char a[24], b[24];
    int slot = parse_path(from, a, sizeof a);
    if (slot < 0 || parse_path(to, b, sizeof b) != slot || !sio_card_data(slot)) return 0;
    int i = find_file(slot, a);
    if (i < 0 || find_file(slot, b) >= 0) return 0;
    uint8_t e[128];
    memcpy(e, dir_entry(slot, i), 128);
    memset(e + 10, 0, 21);
    strncpy((char*)e + 10, b, 20);
    store_entry(slot, i, e);
    return 1;
}

/* ---- BIOS entry points ------------------------------------------------ */

int bios_card_a0(CPUContext* ctx, uint32_t fn) {
    switch (fn) {
        case 0xAB: /* _card_info(port) */
        case 0xAC: { /* _card_load(port): read the directory into the kernel */
            /* Signalled on both card classes: games disagree on which one
               they wait for here, and clear their events before each call. */
            uint32_t result = access_result(port_slot(ctx->r[A0]));
            later(EV_SWCARD, result);
            later(EV_HWCARD, result);
            ctx->r[V0] = 1;
            return 1;
        }
        case 0xAD: /* set_card_auto_format */
            ctx->r[V0] = 0;
            return 1;
        default:
            return 0;
    }
}

int bios_card_b0(CPUContext* ctx, uint32_t fn) {
    uint32_t a0 = ctx->r[A0], a1 = ctx->r[A1], a2 = ctx->r[A2];
    File* f;
    switch (fn) {
        case 0x4A: /* InitCARD(pad_enable) */
        case 0x4B: /* StartCARD */
        case 0x4C: /* StopCARD */
            ctx->r[V0] = 1;
            return 1;
        case 0x4D: /* _card_info_subfunc(port) */
            later(EV_SWCARD, access_result(port_slot(a0)));
            ctx->r[V0] = 1;
            return 1;
        case 0x4E: /* _card_write(port, sector, src) */
        case 0x4F: { /* _card_read(port, sector, dst) */
            int slot = port_slot(a0);
            uint32_t result = access_result(slot);
            /* A new card still transfers; the event tells the game it changed. */
            if (result != SP_TIMEOUT) {
                if (a1 >= 1024) {
                    result = SP_ERROR;
                } else if (fn == 0x4E) {
                    uint8_t fr[128];
                    for (uint32_t k = 0; k < 128; ++k) fr[k] = mem_read8(a2 + k);
                    sio_card_store(slot, (uint16_t)a1, fr);
                } else {
                    const uint8_t* src = sio_card_data(slot) + a1 * 128;
                    for (uint32_t k = 0; k < 128; ++k) mem_write8(a2 + k, src[k]);
                }
            }
            s_skip_new = 0;
            /* Most games wait for HwCARD here; some (Small Brawl) wait for
               SwCARD after the same call, so both classes are told. Games
               test their events before each access, so the extra one is
               harmless to the rest. */
            later(EV_HWCARD, result);
            later(EV_SWCARD, result);
            ctx->r[V0] = 1;
            return 1;
        }
        case 0x50: /* _new_card: the next access ignores the new-card flag */
            s_skip_new = 1;
            ctx->r[V0] = 0;
            return 1;
        case 0x5C: /* _card_status(slot): 1 = ready */
        case 0x5D: /* _card_wait(slot) */
            while (s_npending) rt_safe_point();
            ctx->r[V0] = 1;
            return 1;

        case 0x32: /* open(name, mode) */
            if (!(mem_read8(a0) == 'b' || mem_read8(a0) == 'B')) return 0;
            ctx->r[V0] = file_open(a0, a1);
            return 1;
        case 0x33: /* lseek(fd, offset, whence) */
            if (!(f = file_from_fd(a0))) return 0;
            if (a2 == 0) f->pos = a1;
            else if (a2 == 1) f->pos += a1;
            else {
                ctx->r[V0] = fail(E_INVAL);
                return 1;
            }
            ctx->r[V0] = f->pos;
            return 1;
        case 0x34: /* read(fd, dst, len) */
            if (!(f = file_from_fd(a0))) return 0;
            ctx->r[V0] = file_transfer(f, a1, a2, 0);
            return 1;
        case 0x35: /* write(fd, src, len) */
            if (!(f = file_from_fd(a0))) return 0;
            ctx->r[V0] = (f->mode & F_WRITE) ? file_transfer(f, a1, a2, 1) : fail(E_BADF);
            return 1;
        case 0x36: /* close(fd) */
            if (!(f = file_from_fd(a0))) return 0;
            f->used = 0;
            ctx->r[V0] = a0;
            return 1;
        case 0x41: { /* format(device) */
            char name[24];
            int slot = parse_path(a0, name, sizeof name);
            if (slot < 0) return 0;
            if (sio_card_data(slot)) sio_card_format(slot);
            ctx->r[V0] = sio_card_data(slot) ? 1u : 0u;
            return 1;
        }
        case 0x42: { /* firstfile(pattern, dirent) */
            char pat[24];
            int slot = parse_path(a0, pat, sizeof pat);
            if (slot < 0) return 0;
            s_find_slot = sio_card_data(slot) ? slot : -1;
            s_find_next = 0;
            strcpy(s_find_pattern, pat[0] ? pat : "*");
            ctx->r[V0] = find_from(a1);
            return 1;
        }
        case 0x43: /* nextfile(dirent) */
            ctx->r[V0] = find_from(a0);
            return 1;
        case 0x44: /* rename(old, new) */
            if (!(mem_read8(a0) == 'b' || mem_read8(a0) == 'B')) return 0;
            ctx->r[V0] = file_rename(a0, a1);
            return 1;
        case 0x45: /* erase(name) */
            if (!(mem_read8(a0) == 'b' || mem_read8(a0) == 'B')) return 0;
            ctx->r[V0] = file_erase(a0);
            return 1;
        case 0x54: /* _get_errno */
            ctx->r[V0] = (uint32_t)s_errno;
            return 1;
        case 0x55: /* _get_error(fd) */
            ctx->r[V0] = (f = file_from_fd(a0)) != NULL ? (uint32_t)f->error : (uint32_t)E_BADF;
            return 1;
        default:
            return 0;
    }
}
