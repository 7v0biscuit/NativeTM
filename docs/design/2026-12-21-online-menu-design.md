# Online section of the NativeTM menu

## Why

Online play, ranked lobbies, profiles and leaderboards all work today, but
only as command-line options. Players should reach them from the menu, the
same way they start a game.

## What the player sees

A new **Online** category between Saves and System.

- **Build without a server** (no `NATIVETM_SERVER` secret): one row,
  "Online isn't available in this build".
- **Signed out:** *Sign in with Discord*, *Sign in with GitHub*, *Leaderboards*.
- **Signed in:**
  - *Profile*: name, level and XP in its detail line. Opens a panel with
    the profile's rows (level, ratings and tiers, badges, recent matches).
  - *Ranked: <game>* for each game: the detail says "Find a ranked match",
    "Needs your disc image" or "Ranked not open yet" (no result reader in
    the game's settings).
  - *Leaderboard: Level* and *Leaderboard: <game>* for each game open for
    ranked: one row per board, each opening its page (changed from one row
    with left and right to switch: simpler to reach, same boards).
  - *Sign out*.
- **Lobby panel** while queued or in a lobby: the latest lobby, bracket and
  match lines, with **Leave** on Back. Each match opens the game window as
  usual; when it closes the panel shows the result line.

The server's address never appears anywhere; messages say "the NativeTM
server".

## Approaches

1. **Menu runs the existing online commands as child processes (chosen).**
   The menu starts NativeTM itself with `--sign-in`, `--profile`,
   `--leaderboard`, `--sign-out` or `--ranked`, reads the rows it prints,
   and shows them. Reuses the tested client code, keeps the menu's thread
   free, and a stuck request can't freeze the menu.
2. Link the online client into the menu and call it directly. Needs a
   second, structured copy of every flow (sign-in waits on the browser,
   ranked owns a loop that starts match copies). More code for no gain
   the player would see.
3. Leave ranked on the command line and add only profile and leaderboards.
   Misses the main point.

## Decisions

- The player handles online commands that need no game (`--sign-in`,
  `--sign-out`, `--profile`, `--profile-set`, `--leaderboard`) itself,
  without a disc. Online data (the sign-in token) defaults to an `online`
  folder in the user data folder.
- `--ranked` runs through `--play-plugin` like a game. Match copies started
  by it keep the game: the player passes the plugin's path to its child in
  `NATIVETM_PLAY_PLUGIN`, and the ranked client puts `--play-plugin <path>`
  back after its own path when it starts a copy.
- Signed in means the saved token file exists; the profile row's detail is
  filled from `--profile` in the background.
- A game is shown as ranked-open when its settings have a result reader;
  the server still decides, and its refusal is shown in the lobby panel.

## Not now

Creating or joining a lobby by invite code, watching matches, editing the
profile's icon, colour and title from the menu (`--profile-set` still works).
