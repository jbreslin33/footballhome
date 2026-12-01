-- 💵 Ads (#ad-preview) Live pill: spend totals (James 12/01: "ads live should show how much spent in total in all
-- live ads at top but also each individual one under it and also above each one").
--   Top box: total spent across every live ad since each started (big number), then 30 / 7 days, today's combined
--   daily budget and leads; under it one row per live ad (most spent first, tap → its card).
--   Above each live card: a green strip with that ad's own spend since start / 30 days / 7 days.
-- Numbers = GET /api/ads/live (Meta insights, life/month/week windows) — no backend change.

BEGIN;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public, is_active) VALUES
 ('System', 'Ads — spend total title', 'ads_ui', 'spend_total_title', '💵 Spent on {count} live ads', 20, true, false, true),
 ('System', 'Ads — spend total sub',   'ads_ui', 'spend_total_sub',   '{month} last 30 days · {week} last 7 days · {budget}/day now · {leads} leads in all', 21, true, false, true),
 ('System', 'Ads — spend since',       'ads_ui', 'spend_since',       'total since each started', 22, true, false, true),
 ('System', 'Ads — spend strip',       'ads_ui', 'spend_strip',       '💵 {life} spent since {started} · {month} last 30 days · {week} last 7 days', 23, true, false, true)
ON CONFLICT DO NOTHING;

COMMIT;
