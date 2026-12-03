-- 🥁 Supporters "It always starts with a few people.": "Some groups make the flags and banners. Some tailgate before
-- every home game. Some give back to their neighbourhood. Some do all of it." (James 12/03 "some make flags and
-- banners, some tailgate before matches, some support the neighboorhood. some do all the above." · "yes put it on").
-- Card regenerated.
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Some of the things supporters do: stand together, make the flags and banners, tailgate before home games, travel to away games, and give back to their neighbourhoods.',
  'Some groups make the flags and banners. Some tailgate before every home game. Some give back to their neighbourhood. Some do all of it.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-started-small';

COMMIT;
