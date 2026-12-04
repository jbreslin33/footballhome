-- 5354 (2026-12-04) — Aboubacar "Bayo II" (3488) is just Bayo now.
-- Owner 12/04: "change Bayo II to just Bayo as the other Bayo is Bayo I
-- is no longer a full member" (14501 Bayo I = Pickup only; left as is).
-- Override row keeps the old surname so a sync never writes it back.
UPDATE persons
   SET last_name = 'Bayo', updated_at = NOW()
 WHERE id = 3488 AND last_name = 'Bayo II';

INSERT INTO person_field_overrides (person_id, field_name, value, source_was, original_value, note)
VALUES (3488, 'lastName', 'Bayo', 'la', 'Bayo II',
        'Bayo II → Bayo: Bayo I (14501) no longer a full member. Owner 2026-12-04.')
ON CONFLICT (person_id, field_name) DO UPDATE
   SET value = EXCLUDED.value, original_value = EXCLUDED.original_value,
       note = EXCLUDED.note, updated_at = NOW();
