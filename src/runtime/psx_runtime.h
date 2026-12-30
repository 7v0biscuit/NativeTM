/* NativeTM runtime: the environment recompiled PlayStation code runs in. */
#ifndef NATIVETM_PSX_RUNTIME_H
#define NATIVETM_PSX_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#include "gte.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Guest CPU state. Registers can be used by number (r[4]) or by their MIPS
   name (a0); r[0] / zero is always zero and generated code never writes it. */
typedef struct CPUContext {
    union {
        uint32_t r[32];
        struct {
            uint32_t zero, at, v0, v1, a0, a1, a2, a3;
            uint32_t t0, t1, t2, t3, t4, t5, t6, t7;
            uint32_t s0, s1, s2, s3, s4, s5, s6, s7;
            uint32_t t8, t9, k0, k1, gp, sp, fp, ra;
        };
    };
    uint32_t hi, lo;
    uint32_t pc;
    uint32_t cop0[32];
    Gte gte; /* coprocessor 2 */
} CPUContext;

typedef void (*RecompFunc)(CPUContext* ctx);

/* Provided by the generated code. */
RecompFunc recomp_lookup(uint32_t addr);
extern const uint32_t recomp_entry_pc;
/* The game's default --cpu-speed from its config, or 0 for the runtime default. */
extern const uint32_t recomp_cpu_speed;
/* Where the game keeps a match's result, from the [result] section of its
   config (all zero when it has none): the match is over when the value of
   over_bytes (1, 2 or 4) at over_addr equals over_value, and the winner is
   then the value at winner_addr (1 = controller 1, 2 = controller 2). A game
   with no such value gives one condition per controller instead (winner_bytes
   0): controller N won when its pN condition holds and the other's doesn't. */
#include "recomp_cond.h"
/* Whether the condition holds: the value at addr compared with value. */
int rt_cond_holds(uint32_t bytes, uint32_t addr, uint32_t value);
typedef struct RecompResultReader {
    uint32_t over_bytes, over_addr, over_value;
    uint32_t winner_bytes, winner_addr;
    uint32_t p1_bytes, p1_addr, p1_value;
    uint32_t p2_bytes, p2_addr, p2_value;
} RecompResultReader;
extern const RecompResultReader recomp_result;
/* How the game splits the screen between two players, from the [online]
   section of its config (all zero when it has none): split 1 = controller 1
   top, controller 2 bottom; 2 = left and right. The split view is up while
   the when_bytes value at when_addr equals when_value. */
typedef struct RecompOnlineView {
    uint32_t split, when_bytes, when_addr, when_value;
    /* Some games split the other way on some levels: when this holds too. */
    uint32_t other_bytes, other_addr, other_value;
} RecompOnlineView;
extern const RecompOnlineView recomp_online;

/* How the game's car select shows the car a player is picking, so that an
   imported vehicle can be shown in its place; all zero when it can't. */
typedef struct RecompShow {
    uint32_t player, second;         /* where it keeps who is picking, and what is there for player 2 */
    int32_t size, up;                /* a usual car's length in the game's units; how far the ground is over a car's middle */
    uint32_t z_up;                   /* its axes: 1: right, forward, up; 0: right, down, forward */
    uint32_t flat_page, flat_corner; /* a flat picture instead: its texture page, and where it begins */
    uint32_t flat_name_page, flat_name_corner; /* the same for its name */
} RecompShow;
extern const RecompShow recomp_show;
/* A number of the game's a stats mod can change (stats.h), from the [stats]
   section of its config: kept in the program's data (bytes as in
   recomp_cond.h), set by the instruction at addr (bytes 0), or kept in a file
   on the disc, addr bytes in (original is then read from the disc). With both
   bytes 0 and a file, the instruction at addr is in code the game loads from
   that file, and the one that loads the number is offset bytes in. */
typedef struct RecompStat {
    const char* name; /* group.stat */
    uint32_t bytes, addr;
    int32_t original;
    const char* file; /* 0 when it is in the program */
    uint32_t offset;
} RecompStat;
extern const RecompStat recomp_stats[];
extern const uint32_t recomp_stat_count;
/* How many code mods were built in. Online matches need none. */
extern const uint32_t recomp_code_mods;
/* What such an instruction stores: value, unless a mod changes this stat. */
uint32_t rt_stat(uint32_t index, uint32_t value);
/* The game logic pace the player chose: 0 for the game's own, or 60 for 60
   updates a second (read by a game's built-in logic file). */
uint32_t rt_logic_rate(void);
void rt_set_logic_rate(uint32_t rate);
/* The console's refresh rate in use: the logic rate, or 60 at the original
   pace. The refresh interrupt fires this often in guest time. */
uint32_t rt_refresh_hz(void);
/* Whole sixtieths of a second of guest time since the start, at any rate. */
uint64_t rt_original_vblanks(void);

/* Imported vehicles: a driver of a match gets a vehicle made from another game's
   (--vehicle). The games deal with their cars in two ways.

   Some load a model and its textures for each driver: rt_import,
   rt_import_setup and rt_import_special.

   Called first thing in the game's own function for reading a file (a0: where
   to, a1: its name; returns its size). When the call is one that loads a
   driver's vehicle (told by the address it returns to) and that driver has an
   imported one, puts the imported file in memory instead and returns 1.
   s1 counts the drivers of a kind; a model goes in extra memory, so s0, where
   the caller keeps its place, is moved there and the size returned is 0. */
int rt_import(CPUContext* ctx, uint32_t textures, uint32_t computer_textures, uint32_t models,
              uint32_t computer_models);
/* Called first thing in the function that gives a driver's car its numbers:
   works out whose it is, so an imported vehicle gets its own. A player's call
   returns to player with the driver in s1, a computer's to computer with the
   driver in s0 and the kind of car in a1. drivers is the game's list of who drives what. */
void rt_import_setup(CPUContext* ctx, uint32_t player, uint32_t computer, uint32_t drivers);

/* Which car's special a driver fires: car, unless the driver at this address
   has an imported vehicle that comes with another. */
uint32_t rt_import_special(uint32_t driver, uint32_t car);

/* The others list the kinds of car in a match and load one file for each.
   There an imported vehicle is a kind of its own, so it gets a file of its
   own, and its driver has the special of one of the game's cars.

   First thing in the function that makes the list. roster: the address of the
   kind each driver has, players first; players: the address of how many of
   those there are; kinds: those from here on are left alone (the bosses);
   while the word at in_menu is menu_value the list isn't of a match's cars. */
void rt_import_list(uint32_t roster, uint32_t players, uint32_t kinds, uint32_t in_menu, uint32_t menu_value);
/* A read of the roster, to tell kinds apart and to pick a file. */
uint32_t rt_import_listed(uint32_t addr);
uint32_t rt_import_file(uint32_t addr);
/* First thing in the function called with each loaded file (a0): puts the
   imported one in its place. table holds a (kind, file) pair for each, and
   the word at count is how many are there already. */
void rt_import_loaded(CPUContext* ctx, uint32_t table, uint32_t count);
/* First thing in the function that makes a driver (a1: kind, a word, number). */
void rt_import_driver(CPUContext* ctx);
/* First thing in the function it finds the file with (a0: kind), and the read
   of a made driver's kind (right after its number) for the same. */
void rt_import_lookup(CPUContext* ctx);
uint32_t rt_import_record(uint32_t addr);
/* A read of a made driver's kind to find its name in the table names. */
uint32_t rt_import_name(uint32_t addr, uint32_t names);
/* Games that load a file for each car by its driver's name: first thing in the
   function that does. names is the table of those names, players' first; the
   words at players and count are how many of them and how many in all. */
void rt_import_cars(uint32_t names, uint32_t players, uint32_t count);
/* First thing in the function that looks a file up on the disc. name: the
   address of its name; to: where its position and size go. Returns 1 if it is
   an imported vehicle's, which the disc's directory doesn't have, or one that
   replaces a boss's. */
int rt_import_find(CPUContext* ctx, uint32_t name, uint32_t to);
/* Games that load a match from a list of file names (a0): first thing in the
   function that does. Gives the drivers with an imported vehicle its file and
   the car it counts as. players: the address of the two players' cars (the
   second is -1 without one); computers: of the others'; count: of how many. Cars from
   bosses on are left alone. */
void rt_import_match(CPUContext* ctx, uint32_t players, uint32_t computers, uint32_t count, uint32_t bosses);
/* First thing in the function that gives a car its numbers (a0: the car).
   The cars lie in the order of their files, from first on, size apart. */
void rt_import_numbers(CPUContext* ctx, uint32_t first, uint32_t size);
/* First thing in the function that gives a driver (a1: which) the first car of
   their kind (a2) and copy (a3). Two imported vehicles can count as the same
   car, so it is the copy their own file became: the byte copy in the car.
   computer: 1 when a1 counts the computer's drivers. */
void rt_import_take(CPUContext* ctx, uint32_t first, uint32_t size, uint32_t copy, int computer);

/* Before a sound starts: car is the address of the car whose engine it is, or 0
   for any other sound. An imported vehicle has an engine of its own. */
void rt_import_engine(uint32_t car);

/* Before car select draws the car a player is picking, and after. packets is
   the address of where its next shape goes; or, when it is linked to list, the
   next shape's place itself. 1 from the first when an imported vehicle is shown
   instead: the function then calls itself to draw. */
int rt_import_show(uint32_t packets, uint32_t list);
void rt_import_shown(void);
/* The name to show there instead of the one at that address. */
uint32_t rt_import_shown_name(uint32_t name);

/* The first game has its cars in the level's own file. First thing in the
   function that gives a car (a0) its numbers by its number in the level (a1):
   puts the driver's imported body and paint over that car's. player and
   computer: where the calls that count return to, with the driver's record in
   s1; the computer's lie from first_computer on, size apart, and the boss after
   them. */
void rt_import_body(CPUContext* ctx, uint32_t player, uint32_t computer, uint32_t level, uint32_t first_computer, uint32_t size);

/* ---- Memory ---- */
#define PSX_RAM_SIZE        0x200000u
#define PSX_EXTRA_RAM_SIZE  0x800000u /* with mem_use_extra(1) */
#define PSX_SCRATCH_BASE    0x1F800000u
#define PSX_SCRATCH_SIZE    0x400u
#define PSX_IO_BASE         0x1F801000u
#define PSX_IO_SIZE         0x2000u
#define PSX_BIOS_BASE       0x1FC00000u
#define PSX_BIOS_SIZE       0x80000u
#define PSX_DEFAULT_SP      0x801FFFF0u

void mem_reset(void);
uint8_t mem_read8(uint32_t addr);
uint16_t mem_read16(uint32_t addr);
uint32_t mem_read32(uint32_t addr);
void mem_write8(uint32_t addr, uint8_t value);
void mem_write16(uint32_t addr, uint16_t value);
void mem_write32(uint32_t addr, uint32_t value);
uint8_t* mem_ram(void);
/* How much of it there is: the console's 2 MB, or 8 MB with the extra. */
uint32_t mem_ram_size(void);
/* Gives mods 6 MB more, at 0x80200000 to 0x807FFFFF, where a console repeats
   its 2 MB. Off unless asked for, so an unmodified game sees a console. */
void mem_use_extra(int on);
/* 6 MB for imported vehicles, at 0x80800000 to 0x80DFFFFF, where a console has
   nothing. The repeats of the 2 MB stay, which some games keep their stack in. */
#define PSX_IMPORT_RAM_BASE 0x00800000u
#define PSX_IMPORT_RAM_SIZE 0x600000u
void mem_use_imports(int on);
/* The memory behind an address as DMA sees it. */
uint8_t* mem_dma(uint32_t addr);
/* A 64-bit FNV-1a hash of guest RAM and the scratchpad: two copies of a game
   in step give the same value. */
uint64_t rt_state_hash(void);
/* Loads a PS-X EXE into guest RAM and sets pc, gp, sp and fp.
   Returns 0 on success, nonzero if the data is not a valid executable. */
int mem_load_exe(const uint8_t* data, size_t size, CPUContext* ctx);

/* ---- Control flow ---- */
/* Calls the guest code at target: a recompiled function or a BIOS vector. */
void rt_call_indirect(CPUContext* ctx, uint32_t target);
/* A `jr` through a register other than $ra that leaves the current function:
   calls the target if it is a known function or BIOS vector, otherwise treats
   the jump as a return (compilers sometimes return through a copy of $ra). */
void rt_jr_external(CPUContext* ctx, uint32_t target);
/* Whether a jump to target returns to a call in progress. */
int rt_jr_is_return(const CPUContext* ctx, uint32_t target);
/* Saves the filled block of RAM around target (code the game unpacked at run
   time, which the recompiler never saw) as dir/ovl_<target>.bin, for the
   player to recompile. Returns 0 on success. */
int rt_capture_code(uint32_t target, const char* dir);
/* Exit status of a run that stopped to capture new code. */
#define RT_EXIT_CAPTURED 75
/* Online play: the two games' memory hashes differed. */
#define RT_EXIT_DESYNC 76
/* Online play: the other player stopped answering (or never did). */
#define RT_EXIT_NET_LOST 77
/* BIOS function call through vector 0xA0, 0xB0 or 0xC0; function number in t1. */
void rt_bios_call(CPUContext* ctx, uint32_t table);
/* Formats the guest printf call in a0.. into out (used by BIOS printf). */
size_t rt_bios_format(CPUContext* ctx, char* out, size_t cap);
void rt_syscall(CPUContext* ctx, uint32_t pc);
void rt_break(CPUContext* ctx, uint32_t pc, uint32_t code);
/* Unrecognised instruction: reports and aborts. */
void rt_invalid(CPUContext* ctx, uint32_t pc, uint32_t raw);

/* ---- Coprocessors ---- */
uint32_t rt_mfc0(CPUContext* ctx, int reg);
void rt_mtc0(CPUContext* ctx, int reg, uint32_t value);
void rt_rfe(CPUContext* ctx);
uint32_t rt_mfc2(CPUContext* ctx, int reg);
void rt_mtc2(CPUContext* ctx, int reg, uint32_t value);
uint32_t rt_cfc2(CPUContext* ctx, int reg);
void rt_ctc2(CPUContext* ctx, int reg, uint32_t value);
void rt_gte_command(CPUContext* ctx, uint32_t raw);
/* SWC2: stores a GTE data register, remembering the unrounded position when
   it is a projected screen position (see precise.c). */
void rt_swc2(CPUContext* ctx, int reg, uint32_t addr);
/* LWC2: loads a GTE register from memory; a screen position the GTE projected
   gets back what its rounding lost. */
void rt_lwc2(CPUContext* ctx, int reg, uint32_t addr);
/* Fits GpuPreciseLookup; `addr` is a physical address. */
int rt_precise_lookup(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16);
/* The same for the model point behind it (see gpu_set_point_lookup). */
uint32_t rt_point_lookup(uint32_t addr, uint32_t word, float* depth, int32_t* x16, int32_t* y16);
/* Fits GpuCopiedLookup (gpu.h): what was projected to exactly this screen
   position a short while ago. */
struct GpuProjected;
int rt_copied_lookup(uint32_t word, struct GpuProjected* out);
void rt_precise_reset(void);
/* Screen positions read from the GTE into a CPU register (MFC2 of SXY0-2 or
   SXYP) are remembered for a moment; a 32-bit RAM write of one of them marks
   that word as projected, like an SWC2 of it would. */
void rt_precise_note_read(CPUContext* ctx, int reg, uint32_t value);
extern int g_precise_pending;
void rt_precise_note_write(uint32_t addr, uint32_t value);
/* Whether the word at addr is a screen position the GTE projected (stored
   with SWC2 and not changed since). For widescreen. */
int rt_vertex_from_gte(uint32_t addr, uint32_t word);
/* A game that halves a projected four-cornered piece itself puts the new corners
   where the middle is on the screen, though they are the middle of its texture:
   in space, that is elsewhere. corners: the addresses of its four corner words;
   middles: five words, half way between corners 0 and 2, 1 and 0, 1 and 3, 3
   and 2, and in the centre. Remembers where each of those really is. */
void rt_halved(uint32_t corners, uint32_t middles);
/* The x, in sixteenths, the vertex word at addr was projected around. */
int rt_vertex_middle(uint32_t addr, uint32_t word, int32_t* middle16);

/* ---- Controllers and memory cards ---- */
/* Buttons, 1 = pressed, in the console's bit order. */
#define RT_PAD_SELECT 0x0001u
#define RT_PAD_L3 0x0002u
#define RT_PAD_R3 0x0004u
#define RT_PAD_START 0x0008u
#define RT_PAD_UP 0x0010u
#define RT_PAD_RIGHT 0x0020u
#define RT_PAD_DOWN 0x0040u
#define RT_PAD_LEFT 0x0080u
#define RT_PAD_L2 0x0100u
#define RT_PAD_R2 0x0200u
#define RT_PAD_L1 0x0400u
#define RT_PAD_R1 0x0800u
#define RT_PAD_TRIANGLE 0x1000u
#define RT_PAD_CIRCLE 0x2000u
#define RT_PAD_CROSS 0x4000u
#define RT_PAD_SQUARE 0x8000u
typedef struct {
    int connected;
    uint16_t buttons;
    uint8_t rx, ry, lx, ly; /* sticks, 0x80 = centre */
} RtPad;
/* What the controller in port 0 or 1 is doing now. */
void rt_set_pad(int port, const RtPad* pad);
/* How hard the game is running port 0 or 1's vibration motors (DualShock):
   the small motor is 0 or 255, the large one 0 to 255. Both 0 when the game never set them. */
void rt_pad_rumble(int port, uint8_t* small_motor, uint8_t* large_motor);
/* Puts a memory card backed by `path` (created and formatted if missing)
   in slot 0 or 1, or removes it (NULL). Returns 0 on success. */
int rt_memcard_attach(int slot, const char* path);

/* ---- Sound ---- */
/* Takes up to `frames` stereo 44 100 Hz samples the game has produced. */
size_t rt_audio_read(int16_t* out, size_t frames);
/* The player's volumes in percent (default 100 each): music is the disc's
   audio, CD tracks and XA, which carries the music and the film scenes;
   effects is everything the sound chip's voices play. */
void rt_audio_mix(int music, int effects);

/* ---- CD-ROM ---- */
struct PsxDisc;
/* The disc in the drive (see disc_c.h), or NULL for none. */
void cdrom_insert(struct PsxDisc* disc);
/* Streamed XA audio sectors and CD audio sectors, for the sound stage. */
extern void (*rt_xa_sector_hook)(const uint8_t sector[2352]);
extern void (*rt_cdda_sector_hook)(const uint8_t sector[2352]);

/* ---- Time and interrupts ---- */
/* The context interrupt handlers run on (the game's main context). */
void rt_set_context(CPUContext* ctx);
/* CPU cycles since reset (33 868 800 per second). */
uint64_t rt_cycles(void);
/* Advances time by 2 000 cycles, raises VBlank each frame and delivers
   pending interrupts. Called on I_STAT/GPUSTAT/timer reads and BIOS calls. */
void rt_safe_point(void);
/* Charges a loop iteration of `cycles` CPU cycles, running a safe point each
   time a whole step has built up. Recompiled code calls it on every backward
   branch, so loops that wait for an interrupt let time pass. */
#ifdef NATIVETM_PLUGIN
/* Inside a game plugin these live in the player and are reached through
   pointers handed over when the plugin loads (see src/plugin/plugin_api.h). */
extern uint32_t* rt_plugin_loop_cycles;
extern uint32_t* rt_plugin_loop_step;
extern uint32_t* rt_plugin_cpu_speed;
#define rt_loop_cycles (*rt_plugin_loop_cycles)
#define rt_loop_step (*rt_plugin_loop_step)
#define rt_cpu_speed (*rt_plugin_cpu_speed)
#else
extern uint32_t rt_loop_cycles;
extern uint32_t rt_loop_step;  /* cycles charged per safe point: 2 000 x CPU speed */
extern uint32_t rt_cpu_speed;
#endif
/* Runs recompiled code as if the CPU were `speed` times the console's
   (1-8; anything else means 1), so busy scenes fit in fewer frames. */
void rt_set_cpu_speed(int speed);
static inline void rt_loop_tick(uint32_t cycles) {
    rt_loop_cycles += cycles;
    while (rt_loop_cycles >= rt_loop_step) {
        rt_loop_cycles -= rt_loop_step;
        rt_safe_point();
    }
}
/* The same for a loop that only reads (a wait): charged at the console's
   speed whatever the CPU speed, so waits that count passes keep their length. */
static inline void rt_wait_tick(uint32_t cycles) { rt_loop_tick(cycles * rt_cpu_speed); }
/* Loop conditions in recompiled code: `do { ... } while (rt_loop_while(cond, n));`
   charges the loop's n cycles each time it goes round again. */
static inline int rt_loop_while(int again, uint32_t cycles) {
    if (again) rt_loop_tick(cycles);
    return again;
}
static inline int rt_wait_while(int again, uint32_t cycles) {
    if (again) rt_wait_tick(cycles);
    return again;
}
/* Called once per VBlank (the launcher presents a frame here). */
extern void (*rt_frame_hook)(void);

/* ---- Call tracking ----
   Every jal pushes its return address. A `jr ra` back to an address deeper
   in the stack (a game jumping out of nested calls into an outer loop)
   unwinds the native calls in between instead of resuming each of them. */
#define RT_CALL_DEPTH 4096
typedef struct RtCalls {
    uint32_t links[RT_CALL_DEPTH];
    int depth;       /* calls in progress */
    int base;        /* frames below this belong to interrupted code */
    uint32_t unwind; /* return address being unwound to, or 0 */
} RtCalls;
extern RtCalls* rt_calls;
void rt_return_far(uint32_t ra);
static inline void rt_push(uint32_t link) {
    RtCalls* c = rt_calls;
    if (c->depth < RT_CALL_DEPTH) c->links[c->depth] = link;
    ++c->depth;
}
/* After a call returns: nonzero if the caller must return too. */
static inline int rt_pop(uint32_t link) {
    RtCalls* c = rt_calls;
    --c->depth;
    if (!c->unwind) return 0;
    if (c->unwind == link) { c->unwind = 0; return 0; }
    return 1;
}
static inline void rt_return(uint32_t ra) {
    RtCalls* c = rt_calls;
    int d = c->depth;
    if (d > c->base && d <= RT_CALL_DEPTH && c->links[d - 1] != ra) rt_return_far(ra);
}

/* ---- Logging ---- */
/* Prints "[nativetm] <fmt % value>" the first time a (fmt, value) pair is seen. */
void rt_log_once(const char* fmt, uint32_t value);

#ifdef __cplusplus
}
#endif

#endif
