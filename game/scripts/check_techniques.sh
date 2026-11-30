#!/bin/bash
# game/scripts/check_techniques.sh — R2 (11/30): every technique code the engine can name (ai/concepts/TechniqueOf.cpp,
# kTechniqueCodes) must be a game_techniques row — the taxonomy is the vocabulary, the engine never invents one.
set -euo pipefail
cd "$(dirname "$0")/../.."
codes=$(sed -n '/kTechniqueCodes\[\] = {/,/};/p' game/src/ai/concepts/TechniqueOf.cpp | grep -oE '"[a-z0-9-]+"' | tr -d '"' | sort -u)
list=$(echo "$codes" | sed "s/.*/'&'/" | paste -sd, -)
missing=$(sudo -n podman exec -i footballhome_db psql -U footballhome_user -d footballhome -At -c \
  "SELECT c FROM unnest(ARRAY[$list]) c WHERE NOT EXISTS (SELECT 1 FROM game_techniques t WHERE t.code = c)" < /dev/null)
n=$(echo "$codes" | wc -l)
if [ -n "$missing" ]; then echo "check_techniques.sh: FAIL — not in game_techniques: $missing"; exit 1; fi
echo "check_techniques.sh: OK ($n codes, all taxonomy rows)"
