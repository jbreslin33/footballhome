-- 5163: the "what we searched" line under every federation on 🏛 Sources → Federations (mig 5162 sweep).
INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side, is_public) VALUES
 ('Football', 'Taxonomy — federation searched', 'taxonomy', 'fed_searched', 'searched', 915, true, false);
UPDATE message_templates SET body = 'Every FIFA association searched for its own published principles of play (11/26 and 11/30 sweeps). Found = its list is in the taxonomy; known = in from an earlier source; partial = a published philosophy or curriculum without an explicit list; not published = searched, nothing public (what we searched is under each).' WHERE kind = 'taxonomy' AND tier = 'fed_intro';
