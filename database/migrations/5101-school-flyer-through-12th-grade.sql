-- 5101: the school handout's age range (owner 11/28: "we do allow up to 12th grade").
UPDATE message_templates SET body = 'Boys & girls · Pre-K through 12th grade · every level welcome'
 WHERE kind = 'flyer_schools' AND tier = 'subtitle';
