-- Three APSL payments James made that were on no invoice (owner 2026-12-02:
-- "we have apsl payment $257.78 on nov 9, 13, 25 do we have these in there?"
-- · "they are apsl leuage dues, apsl player registration fees").
-- Not part of the APSL League Dues plan (12), which closed 16 of 16 on
-- 2026.23.  One line per payment on the upcoming sheet, 2026.24 (id 28),
-- each dated the day it was paid.
BEGIN;

INSERT INTO invoice_lines (invoice_id, category, description, quantity, rate, amount, line_date, sort_order)
SELECT 28, 'league_dues', v.descr, 1, 257.78, 257.78, v.d,
       (SELECT COALESCE(MAX(sort_order), 0) FROM invoice_lines WHERE invoice_id = 28) + v.k
  FROM (VALUES (1, DATE '2026-11-09', 'APSL league dues & player registration (paid 11/9)'),
               (2, DATE '2026-11-13', 'APSL league dues & player registration (paid 11/13)'),
               (3, DATE '2026-11-25', 'APSL league dues & player registration (paid 11/25)')) AS v(k, d, descr)
 WHERE EXISTS (SELECT 1 FROM invoices WHERE id = 28 AND NOT is_final)
   AND NOT EXISTS (SELECT 1 FROM invoice_lines l WHERE l.invoice_id = 28 AND l.description = v.descr);

UPDATE invoices SET updated_at = now() WHERE id = 28;

COMMIT;
