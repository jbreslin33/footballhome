-- 5360 — $60 Tri County league dues (women) onto James's NEXT invoice, 2026.25 (12/4–12/17, due 12/18).
-- Owner 12/04: "add 60 to invoice next one i think its 25 as we sent out this friday invoice. 60 for tri county
-- league dues". 2026.24 went out Friday 12/4 — not touched (owner 12/02: never touch old invoices).
-- 2026.25 isn't drafted yet, so this is a one-payment plan that starts on #25: Invoice::createNumbered puts it
-- on the sheet when the draft is made (same as the APSL plan, mig 5263). Same wording as the 2026.23 line.
BEGIN;

INSERT INTO invoice_installment_plans (issuer_id, category, description, total_amount, installment_count, show_total,
                                       starts_invoice_year, starts_invoice_number, club_section_id)
SELECT 1, 'league_dues', 'Tri County League Dues (Womens)', 60.00, 1, false, 2026, 25,
       (SELECT id FROM club_sections WHERE name = 'Womens')
 WHERE NOT EXISTS (SELECT 1 FROM invoice_installment_plans
                    WHERE issuer_id = 1 AND description = 'Tri County League Dues (Womens)'
                      AND starts_invoice_year = 2026 AND starts_invoice_number = 25);

-- If #25 already exists by the time this runs, put the line straight on it (still a draft only).
INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, plan_id, installment_no, sort_order, club_section_id)
SELECT i.id, p.category, p.description, 1, p.total_amount, p.total_amount, p.id, 1,
       (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM invoice_lines WHERE invoice_id = i.id), p.club_section_id
  FROM invoices i
  JOIN invoice_installment_plans p ON p.issuer_id = 1 AND p.description = 'Tri County League Dues (Womens)'
                                  AND p.starts_invoice_year = 2026 AND p.starts_invoice_number = 25
 WHERE i.issuer_id = 1 AND i.invoice_year = 2026 AND i.invoice_number = 25 AND NOT i.is_final
   AND NOT EXISTS (SELECT 1 FROM invoice_lines l WHERE l.plan_id = p.id);

COMMIT;
