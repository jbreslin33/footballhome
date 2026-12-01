-- 🥁 The supporters' ad has its picture (James 11/30: "do we have logo of a lighthosue keeper" · "can we make one
-- if not that is not hokey lol and have the same light beam rotation too to look coool" · "have rocks in the water
-- and boats"): the Lighthouse Keepers badge — the keeper on the gallery with his lantern, the tower on its rocks,
-- rocks and boats in the water, Philadelphia on the horizon — on the ad card (scripts/generate-keepers-badge.js;
-- supporters-ad.mp4 is the same card with the light turning).  A placeholder until the members design their own.
UPDATE ad_drafts SET image_url = '/images/posts/supporters-ad.png', updated_at = now() WHERE key = 'supporters';
