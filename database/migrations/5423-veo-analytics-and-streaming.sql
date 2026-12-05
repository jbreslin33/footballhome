-- 5423: Veo analytics ($799) + live streaming ($399) join the Veo plan on
-- James's invoices (owner 12/05: "we need to add 799 and 399 to veo. same line
-- item just adjust prices over the length of sub till end of feb" · "799 is
-- for analytics package and 399 for streaming but it can be bundled to veo
-- camera subscription and hardware" · "obviously we cant adjust invoice from
-- last friday #24").
--
-- Plan 30 was $1,564.92 over 7 sheets; payment 1 ($223.56) went out on
-- 2026.24 (sent).  New total $1,564.92 + $799 + $399 = $2,762.92.  What is
-- left, $2,539.36, rides the six sheets due 12/18 → 2/26: 5 × $423.23 +
-- $423.21 (Invoice::openPlans spreads what is left over the payments left).
--
-- 2026.24 stays as sent: its line keeps "Veo 3 camera", $223.56, and — via
-- the new invoice_lines.plan_total_printed — the "$1,565 total" it printed.
BEGIN;

-- The plan total a line printed when it went out, when the plan changed later.
ALTER TABLE invoice_lines ADD COLUMN IF NOT EXISTS plan_total_printed numeric(10,2);

UPDATE invoice_lines l
   SET plan_total_printed = 1564.92
  FROM invoice_installment_plans p
 WHERE l.plan_id = p.id AND p.issuer_id = 1 AND p.description = 'Veo 3 camera'
   AND p.total_amount = 1564.92 AND l.plan_total_printed IS NULL;

UPDATE invoice_installment_plans
   SET total_amount = 2762.92,
       description  = 'Veo camera subscription & hardware'
 WHERE issuer_id = 1 AND description = 'Veo 3 camera' AND total_amount = 1564.92;

COMMIT;
