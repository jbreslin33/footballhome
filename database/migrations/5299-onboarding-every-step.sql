-- 5299 (2026-12-02) — #onboarding 🆕 New members: one chip per onboarding step.
--
-- Owner 12/02: "we should on onboard show like we are rsvp status (like nefver
-- did), then also pro rate amount, whether pro rate is in la and whether it was
-- paid" · "sort of all the onboarding steps".  The card had two chips (RSVP
-- yes/no, prorate charged yes/no); now Team → Welcome → Opened app → RSVPs →
-- Came → Prorate (amount to add · in LA but unpaid · paid · not needed).
-- "Onboarded" itself is unchanged (answered an RSVP AND charged the prorate).
-- Data: NewMemberOnboarding::report (welcome_at, app_seen_at, rsvp_n/last,
-- came_n/last, absent_n, paid_usd, prorate_waived).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT 'Onboarding', v.label, 'onboarding', v.tier, v.body, 930 + v.n, true
  FROM (VALUES
    (1,  '#onboarding step: on a team',                                   'step_team_yes',         '✅ On a team'),
    (2,  '#onboarding step: no team',                                     'step_team_no',          '⬜ No team'),
    (3,  '#onboarding step: welcome sent ({date})',                       'step_welcome_yes',      '✅ Welcome {date}'),
    (4,  '#onboarding step: no welcome sent',                             'step_welcome_no',       '⬜ No welcome sent'),
    (5,  '#onboarding step: they or a parent opened the app ({date})',    'step_app_yes',          '✅ Opened app {date}'),
    (6,  '#onboarding step: never opened the app',                        'step_app_no',           '⬜ Never opened app'),
    (7,  '#onboarding step: RSVPs ({n}, {date} = last)',                  'step_rsvp_yes',         '✅ {n} RSVPs · last {date}'),
    (8,  '#onboarding step: never RSVP''d',                               'step_rsvp_no',          '⬜ Never RSVP''d'),
    (9,  '#onboarding step: came ({n}, {date} = last)',                   'step_came_yes',         '✅ Came {n}× · last {date}'),
    (10, '#onboarding step: never came',                                  'step_came_no',          '⬜ Never came'),
    (11, '#onboarding step: absences, added after came ({n})',            'step_absent',           ' · {n} absent'),
    (12, '#onboarding step: prorate not needed (free, volunteer, ✓ Done)', 'step_prorate_waived',  '✅ No prorate needed'),
    (13, '#onboarding step: prorate not in LA yet ({amount} = the 💵 Prorate line)', 'step_prorate_not_in_la', '⬜ Not in LA yet — {amount}'),
    (14, '#onboarding step: prorate in LA, not paid ({billed}, {due})',   'step_prorate_unpaid',   '🟨 Prorate {billed} in LA — {due} not paid'),
    (15, '#onboarding step: prorate paid ({billed})',                     'step_prorate_paid',     '✅ Prorate {billed} paid')
  ) AS v(n, label, tier, body)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'onboarding' AND m.tier = v.tier);

INSERT INTO schema_migrations (filename) VALUES ('5299-onboarding-every-step.sql') ON CONFLICT DO NOTHING;

-- Billed/paid figures are everything LA has billed (dues included), not only
-- the prorate — say so (seen on Armando Pena: "$97 in LA").
UPDATE message_templates SET body = '🟨 {billed} billed in LA — {due} not paid', label = '#onboarding step: billed in LA, not all paid ({billed} = total LA billed, {due})'
 WHERE kind = 'onboarding' AND tier = 'step_prorate_unpaid' AND body = '🟨 Prorate {billed} in LA — {due} not paid';
UPDATE message_templates SET body = '✅ {billed} billed in LA, paid', label = '#onboarding step: billed in LA, all paid ({billed} = total LA billed)'
 WHERE kind = 'onboarding' AND tier = 'step_prorate_paid' AND body = '✅ Prorate {billed} paid';
