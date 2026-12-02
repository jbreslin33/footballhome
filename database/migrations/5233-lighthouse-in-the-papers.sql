-- 5233 — 📰 Lighthouse in the Papers: a newspaper history of the club for Marketing → Profiles.
-- Owner 12/01: "in marketing profiles do research on lighthouse and make a whole history using newspapers in
-- browser … like we did with Brian Breslin … this should go into db though too".
-- Research: Newspapers.com (owner's subscription, read in Chrome) + Library of Congress Chronicling America
-- (public domain, IIIF crops). Summaries say what each clipping says; nothing is embellished. Clipping images
-- live in frontend/exhibit/lighthouse-papers-clips/ — post-1990 articles are cited only (no image: copyright).
-- Tables are generic (any profile): profiles → profile_eras → profile_clippings, newspapers normalised.
-- Rendered by /exhibit/lighthouse-in-the-papers.html and the /profiles/ landing via /api/public/profiles.
BEGIN;

CREATE TABLE IF NOT EXISTS profiles (
    id          serial PRIMARY KEY,
    slug        text NOT NULL UNIQUE,
    name        text NOT NULL,
    kicker      text NOT NULL DEFAULT '',
    blurb       text NOT NULL DEFAULT '',
    links_label text NOT NULL DEFAULT '',
    intro       text NOT NULL DEFAULT '',
    thumb_url   text,
    page_url    text NOT NULL,
    sort_order  integer NOT NULL DEFAULT 0,
    is_active   boolean NOT NULL DEFAULT true,
    created_at  timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS newspapers (
    id   serial PRIMARY KEY,
    name text NOT NULL UNIQUE
);

CREATE TABLE IF NOT EXISTS profile_eras (
    id         serial PRIMARY KEY,
    profile_id integer NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    sort_order integer NOT NULL,
    years      text NOT NULL,
    title      text NOT NULL,
    intro      text NOT NULL DEFAULT '',
    UNIQUE (profile_id, sort_order)
);

CREATE TABLE IF NOT EXISTS profile_clippings (
    id           serial PRIMARY KEY,
    profile_id   integer NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    era_id       integer NOT NULL REFERENCES profile_eras(id) ON DELETE CASCADE,
    newspaper_id integer NOT NULL REFERENCES newspapers(id),
    published_on date NOT NULL,
    page_label   text NOT NULL DEFAULT '',
    source       text NOT NULL CHECK (source IN ('newspapers.com', 'loc.gov')),
    source_ref   text NOT NULL,
    headline     text NOT NULL,
    summary      text NOT NULL,
    image_path   text,
    UNIQUE (profile_id, source, source_ref)
);
CREATE INDEX IF NOT EXISTS profile_clippings_profile_idx ON profile_clippings (profile_id, published_on);

INSERT INTO profiles (slug, name, kicker, blurb, links_label, intro, thumb_url, page_url, sort_order) VALUES
 ('lighthouse', 'Lighthouse in the Papers', 'The club',
  'A history of the Lighthouse told by the newspapers that covered it: Esther Kelly''s Kensington mission, the Boys'' Club, Front & Erie, five national junior titles, and the field where Philadelphia played its big games.',
  'Clippings · Eras · Sources →',
  'This history is built from newspaper clippings. Each entry gives the paper, the date and the page, and the summary only says what that clipping says. Where papers disagree, as they do on the founding year, the disagreement is left in.',
  '/exhibit/lighthouse-papers-clips/1957-07-01_176050955.png', '/exhibit/lighthouse-in-the-papers.html', 1),
 ('brian-breslin', 'Brian Breslin', 'In memory',
  'Archbishop Ryan & Bucknell — soccer, cross country, track. Physics and mathematics. In the papers 116 times, and never mentioned one of them.',
  'Video · Eulogy · Brian in the Papers · Stats →', '',
  '/exhibit/video/brian-breslin-poster.jpg', '/exhibit/brian-breslin.html', 2)
ON CONFLICT (slug) DO NOTHING;

INSERT INTO newspapers (name) VALUES
 ('Evening Public Ledger'),
 ('Philadelphia Daily News'),
 ('The Morning Call (Associated Press)'),
 ('The Philadelphia Inquirer')
ON CONFLICT (name) DO NOTHING;
INSERT INTO profile_eras (profile_id, sort_order, years, title, intro)
SELECT p.id, v.s, v.y, v.t, v.i FROM profiles p, (VALUES
 (1, '1886–1900', 'The Lighthouse and its Boys'' Club', 'Esther Kelly ran a mission for Kensington''s mill workers out of a building on Lehigh Avenue that locals called the Lighthouse. Her 1945 obituary dates the start to 1886; club lore says 1893. In the late 1890s the Church Club of Philadelphia joined her to start a boys'' club, and in 1900 they laid the corner-stone of its building at Somerset and Howard.'),
 (2, '1901–1929', 'Front & Erie', 'By 1906 Lighthouse teams were playing association football at Front Street and Erie Avenue, with cricket and other sports alongside. Through the 1920s the club won league titles, ran seven and eight teams a season, and the papers called it the centre of soccer in the city.'),
 (3, '1937–1945', 'The founder honoured', 'Philadelphia named Esther Kelly Bradford its outstanding woman of 1937. She died in 1945, when the Lighthouse ran a men''s club, a boys'' club, a women and girls'' club, a day nursery and a music school.'),
 (4, '1938–1967', 'National junior champions', 'Five national junior titles (the cup now called the McGuire Cup): 1938 at Bridgeville, PA; 1948 at Holmes Stadium; 1949 in St. Louis; and 1957 and 1967 at home on Lighthouse Field.'),
 (5, '1952–1972', 'The city’s soccer ground', 'Lighthouse Field at Front & Erie was where Philadelphia staged big soccer: Manchester United in 1952, the American Soccer League champion Uhrik Truckers in 1955, and league soccer into the 1970s.'),
 (6, '1994–2026', 'Remembered', 'Later papers keep coming back to Lighthouse: the 1994 World Cup, the old Somerset Street clubhouse still in use as a PAL centre, and the 2026 World Cup coming to Philadelphia.')
) AS v(s, y, t, i) WHERE p.slug = 'lighthouse'
ON CONFLICT (profile_id, sort_order) DO NOTHING;

INSERT INTO profile_clippings (profile_id, era_id, newspaper_id, published_on, page_label, source, source_ref, headline, summary, image_path)
SELECT p.id, e.id, n.id, v.d::date, v.pg, v.src, v.ref, v.h, v.sm, v.img
FROM (VALUES
 (1, 'The Philadelphia Inquirer', '1900-10-14', '3', 'newspapers.com', '168107955', 'Corner-Stone of the Future Home Laid at Somerset and Howard Streets', 'In a drizzling rain George C. Thomas laid the corner-stone of the new Boys'' Club building at Somerset and Howard streets, with Bishop Ozi W. Whitaker leading the service and hundreds of boys watching. Francis A. Lewis told how a group of men had decided "two years ago" to found a boys'' club, picked Kensington, and formed "a sort of alliance with Miss Kelly, who has charge of the ''Lighthouse'' on Lehigh avenue," under the Church Club of Philadelphia. The box in the stone held the club charter, reports, and two pledges signed by boys that they would never use tobacco or liquor.', '/exhibit/lighthouse-papers-clips/1900-10-14_168107955.png'),
 (2, 'The Philadelphia Inquirer', '1903-08-30', '13', 'newspapers.com', '168525553', 'Low Scores Rule in Cricket Games', 'Lighthouse also played cricket: in the Minor League Cup, "Linden scored a point over Lighthouse." Lighthouse sides ran in several sports, not only soccer.', '/exhibit/lighthouse-papers-clips/1903-08-30_168525553.png'),
 (2, 'The Philadelphia Inquirer', '1906-02-18', '15', 'newspapers.com', '168367593', 'Lighthouse Won Close Game', '"At Front street and Erie avenue yesterday, the Lighthouse association football team beat the Eden team 3 to 2." Already playing soccer at the Front & Erie ground in 1906. Goals by Lyall, Jowett and Ward.', '/exhibit/lighthouse-papers-clips/1906-02-18_168367593.png'),
 (2, 'The Philadelphia Inquirer', '1920-04-25', '22', 'newspapers.com', '169227977', 'Lighthouse Soccermen Awarded Honors', 'The Lighthouse Boys'' Club Blue team won the First Division of the Philadelphia Clubs'' Soccer League, losing only one game all season. Captain Robert Fletcher had played for "the former Lighthouse teams when they were at their best." Lighthouse had also won the league the year before (1919).', '/exhibit/lighthouse-papers-clips/1920-04-25_169227977.png'),
 (2, 'Evening Public Ledger', '1922-09-26', '19', 'loc.gov', 'loc:sn83045211/1922-09-26/ed-1/?sp=19', 'Seven Soccer Elevens for Lighthouse B.C.', 'By William S. Dallas. The Lighthouse Boys'' Club, "at Mascher and Somerset streets to be exact," is "the center of soccer-football interest in this city," with "a background of twenty-five years of successful soccer" — dating it to 1897. More than 150 boys tried out for seven teams. The club had "unexcelled training quarters and a sixteen-acre athletic field," and its players were "coached to play the ball and not the man, trained to be gentlemen on as well as off the field." Pictured: Elmer A. Schroeder, president of the Allied American Football Association.', '/exhibit/lighthouse-papers-clips/1922-09-26_loc-epl-19.jpg'),
 (2, 'The Philadelphia Inquirer', '1923-03-11', '21', 'newspapers.com', '170806935', 'Lighthouse Wins Soccer Title, 3-1', 'The Lighthouse Blues "retained a reputation for being admirable mudhorses" and "all but swam into a 3 to 1 victory" over Mt. Pisgah at Front Street and Erie Avenue, clinching the Third Division, Northeast Section championship. Goals by Dunn, Joyce and Boyle.', '/exhibit/lighthouse-papers-clips/1923-03-11_170806935.png'),
 (2, 'The Philadelphia Inquirer', '1923-12-18', '21', 'newspapers.com', '170738784', 'Soccer Is Booming at Lighthouse Boys'' Club', 'By Levi Wilcox. So many boys play at the club at Howard and Somerset streets "every Saturday half holiday that eight teams sport their colors." Well-known players — "Dick" Spalding, "Jimmy" Scott, Blakey and others — coach the youngsters. The first team plays in the First Division of the Allied League.', '/exhibit/lighthouse-papers-clips/1923-12-18_170738784.png'),
 (2, 'The Philadelphia Inquirer', '1929-12-15', '50', 'newspapers.com', '172289492', 'Lighthouse Booters Trip First Germans', 'By Levi Wilcox, with a half-page action photo. Lighthouse Boys'' Club 4, First German 1 at Front Street and Erie Avenue — "a round dozen" wins with only one defeat. Bee scored three; the paper praised the "wonderful combination" of the Lighthouse forwards.', '/exhibit/lighthouse-papers-clips/1929-12-15_172289492.png'),
 (3, 'The Philadelphia Inquirer', '1937-12-29', '19', 'newspapers.com', '171424458', 'Mrs. Robert R. P. Bradford Receives Gimbel Award for Work at ''Lighthouse''', 'By Julia O''Keeffe, with a photograph. Esther Kelly Bradford — "a kindly, white-haired woman of 72, without fame, known best to the mill workers of Kensington" — was named Philadelphia''s outstanding woman of 1937 before 500 women at the Gimbel store, with a $1000 check for the Lighthouse.', '/exhibit/lighthouse-papers-clips/1937-12-29_171424458.png'),
 (4, 'The Philadelphia Inquirer', '1938-05-30', '18', 'newspapers.com', '171180220', 'Lighthouse Wins Soccer Crown', 'National Junior champions of the United States. Lighthouse, Eastern division champions, beat the Pittsburgh Beadlings, Western titlists, 1-0 at Bridgeville Field. Scoreless after 90 minutes; nine minutes into the first extra period Bobbie McGinley scored a penalty. "The crowd rushed on the field and the second extra period could not be played." The referee awarded the game to Philadelphia.', '/exhibit/lighthouse-papers-clips/1938-05-30_171180220.png'),
 (3, 'The Philadelphia Inquirer', '1945-08-25', '16', 'newspapers.com', '171466129', 'Mrs. Bradford Dies at Home', 'Obituary of Esther Kelly Bradford, "of the Lighthouse Club, which she organized among the textile workers," winner of the Gimbel Award as outstanding woman of 1937. The paper says she "started the Lighthouse organization in 1886 in a two-room clubhouse" (other sources say 1893). By 1945: the Lighthouse Men''s Club, Boys'' Club, Women and Girls'' Club, Day Nursery and Music School. Her death also ran on page 1 of the Scranton Times-Tribune.', '/exhibit/lighthouse-papers-clips/1945-08-25_171466129.png'),
 (4, 'The Philadelphia Inquirer', '1948-06-14', '22', 'newspapers.com', '176222181', 'Lighthouse Boys Club Beats St. Louis for U.S. Jr. Title, 1-0', 'National Junior champions again. Lighthouse beat Schumaker Club of St. Louis 1-0 at Holmes Stadium, L St. and Erie Ave., scoring in the last two minutes: former Frankford High captain Jack McKay''s corner from the right "barely shot under the upright for the championship." Dave Rodgers in goal had kept it level.', '/exhibit/lighthouse-papers-clips/1948-06-14_176222181.png'),
 (4, 'The Philadelphia Inquirer', '1949-05-22', '53', 'newspapers.com', '172172096', 'Lighthouse Wins 2d Title in Row', 'National Junior Cup for the second year running: Lighthouse beat Windsor AC 2-1 in St. Louis. All three goals came in the last two minutes. St. Louis led 1-0; fullback Jim Eaise stole the ball and Albert Didriksen equalised after the keeper fumbled, then Northeast High''s Bob Casey scored the winner seconds later.', '/exhibit/lighthouse-papers-clips/1949-05-22_172172096.png'),
 (5, 'The Philadelphia Inquirer', '1952-05-12', '24', 'newspapers.com', '172776644', 'English Booters Beat Stars, 4-0', 'Manchester United, champions of the English First Division, beat a Philadelphia All-Star side 4-0 "before 3000 at Lighthouse Field, Front st. and Erie ave." Walter Bahr played for the Stars; Jack Rowley opened the scoring after 33 minutes.', '/exhibit/lighthouse-papers-clips/1952-05-12_172776644.png'),
 (5, 'The Philadelphia Inquirer', '1955-04-04', '26', 'newspapers.com', '174806097', 'Uhriks Win, 1-0, Over Eintracht, But Lose Title on Total Goals, 4-3', 'Professional soccer at the Lighthouse ground: Uhrik Truckers, the American Soccer League''s newly crowned champions, beat Eintracht SC of New York 1-0 "at Lighthouse BC Field, Front st. and Erie ave." in the Eastern U.S. series, but lost the title 4-3 on aggregate. Tommy Oliver scored.', '/exhibit/lighthouse-papers-clips/1955-04-04_174806097.png'),
 (4, 'The Philadelphia Inquirer', '1957-07-01', '30', 'newspapers.com', '176050955', 'Lighthouse United Wins U.S. Junior Title', 'Fourth National Junior title, won at home on Lighthouse Field, Front St. and Erie Ave.: Lighthouse Boys'' Club United 1, Kriegshausers of St. Louis 0. Mickey Gallagher, at right wing for coach Jim McCrane, scored on a rebound just after the start of the second period. Unbeaten in 1957 — 20 wins. (The paper lists the earlier titles as 1936, 1947, 1948; the 1938, 1948 and 1949 reports on this page date them 1938, 1948, 1949.)', '/exhibit/lighthouse-papers-clips/1957-07-01_176050955.png'),
 (4, 'The Philadelphia Inquirer', '1967-06-26', '28', 'newspapers.com', '179227955', 'Jr. Soccer Title For Lighthouse', 'Fifth National Junior title, again on Lighthouse Field: Lighthouse Boys Club 2, St. Philip Neri of St. Louis 1. Halfbacks Tom Smith and Chuck Savage held off a late St. Louis surge — the Western champions'' first loss after 18 wins. Coach Phil Miller''s side finished 22-1-1.', '/exhibit/lighthouse-papers-clips/1967-06-26_179227955.png'),
 (5, 'The Philadelphia Inquirer', '1972-04-09', '73', 'newspapers.com', '179990047', 'Sunday''s Soccer Schedule', 'Still at Front & Erie in the 1970s: in the United Soccer League First Division, "Lighthouse BC vs. Phoenix SC, Front & Erie." The Lighthouse senior side was playing league soccer on its own field 75 years after the club began.', '/exhibit/lighthouse-papers-clips/1972-04-09_179990047.png'),
 (6, 'The Philadelphia Inquirer', '1994-06-16', 'D12', 'newspapers.com', '176663506', 'Philadelphia''s soccer roots run deep', 'World Cup 1994 feature by Mike Jensen, opening at the Lighthouse Boys Club fields at Front Street and Erie Avenue — "what was once the crossroads of the sport in Philadelphia." He describes the grandstand falling apart: the top rows had collapsed and a tree was growing through the stands. The Lighthouse complex was "founded by a Philadelphia socialite in 1897," with three full-size soccer fields. Walter Bahr, "Kensington''s representative on the 1950 World Cup team," and Benny McLaughlin remember when Lighthouse ran eight soccer teams in each age group; by 1994 the ground was used for baseball and softball.', NULL),
 (6, 'Philadelphia Daily News', '2016-09-14', '11', 'newspapers.com', '226051123', 'After-school program directory', 'In the Daily News after-school directory, the 1900 clubhouse at 141 W. Somerset St. is listed as the "Lighthouse PAL Center — Police Athletic League," offering sports including soccer. The building from the 1900 corner-stone story is still being used for youth sport.', NULL),
 (6, 'The Morning Call (Associated Press)', '2026-06-09', 'C2', 'newspapers.com', '1348092624', 'Philadelphia''s World Cup history', 'Associated Press World Cup history piece, run by papers across Pennsylvania as the 2026 World Cup came to Philadelphia. It names Elmer Schroeder — U.S. Football Association president and manager of the 1934 World Cup team — as a former director of Lighthouse Boys Club; Francis "Hun" Ryan as a Lighthouse product on the 1928 and 1936 Olympic teams; and Benny McLaughlin, "a Philly native who came up at Lighthouse," a U.S. international from 1948 to 1957.', NULL)
) AS v(era, paper, d, pg, src, ref, h, sm, img)
JOIN profiles p ON p.slug = 'lighthouse'
JOIN profile_eras e ON e.profile_id = p.id AND e.sort_order = v.era
JOIN newspapers n ON n.name = v.paper
ON CONFLICT (profile_id, source, source_ref) DO NOTHING;

INSERT INTO schema_migrations (filename) VALUES ('5233-lighthouse-in-the-papers.sql') ON CONFLICT DO NOTHING;
COMMIT;
