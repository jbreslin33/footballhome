-- 5215 — 🗻 To do 143 rewritten to the owner's plan (12/01): "apsl pyramid should just be apsl. mls just mls. then there can
-- be a usa soccer pyramid (all affiliated leagues). we can even have a ncaa pyramid. divion 1 at top etc. ncaa is not
-- affiliated with us soccer. i would love to see one for another country too. this will grow beyond pills so it needs to
-- be drop downs. pick country then it would show thier pyradmid. for usa we have a mess of a pyramde so ours could have
-- pills but also maybe a drop down."
BEGIN;
UPDATE person_todos
   SET title = 'Pyramid: country + pyramid drop-downs',
       body = $b$Make #pyramid the one place for football pyramids: pick a country, see its pyramid.
- Done 12/01: links read footballhome.org/#pyramid/<league> (#pyramid/apsl, #pyramid/usl …); old #apsl-pyramid links still open.
- Names: each league's pyramid is just its name (APSL, MLS, USL …), not "APSL pyramid".
- USA: one "USA soccer pyramid" with every US Soccer–affiliated league; each league on its own too (pills, plus a drop-down as the list grows).
- NCAA pyramid: Division I at the top, then II, III …; separate from US Soccer (not affiliated).
- Other countries: a country drop-down first, then that country's pyramid (England first?).$b$
 WHERE id = 143 AND person_id = 1 AND done_at IS NULL;
COMMIT;
