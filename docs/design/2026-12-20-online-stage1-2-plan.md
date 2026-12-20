# Online play, stages 1-2: determinism and lockstep netplay

**Goal:** Two copies of a game, on any two PCs, run in lockstep over UDP from
the command line, with the other player's controller arriving over the
network and a desync check every 60 frames.

**Architecture:** A state hash in the runtime proves two runs match. A small
C library (`src/net/`) holds the lockstep engine, independent of sockets so
it can be tested with a fake network, plus a UDP socket wrapper. The game
launcher (`src/runtime/main_game.c`) gains `--net-host`/`--net-join`, feeds
the engine from its per-frame hook and stops on a desync or a lost peer.

**Tech stack:** C11 (runtime, net library), C++17 tests on `tests/testing.h`,
Python 3 for the two-process tests, GitHub Actions.

**Spec:** `docs/design/2026-12-20-online-play-design.md` (sections "How a
match runs", "Testing", "Order of work" items 1-2).

## Global constraints

- No new third-party libraries in this stage; sockets use the system API
  (Winsock on Windows, BSD sockets elsewhere).
- Packets: UDP, the last 8 frames of input in each, plus the latest hash;
  60 a second each way.
- Input delay `D`: fixed per match, 2 by default, 0 to 8 allowed.
- Desync check every 60 frames, 64-bit hash of guest RAM and scratchpad.
- No packet for 5 seconds ends the match.
- Both copies start from boot with empty temporary memory cards, never the
  player's own cards.
- Only controller input and hashes travel. Nothing from the disc.
- Commits authored as `ii7v0biscuit`, no trailers, no AI references.

## Review focus

1. `--net-host` on a port already in use: a clear error and a nonzero exit,
   not a hang. (Task 3 test `opening_a_port_in_use_fails`.)
2. Joining when nobody is hosting: gives up after 5 seconds with the
   "stopped responding" message. (Task 4 test `join_with_nobody_hosting`.)
3. Packets from a third address during a match: ignored. (Task 3 test
   `packets_from_strangers_are_ignored`.)
4. Short, garbled or foreign packets: ignored, no crash. (Task 2 test
   `malformed_packets_are_ignored`.)
5. A stale packet arriving long after its frames: ignored, inputs already
   known stay as they were. (Task 2 test `late_packets_change_nothing`.)

## Exit codes and messages (used by Tasks 4 and 5)

| Event | Exit code | Message on stderr |
| --- | --- | --- |
| Desync | `76` (`RT_EXIT_DESYNC`) | `[nativetm] online: the two games went out of sync at frame N` |
| Peer lost / never came | `77` (`RT_EXIT_NET_LOST`) | `[nativetm] online: the other player stopped responding` |
| Socket error | `1` | `[nativetm] online: <reason>` |

---

### Task 1: State hash and the determinism check

**Files:**
- Modify: `src/runtime/memory.c`, `src/runtime/psx_runtime.h` (hash)
- Modify: `src/runtime/main_game.c` (`--hash-every N`)
- Modify: `tests/programs/programs.cpp` (program `spin`), `tests/CMakeLists.txt`
- Create: `tests/net/same_twice.py`
- Modify: `.github/workflows/ci.yml` (cross-system job)
- Test: `tests/runtime/test_runtime.cpp`

**Interfaces:**
- Produces: `uint64_t rt_state_hash(void);` FNV-1a 64 (offset
  `0xcbf29ce484222325`, prime `0x100000001b3`) over guest RAM bytes then
  scratchpad bytes, in address order.
- Produces: launcher option `--hash-every N` printing
  `[hash] <frame> <16 lowercase hex digits>` on stdout every N frames.
- Produces: test program `spin`: an endless loop that adds 1 to a word in RAM
  and stores it, so RAM changes every frame.

- [ ] **Step 1: Failing tests** in `test_runtime.cpp`:
  `state_hash_is_stable` (two calls with no change give the same value) and
  `state_hash_sees_one_byte` (after `mem_write8(0x80001234, x ^ 1)` the hash
  differs, and writing the old byte back restores it). Run
  `ctest -R runtime` → fails to build (`rt_state_hash` undefined).
- [ ] **Step 2: Implement** `rt_state_hash` in `memory.c`. Run → pass.
- [ ] **Step 3: Failing test** `launcher_same_hashes_twice`: CTest runs
  `same_twice.py <launcher_test> <spin.exe>`, which runs the program twice
  with `--headless --frames 600 --hash-every 60` and requires 10 `[hash]`
  lines, identical in both runs. Run → fails (`--hash-every` unknown, or
  `spin` missing).
- [ ] **Step 4: Implement** the `spin` program (registered in
  `program_names()` and the e2e build like the others, but *not* in the
  self-check list since it never ends) and `--hash-every`, documented in the
  launcher's usage text. Run → pass.
- [ ] **Step 5: CI job `determinism`:** on Windows, macOS and Linux, build
  `launcher_test`, run `spin` for 600 frames with `--hash-every 60`, upload
  the output; a final job downloads the three outputs and fails unless they
  are identical.
- [ ] **Step 6: Full suite, commit** "Runtime: state hash and a determinism
  check across systems", push, confirm the CI job passes on all three.

### Task 2: Lockstep engine

**Files:**
- Create: `src/net/lockstep.h`, `src/net/lockstep.c`, `src/net/CMakeLists.txt`
  (library `nativetm_net`); add `add_subdirectory(src/net)` at the top level.
- Test: `tests/net/test_lockstep.cpp` (CTest `net_lockstep`)

**Interfaces:**
- Produces (C, in `lockstep.h`):
  ```c
  typedef struct NetTransport {
      void* self;
      int (*send)(void* self, const uint8_t* data, size_t size);  /* <0 on error */
      int (*recv)(void* self, uint8_t* buf, size_t cap);          /* bytes, 0 if none */
  } NetTransport;
  typedef enum { NET_OK, NET_DESYNC, NET_LOST } NetStatus;
  #define NET_TIMEOUT_MS 5000
  #define NET_RESEND_MS 16
  typedef struct Lockstep { ... } Lockstep;  /* plain struct, no allocation */
  void lockstep_init(Lockstep* ls, int local_port /*0 or 1*/, int delay /*0..8*/, uint64_t now_ms);
  /* Local input for `frame`; it takes effect at frame + delay. Sends a packet. */
  void lockstep_local_input(Lockstep* ls, const NetTransport* t, uint32_t frame, uint16_t buttons, uint64_t now_ms);
  /* Reads packets, resends when NET_RESEND_MS passed since the last send. */
  NetStatus lockstep_poll(Lockstep* ls, const NetTransport* t, uint64_t now_ms);
  int lockstep_ready(const Lockstep* ls, uint32_t frame);
  uint16_t lockstep_input(const Lockstep* ls, int port, uint32_t frame);
  void lockstep_report_hash(Lockstep* ls, uint32_t frame, uint64_t hash);
  uint32_t lockstep_desync_frame(const Lockstep* ls);
  ```
- Packet (little-endian): `"NTM1"` | u32 ack (first frame of the
  receiver's input the sender lacks) | u32 first frame | u8 count (1-8) |
  count × u16 buttons from the first frame | u32 hash frame (`0xFFFFFFFF` =
  none) | u64 hash. Anything else is ignored. A packet starts at the
  other side's ack when it lags by more than 8 frames, so a long burst of
  loss is caught up instead of stalling both sides.
- Frames below `delay` have no buttons pressed on either port. Inputs are
  kept in a ring of 128 frames per port.

- [ ] **Step 1: Failing tests** with a fake transport pair in the test file
  (two queues, with optional drop-every-Nth and N-call delay):
  - `inputs_cross_with_the_set_delay`: delay 2; both sides submit frames
    0-99 with buttons `frame * 7` (port 0) and `frame * 11` (port 1);
    after polling, both report `lockstep_ready` for 0-101 and the same
    `lockstep_input` for both ports; frames 0-1 read 0 on both ports.
  - `not_ready_without_the_remote_input`: one side submits, the other
    doesn't; frame `delay` is not ready.
  - `survives_lost_packets`: every 3rd packet dropped; still all ready and
    equal (redundancy of 8 frames).
  - `matching_hashes_stay_ok` and `different_hashes_report_desync`
    (`NET_DESYNC`, `lockstep_desync_frame` = 60).
  - `silence_for_5_seconds_is_lost`: no packets from the peer, poll at
    `now_ms` 4999 → `NET_OK`, at 5001 → `NET_LOST`.
  - `waiting_side_keeps_resending`: polling without new input sends again
    after 16 ms, not before.
  - `malformed_packets_are_ignored`: packets of 0, 3, 11 bytes, wrong
    magic, count 0 and count 9 change nothing and return `NET_OK`.
  - `late_packets_change_nothing`: a packet for frames 0-7 arriving after
    frame 300 leaves frames 290-300 as they were.
  Run `ctest -R net_lockstep` → fails to build.
- [ ] **Step 2: Implement** `lockstep.c`. Run → pass.
- [ ] **Step 3: Full suite, commit** "Netplay: lockstep engine", push.

### Task 3: UDP sockets

**Files:**
- Create: `src/net/udp.h`, `src/net/udp.c` (in `nativetm_net`; links
  `ws2_32` on Windows)
- Test: `tests/net/test_udp.cpp` (CTest `net_udp`)

**Interfaces:**
- Produces:
  ```c
  typedef struct UdpSocket UdpSocket;
  UdpSocket* udp_open(uint16_t port /*0 = any*/, char* err, size_t cap);
  uint16_t udp_local_port(const UdpSocket* s);
  int udp_set_peer(UdpSocket* s, const char* host, uint16_t port, char* err, size_t cap); /* 0 = ok */
  int udp_send(UdpSocket* s, const uint8_t* data, size_t size);
  int udp_recv(UdpSocket* s, uint8_t* buf, size_t cap); /* non-blocking; 0 if none */
  NetTransport udp_transport(UdpSocket* s);
  void udp_close(UdpSocket* s);
  ```
  A socket with no peer adopts the address of the first packet it receives;
  after that, packets from any other address are dropped. IPv4 only in this
  stage.

- [ ] **Step 1: Failing tests:** `two_sockets_talk_on_localhost` (host on
  port 0, joiner sets peer `127.0.0.1:<host port>`, sends "hi", host
  receives it and replies to the adopted address);
  `opening_a_port_in_use_fails` (second `udp_open` on the same port returns
  NULL with `err` non-empty); `packets_from_strangers_are_ignored` (a third
  socket's packet after adoption never arrives); `unknown_host_is_an_error`
  (`udp_set_peer` with `"no-such-host.invalid"` returns nonzero with `err`).
  Run → fails to build.
- [ ] **Step 2: Implement** `udp.c`. Run → pass.
- [ ] **Step 3: Full suite, commit** "Netplay: UDP sockets", push; confirm
  CI passes on Windows (Winsock) as well.

### Task 4: Online play in the launcher

**Files:**
- Modify: `src/runtime/main_game.c`, `src/runtime/psx_runtime.h` (exit codes),
  `src/runtime/CMakeLists.txt` or the launcher targets (link `nativetm_net`)
- Modify: `tests/CMakeLists.txt`; Create: `tests/net/pair.py`
- Modify: `docs/building.md` (options)

**Interfaces:**
- Consumes: Task 1 `rt_state_hash`; Task 2 `Lockstep` API; Task 3 `UdpSocket`.
- Produces: options `--net-host [PORT]` (default UDP 47631) (controller 1), `--net-join HOST:PORT`
  (controller 2), `--net-delay N` (default 2). In online mode:
  - The local controller is window pad 1 or, with `--input`, the script's
    port-1 column; it is sent as this player's port.
  - Each frame: `lockstep_local_input` for this frame, then poll (sleeping
    1 ms between polls) until `lockstep_ready(frame)`, then both pads are
    set from `lockstep_input`. Every 60 frames the hash is reported.
  - Memory cards: both slots use fresh files
    `<temp dir>/nativetm-online-<pid>-<slot>.mcd`, deleted at exit;
    `--memcard1/2` are ignored, with a note.
  - `NATIVETM_NET_TRACE=1` prints `[net] <frame> <p1 hex4> <p2 hex4>` for
    each frame; `NATIVETM_NET_TEST_POKE=<frame>` flips one RAM byte at that
    frame (tests only).
  - Exits as in the table above.

- [ ] **Step 1: Failing tests** in `pair.py`, run by CTest with the
  `launcher_test` path and `spin.exe` (Task 1), each copy `--headless
  --frames 600`, the host on a free port, each with its own `--input`
  script pressing different buttons:
  - `net_pair_in_sync`: both exit 0 (so no hash ever mismatched), and the
    `[net]` traces are identical line for line, showing each side's own
    script buttons on its own port (host on p1, joiner on p2).
  - `net_pair_desync`: the joiner sets `NATIVETM_NET_TEST_POKE=100`; both
    exit 76 with the desync message naming frame 120.
  - `net_peer_lost`: the joiner is killed at frame 200; the host exits 77
    within 7 seconds.
  - `join_with_nobody_hosting`: exits 77 within 7 seconds.
  Run → fail (options unknown).
- [ ] **Step 2: Implement** in `main_game.c`. Run → pass.
- [ ] **Step 3: Document** the options in `docs/building.md` (Options) with
  an example for two PCs, and that both must use the same disc and NativeTM
  version.
- [ ] **Step 4: Full suite, commit** "Online play from the command line:
  lockstep over UDP with a desync check", push, confirm CI on all three
  systems.

### Task 5: A real game, two copies

Not automated (needs a disc). With the TM1 disc: run a host and a joiner on
this machine with scripted input into a 2-player match for 3000 frames;
both must finish with no desync, and frames dumped from both every 300
frames must be identical. Then the same for TM2, III, 4 and Small Brawl. Any
desync found becomes a runtime bug to fix, test-first, before stage 3.

- [ ] Record the results per game in the README's status table notes.
