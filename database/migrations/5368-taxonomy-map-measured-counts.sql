-- 5368: 🗺 Map — measured counts follow the same split as listed/built (mig 5265 counted every individual/keeper
-- measure under Individual decisions, calls and set pieces included, and left Team tactics, Communication and
-- Set pieces blank though 90 / 7 / 11 of their concepts have real-data measures).
BEGIN;
UPDATE game_taxonomy_categories SET measured_sql =
  'SELECT count(DISTINCT c.id) FROM game_concept_measures m JOIN game_concepts c ON c.name = m.concept WHERE c.family IN (''individual'', ''keeper'') AND c.kind <> ''call'' AND c.moment <> ''set_piece'''
 WHERE code = 'decisions';
UPDATE game_taxonomy_categories SET measured_sql =
  'SELECT count(DISTINCT c.id) FROM game_concept_measures m JOIN game_concepts c ON c.name = m.concept WHERE c.family IN (''team'', ''group'') AND c.kind <> ''call'' AND c.moment <> ''set_piece'''
 WHERE code = 'team-tactics';
UPDATE game_taxonomy_categories SET measured_sql =
  'SELECT count(DISTINCT c.id) FROM game_concept_measures m JOIN game_concepts c ON c.name = m.concept WHERE c.kind = ''call'''
 WHERE code = 'calls';
UPDATE game_taxonomy_categories SET measured_sql =
  'SELECT count(DISTINCT c.id) FROM game_concept_measures m JOIN game_concepts c ON c.name = m.concept WHERE c.moment = ''set_piece'''
 WHERE code = 'set-pieces';
COMMIT;
