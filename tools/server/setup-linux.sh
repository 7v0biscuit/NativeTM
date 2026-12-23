#!/usr/bin/env bash
# Runs the NativeTM server on a Linux machine around the clock: it starts with
# the machine, starts again if it ever stops, updates itself to new releases
# (going back if one doesn't run) and keeps a week of backups.
#
#   sudo bash setup-linux.sh                    set it up, or repair it
#   sudo bash setup-linux.sh --from FOLDER      and bring over a server that ran elsewhere:
#                                               its server.conf, .key and .dat files
#   sudo bash setup-linux.sh --remove           stop and remove it; its data stays
#   sudo bash setup-linux.sh --update           what the daily timer runs
#   --binary FILE                               use this nativetm-server, not the newest release
set -euo pipefail

REPO=7v0biscuit/NativeTM
API=${NATIVETM_API:-https://api.github.com/repos/$REPO/releases?per_page=1}
R=${NATIVETM_ROOT:-}   # tests put everything under a folder instead of /
APP=$R/opt/nativetm-server
DATA=$R/var/lib/nativetm-server
UNITS=$R/etc/systemd/system
FROM="" BINARY="" MODE=setup

say() { echo "[setup] $*"; }
fail() { echo "[setup] $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --from) FROM=${2:?--from needs a folder}; shift ;;
    --binary) BINARY=${2:?--binary needs a file}; shift ;;
    --update) MODE=update ;;
    --remove) MODE=remove ;;
    -h|--help) sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) fail "unknown option $1" ;;
  esac
  shift
done

[ -n "$R" ] || [ "$(id -u)" = 0 ] || fail "run this with sudo"
[ "$(uname -m)" = x86_64 ] || fail "the server needs a 64-bit Intel or AMD machine; this one is $(uname -m)"
command -v systemctl > /dev/null || fail "this needs a Linux with systemd, such as Ubuntu 22.04 or newer"

# Everything the server keeps, so a bad day costs a day at most.
backup() {
  [ -e "$DATA/server.conf" ] || return 0
  mkdir -p "$DATA/backups"
  tar -czf "$DATA/backups/$(date -u +%Y-%m-%d).tar.gz.tmp" -C "$DATA" --exclude=./backups . || true
  mv "$DATA/backups/$(date -u +%Y-%m-%d).tar.gz.tmp" "$DATA/backups/$(date -u +%Y-%m-%d).tar.gz"
  chmod 600 "$DATA"/backups/*.tar.gz
  ls -1 "$DATA"/backups/*.tar.gz | sort | head -n -7 | xargs -r rm -f
}

# Puts the newest release's server in $1 and its version in $1.version.
# 1: this version is installed already.
download() {
  local info tag url digest zip
  for tool in curl unzip python3; do command -v $tool > /dev/null || missing="${missing:-} $tool"; done
  if [ -n "${missing:-}" ]; then
    command -v apt-get > /dev/null || fail "install these first:$missing"
    apt-get update -qq && apt-get install -y -qq $missing > /dev/null
  fi
  info=$(curl -fsSL --retry 3 "$API") || fail "couldn't reach GitHub"
  read -r tag url digest < <(python3 -c '
import json, sys
for r in json.load(sys.stdin):
    for a in r["assets"]:
        if a["name"].endswith("linux-x64.zip"):
            print(r["tag_name"], a["browser_download_url"], a.get("digest") or "-")
            sys.exit()' <<< "$info") || true
  [ -n "${tag:-}" ] || fail "the newest release has no Linux download yet"
  [ "$tag" != "$(cat "$APP/version" 2> /dev/null)" ] || return 1
  say "getting the server from NativeTM $tag"
  zip=$(mktemp "$APP/release.XXXXXX")
  if ! curl -fsSL --retry 3 -o "$zip" "$url"; then rm -f "$zip"; fail "the download didn't finish"; fi
  if [ "$digest" != - ] && [ "sha256:$(sha256sum "$zip" | cut -d' ' -f1)" != "$digest" ]; then
    rm -f "$zip"
    fail "the download is damaged"
  fi
  unzip -p "$zip" '*/server/nativetm-server' > "$1" || { rm -f "$zip" "$1"; fail "the release has no server in it"; }
  rm -f "$zip"
  chmod 755 "$1"
  echo "$tag" > "$1.version"
}

runs() {  # whether it is still up a few seconds after starting
  local n
  for n in 1 2 3 4 5 6; do
    sleep "${NATIVETM_WAIT:-1}"
    systemctl is-active --quiet nativetm-server || return 1
  done
}

if [ "$MODE" = remove ]; then
  systemctl disable --now nativetm-server nativetm-server-update.timer 2> /dev/null || true
  rm -f "$UNITS/nativetm-server.service" "$UNITS/nativetm-server-update.service" "$UNITS/nativetm-server-update.timer"
  systemctl daemon-reload
  rm -rf "$APP"
  say "removed. Accounts, settings and the key are still in $DATA"
  exit 0
fi

if [ "$MODE" = update ]; then
  backup
  new=$APP/nativetm-server.new
  download "$new" || { say "up to date"; exit 0; }
  cp -p "$APP/nativetm-server" "$APP/nativetm-server.previous"
  mv "$new" "$APP/nativetm-server"
  systemctl restart nativetm-server || true
  if runs; then
    mv "$new.version" "$APP/version"
    say "updated to $(cat "$APP/version")"
  else
    # Marked as tried, so it isn't downloaded and rolled back again every day.
    mv "$new.version" "$APP/version"
    mv "$APP/nativetm-server.previous" "$APP/nativetm-server"
    systemctl restart nativetm-server || true
    fail "$(cat "$APP/version") didn't run here, so the server went back to the version before it"
  fi
  exit 0
fi

mkdir -p "$APP" "$DATA" "$UNITS"
if [ -z "$R" ] && ! id nativetm > /dev/null 2>&1; then
  useradd --system --home-dir "$DATA" --shell /usr/sbin/nologin nativetm
fi

if [ -n "$FROM" ]; then
  [ -d "$FROM" ] || fail "$FROM isn't a folder"
  ls "$FROM"/*.key > /dev/null 2>&1 || fail "$FROM has no .key file. Players can only connect to a server with the same key, so bring it too"
  if ls "$DATA"/*.key > /dev/null 2>&1; then
    fail "there is a server in $DATA already; move that folder away first if you want to replace it"
  fi
  find "$FROM" -maxdepth 1 -mindepth 1 \( -name '*.conf' -o -name '*.key' -o -name '*.dat' -o -name '*.dat.*' -o -name 'unlocks.txt' \) \
    -exec cp -R {} "$DATA/" \;
  # Settings written on Windows end their lines differently.
  sed -i 's/\r$//' "$DATA"/*.conf "$DATA"/*.key 2> /dev/null || true
  say "brought over the server from $FROM"
fi

if [ -n "$BINARY" ]; then
  install -m 755 "$BINARY" "$APP/nativetm-server.new" && mv "$APP/nativetm-server.new" "$APP/nativetm-server"
  rm -f "$APP/version"
elif download "$APP/nativetm-server.new"; then
  mv "$APP/nativetm-server.new" "$APP/nativetm-server"
  mv "$APP/nativetm-server.new.version" "$APP/version"
fi
[ "$(readlink -f "$0")" = "$(readlink -f "$APP/setup-linux.sh")" ] || install -m 755 "$0" "$APP/setup-linux.sh"

cat > "$UNITS/nativetm-server.service" <<UNIT
[Unit]
Description=NativeTM server
Wants=network-online.target
After=network-online.target
StartLimitIntervalSec=0

[Service]
ExecStart=$APP/nativetm-server
WorkingDirectory=$DATA
User=nativetm
UMask=0077
Restart=always
RestartSec=3
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ReadWritePaths=$DATA

[Install]
WantedBy=multi-user.target
UNIT
cat > "$UNITS/nativetm-server-update.service" <<UNIT
[Unit]
Description=Back up the NativeTM server and update it
Wants=network-online.target
After=network-online.target

[Service]
Type=oneshot
ExecStart=/usr/bin/env bash $APP/setup-linux.sh --update
UNIT
cat > "$UNITS/nativetm-server-update.timer" <<UNIT
[Unit]
Description=Back up and update the NativeTM server once a day

[Timer]
OnCalendar=*-*-* 10:00:00 UTC
RandomizedDelaySec=20min
Persistent=true

[Install]
WantedBy=timers.target
UNIT
if [ -z "$R" ]; then
  chown -R nativetm:nativetm "$DATA"
  chmod 700 "$DATA"
fi
systemctl daemon-reload
systemctl enable nativetm-server nativetm-server-update.timer > /dev/null 2>&1
systemctl restart nativetm-server
systemctl start nativetm-server-update.timer
runs || fail "it doesn't stay up. What it says: journalctl -u nativetm-server -n 30"

say "the server is running, and starts with this machine from now on"
if grep -qE '^sign_up *= *no' "$DATA/server.conf" 2> /dev/null &&
   ! grep -qE '^(discord|github)_client_id *= *[^ #]' "$DATA/server.conf"; then
  say "nobody can sign in: $DATA/server.conf has sign_up off and no Discord or GitHub app"
fi
say "what it says: journalctl -u nativetm-server -f"
