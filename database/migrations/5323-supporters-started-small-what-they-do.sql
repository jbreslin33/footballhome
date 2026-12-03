-- 🥁 Supporters "It always starts with a few people.": what supporters do (James 12/03 "and it can show what they
-- do?") — one line of the everyday, and Kingston's school supply drives as the proof.  Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(replace(body,
  'Now they tailgate every home match and follow the team on the road.',
  'Now they tailgate every home match, follow the team on the road and run school supply drives.'),
  'Every one of them started at the amateur level.',
  'What supporters do: stand together and sing, make the flags and banners, tailgate before home games, travel to away games, and give back to their neighbourhoods.

Every one of them started at the amateur level.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
