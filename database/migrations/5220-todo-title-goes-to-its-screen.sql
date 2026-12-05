-- 5220 — ✅ To do: tapping an item with a screen goes to that screen.
--
-- Owner 12/01: "mini pitch proposal. why on todo when i click it it says finish it and send it? it should
-- when clicked bring me to the working page for that" · "that page should have tools to send etc".
--   Frontend (no schema): a band box whose only due item has a link goes straight to it (no list);
--   in the list a linked item's title is the way there (➡ <title>) and Open › beside it unfolds the
--   details (mig 5205 kept for items with no screen). The send tools are already on the page
--   (#proposals/turf-mini-pitch: ticked recipients + ✉️ Gmail compose + the public link, mig 1713).
--   Data: the Mini Pitch item gets a title that says what it is; its body says how to send it.
BEGIN;

UPDATE person_todos
   SET title = 'Mini Pitch proposal: finish + send',
       body  = 'Finish the proposal on its page, tick who gets it and press ✉️ to email it (the public link goes with it).'
 WHERE person_id = 1 AND done_at IS NULL AND link = '#proposals/turf-mini-pitch'
   AND body = 'Finish it and send it';

COMMIT;
