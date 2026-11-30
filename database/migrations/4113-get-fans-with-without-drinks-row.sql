-- 📣 Get fans: the "With or without the rodeo" drinks row, which mig 4112's replace missed (its pattern carried a
-- trailing "|" the row doesn't have).  Ramiro sells the drinks on rodeo days.
BEGIN;
UPDATE proposal_sections s SET body = replace(s.body,
'|Food, drink and atmosphere already there|His vendors may clash with our BYOB and our food share',
'|Food, drink and atmosphere already there|Ramiro sells the drinks: no BYOB of ours that day; a share of his bar is the ask')
FROM proposals p WHERE p.id = s.proposal_id AND p.code = 'get-fans' AND s.heading = 'With or without the rodeo';
COMMIT;
