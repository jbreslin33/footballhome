-- 5301 (2026-12-02) — 💳 Tuition ↩️ Bounced bank: every bank payment LA
-- recorded and then took back (the bank returned it), oldest first.
--
-- Owner 12/02 "question is jesueth payments going in and then failinng at bank
-- level?" (yes — 12 bank tries by his parent since 9/7, all returned) · "like
-- can we get list of failed bank payments in money? as a pill? n chrono order".
-- Data: GET /api/payments/bounced over person_payments_la_dropped (mig 1370's
-- 6-hourly reconcile).  Words here; client_side.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT 'Payments', v.label, 'payments_overview', v.tier, v.body, 700 + v.n, true
  FROM (VALUES
    (1,  '#tuition view pill: bounced bank payments',                 'bounced_pill',       '↩️ Bounced bank'),
    (2,  '#tuition bounced: loading',                                 'bounced_loading',    'Loading bounced bank payments…'),
    (3,  '#tuition bounced: summary ({n}, {total}, {people})',        'bounced_summary',    '{n} bounced · {total} · {people} members'),
    (4,  '#tuition bounced: line above the table',                    'bounced_note',       'Bank payments LeagueApps recorded and then took back: the bank returned them. Oldest first. Due = what LA says the member owes now.'),
    (5,  '#tuition bounced: none',                                    'bounced_empty',      'No bounced bank payments. ✓'),
    (6,  '#tuition bounced column: date tried',                       'bounced_col_tried',  'Tried'),
    (7,  '#tuition bounced column: member',                           'bounced_col_member', 'Member'),
    (8,  '#tuition bounced column: who paid',                         'bounced_col_payer',  'Paid by'),
    (9,  '#tuition bounced column: amount',                           'bounced_col_amount', 'Amount'),
    (10, '#tuition bounced column: when LA took it back',             'bounced_col_gone',   'Taken back'),
    (11, '#tuition bounced column: due now',                          'bounced_col_due',    'Due now'),
    (12, '#tuition bounced: months behind after due ({n})',           'bounced_months',     '{n} mo behind')
  ) AS v(n, label, tier, body)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'payments_overview' AND m.tier = v.tier);

INSERT INTO schema_migrations (filename) VALUES ('5301-tuition-bounced-bank-pill.sql') ON CONFLICT DO NOTHING;

-- Current members only — no pickup, camps or basketball (owner 12/02 "don't show pickup guys on there" · "only members").
UPDATE message_templates
   SET body = 'Bank payments LeagueApps recorded and then took back: the bank returned them. Current members only, oldest first. Due = what LA says the member owes now.'
 WHERE kind = 'payments_overview' AND tier = 'bounced_note' AND body NOT LIKE '%Current members only%';
