-- 5099: the school handout's headline is "Play Soccer!" (owner 11/28: "play soccer").
UPDATE message_templates SET body = 'Play Soccer!' WHERE kind = 'flyer_schools' AND tier = 'title';
