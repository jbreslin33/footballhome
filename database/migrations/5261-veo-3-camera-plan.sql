-- Veo 3 camera on James's invoices (owner 2026-12-02: "1564.92 veo 3 camera.
-- spread over invoices through february").
--
-- Seven sheets fall due from now through February: 2026.24 (due 12/4) and
-- the ones due 12/18, 1/1, 1/15, 1/29, 2/12, 2/26.  $1,564.92 / 7 = $223.56
-- exactly.  Payment 1 goes on the open 2026.24 draft (invoice id 28); the
-- auto-drafted sheets after it carry 2..7 through openPlans().  The XbotGo
-- Falcon plan (24) is left as it is.
BEGIN;

WITH plan AS (
    INSERT INTO invoice_installment_plans (issuer_id, category, description, total_amount, installment_count, show_total)
    SELECT 1, 'equipment', 'Veo 3 camera', 1564.92, 7, true
     WHERE NOT EXISTS (SELECT 1 FROM invoice_installment_plans WHERE issuer_id = 1 AND description = 'Veo 3 camera')
    RETURNING id
)
INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order)
SELECT 28, 'equipment', 'Veo 3 camera', 1, 223.56, 223.56, plan.id, 1,
       (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = 28)
  FROM plan
 WHERE EXISTS (SELECT 1 FROM invoices WHERE id = 28 AND NOT is_final);

UPDATE invoices SET updated_at = now() WHERE id = 28;

COMMIT;
