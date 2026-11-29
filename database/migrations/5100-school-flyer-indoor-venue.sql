-- 5100: the school handout shows where we play NOW (owner 11/28: "indoor is now. so that is at Lighthouse Community Center
-- 141 West Somerset"). flyer_schools/venue names the lead_venue tier to print: 'indoor' for the winter, 'outdoor' when
-- the season moves back to the complex (change this row).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public, is_active)
VALUES ('System', 'Flyer — school handout: which venue (lead_venue tier)', 'flyer_schools', 'venue', 'indoor', 12, true, true, true)
ON CONFLICT DO NOTHING;
