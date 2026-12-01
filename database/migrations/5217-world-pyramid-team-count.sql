-- 5217 — 🗻 world_pyramid_leagues.team_count: how many teams a league / conference holds, where the source says
-- (NCAA conferences: their men's soccer schools; scripts/pyramid-world/ncaa.py). NULL = not known.
ALTER TABLE world_pyramid_leagues ADD COLUMN IF NOT EXISTS team_count smallint CHECK (team_count IS NULL OR team_count >= 0);
