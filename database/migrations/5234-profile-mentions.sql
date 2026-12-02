-- 5234 — 📰 Every mention: a row for every place the Lighthouse turns up in print, not just the curated clippings.
-- Owner 12/01: "i need every thing there is in chronological order for lighthouse in any paper we can or
-- publicaion etc" · "need all articles and picutres etc. for not just soccer antying lighthosue" · "i want every
-- thing". Sources: Newspapers.com search results (harvested in the owner's Chrome), Library of Congress
-- Chronicling America, Internet Archive full text (magazines, almanacs, yearbooks, books, government records).
-- newspapers (mig 5233) becomes publications: magazines, books and yearbooks sit beside papers.
-- Curated profile_clippings stay the story; profile_mentions is the complete chronological index, each row
-- linking back to its page. A mention that has been read and written up points at its clipping.
BEGIN;

ALTER TABLE IF EXISTS newspapers RENAME TO publications;
ALTER TABLE publications ADD COLUMN IF NOT EXISTS kind text NOT NULL DEFAULT 'newspaper'
    CHECK (kind IN ('newspaper', 'magazine', 'book', 'yearbook', 'government', 'almanac', 'website', 'other'));
ALTER TABLE profile_clippings RENAME COLUMN newspaper_id TO publication_id;
ALTER TABLE profile_clippings DROP CONSTRAINT IF EXISTS profile_clippings_source_check;
ALTER TABLE profile_clippings ADD CONSTRAINT profile_clippings_source_check
    CHECK (source IN ('newspapers.com', 'loc.gov', 'archive.org'));

CREATE TABLE IF NOT EXISTS profile_mentions (
    id             serial PRIMARY KEY,
    profile_id     integer NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    publication_id integer NOT NULL REFERENCES publications(id),
    published_on   date,                 -- NULL when only the year is known
    year           integer,
    page_label     text NOT NULL DEFAULT '',
    place          text NOT NULL DEFAULT '',
    source         text NOT NULL CHECK (source IN ('newspapers.com', 'loc.gov', 'archive.org')),
    source_ref     text NOT NULL,
    hits           integer,              -- matches on the page, where the source says
    snippet        text NOT NULL DEFAULT '',
    queries        text[] NOT NULL DEFAULT '{}',
    clipping_id    integer REFERENCES profile_clippings(id) ON DELETE SET NULL,
    UNIQUE (profile_id, source, source_ref)
);
CREATE INDEX IF NOT EXISTS profile_mentions_profile_year_idx ON profile_mentions (profile_id, year, published_on);

INSERT INTO schema_migrations (filename) VALUES ('5234-profile-mentions.sql') ON CONFLICT DO NOTHING;
COMMIT;
