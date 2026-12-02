#!/usr/bin/env python3
"""Write a migration deleting Lighthouse mentions that relevance.py says are not about our Lighthouse.
usage: prune_mentions.py MIGRATION_NUMBER DUMP_TSV   (TSV: source, source_ref, place, has_clipping, snippet, year)"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import relevance
num, dump = sys.argv[1], sys.argv[2]
drop = []
for line in open(dump):
    src, ref, place, clip, snip, year = (line.rstrip('\n').split('\t') + [''] * 6)[:6]
    if clip == '1':
        continue
    ok = relevance.newspapers_com_ok(place, year or None) if src == 'newspapers.com' else relevance.text_ok(snip)
    if not ok:
        drop.append((src, ref))
q = lambda s: "'" + s.replace("'", "''") + "'"
name = f'{num}-lighthouse-mentions-only-ours.sql'
out = [f"""-- {num} — 📰 Lighthouse mentions: only OUR Lighthouse (owner 12/02 "a lot are generic lighthouse … like a
-- lighthouse on the water"). Drops {len(drop)} rows that scripts/profiles/lighthouse/relevance.py rejects:
-- Newspapers.com hits outside PA/NJ/DE (other towns' "Lighthouse Boys", Burnham-on-Sea's lighthouse) and book/OCR
-- text with no club/settlement/Kensington context (lighthouse keepers, the Blind, trigonometry). Rows tied to a
-- curated clipping are kept. Harvest files are untouched; load_mentions.py applies the same rule from now on.
BEGIN;
DELETE FROM profile_mentions m USING profiles p, (VALUES
"""]
out.append(',\n'.join(f' ({q(s)}, {q(r)})' for s, r in drop))
out.append(f"""
) AS v(src, ref)
WHERE p.slug = 'lighthouse' AND m.profile_id = p.id AND m.source = v.src AND m.source_ref = v.ref
  AND m.clipping_id IS NULL;
INSERT INTO schema_migrations (filename) VALUES ('{name}') ON CONFLICT DO NOTHING;
COMMIT;
""")
open(f'/srv/footballhome/database/migrations/{name}', 'w').write(''.join(out))
print(name, len(drop))
