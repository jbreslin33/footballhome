-- APSL TeamPass payments from 10/7 onto James's invoices, spread through
-- February (owner 2026-12-02: "all paments from 10/7 that went into teampass
-- need go into invoices from here forward. spread out through feb";
-- "ddont touch old ionvies").
--
-- TeamPass "List of Transactions" (Lighthouse 1893 SC, fcID 5888) payments:
-- 10/7 $250, 10/13 $250, 10/22 $250, 11/6 $250, 11/12 $500, 11/24 $250 =
-- $1,750.  Billed at the card amount ($250 → $257.78, +3.11% fee):
-- 5 × $257.78 + $515.56 = $1,804.46 = 7 × $257.78 exactly.
--
-- Replaces mig 5262's three single $257.78 lines on 2026.24 (id 28) with
-- payment 1 of 7; the sheets due 12/18, 1/1, 1/15, 1/29, 2/12, 2/26 carry
-- 2..7.  Older invoices are not touched.
BEGIN;

DELETE FROM invoice_lines
 WHERE invoice_id = 28
   AND plan_id IS NULL
   AND description LIKE 'APSL league dues & player registration (paid %)'
   AND EXISTS (SELECT 1 FROM invoices WHERE id = 28 AND NOT is_final);

WITH plan AS (
    INSERT INTO invoice_installment_plans (issuer_id, category, description, total_amount, installment_count, show_total)
    SELECT 1, 'league_dues', 'APSL league dues & player registration (TeamPass 10/7–11/24)', 1804.46, 7, true
     WHERE NOT EXISTS (SELECT 1 FROM invoice_installment_plans
                        WHERE issuer_id = 1 AND description = 'APSL league dues & player registration (TeamPass 10/7–11/24)')
    RETURNING id
)
INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order)
SELECT 28, 'league_dues', 'APSL league dues & player registration (TeamPass 10/7–11/24)', 1, 257.78, 257.78, plan.id, 1,
       (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = 28)
  FROM plan
 WHERE EXISTS (SELECT 1 FROM invoices WHERE id = 28 AND NOT is_final);

UPDATE invoices SET updated_at = now() WHERE id = 28;

COMMIT;
