-- 4403: Owner 12/04 "what are we still showing call downs as sep list. we
-- said to just put label and flash them if more than 2 on liga 1".  The game
-- card's "⬇ APSL call-downs n/2" list under the card is gone; a call-down is
-- the ⬇ flag under his name (eligibility lineup_note_calldown), blinking red
-- on all of them once starters + bench pass the cap (owner 12/03, 9dc0532f).
UPDATE message_templates SET is_active = false
 WHERE kind = 'event_center' AND tier IN ('card_calldowns', 'card_calldowns_over');
