-- 5361 — Tri County dues on 2026.25 are $63.45, not $60 (owner 12/04: "actually 63.45").
-- Fixes mig 5360's one-payment plan; also the line itself if #25 was already drafted (draft only).
BEGIN;

UPDATE invoice_installment_plans SET total_amount = 63.45
 WHERE issuer_id = 1 AND description = 'Tri County League Dues (Womens)'
   AND starts_invoice_year = 2026 AND starts_invoice_number = 25;

UPDATE invoice_lines l SET rate = 63.45, amount = 63.45
  FROM invoice_installment_plans p, invoices i
 WHERE l.plan_id = p.id AND i.id = l.invoice_id AND NOT i.is_final
   AND p.issuer_id = 1 AND p.description = 'Tri County League Dues (Womens)'
   AND p.starts_invoice_year = 2026 AND p.starts_invoice_number = 25;

COMMIT;
