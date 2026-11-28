-- 5054 (2026-11-28): the Taxonomy page's sync check covers MACHINES too (owner: "it always needs to be" in sync with
-- the engine) — the Out-of-step banner's lines for the new diff keys (backend/src/models/TaxonomySync.cpp).
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy sync — machine numbers in the engine with no row', 'taxonomy', 'sync_d_machine_engine_no_row', 'Machine numbers in the engine with no database row (run scripts/taxonomy/gen_machines.py): {list}', 801, true, false),
 ('Football', 'Taxonomy sync — machine rows the engine does not have', 'taxonomy', 'sync_d_machine_row_no_engine', 'Machine numbers in the database the engine does not have (regenerate + rebuild the game): {list}', 802, true, false),
 ('Football', 'Taxonomy sync — machines with no engine code', 'taxonomy', 'sync_d_machine_no_code', 'Machines on the State machines tab with no engine code: {list}', 803, true, false),
 ('Football', 'Taxonomy sync — states with no engine code', 'taxonomy', 'sync_d_state_no_code', 'States with no engine code: {list}', 804, true, false),
 ('Football', 'Taxonomy sync — machines off the shape', 'taxonomy', 'sync_d_machine_off_shape', 'Machines whose engine code is not an engine machine: {list}', 805, true, false),
 ('Football', 'Taxonomy sync — states off the shape', 'taxonomy', 'sync_d_state_off_shape', 'States whose engine code is not <machine>.<state> in the engine: {list}', 806, true, false);
COMMIT;
