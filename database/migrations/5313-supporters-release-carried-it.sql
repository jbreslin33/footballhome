-- 🥁 Supporters press-release poster (mig 5311): the handing-on before "Now it's your turn" (James 12/03 "i feel like
-- we need those that built and continue to build lh understood that others would come after them and tried to pass
-- it on" · "that its understood that generations need to carry it?").  Replaces the good-times/hard-times line;
-- card regenerated (generate-supporters-release.js).
BEGIN;

UPDATE message_templates SET body = replace(body,
  'Every club has good times and hard times. Lighthouse came through all of them for one reason: people who showed up.',
  'The people who built Lighthouse knew they were only carrying it for a while, and so do the people building it today. Through good times and hard times, each generation carried it, then handed it on.')
 WHERE kind = 'meta_ad_caption' AND tier = 'supporters-release';

COMMIT;
