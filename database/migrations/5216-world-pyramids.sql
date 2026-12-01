-- 5216 — 🗻 Every country's domestic league pyramid (owner 12/01: "we want to try to get all countries domestic league
-- pyramdids and in us ncaa too" · "pick country then it would show thier pyradmid" · "ncaa in us would start at 4th
-- divions for d1" · "ncaa is not affiliated with us soccer").
--   world_countries         one row per country (FIFA member or not), its confederation.
--   world_pyramids          a country's pyramids: its domestic one, and for the USA also NCAA. top_level = the level
--                           its first tier sits at in the country's whole pyramid (NCAA Division I = 4); affiliated =
--                           under the national federation (NCAA: false).
--   world_pyramid_leagues   each league (or division) on a tier, men or women; group_name = the league a division
--                           belongs to (Northern Premier League → its Premier Division).
-- Filled by scripts/pyramid-world/load.py from Wikipedia's "List of association football competitions" (rerunnable;
-- public data, not a migration). The USA's own pyramid stays the existing one (pro_leagues + pyramid_competitions).
BEGIN;

CREATE TABLE IF NOT EXISTS world_countries (
    id          serial PRIMARY KEY,
    slug        text NOT NULL UNIQUE CHECK (slug ~ '^[a-z0-9-]+$'),
    name        text NOT NULL UNIQUE,
    confed      text,
    created_at  timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS world_pyramids (
    id          serial PRIMARY KEY,
    country_id  integer NOT NULL REFERENCES world_countries(id) ON DELETE CASCADE,
    slug        text NOT NULL UNIQUE CHECK (slug ~ '^[a-z0-9-]+$'),
    name        text NOT NULL,
    top_level   smallint NOT NULL DEFAULT 1 CHECK (top_level >= 1),
    affiliated  boolean NOT NULL DEFAULT true,
    source_url  text,
    fetched_at  timestamptz,
    sort_order  integer NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS world_pyramid_leagues (
    id          serial PRIMARY KEY,
    pyramid_id  integer NOT NULL REFERENCES world_pyramids(id) ON DELETE CASCADE,
    gender      text NOT NULL CHECK (gender IN ('men', 'women')),
    tier        smallint NOT NULL CHECK (tier >= 1),
    name        text NOT NULL,
    wiki_title  text,
    group_name  text,
    sort_order  integer NOT NULL DEFAULT 0,
    UNIQUE (pyramid_id, gender, tier, name)
);
CREATE INDEX IF NOT EXISTS world_pyramid_leagues_pyramid ON world_pyramid_leagues (pyramid_id, gender, tier);

COMMIT;
