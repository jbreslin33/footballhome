-- 5098: the school handout's headline without "season" (owner 11/28: "not sure i like season") — the club plays year-round.
UPDATE message_templates SET body = 'Come Play Soccer!' WHERE kind = 'flyer_schools' AND tier = 'title';
