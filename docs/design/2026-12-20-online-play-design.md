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
- Public ranked matchmaking first; private invite-code lobbies later.
- Accounts with a public profile, signed in through Discord or GitHub.
- A ranked rating per game with seasons and tiers, XP and levels that unlock
  profile cosmetics, results counted only when both players' copies of the
  game agree.
- Public leaderboards for every matchmaking mode, in the menu and on a web
  page anyone can open.
- Free to run, on the maintainer's Cloudflare account (Workers free tier).
- Works on Windows, macOS and Linux, between any two of them.

## Non-goals

- More than two players in one match, or one full screen per player. The
  games can't do it without rewriting their camera, AI and physics code.
- Rollback netcode (hiding lag by predicting input). Needs save states; a
  later project.
- NativeTM's own passwords or e-mail; chat; friends lists.
- Unlocks that change the games. Progression is cosmetic only, so every
  match stays fair and both copies stay in step.

## Anti-goals

- Sending anything from a player's disc or game code over the network. Only
  controller input, small checksums of game memory, and lobby data travel.
- Showing or sharing anything about a player beyond their profile. The
  Discord or GitHub user id is kept only to recognise the account; it's
  never shown, and NativeTM asks those services for no e-mail or other
  details.
- Ranked results that one player alone can decide.

## Constraints

- Cloudflare Workers carry HTTP and WebSockets only, no UDP.
- Free-tier limits on requests and Durable Object usage: the design keeps
  the per-frame traffic off the Worker whenever a direct connection works.
- Both players must run the same disc (same boot executable and revision),
  the same NativeTM version and the same game-logic settings (CPU speed,
  precise vertices). Renderer and resolution don't matter. Widescreen is
  turned off online for now: it changes the 3D maths results the game
  reads, so two players with different settings would drift apart.
- One new library: Monocypher (encryption, BSD or CC0), in the player and
  the server. UDP sockets are written directly on the system's
  socket API.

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

When the game shows a match result, both PCs report it to the server. A
result counts only when both reports agree; otherwise the match is replayed
once, then voided. **Ranked opens for a game only once its result reader
exists** (TM1 first); players never pick the winner themselves.
*(Maintainer's call.)* Until then the server lists that game's queue as
closed.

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
- **Rating:** Elo, starting at 1000 (see Ranked seasons), updated after every
  agreed ranked 1v1. Leaderboard of the top 100 per game.
- **Modes:** for now, **Ranked** only: public matchmaking into lobbies of
  up to 8, with ratings, seasons, XP and unlocks. Casual matchmaking and
  invite-code lobbies come later. *(Maintainer's call.)*

## Accounts and profiles

- **Sign-in** through Discord or GitHub. The menu's **Sign in** opens the
  browser at the Worker, which sends the player to the chosen service and
  back; the launcher waits for that sign-in to finish by polling the Worker
  with a one-time code, then keeps a session token in the user data folder.
  Scopes: Discord `identify`, GitHub none beyond the public user id. The
  maintainer registers one Discord and one GitHub app; their client ids and
  secrets are Worker secrets.
- **Profile:** a display name picked at first sign-in (3 to 16 letters,
  digits, spaces, `-` and `_`, unique, changeable once a season), an icon, a
  colour and a title from the player's unlocks, level and XP, each game's
  rating and tier, season badges, wins and losses per game and mode, and the
  last 20 matches. Anyone can view a profile, in the menu or on the web.
- **Signing out** deletes the token on that PC. **Delete account** removes
  the profile and its leaderboard entries.
- Playing online needs an account: matchmaking, lobbies and results all
  name a profile.

## Progression

- **XP** for every finished ranked match: 100 for playing it and 50 for
  winning. Reaching the bracket's final adds 100, winning it 200. The day's
  first win (UTC) adds 150, each further win in a row 25 up to 100, and
  beating someone rated 100 or more higher 50. Leaving a match earns nothing,
  and a match with no agreed result counts for nobody.
- **Milestones** add to that: 300 XP for the tenth match of a season, which
  gives a rank; 200 for each higher tier, once a season; 100 for the day's
  third match; and 75 for a win after three losses in a row or more.
- **Rank rewards:** a title for each tier, and a colour from Gold up, kept for
  good once reached. Profiles count the lobbies a player has won.
- **Levels:** level n to n+1 takes 500 + 100 × n XP. No cap.
- **Unlocks:** every level unlocks something cosmetic: profile icons,
  colours, titles, and frames around the name in lobbies and leaderboards.
  The unlock list is data on the Worker, so new ones can be added without
  a release.

**Changed on 2026-12-23: one ranked queue, a random game and level.** Players
no longer queue for a game. The server draws a game both players have and one
of its levels for every match, NativeTM goes through the menus by itself, and
players choose only their car. Ranked has one rating and one board; ratings
from the per-game queues stay readable (`ranked:<game>`). A lobby forms from
players who share at least one game.

## Matchmaking by skill

- A lobby is made of players with ratings close to each other. How far apart
  they may be depends on whoever in it has waited longest: 150 points at
  first, 350 when the queue's wait is over (60 seconds, after which 4 players
  are enough), then wider, and anyone after twice that wait. With few players
  online, people still get a match.
- Among the lobbies possible it takes the largest, then the closest in rating.
- A player who hasn't been placed yet counts 40 points higher for each win in
  a row, up to five, as their rating hasn't caught up with them.
- The menu shows the ratings being searched and how many others fit.

## Ranked seasons

- **Seasons** of three months. Ratings are Elo, starting at 1000. K is 48 for
  a player's first ten matches of the season, then 32, and 24 from 1700 up;
  each side moves by their own. Against someone a player has already beaten
  three times in the last day it is halved, and after five wins quartered, so
  friends can't trade a rating upwards. Every win is worth at least 1, and
  nobody falls below 100.
- **Tiers** from rating: Bronze below 900, Silver 900, Gold 1100, Platinum
  1300, Diamond 1500, Champion 1700 and up. A player is placed (shown with a
  tier and on the ranked board) after 10 ranked matches in the season. The menu
  splits each tier but Champion in three divisions, III to I, for show only.
- **Season end:** each player gets a badge for the highest tier reached,
  and ratings soft-reset to 1000 + (old − 1000) / 2.

## Friends, messages and pictures

- The menu keeps one line open to the server (`NativeTM --people`, a process of
  its own), so messages and invitations arrive while it is open.
- Players find each other by part of a name, ask to be friends, write to each
  other, block and report. A blocked player isn't told; they just never see the
  other one online. Strangers can send three messages before an answer.
- Everyone can open anyone's profile, from the Friends tab or a leaderboard.
  Whether someone is online, and when they last were, is for friends only.
- A profile picture is any PNG, JPG or GIF. The server keeps the file exactly
  as uploaded, up to its size limit (16 MB unless the server's settings say
  otherwise); each PC decodes it in that separate process and shows its middle
  square. Without one, a profile shows the player's first letter.
- A friendly match is one match by invitation, on a random game and level. It
  never touches a rating. The first five a day earn 40 XP, 50 for a win.

## Leaderboards

Public, in the menu and at the Worker's `/leaderboards` web page, with no
sign-in needed to look:

- **Ranked** per game: the current season by rating, plus past seasons.
- **Level:** everyone by XP.
- Top 100 on each, with the player's own position shown when signed in.

## The menu

A new **Online** category in the menu:

- **Find a match** (per game with a disc ready): joins the ranked queue.
- **Create a lobby** / **Join a lobby** by invite code: later, not in the first release.
- **Lobby screen**: players and their ping, the bracket, Start (host),
  Watch, Leave.
- **Leaderboards** for every mode, with the player's own rank.
- **Profile:** your own, editable (icon, colour, title); others' from lobbies
  and leaderboards.
- **Sign in** / **Sign out**, and **Online** on/off in its settings.

## The server (Cloudflare Worker)

TypeScript, in `server/`, deployed by a GitHub workflow with the
maintainer's `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID` secrets.

- **Durable Objects** (SQLite storage, free tier): `Queue` per game and
  version, `Lobby` per lobby (players, bracket, match state, WebSocket hub
  for lobby events and the relay), `Ladder` per game (ratings, leaderboard),
  `Accounts` (profiles, sign-ins, session tokens, XP and unlocks),
  `Seasons` (season dates and end-of-season resets, run by a Cron
  Trigger).
- **HTTP API** for sign-in, profiles, joining, leaving, results and the
  leaderboards; the public leaderboard and profile pages; one
  **WebSocket** per player while in a lobby for live updates, address
  exchange and, when needed, relayed input.
- Rate limits per key, input checks on every request.

## Interim hosting with playit.gg

Until the Cloudflare Worker is deployed, the maintainer runs the server on
their own PC and makes it reachable through one playit.gg UDP tunnel (the
free plan's kind):

| Port | Protocol | What uses it | Tunnel |
| --- | --- | --- | --- |
| 47631 | UDP | `nativetm-server`: accounts, matchmaking, lobbies, leaderboards, and the input relay; also the default port for direct `--net-host` | playit.gg UDP tunnel |
| 47632 | TCP | Sign-in callback, on the player's own PC at 127.0.0.1 only | none |

- `nativetm-server` is a native program in the repo. Everything it does
  goes over UDP port 47631: requests and replies (sign-in, profiles,
  joining a queue, results, leaderboard pages), lobby events, and relayed
  input, each as small datagrams.
- **Reliability:** requests carry an id and are resent until answered
  (every 250 ms, up to 5 s); the server remembers recent answers, so a
  resent request gets the same answer instead of running twice. Lobby
  events are numbered and acknowledged, so none are lost or applied out of
  order. Input uses the lockstep packets as they are.
- **Encryption:** every session starts with a key exchange (X25519) against
  the server's fixed public key, and everything after is sealed with
  XChaCha20-Poly1305, both from Monocypher (two small source files, BSD or
  CC0). Session tokens never travel in the clear, and a fake server can't
  read them. The public key ships next to the address. *(Builder's call:
  simpler over our own UDP messages than DTLS from Mbed TLS.)*
- **Storage:** the server keeps accounts, ratings, XP, unlocks, seasons and
  match history in memory and saves them to one file next to it after every
  change (written to a temporary file, then renamed over the old one, so a
  crash never leaves half a file). *(Builder's call: enough for this
  player count, with no database library.)*
- **Sign-in exchange:** the server trades a Discord or GitHub sign-in code
  for the user id by running `curl` (built into Windows 10 and later, macOS
  and Linux), the same way the launcher's updater does.
- **Size:** every datagram stays under 1200 bytes; leaderboards come in
  pages of 20.
- With a self-hosted server, input goes through the server's relay when two
  players can't reach each other directly, since only the server has a
  public address.
- Discord and GitHub sign-in sends the browser back to
  `http://127.0.0.1:47632/callback` on the player's own PC, which needs no
  tunnel. The server then trades the code with Discord or GitHub over its
  own outgoing connection, which needs none either.
- **Not available while self-hosted:** the public leaderboard web page,
  since a web page needs TCP. Leaderboards stay public to everyone in the
  menu, signed in or not; the web page arrives with the Worker.
- **The server's address is private.** It is never written in the
  repository, the docs or anything the launcher shows. Release builds get it
  from a GitHub Actions secret (`NATIVETM_SERVER`) when they're built;
  builds from source have no server unless one is given in the player's own
  settings file. Players' copies still connect to it, so someone watching
  their own network traffic could see it: it's kept out of sight, not
  secret. Moving to the Worker later only changes that secret.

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
3. STUN and hole punching, server relay fallback; two-player lobbies.
4. Lobbies of up to 8 with brackets and spectating.
5. Result readers, game by game (TM1 first).
6. Accounts: Discord and GitHub sign-in, profiles.
7. Ranked matchmaking queue, ratings, XP, levels and unlocks.
8. Seasons, tiers and the public leaderboards (menu and web page).

## Calls made while writing this up

- Monocypher as the one new library;
  sign-in returns to a tiny listener on 127.0.0.1:47632 in the launcher.
- The higher seed is controller 1 and drives the game's menus.
- Online matches use the game's default logic settings and the frame limit,
  whatever the player's own settings say; display settings stay the
  player's.
- One `Accounts` Durable Object keeps display names unique.
- The XP amounts, level curve, tier thresholds and reset formula above.

## Left to the builder

Packet formats, file layout under `server/` and `src/net/`, the hash
function, STUN server list, exact menu wording and the lobby screen's look,
timeouts other than those above.
