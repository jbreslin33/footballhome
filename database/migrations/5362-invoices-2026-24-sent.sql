-- 5362 — all four 2026.24 sheets (11/20–12/3, dated Fri 12/4) went out: mark them Final.
-- Owner 12/04: "they have been sent". Same as ticking Final on #invoices: freezes them so the calendar check /
-- default ref fees never touch them again. Totals as sent: James $2,843.50, Luke $285.00, Jamie $30.00, Anthony $288.75.
BEGIN;
UPDATE invoices SET is_final = true, updated_at = now()
 WHERE invoice_year = 2026 AND invoice_number = 24 AND NOT is_final;
COMMIT;
