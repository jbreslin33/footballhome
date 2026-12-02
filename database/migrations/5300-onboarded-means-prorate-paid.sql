-- 5300 (2026-12-02) — "Onboarded" = answered an RSVP AND PAID the prorate
-- (was: charged).  Owner 12/02 "yes" to Denver Brown / Asif Nifaz / Ralph Andy
-- Charles staying on the list until the money is in · "we should sort by no
-- rsvp and not paid pro rate".  Rule lives in NewMemberOnboarding::report;
-- this is the line under the pills.
UPDATE message_templates
   SET body = replace(body, 'AND charged the prorate', 'AND paid the prorate')
 WHERE kind = 'onboarding' AND tier = 'new_note' AND body LIKE '%AND charged the prorate%';

INSERT INTO schema_migrations (filename) VALUES ('5300-onboarded-means-prorate-paid.sql') ON CONFLICT DO NOTHING;

-- Group headings on 🆕 New members ({n} = how many in the group), each group oldest signup first.
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT 'Onboarding', v.label, 'onboarding', v.tier, v.body, 950 + v.n, true
  FROM (VALUES
    (1, '#onboarding new members heading: no RSVP and prorate not paid ({n})', 'new_group_both',    '⬜⬜ No RSVP and prorate not paid ({n})'),
    (2, '#onboarding new members heading: never RSVP''d ({n})',                'new_group_rsvp',    '⬜ Never RSVP''d ({n})'),
    (3, '#onboarding new members heading: prorate not paid ({n})',             'new_group_prorate', '💵 Prorate not paid ({n})'),
    (4, '#onboarding new members heading: onboarded ({n})',                    'new_group_done',    '✅ Onboarded ({n})')
  ) AS v(n, label, tier, body)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'onboarding' AND m.tier = v.tier);
