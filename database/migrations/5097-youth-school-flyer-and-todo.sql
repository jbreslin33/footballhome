-- 5097: the youth flyer for schools (owner 11/28: "todo email joseph and mike flyer for youth to give out to schools" ·
-- "so make flyer too" · "with qr code to register for boys or girls"). A printable letter-size handout on #flyers
-- (🏫 Youth — school handout): two QR codes straight to the Boys Club / Girls Club LeagueApps registration
-- (leagueapps_programs), practice times, games, cost and venue from the program copy the site already uses; only
-- the handout's own words are new rows here. And James's to-do: email it to Joseph Vazquez and Michael Lopez.
BEGIN;
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public, is_active) VALUES
 ('System', 'Flyer — school handout: kicker', 'flyer_schools', 'kicker', 'Lighthouse 1893 · Philadelphia''s oldest community club', 1, true, true, true),
 ('System', 'Flyer — school handout: title', 'flyer_schools', 'title', 'Play Soccer This Season!', 2, true, true, true),
 ('System', 'Flyer — school handout: subtitle', 'flyer_schools', 'subtitle', 'Boys & girls · Pre-K through 10th grade · every level welcome', 3, true, true, true),
 ('System', 'Flyer — school handout: practice heading', 'flyer_schools', 'practice', 'When', 4, true, true, true),
 ('System', 'Flyer — school handout: games heading', 'flyer_schools', 'games', 'Games', 5, true, true, true),
 ('System', 'Flyer — school handout: cost heading', 'flyer_schools', 'cost', 'Cost', 6, true, true, true),
 ('System', 'Flyer — school handout: where heading', 'flyer_schools', 'where', 'Where', 7, true, true, true),
 ('System', 'Flyer — school handout: scan', 'flyer_schools', 'scan', 'Scan to register', 8, true, true, true),
 ('System', 'Flyer — school handout: boys box', 'flyer_schools', 'boys', 'Boys Club', 9, true, true, true),
 ('System', 'Flyer — school handout: girls box', 'flyer_schools', 'girls', 'Girls Club', 10, true, true, true),
 ('System', 'Flyer — school handout: questions', 'flyer_schools', 'questions', 'Questions? Email {outreach_email} or text (215) 769-9197', 11, true, true, true)
ON CONFLICT DO NOTHING;

INSERT INTO todo_categories (name, icon, sort_order) VALUES ('Youth school flyers', '🏫', 10);
INSERT INTO person_todos (person_id, body, category_id, assigned_by_person_id)
SELECT 1, 'Email Joseph Vazquez and Mike Lopez the youth flyer to give out to schools: #flyers → 🏫 Youth — school handout → Download, attach the PNG (Boys / Girls QR codes go straight to registration).',
       id, 1 FROM todo_categories WHERE name = 'Youth school flyers' ORDER BY id DESC LIMIT 1;
COMMIT;
