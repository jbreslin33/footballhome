-- Temple 7v7 indoor is a league entry (Lighthouse in Temple's A and C
-- divisions, mig 3102), not a field rental (owner 2026-12-02: "why is temple
-- under field rentals and not league").  Mig 5094 filed its plan under
-- field_rentals; move the plan (so payments 2..7 follow) and its 1 of 7 on
-- the open 2026.24 (id 28) to league_dues.  Older invoices: none carry it.
BEGIN;
UPDATE invoice_installment_plans SET category = 'league_dues'
 WHERE id = 29 AND description LIKE 'Temple 7v7 indoor%';
UPDATE invoice_lines l SET category = 'league_dues'
  FROM invoices i
 WHERE i.id = l.invoice_id AND NOT i.is_final AND l.plan_id = 29 AND i.id = 28;
UPDATE invoices SET updated_at = now() WHERE id = 28;
COMMIT;
