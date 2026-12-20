# Ranked matchmaking server Implementation Plan

**Goal:** `nativetm-server`, the self-hosted server for ranked 8-player
matchmaking over one UDP port, with Discord and GitHub sign-in, profiles,
ratings, XP, levels, unlocks, seasons and leaderboards, plus the launcher's
command-line side (`--sign-in`, `--ranked`, `--leaderboard`, `--profile`).
The menu's Online category is the next plan.

**Architecture:** A C library `src/online/` holds what both sides share:
message encoding, the encrypted session (Monocypher), and reliable requests
over UDP. `tools/server/` is the server: config, saved state, ranking maths,
sign-in, queue, lobbies, brackets, input relay and results. The launcher
(`src/runtime/main_game.c`) gains the client options and plays bracket
matches through the server's relay with the existing lockstep engine. Each
game's config gains a result reader; ranked opens for a game only when it
has one.

**Tech Stack:** C11 (shared library, launcher), C++17 (server), Monocypher
4.0.2 via FetchContent from GitHub, Python 3 for end-to-end tests, `curl`
for the server's sign-in exchange.

**Spec:** `docs/design/2026-12-20-online-play-design.md`

## Global Constraints

- The server's address and public key never appear in the repository, the
  docs, logs or anything the launcher shows. Release builds take them from
  the GitHub Actions secrets `NATIVETM_SERVER` and `NATIVETM_SERVER_KEY`;
  messages say "the NativeTM server".
- Everything goes over one UDP port, default 47631. Every datagram ≤ 1200
  bytes. The sign-in callback is TCP on 127.0.0.1:47632, on the player's PC.
- Requests resend every 250 ms for up to 5 s; the server answers a resent
  request from its cache of recent answers.
- Ranked only, lobbies of up to 8: a lobby starts at 8 queued players, or
  with 4 or more after 60 s; single elimination seeded by rating, byes up to
  the next power of two; all matches of a round at once.
- Elo K = 32, start 1000. XP: 100 per finished match, +50 for a win, +200
  for winning the bracket or +100 for reaching the final; nothing for a
  desync or lost match. Level n → n+1 takes 500 + 100 × n XP.
- Tiers: Bronze < 900, Silver 900, Gold 1100, Platinum 1300, Diamond 1500,
  Champion 1700+; placed after 10 ranked matches in a season. Seasons start
  1 January, 1 April, 1 July, 1 October (UTC); at the end each player gets a
  badge for the highest tier reached and rating → 1000 + (old − 1000) / 2.
- A result counts only when both players' result readers agree; otherwise
  the match is replayed once, then voided. Ranked is closed for a game with
  no result reader.
- Names: 3 to 16 of letters, digits, space, `-`, `_`; unique ignoring case;
  changeable once a season.
- Discord scope `identify`; GitHub no scopes. No e-mail or other details are
  asked for or stored.
- No AI-related names anywhere; commits by ii7v0biscuit, no trailers.

## Review Focus

- A player who disconnects mid-match: the other player wins by forfeit,
  ratings and XP update as a normal result, and the lobby carries on.
- A player who disconnects between matches: forfeits their next match; a
  lobby left with one player ends with that player as winner.
- The server restarting: running lobbies are gone; clients get "the NativeTM
  server restarted" and return to the queue; saved accounts and ratings are
  intact.
- Two players reporting different winners: one replay, then void, no rating
  change; a second disagreement from the same pair is logged.
- A name that differs only by case from an existing one is refused.

---

### Task 1: Shared messages and encrypted sessions

**Files:**
- Create: `src/online/CMakeLists.txt` (library `nativetm_online`, C, links
  `monocypher` built from FetchContent `LoupVaillant/Monocypher` tag `4.0.2`)
- Create: `src/online/wire.h`, `src/online/wire.c`, `src/online/session.h`,
  `src/online/session.c`
- Test: `tests/online/test_wire.cpp` (`online_wire`),
  `tests/online/test_session.cpp` (`online_session`)

**Interfaces:**
- Produces:
  ```c
  /* A message: u8 type | u32 request id | fields, each u8 tag | u16 length | bytes. */
  typedef struct { uint8_t type; uint32_t id; uint8_t buf[1100]; size_t len; } OnMsg;
  void on_msg_init(OnMsg* m, uint8_t type, uint32_t id);
  int on_put_u32(OnMsg* m, uint8_t tag, uint32_t v);   /* 0 = ok, -1 = full */
  int on_put_str(OnMsg* m, uint8_t tag, const char* s);
  int on_put_bytes(OnMsg* m, uint8_t tag, const uint8_t* p, size_t n);
  int on_get_u32(const OnMsg* m, uint8_t tag, uint32_t* out);  /* 1 = found */
  int on_get_str(const OnMsg* m, uint8_t tag, char* out, size_t cap);
  int on_get_bytes(const OnMsg* m, uint8_t tag, uint8_t* out, size_t cap, size_t* n);
  size_t on_encode(const OnMsg* m, uint8_t* out, size_t cap);
  int on_decode(const uint8_t* p, size_t n, OnMsg* m);         /* 0 = ok */

  typedef struct OnSession OnSession;  /* one per client on the server */
  void on_keypair(uint8_t secret[32], uint8_t public_key[32], const uint8_t seed[32]);
  /* Client: builds the opening datagram (ephemeral public key + sealed hello). */
  OnSession* on_client_open(const uint8_t server_public[32], uint8_t* out, size_t* n);
  /* Server: accepts an opening datagram; NULL if it doesn't open. */
  OnSession* on_server_accept(const uint8_t server_secret[32], const uint8_t* in, size_t n);
  size_t on_seal(OnSession* s, const uint8_t* plain, size_t n, uint8_t* out, size_t cap);
  int on_open(OnSession* s, const uint8_t* in, size_t n, uint8_t* plain, size_t cap); /* bytes or -1 */
  void on_session_free(OnSession* s);
  ```
  Sealed datagram: `"NTS1"` | u64 nonce counter | ciphertext | 16-byte tag
  (XChaCha20-Poly1305, key from X25519 + BLAKE2b, nonce = counter, one key
  per direction). A counter not above the last one accepted is refused.

- [ ] **Step 1: Failing tests:** `fields_round_trip`, `unknown_tags_are_skipped`,
  `full_message_refuses_more`, `truncated_input_is_refused` (wire);
  `client_and_server_agree`, `tampered_byte_is_refused`,
  `replayed_datagram_is_refused`, `wrong_server_key_cannot_open` (session).
  Run → fails to build.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Full suite, commit** "Online: messages and encrypted sessions", push.

### Task 2: Reliable requests over UDP

**Files:**
- Create: `src/online/request.h`, `src/online/request.c`
- Test: `tests/online/test_request.cpp` (`online_request`)

**Interfaces:**
- Consumes: Task 1 `OnMsg`, `OnSession`; `NetTransport` from `src/net/lockstep.h`.
- Produces:
  ```c
  typedef struct OnClient OnClient;
  OnClient* on_client_new(const NetTransport* t, const uint8_t server_public[32]);
  /* Sends and resends every 250 ms until answered or 5 s pass. 0 = answered. */
  int on_request(OnClient* c, const OnMsg* req, OnMsg* reply, uint64_t (*now_ms)(void), void (*sleep_ms)(unsigned));
  /* Events the server pushes (lobby updates, relayed input), acknowledged automatically. */
  int on_poll_event(OnClient* c, OnMsg* ev, uint64_t now_ms);  /* 1 = got one */
  void on_client_free(OnClient* c);
  /* Server side: remembers the last 64 answers per session, keyed by request id. */
  typedef struct OnAnswerCache OnAnswerCache;
  ```
  Events carry a sequence number; the client acknowledges each and applies
  them in order once; the server resends unacknowledged events every 250 ms.

- [ ] **Step 1: Failing tests** over the fake lossy transport from
  `tests/net/test_lockstep.cpp` (move its `Pipe` into
  `tests/net/fake_net.h`): `answer_arrives_despite_loss`,
  `resent_request_runs_once`, `gives_up_after_5_seconds`,
  `events_arrive_once_and_in_order`.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Full suite, commit** "Online: reliable requests and events", push.

### Task 3: Ranking maths

**Files:**
- Create: `tools/server/rank.h`, `tools/server/rank.cpp`
- Test: `tests/server/test_rank.cpp` (`server_rank`)

**Interfaces:**
- Produces:
  ```cpp
  struct EloChange { int winner, loser; };
  EloChange elo(int winner_rating, int loser_rating);     // K = 32, rounded
  int xp_for_match(bool won, int bracket_place);          // place 1 = winner, 2 = final, else 0
  int level_for_xp(long long xp);                         // level 1 at 0 XP
  long long xp_for_level(int level);                      // total XP to reach it
  enum class Tier { None, Bronze, Silver, Gold, Platinum, Diamond, Champion };
  Tier tier_for(int rating, int matches_this_season);
  int season_reset(int rating);                           // 1000 + (r - 1000) / 2
  int season_of(int64_t unix_seconds);                    // 0 = preseason, 1 from 2027-01-01
  ```
- [ ] **Step 1: Failing tests:** `equal_ratings_move_16`, `upset_moves_more`,
  `xp_matches_the_table` (lose 100, win 150, win the bracket 350, lose the
  final 200), `levels_follow_500_plus_100n`, `tiers_and_placement`,
  `reset_halves_the_distance_to_1000`, `seasons_start_each_quarter`
  (season 1 = 2027-01-01 to 2027-03-31; dates before it are season 0, the
  preseason).
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Server: ranking maths", push.

### Task 4: Server skeleton: config, key, saved state

**Files:**
- Create: `tools/server/CMakeLists.txt` (`nativetm-server`), `tools/server/main.cpp`,
  `tools/server/config.{h,cpp}`, `tools/server/store.{h,cpp}`
- Test: `tests/server/test_store.cpp` (`server_store`), `tests/server/hello.py`
  (`server_hello`)

**Interfaces:**
- Produces: `nativetm-server [--config FILE] [--now UNIX_SECONDS]`. Config is
  `key = value` lines: `port` (47631), `data` (`nativetm-server.dat`), `key`
  (`nativetm-server.key`, made on first run), `discord_client_id`,
  `discord_client_secret`, `github_client_id`, `github_client_secret`,
  `auth_url_base` (default the real providers; tests point it at a fake).
  On start it prints `[server] public key <64 hex>` and `[server] ready on
  UDP port N` — and never its public address, which it doesn't know.
  `--now` fixes the clock for tests.
  ```cpp
  struct Account { uint64_t id; std::string provider, provider_user, name;
                   int icon, colour, title; long long xp; int name_season;
                   std::map<std::string, GameStats> games; std::vector<Badge> badges;
                   std::deque<MatchRecord> history; /* last 20 */ };
  class Store { public: bool load(const std::string& path, std::string& err);
                bool save(std::string& err);   /* temp file + rename */ ... };
  ```
  Message type 1 `hello` → reply with field season (u32) and the list of
  games whose ranked queue is open.
- [ ] **Step 1: Failing tests:** `save_and_load_round_trip`,
  `save_replaces_the_file_whole` (a leftover `.tmp` from a crash is ignored
  on load), `names_are_unique_ignoring_case`; `server_hello` starts the
  server with a temp config on a free port, sends a sealed `hello` with the
  printed key, and checks the season.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Server: config, key and saved state", push.

### Task 5: Sign-in and profiles

**Files:**
- Create: `tools/server/auth.{h,cpp}`, `src/online/signin.{h,c}` (the
  127.0.0.1:47632 listener), `tests/server/fake_oauth.py`,
  `tests/server/signin.py` (`server_signin`)
- Modify: `tools/server/main.cpp`, `src/runtime/main_game.c`

**Interfaces:**
- Produces: launcher `--sign-in discord|github`: opens the browser at the
  provider's authorize URL (client id from the server's `hello` reply,
  redirect `http://127.0.0.1:47632/callback`, random `state`), waits up to 5
  minutes for the callback, sends the code in message type 2 `sign_in`, and
  saves the returned token to `online.dat` in the user data folder. With
  `NATIVETM_SIGNIN_URL_ONLY=1` it prints the URL instead of opening a
  browser. First sign-in asks for a name on the command line (`--name NAME`
  for tests). The server exchanges the code with `curl` and keeps only the
  provider's user id.
  Messages: 3 `profile_get` (by name or own), 4 `profile_set` (name, icon,
  colour, title; unlocks checked), 5 `sign_out`, 6 `delete_account`.
- [ ] **Step 1: Failing test** `server_signin`: fake provider (authorize
  redirects straight to the callback with a code; token and user endpoints
  answer fixed JSON), sign in, pick a name, get the profile; a second
  sign-in with the same provider user returns the same account; a taken
  name is refused; an unlocked icon is refused.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Sign-in through Discord and GitHub, and profiles", push.

### Task 6: Result readers

**Files:**
- Modify: `tools/recomp/config.*` and the emitter's header output, the
  runtime (`src/runtime/result.{h,c}`), `tests/programs/programs.cpp`
  (new `duel` program), game configs gain a commented `[result]` example
- Test: `tests/runtime/test_result.cpp` (`runtime_result`)

**Interfaces:**
- Produces: game config
  ```toml
  [result]
  over = "u8 0x801F0000 == 1"     # the match has ended
  winner = "u8 0x801F0001"        # 1 = controller 1 won, 2 = controller 2
  ```
  `rt_result_poll()` → `RT_RESULT_NONE`, `RT_RESULT_P1`, `RT_RESULT_P2`;
  `GAME_HAS_RESULT_READER` is 0 when the config has none. The `duel` test
  program ends a match at frame 300, the winner being the controller that
  pressed Cross more often.
- [ ] **Step 1: Failing tests:** reading each width (u8, u16, u32), a
  missing section gives no reader, `duel` through the launcher reports the
  right winner.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Result readers in game configs", push.

### Task 7: Ranked queue, lobbies, brackets and relay

**Files:**
- Create: `tools/server/lobby.{h,cpp}`, `tools/server/relay.{h,cpp}`,
  `tests/server/ranked.py` (`server_ranked_8`, `server_ranked_4_after_wait`,
  `server_forfeit`, `server_disagree`)
- Modify: `tools/server/main.cpp`, `src/runtime/main_game.c`

**Interfaces:**
- Produces: launcher `--ranked`: signs in with the saved token, sends 7
  `queue_join` (game id, disc revision, NativeTM version), waits for events
  (lobby formed, bracket, your match), runs each match from boot with a
  fresh lockstep session whose packets go to the server as message type 20
  `relay` and come back as events, reports type 8 `match_result` from the
  result reader, and prints the final standings. The server relays input
  between the two players of each match without looking inside it.
  `--queue-wait N` shortens the 60 s wait (tests).
- [ ] **Step 1: Failing tests** with the `duel` program and 8 (or 4)
  headless copies, each with an input script so the winners are known:
  standings match the scripts; ratings, XP, levels and match history change
  exactly as Task 3 says; a copy killed mid-match loses by forfeit; two
  copies whose readers disagree (test env var flips one) replay, then void.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Ranked matchmaking: queue, lobbies, brackets and relay", push.

### Task 8: Leaderboards, seasons and unlocks

**Files:**
- Create: `tools/server/unlocks.txt` (the unlock list: level → kind, id, name),
  `tests/server/boards.py` (`server_boards`)
- Modify: `tools/server/main.cpp`, `src/runtime/main_game.c`

**Interfaces:**
- Produces: message 9 `leaderboard` (board `ranked:<game>` or `level`,
  season, page of 20) and launcher `--leaderboard ranked:tm1|level
  [--season N] [--page N]`, `--profile [NAME]`, which print plain tables. At
  a season boundary (checked on every request and once a minute) the server
  gives badges and resets ratings.
- [ ] **Step 1: Failing test** `server_boards`: after a test bracket, the
  ranked board lists players by rating, unplaced players (< 10 matches) are
  left off the ranked board but on the level board; moving `--now` past a
  season start resets ratings and gives badges; past seasons stay readable.
- [ ] **Step 2: Implement.** Run → pass.
- [ ] **Step 3: Commit** "Leaderboards, seasons and unlocks", push.

### Task 9: Release wiring and the server guide

**Files:**
- Modify: `.github/workflows/release.yml` (pass `NATIVETM_SERVER`,
  `NATIVETM_SERVER_KEY` secrets as CMake values; package `nativetm-server`
  too), `CMakeLists.txt` (`NATIVETM_SERVER`, `NATIVETM_SERVER_KEY` cache
  values, empty by default)
- Create: `docs/online-server.md` (running the server, the playit.gg UDP
  tunnel to 47631, registering the Discord and GitHub apps with redirect
  `http://127.0.0.1:47632/callback`, adding the two GitHub secrets)

- [ ] **Step 1:** A check in CI that the built launcher binaries contain
  no address when the secrets are absent, and the release job fails if a
  secret is set but not a key, or the other way round.
- [ ] **Step 2: Commit** "Release builds get the server from secrets; server guide", push.
