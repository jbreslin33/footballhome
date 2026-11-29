-- 5094: Temple 7v7 indoor spread over the invoices through February (owner 11/28: "temple 7v7 we just paid 933.50 and
-- then 2nd payment will be 1644.54 can we spread temple indoor over invoices through february" · "yes add it, show the
-- total"). $2,578.04 over 7 fortnightly invoices (#24 Dec 4 … #30 Feb 26): $368.29 each, the last $368.30.
-- As the app's "add plan" does (Invoice::createPlan): the plan, and its 1 of 7 on the open draft #24.
BEGIN;
WITH p AS (
  INSERT INTO invoice_installment_plans (issuer_id, category, description, total_amount, installment_count, show_total)
  VALUES (1, 'field_rentals', 'Temple 7v7 indoor ($933.50 paid + $1,644.54 second payment)', 2578.04, 7, true)
  RETURNING id)
INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order)
SELECT i.id, 'field_rentals', 'Temple 7v7 indoor ($933.50 paid + $1,644.54 second payment)', 1, 368.29, 368.29, p.id, 1,
       (SELECT coalesce(max(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = i.id)
  FROM p, invoices i WHERE i.issuer_id = 1 AND i.invoice_year = 2026 AND i.invoice_number = 24 AND NOT i.is_final;
UPDATE invoices SET updated_at = now() WHERE issuer_id = 1 AND invoice_year = 2026 AND invoice_number = 24;
COMMIT;
