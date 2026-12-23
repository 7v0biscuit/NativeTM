# Running the NativeTM server

`nativetm-server` runs ranked online play: sign-in, profiles, the ranked
queues, lobbies of up to 8 players with 1v1 brackets, the input relay for
every match, ratings, seasons, XP, unlocks and leaderboards. Everything goes
over **one UDP port, 47631**, so it can run on your own PC behind a
[playit.gg](https://playit.gg) UDP tunnel, with no other ports opened.

Release downloads include it in the `server` folder, with this guide and
`unlocks.txt`. To build it from source, build the `nativetm-server` target
(see [building.md](building.md)).

## Starting it

Double-click **Start-Server** in the download's `server` folder (on Linux and
macOS, `nativetm-server`). There is nothing to type and no file to edit. It
starts the server, starts playit.gg if that isn't running, checks that players
can get in, and says **ONLINE**. Leave the window open while people play.

Players can then make accounts with a name and a password, and all five games
are open for ranked.

- **You had a server before:** the new download looks for its folder (beside
  the download, in the folders above it, and on the Desktop or in Downloads or
  Documents) and carries on there, with the same
  key, accounts and settings. If it can't find it, it says so: copy
  `nativetm-server.key`, `nativetm-server.dat` and everything else from the old
  folder next to the new program.
- **playit.gg** has to be installed on the same machine, and signed in to the
  account that has the NativeTM tunnel. That is needed once. If the window says
  `NOT ONLINE`, it also says what to look at, and keeps trying by itself.
- **Only one server runs at a time.** A second one says the first is already
  running.

The rest of this guide is for changing something, for a first server of your
own, or for running it around the clock.

## 1. Settings

The first start writes `server.conf` next to the server's other files. Restart
the server after changing it:

```ini
port = 47631
data = nativetm-server.dat       # accounts, ratings, seasons (saved after every change)
key = nativetm-server.key        # the server's secret key, made on first run
ranked_games = tm1, tm2, tm3, tm4, smallbrawl   # games ranked matches can be drawn from
sign_up = yes                    # players can make an account with a name and a password
discord_client_id =              # to also offer Discord or GitHub (step 3)
discord_client_secret =
github_client_id =
github_client_secret =
queue_wait = 60                  # seconds before a lobby starts with 4 to 7 players; twice this, and ratings no longer matter
picture_limit_mb = 16            # the largest profile picture
banned =                         # names that can't go online any more
# unlocks = unlocks.txt          # an edited unlock list, instead of the built-in one
```

`ranked_games` uses the game folder names: `tm1`, `tm2`, `tm3`, `tm4`,
`smallbrawl`. There is one ranked queue: for every match the server draws one
of these games that both players have the disc of, then a level. Leave a game
out to keep it from being drawn. Ranked results come from the game's memory,
never from the players.

Start it:

```bash
./nativetm-server
```

The first run makes the key file and prints:

```
[server] public key 0123...cdef   (64 hex digits)
[server] ready on UDP port 47631
```

The **public key** is what release builds need (step 4). Keep the key file
private and backed up with the data file: a new key means every release has
to be rebuilt before players can connect again.

## 2. The playit.gg tunnel

1. Install the playit.gg agent on the PC that runs the server and sign in.
2. Add a tunnel of type **UDP**, pointing to local port **47631**.
3. playit.gg shows the tunnel's public address, `HOST:PORT`. That is the
   server address releases connect to (step 4).

On playit.gg's free plan the address is assigned to you; if it ever changes,
update the `NATIVETM_SERVER` secret and publish a new release.

## 3. Signing in with Discord or GitHub

Players can always make an account in NativeTM itself. To offer Discord or
GitHub as well, the server needs an app of yours on that site; until then the
menu shows them as "Not yet".

With these, players sign in through their browser. The page sends
them back to NativeTM on their own PC, so both apps use the same redirect:

```
http://127.0.0.1:47632/callback
```

**Discord:** open the [Discord Developer Portal](https://discord.com/developers/applications),
choose **New Application**, then **OAuth2**. Add the redirect above, and copy
the **Client ID** and **Client Secret** into `discord_client_id` and
`discord_client_secret`.

**GitHub:** open [Developer settings → OAuth Apps](https://github.com/settings/developers),
choose **New OAuth App**, set the homepage to the NativeTM repository and the
**Authorization callback URL** to the redirect above. Copy the **Client ID**,
generate a **client secret**, and put them in `github_client_id` and
`github_client_secret`.

Restart the server after changing `server.conf`. The secrets stay on your
PC: players' copies of NativeTM never see them.

## 4. Building the server into releases

The server address is private, so it never goes in the repository. Release
builds get it from two GitHub secrets, in the repository's **Settings →
Secrets and variables → Actions → New repository secret**:

| Secret | Value |
| --- | --- |
| `NATIVETM_SERVER` | the playit.gg tunnel address, `HOST:PORT`; give its IP as well, `HOST:PORT,IP:PORT`, so players whose PC can't look the name up still connect |
| `NATIVETM_SERVER_KEY` | the public key the server printed (64 hex digits) |

Set both: the release workflow stops before publishing anything if one is
missing, and warns if a finished download can't reach the server. The
next release is then built with the server inside; `NativeTM --online-check`
says whether a download has one, without showing the address. Builds from
the repository never have one, and GitHub's checks make sure of it.

Players can still reach a different server with `--server HOST:PORT
--server-key KEY`.

The address can't be hidden completely: every player's NativeTM has to
connect to it, so someone watching their own network traffic can see it. It
stays out of the repository, the logs and the menus.

## 5. Running it around the clock

The server saves everything as it happens, so it can be stopped and started
at any time. Seasons end on their own (1 January, 1 April, 1 July and
1 October, UTC). People can only play while the server **and** its tunnel are
running, so for play at any hour both have to be on a machine that is always
on. Two ways:

### On a machine that isn't yours to switch off (a small cloud server)

Any 64-bit Intel or AMD machine with Ubuntu 22.04 or newer will do; 1 GB of
memory is plenty. The game data of players never goes through it, only their
button presses, messages and profile pictures. Expect up to
100 MB an hour for each match being played, and pictures on top: some free
cloud servers only include about 1 GB a month.

1. Stop the server on your PC, so nothing changes while you copy it. Then copy
   its folder to the machine, so accounts and the key come along. On your PC,
   with the machine's address for `ADDRESS` (some hosts have you sign in as
   `root` instead of `ubuntu`):

   ```bash
   scp -r C:\NativeTM-server ubuntu@ADDRESS:server
   ```

2. On the machine, download the setup script and run it:

   ```bash
   curl -fsSLO https://raw.githubusercontent.com/7v0biscuit/NativeTM/main/tools/server/setup-linux.sh
   ```

   ```bash
   sudo bash setup-linux.sh --from ~/server
   ```

   From then on the server starts with the machine and starts again if it
   ever stops. Once a day, around 10:00 UTC, it backs itself up (a week is
   kept, in `/var/lib/nativetm-server/backups`) and moves to the newest
   NativeTM release, going back by itself if that one doesn't run.

3. Install the playit.gg agent there too, with
   [playit.gg's guide for Linux](https://playit.gg/support/run-on-linux), and
   assign your existing tunnel to it on the playit.gg website. The address
   stays the same, so players notice nothing and no new release is needed.
   Move the tunnel you have rather than making a new one: a new one has
   another address, and every download already out would look for the old one.
4. Stop the playit.gg agent on your PC and leave the server there off for good.
   Only one of the two servers may run: accounts made on the other would be
   missing.

To see what it says:

```bash
journalctl -u nativetm-server -f
```

Settings are in `/var/lib/nativetm-server/server.conf`; after changing them:

```bash
sudo systemctl restart nativetm-server
```

### On your own PC, whenever it is on

Windows: put `start-with-windows.bat` (it is in the download's `server`
folder) next to `nativetm-server.exe` and double-click it once. The server
then starts with the PC, without a window and before anyone signs in, and
starts again if it stops. `start-with-windows.bat remove` turns that off. The
playit.gg agent for Windows can start with the PC as well.

## 6. Players, pictures and messages

- **Profile pictures** are kept exactly as players uploaded them, in
  `nativetm-server.dat.pictures`, one file each. `picture_limit_mb` in
  `server.conf` is the largest one taken (16 to begin with; 0 takes none).
  Deleting a file there takes the picture down.
- **Messages** between players are kept in `nativetm-server.dat.social`, the
  last 200 of each conversation. They are encrypted on their way, but whoever
  runs the server could read them there, and the menu says so.
- **Reports:** when a player reports another, a line goes to
  `nativetm-server.dat.reports.txt`, with the picture's file if there is one.
- **Accounts made in NativeTM:** passwords never reach the server. It keeps a
  hash of a key that players' copies make from them, and one of the recovery
  code. Someone who lost both can't be let back in. Ten wrong passwords for a
  name in 15 minutes and that name has to wait.
- **Closing an account:** add the player's name to `banned` in `server.conf`
  and restart the server.
