# Online play, matchmaking and ranked brackets

## Intent

Let people play the Twisted Metal games against each other over the internet
from the NativeTM menu: friends through an invite code, strangers through
public matchmaking, and ranked play with a rating and leaderboard per game.

The games themselves only take two players (one console, two controllers,
split screen). Online play keeps the games exactly as they are and builds the
larger structure around them: a **lobby of up to 8 players** plays a
**single-elimination bracket of 1v1 matches**, each match being the game's own
two-player mode.

## Goals

- Online 1v1 for all five games, with the original game logic.
- Lobbies of 2 to 8 players, run as a 1v1 bracket.
- Private lobbies by invite code (unranked), public matchmaking (ranked).
- A rating per game, a leaderboard in the menu, results counted only when
  both players' copies of the game agree.
- Free to run, on the maintainer's Cloudflare account (Workers free tier).
- Works on Windows, macOS and Linux, between any two of them.

## Non-goals

- More than two players in one match, or one full screen per player. The
  games can't do it without rewriting their camera, AI and physics code.
- Rollback netcode (hiding lag by predicting input). Needs save states; a
  later project.
- Accounts with passwords or e-mail, chat, friends lists.

## Anti-goals

- Sending anything from a player's disc or game code over the network. Only
  controller input, small checksums of game memory, and lobby data travel.
- Sending anything that identifies the player beyond the display name they
  choose and a random key NativeTM makes.
- Ranked results that one player alone can decide.

## Constraints

- Cloudflare Workers carry HTTP and WebSockets only, no UDP.
- Free-tier limits on requests and Durable Object usage: the design keeps
  the per-frame traffic off the Worker whenever a direct connection works.
- Both players must run the same disc (same boot executable and revision),
  the same NativeTM version and the same game-logic settings (CPU speed,
  precise vertices). Renderer, resolution and widescreen don't matter.
- One new library in the player: Mbed TLS (Apache-2.0), for the encrypted
  WebSocket to the Worker. UDP sockets are written directly on the system's
  socket API. *(Builder's call: the player has no TLS today, and the
  updater's use of `curl` can't hold a live two-way connection.)*

## Approaches considered

1. **Direct UDP between the two PCs, the Worker relaying when that fails
   (chosen).** Each PC learns its public UDP address from a public STUN
   server; the Worker swaps the addresses and both PCs send to each other at
   once to open their routers (hole punching). When that fails within a few
   seconds, the match's input goes through the Worker over a WebSocket. Free,
   no new libraries, lowest lag for most matches.
2. **WebRTC with Cloudflare's TURN relay.** Better at getting through
   routers, but a large library to build on three systems and relay keys to
   manage.
3. **Everything through the Worker.** Simplest, but every match is laggier
   and the free tier would run out after a few dozen matches a day.

## How a match runs (netplay)

- **Lockstep with input delay.** Both PCs run the same game. Each frame,
  every PC sends its own controller state for frame `f + D` and waits until
  it has both players' input for frame `f`. `D` is picked from the measured
  round trip at the start (2 frames on a good connection, up to 8), and stays
  fixed for the match.
- **Ports.** The lobby assigns who is controller 1 (the higher seed) and who
  is controller 2;
  each PC reads its local controller and the remote one arrives over the
  network. Controller 1 drives the game's menus.
- **Same start.** Both PCs start the game fresh from boot with the game's
  default game-logic settings (whatever the players chose in Settings: CPU
  speed and precise vertices are fixed online, and the frame limit is always
  on),  an empty temporary memory card in both slots (never the player's
  own cards) and the same frame counter, so their memory stays identical.
- **Desync check.** Every 60 frames each PC sends a 64-bit hash of guest RAM
  (and the CPU registers). A mismatch ends the match as "out of sync": no
  result, and the log says at which frame. This also stops cheating by memory
  editing, since an edited copy no longer matches.
- **Disconnects.** No input for 5 seconds ends the match; in ranked play the
  player who stopped sending loses.
- **Packets.** UDP, each packet carrying the last 8 frames of input
  (redundancy instead of resends), plus the latest hash. A packet is a few
  dozen bytes; 60 a second each way.

## Results

A per-game **result reader**, set in the game's config file, says where in
memory the game keeps the state of a two-player match: whether a match is
running, and which player won when it ends. Finding these addresses is
per-game investigation work, done for each game in turn.

When the game shows a match result, both PCs report it to the Worker. A
result counts only when both reports agree; otherwise the match is replayed
once, then voided. A lobby with no result reader for its game can still be
played, unranked, with players picking the winner by agreement.

## Lobbies and brackets

- A lobby holds 2 to 8 players for one game. Its host (the first player, or
  the Worker for matchmaking) starts the bracket.
- **Single elimination**, seeded by rating (random in unranked lobbies), with
  byes to fill up to the next power of two. 8 players play 7 matches over 3
  rounds; all matches of a round run at the same time.
- A **match** is one game of the game's two-player mode, winner advances.
  (Best-of-three is a possible later setting.)
- Players between matches see the bracket, who is playing whom, and can
  **watch** a running match: a spectator gets both players' input from the
  start of that match and runs the game too, a few frames behind. No video is
  sent. Spectators can only watch from a match's start.
- The lobby ends with final standings (winner, runner-up, semi-finalists).

## Matchmaking and ranked

- **Queue** per game, disc revision and NativeTM version. The Worker fills a
  lobby when 8 players are waiting, or starts one with 4 or more after 60
  seconds, preferring players with close ratings.
- **Rating** per game: Elo with K = 32, start 1000, updated after every
  agreed ranked 1v1. Leaderboard of the top 100 per game.
- **Identity:** on first online use the player picks a display name (3 to 16
  letters, digits, spaces, `-` and `_`, unique) and the Worker issues a random
  secret token, kept in the user data folder and sent with every request over
  the encrypted connection. Losing the token file loses the rating; that's
  accepted. *(Builder's call: a server-issued token instead of a key pair,
  so the player needs no signing code.)*

## The menu

A new **Online** category in the menu:

- **Find a match** (per game with a disc ready): joins the ranked queue.
- **Create a lobby**: shows a 6-letter invite code. **Join a lobby**: types
  one in.
- **Lobby screen**: players and their ping, the bracket, Start (host),
  Watch, Leave.
- **Leaderboard** per game, with the player's own rank.
- **Online name** and **Online** on/off in its settings.

## The server (Cloudflare Worker)

TypeScript, in `server/`, deployed by a GitHub workflow with the
maintainer's `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID` secrets.

- **Durable Objects** (SQLite storage, free tier): `Queue` per game and
  version, `Lobby` per lobby (players, bracket, match state, WebSocket hub
  for lobby events and the relay), `Ladder` per game (ratings, leaderboard),
  `Names` (display names and tokens).
- **HTTP API** for joining, leaving, results and the leaderboard; one
  **WebSocket** per player while in a lobby for live updates, address
  exchange and, when needed, relayed input.
- Rate limits per key, input checks on every request.

## Testing

- Determinism: two copies of a game run with the same scripted input on
  different machines (CI's Windows, macOS and Linux) must give the same RAM
  hash every 60 frames.
- Netplay core: two copies in one test, connected over local UDP and over a
  fake relay, with packet loss and delay injected; hashes must match.
- Server: unit tests for brackets, ratings, queue and lobby state (Vitest
  with Cloudflare's Workers test pool), run in CI.
- Bracket and protocol logic in the player: unit tests without a network.

## Order of work

1. Determinism check across systems (hash over frames, CI job).
2. Netplay core: lockstep over UDP between two local copies, desync check.
3. STUN and hole punching, Worker relay fallback; invite-code lobbies with
   two players, unranked.
4. Lobbies of up to 8 with brackets and spectating.
5. Result readers, game by game (TM1 first).
6. Matchmaking queue, identity, ratings and leaderboard; ranked play.

## Calls made while writing this up

- Mbed TLS as the one new library, and server-issued tokens for identity.
- The higher seed is controller 1 and drives the game's menus.
- Online matches use the game's default logic settings and the frame limit,
  whatever the player's own settings say; display settings stay the
  player's.
- One `Names` Durable Object keeps display names unique.

## Left to the builder

Packet formats, file layout under `server/` and `src/net/`, the hash
function, STUN server list, exact menu wording and the lobby screen's look,
timeouts other than those above.
