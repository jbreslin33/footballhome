-- 5270 — 🗻 Pyramid clubs + the US leagues in the 🌍 picker (owner 12/02: "lets list all england clubs and then we can
-- after seeing decide" · "yes handle us in way its navigatible").
--   world_pyramid_clubs   every club a country's one club list names (England: "List of football clubs in England",
--                         levels 1–10), tied to its league row where the names match. Filled by
--                         scripts/pyramid-world/clubs.py (public data, rerunnable).
--   fh_norm_league(text)  a league name boiled down for matching ('&' = 'and', case, punctuation, "Football");
--   fh_league_words(text) its distinctive words, for the most-words-shared fallback.
--   US leagues            world_pyramids rows usa-mls … usa-lfc: the 🌍 picker lists them under the United States
--                         beside the USA soccer pyramid and NCAA; picking one opens that league's 3D pyramid
--                         (#pyramid/mls …). They hold no world leagues — the site's own pyramid is theirs.
BEGIN;

CREATE TABLE IF NOT EXISTS world_pyramid_clubs (
    id           serial PRIMARY KEY,
    pyramid_id   integer NOT NULL REFERENCES world_pyramids(id) ON DELETE CASCADE,
    gender       text NOT NULL DEFAULT 'men' CHECK (gender IN ('men', 'women')),
    name         text NOT NULL,
    wiki_title   text,
    nickname     text,
    league_id    integer REFERENCES world_pyramid_leagues(id) ON DELETE SET NULL,
    league_text  text,
    level        smallint NOT NULL CHECK (level >= 1),
    source_url   text,
    sort_order   integer NOT NULL DEFAULT 0,
    UNIQUE (pyramid_id, gender, name)
);
CREATE INDEX IF NOT EXISTS world_pyramid_clubs_pyramid ON world_pyramid_clubs (pyramid_id, gender, level);

CREATE OR REPLACE FUNCTION fh_norm_league(t text) RETURNS text LANGUAGE sql IMMUTABLE AS $f$
  SELECT regexp_replace(regexp_replace(replace(lower(coalesce(t, '')), '&', ' and '), '\m(football|association|fc)\M', '', 'g'),
                        '[^a-z0-9]+', '', 'g')
$f$;
-- its distinctive words (the fallback match: most words shared, same level)
CREATE OR REPLACE FUNCTION fh_league_words(t text) RETURNS text[] LANGUAGE sql IMMUTABLE AS $f$
  SELECT coalesce(array_agg(DISTINCT w), '{}') FROM regexp_split_to_table(replace(lower(coalesce(t, '')), '&', ' and '), '[^a-z0-9]+') w
   WHERE length(w) > 1 AND w NOT IN ('league', 'division', 'football', 'association', 'the', 'and', 'of', 'fc')
$f$;

INSERT INTO world_pyramids (country_id, slug, name, sort_order)
SELECT c.id, v.slug, v.name, v.sort_order FROM world_countries c,
  (VALUES ('usa-mls', 'MLS', 2), ('usa-usl', 'USL', 3), ('usa-apsl', 'APSL', 4), ('usa-npsl', 'NPSL', 5),
          ('usa-upsl', 'UPSL', 6), ('usa-lfc', 'LfC', 7)) AS v(slug, name, sort_order)
 WHERE c.slug = 'united-states'
ON CONFLICT (slug) DO UPDATE SET name = EXCLUDED.name, sort_order = EXCLUDED.sort_order;

INSERT INTO message_templates (category, label, kind, tier, body, client_side, sort_order)
SELECT 'APSL pyramid', v.label, 'apsl_pyramid', v.tier, v.body, true, v.sort_order
  FROM (VALUES
    ('Pyramid — Leagues pill (another country)', 'world_leagues_pill', 'Leagues', 514),
    ('Pyramid — Clubs pill (another country)', 'world_clubs_pill', 'Clubs', 515),
    ('Pyramid — totals line with clubs', 'world_totals_clubs', '{leagues} leagues · {tiers} levels · {clubs} clubs listed', 516),
    ('Pyramid — club search box', 'world_club_search', 'Find a club…', 517),
    ('Pyramid — a league''s club count on its chip', 'world_clubs_n', '{n} clubs', 518),
    ('Pyramid — levels with no club list', 'world_clubs_more', 'Levels {from}–{to}: about {n} more clubs in {leagues} leagues — no club list yet.', 519),
    ('Pyramid — where the club list comes from', 'world_clubs_source', 'Clubs from {article}.', 520),
    ('Pyramid — a club whose league has no row', 'world_clubs_other', 'Other', 521)
  ) AS v(label, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'apsl_pyramid' AND m.tier = v.tier);
COMMIT;
