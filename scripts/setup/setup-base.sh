#!/bin/bash
# scripts/setup/setup-base.sh — curl, make, build-essential, vm.swappiness
set -e
source "$(dirname "$0")/_lib.sh"

if ! command -v curl &> /dev/null; then
  print_status "Installing curl..."
  if [ "$OS_TYPE" = "Linux" ]; then
    sudo apt-get update -qq
    sudo apt-get install -y curl
  elif [ "$OS_TYPE" = "Darwin" ]; then
    if ! command -v brew &> /dev/null; then
      print_error "curl missing and Homebrew not installed. Install Homebrew: https://brew.sh"
      exit 1
    fi
    brew install curl
  fi
  print_success "curl installed"
else
  print_success "curl already installed"
fi

if ! command -v make &> /dev/null; then
  print_status "Installing make + build essentials..."
  if [ "$OS_TYPE" = "Linux" ]; then
    sudo apt-get update -qq
    sudo apt-get install -y make build-essential
  elif [ "$OS_TYPE" = "Darwin" ]; then
    xcode-select --install 2>/dev/null || true
  fi
  print_success "make installed"
else
  print_success "make already installed"
fi

# Keep the backend + postgres in RAM: at the default swappiness (60) the
# kernel swaps idle app memory out even with GBs free, and on a spinning
# disk every request then waits on swap-ins ("loading" on every screen,
# 2026-10-29).
if [ "$OS_TYPE" = "Linux" ]; then
  SWAPPINESS_CONF=/etc/sysctl.d/99-swappiness.conf
  if [ "$(cat /proc/sys/vm/swappiness)" != "10" ] || [ ! -f "$SWAPPINESS_CONF" ]; then
    print_status "Setting vm.swappiness=10..."
    echo 'vm.swappiness=10' | sudo tee "$SWAPPINESS_CONF" > /dev/null
    sudo sysctl -q -p "$SWAPPINESS_CONF"
    print_success "vm.swappiness=10"
  else
    print_success "vm.swappiness already 10"
  fi
fi

# Time zone: the timers in systemd/ are written in club time ("backup at 3am", "CASA scores Sunday
# 6pm") and a freshly installed server is on UTC — every job would run 4–5 hours off.  This box was set
# by the desktop installer; nothing in setup did it (rebuild audit 12/05).
if [ "$OS_TYPE" = "Linux" ] && command -v timedatectl > /dev/null; then
  FH_TZ="${FH_TZ:-America/New_York}"
  if [ "$(timedatectl show -p Timezone --value 2>/dev/null)" != "$FH_TZ" ]; then
    print_status "Setting the time zone to $FH_TZ..."
    sudo timedatectl set-timezone "$FH_TZ"
  fi
  print_success "time zone $FH_TZ"
fi

# Small host tools scripts call that a new server doesn't have: git (the clone was made with it, but
# backups + the code-push timer need it too), ffmpeg (scripts/generate-keepers-badge.js, scripts/film/ —
# on this box it was a link into a long-gone temp dir), flock/sha256sum come with the base system.
if [ "$OS_TYPE" = "Linux" ]; then
  MISSING=()
  for pkg in git ffmpeg; do dpkg -s "$pkg" > /dev/null 2>&1 || MISSING+=("$pkg"); done
  if [ ${#MISSING[@]} -gt 0 ]; then
    print_status "Installing ${MISSING[*]}..."
    sudo apt-get update -qq
    sudo apt-get install -y "${MISSING[@]}"
  fi
  print_success "git + ffmpeg present"
fi

# The desktop file indexer (GNOME tracker) is off: a server has no use for file search, and it indexed
# every backup + page image as it landed, on the same slow disk as Postgres (12/05: disk wait ~70 %
# after a 3.9 GB backup run; owner "you run it and add it to setup").  Masked for the owner's user —
# plain symlinks to /dev/null, which is all `systemctl --user mask` does, so no login session is needed.
if [ "$OS_TYPE" = "Linux" ]; then
  TR_USER="${SUDO_USER:-$USER}"; [ "$TR_USER" = root ] && TR_USER=jbreslin
  TR_HOME=$(getent passwd "$TR_USER" | cut -d: -f6)
  as_tr() { if [ "$(id -un)" = "$TR_USER" ]; then "$@"; else sudo -u "$TR_USER" -H "$@"; fi; }
  as_tr mkdir -p "$TR_HOME/.config/systemd/user"
  for u in tracker-miner-fs-3.service tracker-extract-3.service tracker-miner-fs-control-3.service; do
    [ "$(readlink "$TR_HOME/.config/systemd/user/$u" 2>/dev/null)" = /dev/null ] || as_tr ln -sfn /dev/null "$TR_HOME/.config/systemd/user/$u"
  done
  as_tr env XDG_RUNTIME_DIR="/run/user/$(id -u "$TR_USER")" systemctl --user daemon-reload > /dev/null 2>&1 || true
  pkill -u "$TR_USER" -x tracker-miner-f > /dev/null 2>&1 || true
  pkill -u "$TR_USER" -x tracker-extract > /dev/null 2>&1 || true
  print_success "desktop file indexer (tracker) off for $TR_USER"
fi

# Shared group for everyone who deploys (jbreslin, lbreslin): the repo,
# backups/ and the off-site backup repo are group footballhome, setgid
# dirs so new files keep the group.  Was made by hand (groupadd + chgrp)
# on this box; a fresh clone had none of it (audit 2026-12-01).
if [ "$OS_TYPE" = "Linux" ]; then
  FH_USER="${SUDO_USER:-$USER}"
  [ "$FH_USER" = root ] && FH_USER=jbreslin
  REPO_DIR="$(setup_repo_root)"
  if ! getent group footballhome > /dev/null; then
    print_status "Creating group footballhome..."
    sudo groupadd footballhome
  fi
  if ! id -nG "$FH_USER" | tr ' ' '\n' | grep -qx footballhome; then
    print_status "Adding $FH_USER to group footballhome (takes effect at next login)..."
    sudo usermod -aG footballhome "$FH_USER"
  fi
  if [ "$(stat -c %G "$REPO_DIR")" != footballhome ] || [ ! -g "$REPO_DIR" ]; then
    print_status "Giving $REPO_DIR to group footballhome (setgid dirs, group-writable)..."
    sudo chgrp -R footballhome "$REPO_DIR"
    sudo find "$REPO_DIR" -type d -not -path '*/node_modules/*' -exec chmod g+ws {} +
  fi
  print_success "group footballhome ready ($(getent group footballhome | cut -d: -f4))"
fi
