-- 5377: ⚖️ Law 4 — The Players' Equipment (owner 12/04 "continue"; keeper kits = "Real club GK kits"). Fourth Law of
-- layer 1 on the 🗺 Map. The part the game shows is 4.3, colours: "the two teams must wear colours that distinguish them
-- from each other and the match officials" and "each goalkeeper must wear colours that are distinguishable from the other
-- players and the match officials". The sides were already told apart (server/Kits, mig 1923); the keepers wore a hard-coded
-- green / orange and the officials black, never checked. Now server/Kits picks, after the sides, each keeper's first REAL
-- club goalkeeper kit apart from both shirts (and from the other keeper when he can be — the Law lets them match otherwise),
-- then the officials' first shirt apart from all four, and the TEAMS frame (2.6) carries them to the client.
-- Checked 12/04 against https://www.theifab.com/laws/latest/the-players-equipment/ (Law 4.1-4.6).
--
-- The kits (research 12/04): 2015/16 goalkeeper kits from footyheadlines.com (read), footballkitarchive.com and
-- shirtsociety.eu (their colour words as search engines show them — both refuse automated reading), club / fan pages.
-- Hex = a reading of the colour word, not of an image. confirmed = two or more sources agree on the shirt. Shorts and socks
-- only where a source says them (else NULL: the client keeps its default). kit_order = the source's order (1 = first);
-- not found = no row, never a guess. NOT FOUND: Bournemouth GK 1, Aston Villa (GK 1 / 2; its GK 3 sources conflict),
-- Palace GK 2, Man City GK 3, Newcastle GK 2, Southampton GK 2, Spurs GK 3, Watford GK 2, West Brom GK 2 / 3, West Ham GK 2.
-- A club with none (Villa, the non-PL sides) keeps the client's default keeper colours. To fill: the footballkitarchive.com
-- goalkeeper pages, read in a browser.
-- Officials: PGMOL wore Nike's 2014-16 range in 2015/16 — black, volt yellow, grey and turquoise shirts, black shorts and
-- socks (refereekithistory.com Premier League page, its 2014-16 image sampled for the hex; dutchreferee.com on the range).
BEGIN;

INSERT INTO game_ref_laws (id, number, code, title, summary, status, source_id)
VALUES (4, 4, 'law-4-players-equipment', 'The Players'' Equipment',
        'Nothing dangerous, no jewellery; shirt with sleeves, shorts, socks, shinguards and footwear; the teams in colours apart from each other and the officials, each goalkeeper apart from everyone; other equipment, electronic devices and EPTS; no slogans; a player sent off to correct his equipment returns with the referee''s permission.',
        'partial', (SELECT id FROM game_sources WHERE code = 'ifab-lotg'));

INSERT INTO game_ref_law_sources (law_id, source_id, citation, verified)
VALUES (4, (SELECT id FROM game_sources WHERE code = 'ifab-lotg'),
        'IFAB Laws of the Game, Law 4 The Players'' Equipment (4.1-4.6), https://www.theifab.com/laws/latest/the-players-equipment/ — read 12/04', true);

INSERT INTO game_ref_judgements (id, law_id, code, title, cue_call, made_by, status, sort_order) VALUES
 (29, 4, 'teams-colours', 'The teams told apart', 'The two shirts in the same colour family → the away side changes (then the home side), else the most apart pair.', 'world', 'wired', 1),
 (30, 4, 'keeper-colours', 'Goalkeepers told apart', 'Each keeper wears his club''s first goalkeeper kit apart from both sides (and from the other keeper if he can); both keepers alike and neither has another → allowed.', 'world', 'wired', 2),
 (31, 4, 'officials-colours', 'Officials told apart', 'The officials wear the first of their shirts apart from all four kits on the field.', 'world', 'wired', 3),
 (32, 4, 'dangerous-equipment', 'Dangerous equipment, jewellery', 'Anything dangerous or any jewellery → removed; can''t or won''t → off at the next stoppage; refuses or wears it again → caution.', 'referee', 'teaching', 4),
 (33, 4, 'compulsory-equipment', 'Compulsory equipment', 'Shirt with sleeves, shorts, socks, shinguards covered by the socks, footwear; a lost boot or shinguard replaced by the next time the ball is out — a goal scored before then stands.', 'referee', 'teaching', 5),
 (34, 4, 'equipment-reentry', 'Correcting equipment', 'Sent to correct it → leaves when play stops, checked by an official, back with the referee''s permission (may be in play); back without it → caution (indirect free kick; direct if he interfered).', 'referee', 'teaching', 6),
 (35, 4, 'electronic-devices', 'Electronic devices and EPTS', 'Players wear no communication devices except approved tracking (EPTS); team officials may use small handheld ones for welfare or tactics.', 'referee', 'teaching', 7),
 (36, 4, 'slogans', 'Slogans and advertising', 'No political, religious or personal slogans, statements or images on equipment or undergarments shown; sanctions by the competition.', 'referee', 'teaching', 8);

CREATE TABLE game_demo_team_keeper_kits (
    team_id    INT NOT NULL REFERENCES game_demo_teams(id) ON DELETE CASCADE,
    kit_order  SMALLINT NOT NULL CHECK (kit_order >= 1),
    label      TEXT NOT NULL,
    shirt      TEXT NOT NULL CHECK (shirt  ~ '^#[0-9a-fA-F]{6}$'),
    shorts     TEXT          CHECK (shorts ~ '^#[0-9a-fA-F]{6}$'),
    socks      TEXT          CHECK (socks  ~ '^#[0-9a-fA-F]{6}$'),
    trim       TEXT          CHECK (trim   ~ '^#[0-9a-fA-F]{6}$'),
    source     TEXT NOT NULL,
    confirmed  BOOLEAN NOT NULL DEFAULT false,
    note       TEXT,
    PRIMARY KEY (team_id, kit_order)
);
COMMENT ON TABLE game_demo_team_keeper_kits IS 'Law 4.3 (mig 5377): each club''s real goalkeeper kits in order; server/Kits picks the first apart from both sides.';

CREATE TABLE game_official_kits (
    level      TEXT NOT NULL,                -- game_official_crews.level
    kit_order  SMALLINT NOT NULL CHECK (kit_order >= 1),
    label      TEXT NOT NULL,
    shirt      TEXT NOT NULL CHECK (shirt  ~ '^#[0-9a-fA-F]{6}$'),
    shorts     TEXT          CHECK (shorts ~ '^#[0-9a-fA-F]{6}$'),
    socks      TEXT          CHECK (socks  ~ '^#[0-9a-fA-F]{6}$'),
    trim       TEXT          CHECK (trim   ~ '^#[0-9a-fA-F]{6}$'),
    source     TEXT NOT NULL,
    confirmed  BOOLEAN NOT NULL DEFAULT false,
    note       TEXT,
    PRIMARY KEY (level, kit_order)
);
COMMENT ON TABLE game_official_kits IS 'Law 4.3 (mig 5377): the shirts the officials at a level may wear; server/Kits picks the first apart from all four players'' kits.';

INSERT INTO game_demo_team_keeper_kits (team_id, kit_order, label, shirt, shorts, socks, trim, source, confirmed, note)
SELECT t.id, v.o, v.label, v.shirt, v.shorts, v.socks, v.trim, v.source, v.confirmed, v.note
  FROM (VALUES
  ('AFC Bournemouth', 2, 'GK away', '#ffd700', NULL, NULL, '#1b2a4a', 'shirtsociety.eu/shirt/afc-bournemouth-2015-16-gk-away-kit', false, NULL),
  ('AFC Bournemouth', 3, 'GK third', '#111111', NULL, NULL, '#ffffff', 'footballkitarchive.com/afc-bournemouth-2015-16-gk-third-kit', false, 'same black / white chest-band wording as Chelsea''s GK third — possibly a mix-up in the source summary'),
  ('Arsenal', 1, 'GK home', '#3a3d42', NULL, NULL, '#c9a227', 'footyheadlines.com/2015/06/arsenal-15-16-goalkeeper-kit.html; footballkitarchive.com/arsenal-fc-2015-16-gk-home-kit', true, 'anthracite, gold hoop'),
  ('Arsenal', 2, 'GK away', '#2eb8a8', NULL, NULL, '#c9a227', 'footyheadlines.com/2015/06/arsenal-15-16-goalkeeper-kit.html; footballkitarchive.com/arsenal-fc-2015-16-gk-away-kit', true, 'turquoise'),
  ('Arsenal', 3, 'GK third', '#ff7a00', NULL, NULL, '#1b2a4a', 'footballkitarchive.com/arsenal-fc-2015-16-gk-third-kit; shirtsociety.eu/shirt/arsenal-fc-2015-16-gk-third-kit', true, NULL),
  ('Chelsea', 1, 'GK home', '#7fe3b5', '#7fe3b5', '#7fe3b5', '#1b2a4a', 'footyheadlines.com/2015/07/chelsea-15-16-goalkeeper-kit.html; footballkitarchive.com/chelsea-fc-2015-16-gk-home-kit', true, 'vivid mint, all one colour'),
  ('Chelsea', 2, 'GK away', '#f5e100', NULL, NULL, '#111111', 'footballkitarchive.com/chelsea-fc-2015-16-gk-away-kit', false, NULL),
  ('Chelsea', 3, 'GK third', '#111111', NULL, NULL, '#ffffff', 'footballkitarchive.com/chelsea-fc-2015-16-gk-third-kit', false, 'worn by Courtois'),
  ('Crystal Palace', 1, 'GK home', '#2e8b3c', NULL, NULL, NULL, 'footballkitarchive.com/crystal-palace-2015-16-gk-home-kit', false, NULL),
  ('Everton', 1, 'GK home', '#f5d90a', '#f5d90a', '#f5d90a', '#1f7a3a', 'footyheadlines.com/2015/05/everton-15-16-kit.html', false, 'all yellow'),
  ('Everton', 2, 'GK away', '#1a1a1a', NULL, NULL, '#808080', 'footyheadlines.com/2015/07/everton-15-16-away-kit.html; footballkitarchive.com/everton-2015-16-gk-away-kit', true, NULL),
  ('Leicester City', 1, 'GK home', '#f5e100', NULL, NULL, '#111111', 'footballkitarchive.com/leicester-city-2015-16-gk-home-kit', false, 'first choice disputed: footyheadlines calls the black kit the home one'),
  ('Leicester City', 2, 'GK away', '#5b2a86', NULL, NULL, '#111111', 'footballkitarchive.com/leicester-city-2015-16-gk-away-kit; footyheadlines.com/2015/05/leicester-city-15-16-home-kit-leaked.html', true, NULL),
  ('Leicester City', 3, 'GK third', '#1a1a1a', NULL, NULL, '#808080', 'footballkitarchive.com/leicester-city-2015-16-gk-third-kit; shirtsociety.eu/shirt/leicester-city-2015-16-gk-third-kit; footyheadlines.com', true, NULL),
  ('Liverpool', 1, 'GK home', '#111111', NULL, NULL, '#c8102e', 'footballkitarchive.com/liverpool-fc-2015-16-gk-home-kit; footyheadlines.com/2014/10/new-balance-liverpool-15-16-kits.html', true, NULL),
  ('Liverpool', 2, 'GK away', '#2e8b57', NULL, NULL, '#ffffff', 'shirtsociety.eu/shirt/liverpool-fc-2015-16-gk-away-kit', false, 'weak: footballkitarchive''s away page describes the turquoise kit'),
  ('Liverpool', 3, 'GK third', '#00676b', NULL, NULL, '#ffffff', 'footyheadlines.com/2015/05/new-balance-liverpool-15-16-third-kit.html; footballkitarchive.com/liverpool-fc-2015-16-gk-third-kit', true, NULL),
  ('Manchester City', 1, 'GK home', '#f5e100', '#f5e100', '#f5e100', '#111111', 'footyheadlines.com/2015/07/manchester-city-15-16-goalkeeper-kits.html', false, NULL),
  ('Manchester City', 2, 'GK away', '#5b2a86', '#5b2a86', '#5b2a86', '#1e5aa8', 'footyheadlines.com/2015/07/manchester-city-15-16-goalkeeper-kits.html', false, NULL),
  ('Manchester United', 1, 'GK home', '#1e8a3c', '#0b4d23', '#6cc070', '#0b4d23', 'footyheadlines.com/2015/05/adidas-manchester-united-15-16-goalkeeper-shirt.html', false, NULL),
  ('Manchester United', 2, 'GK away', '#e6f03c', '#3a3d42', '#e6f03c', '#111111', 'footyheadlines.com/2015/05/adidas-manchester-united-15-16-goalkeeper-shirt.html; footballkitarchive.com/manchester-united-2015-16-gk-away-kit', false, 'solar yellow, night grey shorts'),
  ('Manchester United', 3, 'GK third', '#1f4fa3', NULL, NULL, '#da291c', 'footballkitarchive.com/manchester-united-2015-16-gk-third-kit; shirtsociety.eu/shirt/manchester-united-2015-16-gk-third-kit', true, NULL),
  ('Newcastle United', 1, 'GK home', '#ffd400', NULL, NULL, NULL, 'soccerbible.com/performance/football-apparel/2015/05/newcastle-united-1516-home-kits/', false, NULL),
  ('Norwich City', 1, 'GK home', '#8fd14f', NULL, NULL, '#000000', 'footballkitarchive.com/norwich-city-2015-16-gk-home-kit; footyheadlines.com/2015/07/norwich-city-15-16-kit.html', true, NULL),
  ('Norwich City', 2, 'GK away', '#ff4fa3', NULL, NULL, '#808080', 'footballkitarchive.com/norwich-city-2015-16-gk-away-kit; readnorwich.com/2015/07/17/our-thoughts-on-the-away-kit', true, NULL),
  ('Norwich City', 3, 'GK third', '#808080', NULL, NULL, '#ff4fa3', 'footballkitarchive.com/norwich-city-2015-16-gk-third-kit', false, NULL),
  ('Southampton', 1, 'GK 1', '#1f4fbf', NULL, NULL, NULL, 'footballkitarchive.com/southampton-2015-16-gk-1-kit', false, 'weak: shade unknown'),
  ('Stoke City', 1, 'GK home', '#6cb4e4', NULL, NULL, '#000000', 'footyheadlines.com/2015/04/new-balance-stoke-city-15-16-kits.html', false, NULL),
  ('Stoke City', 2, 'GK away', '#ff7a00', NULL, NULL, '#000000', 'footyheadlines.com/2015/04/new-balance-stoke-city-15-16-kits.html', false, NULL),
  ('Sunderland', 1, 'GK 1', '#1e5aa8', NULL, NULL, '#e21b23', 'footyheadlines.com/2015/06/sunderland-15-16-kit.html; footballkitarchive.com/sunderland-2015-16-gk-1-kit', true, NULL),
  ('Sunderland', 2, 'GK 2', '#808080', NULL, NULL, '#ff4fa3', 'footballkitarchive.com/sunderland-2015-16-gk-2-kit', false, NULL),
  ('Sunderland', 3, 'GK 3', '#ff7a00', NULL, NULL, '#e21b23', 'footballkitarchive.com/sunderland-2015-16-gk-3-kit', false, NULL),
  ('Swansea City', 1, 'GK red', '#c8102e', NULL, NULL, '#1f3f99', 'footyheadlines.com/2015/06/swansea-city-15-16-kit.html; footballkitarchive.com/swansea-city-2015-16-gk-away-kit', false, 'footyheadlines'' red keeper shirt and footballkitarchive''s GK away may be the same shirt; home vs away unresolved'),
  ('Swansea City', 3, 'GK third', '#ffd700', NULL, NULL, '#000000', 'footballkitarchive.com/swansea-city-2015-16-gk-third-kit', false, NULL),
  ('Tottenham Hotspur', 1, 'GK home', '#1e5b3a', NULL, NULL, '#ffffff', 'tottenhamhotspur.com/news/1023673/new-2015-16-under-armour-home-kit-out-now; footyheadlines.com/2015/05/tottenham-hotspur-15-16-kit.html', true, 'forest green'),
  ('Tottenham Hotspur', 2, 'GK away', '#f0e68c', NULL, NULL, '#5f9ea0', 'footballfashion.org/wordpress/2015/07/17/tottenham-hotspur-201516-under-armour-away-kit/; footballkitarchive.com/tottenham-hotspur-2015-16-gk-away-kit', true, 'sunbleached yellow'),
  ('Watford', 1, 'GK 1', '#87ceeb', NULL, NULL, '#000000', 'footballkitarchive.com/watford-fc-2015-16-gk-kit', false, 'possibly carried over from 2014/15'),
  ('West Bromwich Albion', 1, 'GK 1', '#808080', NULL, NULL, '#ff69b4', 'footballkitarchive.com/west-bromwich-albion-2015-16-gk-1-kit', false, NULL),
  ('West Ham United', 1, 'GK home', '#2e8b57', '#2e8b57', '#2e8b57', NULL, 'footyheadlines.com/2015/06/west-ham-united-15-16-kit.html; westhamunitedblog.co.uk/2015/06/19/pictures-gorgeous-west-ham-home-kit-2015-16-revealed-by-umbro-a-tribute-to-the-boleyn-ground/', true, 'shorts and socks from the fan blog''s "all green"')
  ) AS v(team, o, label, shirt, shorts, socks, trim, source, confirmed, note)
  JOIN game_demo_teams t ON t.name = v.team;

INSERT INTO game_official_kits (level, kit_order, label, shirt, shorts, socks, trim, source, confirmed, note) VALUES
 ('pro', 1, 'Black', '#000000', '#000000', '#000000', NULL, 'refereekithistory.com/premier-league/ (2014-16 image); dutchreferee.com/nike-2014-2015-referee-kit/', true, 'PGMOL, Nike 2014-16 range'),
 ('pro', 2, 'Volt yellow', '#f6ff00', '#000000', '#000000', NULL, 'refereekithistory.com/premier-league/ (2014-16 image); dutchreferee.com/nike-2014-2015-referee-kit/', true, NULL),
 ('pro', 3, 'Grey', '#c9c9c9', '#000000', '#000000', NULL, 'refereekithistory.com/premier-league/ (2014-16 image); dutchreferee.com/nike-2014-2015-referee-kit/', true, NULL),
 ('pro', 4, 'Turquoise', '#00d8d0', '#000000', '#000000', NULL, 'refereekithistory.com/premier-league/ (2014-16 image); dutchreferee.com/nike-2014-2015-referee-kit/', true, 'the range''s fourth colour; the image shows turquoise, the Dutch blog says green');

UPDATE game_taxonomy_categories
   SET gap = 'Laws 7, 8, 10 not listed; zones and physics not rows; lines zero-width; ball pressure, substitutes, cards not modelled; 12 of the 2015/16 keeper kits not found (Villa none); restart distances (Laws 8, 13-17) still in tactic_restarts'
 WHERE code = 'laws';
COMMIT;
