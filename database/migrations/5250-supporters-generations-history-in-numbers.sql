-- 🥁 "Every generation since 1893" tells the club's history in five numbers, on the card and at the top of the caption
-- (James 12/01: "ok keep every gen since 1893 kept this club going. i think we need to quickly tell the history of the
-- club lol which is hard. 7 US SOccer hall of famers. x wordl cup players, 5 national u19 champtionships etc?").
-- Counts as frontend/exhibit/lighthouse-history.html gives them: 7 National Soccer Hall of Famers, 2 World Cup players,
-- 4 U.S. Olympians, 5 national U-19 titles (1938, 1948, 1949, 1957, 1967); Man United 1952 (Inquirer clipping).
BEGIN;
UPDATE message_templates SET body =
'Every generation since 1893 kept this club going.

7 National Soccer Hall of Famers. 2 World Cup players. 4 U.S. Olympians. 5 national U-19 titles. Manchester United played on our field in 1952, and the Uhrik Truckers, champions of the American Soccer League, made it their home.

It happened here, at Front & Erie. Now it''s your turn: Lighthouse is starting a supporters'' group, and what it turns into is up to the people who show up.

First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, Front & Erie. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.',
       updated_at = now()
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-generations';
COMMIT;
