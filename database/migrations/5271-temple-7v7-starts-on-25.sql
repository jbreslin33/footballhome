-- Temple 7v7 indoor moves off 2026.24 and starts on 2026.25 (owner
-- 2026-12-02: "i guess we could push temple invoice to to 25 and on?").
-- Still finishes by February (mig 5094: "spread temple indoor over invoices
-- through february"): 6 payments on the sheets due 12/18, 1/1, 1/15, 1/29,
-- 2/12, 2/26 — $429.67 each, the last $429.69 (Invoice::draft's last-absorbs-
-- rounding).  2026.24 (id 28) loses its 1 of 7 ($368.29).  No older invoice
-- carries Temple.
BEGIN;
DELETE FROM invoice_lines l USING invoices i
 WHERE i.id = l.invoice_id AND l.plan_id = 29 AND i.id = 28 AND NOT i.is_final;
UPDATE invoice_installment_plans
   SET installment_count = 6, starts_invoice_year = 2026, starts_invoice_number = 25
 WHERE id = 29 AND description LIKE 'Temple 7v7 indoor%';
UPDATE invoices SET updated_at = now() WHERE id = 28;
COMMIT;
