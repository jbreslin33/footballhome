#!/bin/bash
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
# Football Home — first-time setup orchestrator
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
#
# Runs the per-concern setup scripts under scripts/setup/ in order.
# Each step is idempotent and runnable on its own.
#
# Override which steps run with --skip / --only:
#   ./setup.sh --only base,podman,node
#   ./setup.sh --skip nginx
#
# Public-server cert bootstrap (one-shot, optional):
#   LE_EMAIL=you@example.com ./setup.sh
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

set -e

cd "$(dirname "$0")"
source scripts/setup/_lib.sh

# ── Arg parsing ───────────────────────────────────────────────────────
SKIP=""
ONLY=""
while [ $# -gt 0 ]; do
  case "$1" in
    --skip) SKIP="$2"; shift 2 ;;
    --only) ONLY="$2"; shift 2 ;;
    -h|--help)
      sed -n '2,16p' "$0"
      exit 0 ;;
    *)
      echo "Unknown arg: $1" >&2; exit 2 ;;
  esac
done

# Load LE_EMAIL (and any other vars) from env file if present, so the
# nginx step can auto-issue a cert without the caller exporting it.
# On a fresh clone env may not exist yet (it's decrypted from env.age by
# the `age` step below) — we re-source after that step runs.
load_env() {
  if [ -f env ]; then
    set -a; source ./env; set +a
  fi
}
load_env

echo -e "${BLUE}========================================${NC}"
echo -e "${BLUE}Football Home - First-Time Setup${NC}"
echo -e "${BLUE}========================================${NC}"
echo ""

# Order matters: base -> sudoers -> age -> podman -> node -> chrome -> env -> scraper -> ocr -> vendor -> sim
#                -> nginx -> stack -> gcal -> jobs -> vpn
# (stack = build + start containers, restore the DB from the off-site backup if it is a new one, migrate)
# (age must precede vpn so scrape-vpn.conf.age is decrypted before vpn step reads it)
# (stack BEFORE gcal + jobs: their timers post to Instagram, write the calendar and back the database up —
#  until 12/05 they were switched on before a new box had its database back)
# (vpn LAST: the scraper container joins the app's network, which only exists once stack ran — started
#  earlier it came up outside it and the backend's TeamPass proxy was dead; and a VPN that won't come up
#  no longer stops the steps after it)
STEPS=(base sudoers age podman node chrome env scraper ocr vendor sim)
[ "$OS_TYPE" = "Linux" ] && STEPS+=(nginx stack gcal jobs vpn)

step_enabled() {
  local s="$1"
  if [ -n "$ONLY" ]; then
    [[ ",$ONLY," == *",$s,"* ]] || return 1
  fi
  if [ -n "$SKIP" ]; then
    [[ ",$SKIP," == *",$s,"* ]] && return 1
  fi
  return 0
}

# ── Pre-warm sudo on Linux so individual steps don't re-prompt ────────
if [ "$OS_TYPE" = "Linux" ] && [ "$EUID" -ne 0 ]; then
  print_status "Requesting sudo access..."
  sudo -v
fi

# ── New server? Say now what the database restore will need ───────────
# A box with no database volume yet gets its data from the off-site backup (stack step).  That needs two
# things no step can make: the backup key file, and a GitHub credential that can read the PRIVATE
# jbreslin33/footballhome-backups repo.  Found out 25 minutes in, the site comes up on the image's seed
# data — so check before starting (rebuild audit 12/05).
if [ "$OS_TYPE" = "Linux" ] && step_enabled stack \
   && ! { command -v podman > /dev/null && sudo podman volume exists footballhome_db_data 2>/dev/null; }; then
  PF_USER="${SUDO_USER:-$USER}"; PF_HOME=$(getent passwd "$PF_USER" | cut -d: -f6)
  PF_MISSING=0
  print_status "New server (no database volume yet) — checking what the restore needs..."
  if [ -s "$PF_HOME/.config/footballhome/backup-age-key.txt" ]; then
    print_success "backup key file present"
  else
    print_warning "MISSING: $PF_HOME/.config/footballhome/backup-age-key.txt (password manager: 'database backup key')"
    print_warning "    mkdir -p ~/.config/footballhome && chmod 700 ~/.config/footballhome"
    print_warning "    nano ~/.config/footballhome/backup-age-key.txt && chmod 600 ~/.config/footballhome/backup-age-key.txt"
    PF_MISSING=1
  fi
  if sudo -u "$PF_USER" -H env GIT_TERMINAL_PROMPT=0 git ls-remote -q https://github.com/jbreslin33/footballhome-backups.git HEAD > /dev/null 2>&1; then
    print_success "GitHub: can read the backups repo"
  else
    print_warning "MISSING: a stored GitHub credential that can read jbreslin33/footballhome-backups (private):"
    print_warning "    git config --global credential.helper store"
    print_warning "    git ls-remote https://github.com/jbreslin33/footballhome-backups.git   # user jbreslin33 + a personal access token"
    PF_MISSING=1
  fi
  if [ "$PF_MISSING" = 1 ]; then
    print_warning "Without both, this run ends with the site on SEED data and no club database"
    print_warning "(finish later with: ./setup.sh --only stack)."
    if [ -t 0 ]; then
      read -r -p "Go on anyway? [y/N] " PF_GO
      [ "$PF_GO" = y ] || [ "$PF_GO" = Y ] || { echo "Stopped — nothing was changed."; exit 1; }
    fi
  fi
fi

# ── Run steps ─────────────────────────────────────────────────────────
for step in "${STEPS[@]}"; do
  if ! step_enabled "$step"; then
    print_warning "Skipping: $step"
    continue
  fi
  echo ""
  echo -e "${BLUE}── $step ──${NC}"

  case "$step" in
    nginx)
      # Cert issuance is opt-in via LE_EMAIL (needs public DNS + ports 80/443)
      if [ -n "${LE_EMAIL:-}" ]; then
        sudo LE_EMAIL="$LE_EMAIL" ./scripts/setup/setup-nginx.sh --obtain-cert
      else
        sudo ./scripts/setup/setup-nginx.sh
      fi
      ;;
    vpn)
      # Pass through provider config hint from env (if set).  Not fatal: without the VPN only the
      # APSL/TeamPass pulls are down, the site itself is up.
      WIREGUARD_CONFIG_FILE="${WIREGUARD_CONFIG_FILE:-}" \
        ./scripts/setup/setup-vpn.sh \
        || print_warning "vpn step failed — APSL/TeamPass pulls won't work until: ./setup.sh --only vpn"
      ;;
    *)
      ./scripts/setup/setup-${step}.sh
      ;;
  esac

  # After age decrypts env.age (on first clone), pick up env vars
  # so subsequent steps (nginx LE_EMAIL, env Docker Hub creds) see them.
  [ "$step" = "age" ] && load_env
done

# ── Done ──────────────────────────────────────────────────────────────
HAS_CERT=0
[ -f /etc/letsencrypt/live/footballhome.org/fullchain.pem ] && HAS_CERT=1

STEP=1
echo ""
echo -e "${GREEN}========================================${NC}"
echo -e "${GREEN}✓ Setup Complete!${NC}"
echo -e "${GREEN}========================================${NC}"
echo ""
echo "Next steps:"
echo ""
if [ "$OS_TYPE" != "Linux" ]; then
  echo "  ${STEP}. Build app containers:"
  echo -e "     ${YELLOW}make build${NC}"
  STEP=$((STEP+1))
  echo ""
fi
echo "  ${STEP}. Open in your browser:"
if [ "$HAS_CERT" -eq 1 ]; then
  echo -e "     ${YELLOW}https://footballhome.org${NC}    (public)"
fi
echo -e "     ${YELLOW}http://localhost:3000${NC}        (local)"
STEP=$((STEP+1))
echo ""

if [ "$OS_TYPE" = "Linux" ] && [ "$HAS_CERT" -eq 0 ]; then
  echo "  ${STEP}. (Public server only) Issue a TLS cert:"
  if [ -n "${LE_EMAIL:-}" ]; then
    echo -e "     ${YELLOW}sudo LE_EMAIL=$LE_EMAIL ./scripts/setup/setup-nginx.sh --obtain-cert${NC}"
  else
    echo -e "     ${YELLOW}sudo LE_EMAIL=you@example.com ./scripts/setup/setup-nginx.sh --obtain-cert${NC}"
    echo "     (or set LE_EMAIL in ./env and re-run setup.sh)"
  fi
  STEP=$((STEP+1))
  echo ""
fi

echo "  ${STEP}. Log in:"
echo "     Email:    soccer@lighthouse1893.org"
echo "     Password: 1893Soccer!"
echo "     Name:     James Breslin"
echo ""
