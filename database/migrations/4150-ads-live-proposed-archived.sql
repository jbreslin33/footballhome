-- 📣 Ads (#ad-preview): three pills — ● Live · 📝 Proposed · 🗂 Archived — and one-tap buttons to move an ad
-- between them (James 11/30: "in marketing we have sub menu ads. but then we should have sub menu: live, proposed,
-- archived etc right?" · "we should have button to make a proposed live or archived right? and to archive a live
-- ad? and to make live an archive or make it proposed all with 1 button right?" · "yes build it").
--
--   Meta ads: Live = delivering.  ▶ Go live switches the ad (and its paused ad set + campaign) ON in Meta — it
--     spends, so the page asks first.  ⏸ Back to proposed / 🗂 Archive pause the ad in Meta (instant, never
--     costs).  Archive is FH's: paused in Meta + ad_preview_hidden — never Meta's near-permanent ARCHIVED, so an
--     archived ad goes live again in one tap.
--   FH drafts (ad_drafts): an ad written in FH that isn't in Meta yet — shown under Proposed as "Draft, not in
--     Meta yet".  Its words are the same message_templates rows scripts/ads/create-ad.js reads (meta_ad_caption /
--     meta_context_card / meta_thank_you, tier = the draft's key), so building it in Meta later is
--     `node scripts/ads/create-ad.js <key>` (created PAUSED, lands under Proposed).  Drafts can be archived and
--     restored; nothing goes to Meta.
--   Every switch is logged in ad_state_changes (who, when, what).
--
-- First draft: the supporters' ad (🥁 Supporters' group project), words from James 11/30 ("Lighthouse has served
-- Kensington, Fishtown, etc since 1893 …"), photo still to come.

BEGIN;

CREATE TABLE ad_drafts (
    id                serial PRIMARY KEY,
    key               text NOT NULL UNIQUE,
    name              text NOT NULL,
    status            text NOT NULL DEFAULT 'draft' CHECK (status IN ('draft', 'archived')),
    image_url         text,
    audience          text NOT NULL DEFAULT '',
    daily_budget_usd  numeric(8,2),
    cta               text NOT NULL DEFAULT 'SIGN_UP',
    project_code      text,
    created_at        timestamptz NOT NULL DEFAULT now(),
    updated_at        timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE ad_state_changes (
    id           bigserial PRIMARY KEY,
    meta_ad_id   text,
    draft_id     integer REFERENCES ad_drafts(id) ON DELETE SET NULL,
    to_state     text NOT NULL CHECK (to_state IN ('live', 'proposed', 'archived', 'draft')),
    by_user_id   integer,
    at           timestamptz NOT NULL DEFAULT now(),
    CHECK (meta_ad_id IS NOT NULL OR draft_id IS NOT NULL)
);
CREATE INDEX ad_state_changes_meta_ad_idx ON ad_state_changes (meta_ad_id, at DESC);

INSERT INTO ad_drafts (key, name, audience, daily_budget_usd, cta, project_code) VALUES
 ('supporters', 'Lighthouse supporters'' section',
  'Homes within a few miles of the complex · ages 21–45 · follows the Union, the Premier League, Liga MX, our players'' national teams',
  3.00, 'SIGN_UP', 'supporters');

INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, client_side, is_public, is_active) VALUES
 ('Marketing', 'Meta ad caption — supporters (draft)', 'meta_ad_caption', 'supporters', NULL,
  E'Lighthouse has served Kensington and Fishtown since 1893.\n\nThis spring we''re forming a supporters'' section to carry that on: the dugout end, every home game, on our own ground.\n\nIt isn''t a fan club and there''s nothing to sell. It''s for people who want to stand behind this club and this neighbourhood.\n\nLeave your name and we''ll tell you when we first meet.',
  1, true, false, true),
 ('Marketing', 'Meta lead form card — supporters (draft)', 'meta_context_card', 'supporters', 'The Lighthouse supporters'' section',
  'Your name and number. We''ll text you when and where we meet before the season.', 2, true, false, true),
 ('Marketing', 'Meta thank-you — supporters (draft)', 'meta_thank_you', 'supporters', 'Thank you.',
  'We''ll be in touch before the first meet-up. See you at the dugout end.', 3, true, false, true);

-- Page words (kind 'ads_ui').
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public, is_active) VALUES
 ('System', 'Ads — pill live',          'ads_ui', 'pill_live',        '● Live', 1, true, false, true),
 ('System', 'Ads — pill proposed',      'ads_ui', 'pill_proposed',    '📝 Proposed', 2, true, false, true),
 ('System', 'Ads — pill archived',      'ads_ui', 'pill_archived',    '🗂 Archived', 3, true, false, true),
 ('System', 'Ads — go live',            'ads_ui', 'btn_live',         '▶ Go live', 4, true, false, true),
 ('System', 'Ads — back to proposed',   'ads_ui', 'btn_proposed',     '⏸ Back to proposed', 5, true, false, true),
 ('System', 'Ads — restore to proposed','ads_ui', 'btn_restore',      '📝 Back to proposed', 6, true, false, true),
 ('System', 'Ads — archive',            'ads_ui', 'btn_archive',      '🗂 Archive', 7, true, false, true),
 ('System', 'Ads — confirm go live',    'ads_ui', 'confirm_live',     'Go live: {name}. This switches it on in Meta and starts spending at its daily budget now.', 8, true, false, true),
 ('System', 'Ads — confirm yes',        'ads_ui', 'confirm_yes',      '▶ Yes, go live', 9, true, false, true),
 ('System', 'Ads — confirm cancel',     'ads_ui', 'confirm_cancel',   'Cancel', 10, true, false, true),
 ('System', 'Ads — draft badge',        'ads_ui', 'draft_badge',      '📝 Draft, not in Meta yet', 11, true, false, true),
 ('System', 'Ads — draft note',         'ads_ui', 'draft_note',       'Built in Meta (paused) once the words and photo are approved; then it can go live from here.', 12, true, false, true),
 ('System', 'Ads — no photo',           'ads_ui', 'no_photo',         'Photo to come', 13, true, false, true),
 ('System', 'Ads — empty live',         'ads_ui', 'empty_live',       'No ads are live right now.', 14, true, false, true),
 ('System', 'Ads — empty proposed',     'ads_ui', 'empty_proposed',   'Nothing proposed.', 15, true, false, true),
 ('System', 'Ads — empty archived',     'ads_ui', 'empty_archived',   'Nothing archived.', 16, true, false, true),
 ('System', 'Ads — working',            'ads_ui', 'working',          'Switching…', 17, true, false, true),
 ('System', 'Ads — budget',             'ads_ui', 'budget',           '${amount}/day', 18, true, false, true),
 ('System', 'Ads — audience',           'ads_ui', 'audience',         'Who sees it', 19, true, false, true)
ON CONFLICT DO NOTHING;

COMMIT;
