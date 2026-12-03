-- 🥁 Supporters "It always starts with a few people.": every story names its supporters' group (James 12/03
-- "annapolis needs supporter group" · "it does not mention it" · "we need the names of the all the suporters groups
-- mentined"): Chattahooligans (Chattanooga, since 2009), Northern Guard, Dutch Guard, South Slope Blues (Asheville),
-- Green Mountain Bhoys (Vermont), Bay Bhoys (Annapolis; no founding date claimed).  Sources in
-- scripts/generate-supporters-started-small.js.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(replace(replace(replace(body,
  'Friends started an amateur club. Today more than 3,000 fans own it,',
  'Friends started an amateur club, and the Chattahooligans were there from the first game. Today more than 3,000 fans own it,'),
  'A group of high school friends started a club in an amateur league. In 2025 it beat a professional team in the U.S. Open Cup.',
  'High school friends started a club in an amateur league. With the South Slope Blues behind it, in 2025 it beat a professional team in the U.S. Open Cup.'),
  'A supporters'' group started as a joke between a fan and the club''s founder.',
  'The Green Mountain Bhoys started as a joke between a fan and the club''s founder.'),
  'A new amateur club''s first home game drew 8,368 fans.',
  'A new amateur club, and the Bay Bhoys to wave the flags and lead the cheers. The first home game drew 8,368 fans.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
