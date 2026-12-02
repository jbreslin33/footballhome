#!/usr/bin/env node
// scripts/ads/create-ad.js — Create a boosted Instagram ad via Meta Marketing API
//
// Usage:
//   node scripts/ads/create-ad.js u23-mens --budget 10 --days 5
//   node scripts/ads/create-ad.js u23-womens --budget 5 --days 3
//   node scripts/ads/create-ad.js grassroots-brazil --budget 20 --days 7
//
// Options:
//   --budget  Daily budget in USD (default: 5)
//   --days    Number of days to run (default: 3)
//   --age-min Minimum age (default: 16)
//   --age-max Maximum age (default: 40)
//   --dry-run Print what would be created without actually creating it

const path = require('path');
const REPO_ROOT = path.resolve(__dirname, '..', '..');
require('dotenv').config({ path: path.join(REPO_ROOT, 'env') });

const AD_ACCOUNT_ID = process.env.META_AD_ACCOUNT_ID;   // act_XXXXXXXXXX
const PAGE_ID       = process.env.META_PAGE_ID;
const ACCESS_TOKEN  = process.env.META_ADS_TOKEN;
const API           = 'https://graph.facebook.com/v21.0';

// Geo shared by the year-round ads: HOMES within 5 miles of the complex
// (owner 2026-10-28: "our most long term players will be local … keeping
// the radius of ad target small is key").  Same as club-wide.
const YEAR_ROUND_GEO = {
  custom_locations: [{
    latitude:  40.0071,
    longitude: -75.1306,
    radius:    5,
    distance_unit: 'mile',
    address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
  }],
  location_types: ['home'],
};

// Lead form shared by the year-round ads: name/email/phone + best time.
const YEAR_ROUND_FORM = {
  questions: [
    { type: 'FULL_NAME' },
    { type: 'EMAIL' },
    { type: 'PHONE' },
    {
      type: 'CUSTOM',
      key: 'best_time',
      label: 'Best time for a coach to reach you?',
      options: [
        { key: 'morning',   value: 'Morning (8am–12pm)' },
        { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
        { key: 'evening',   value: 'Evening (5pm–9pm)' },
        { key: 'anytime',   value: 'Anytime' },
      ],
    },
  ],
  context_card:   { style: 'LIST_STYLE' },
  thank_you_page: { button_type: 'VIEW_WEBSITE' },
};

// ── Ad definitions (image + CTA + targeting + form fields per ad) ─────
// No wording here (owner 2026-09-17: "all messages in db"): each ad's
// caption, its lead form's intro card and thank-you page are
// message_templates rows keyed by the ad key (migration 371) — see
// loadAdCopy() below.  Change the wording by migration.
const ADS = {
  'u23-mens': {
    name:       'U23 Mens Interest Form',
    imageUrl:   'https://footballhome.org/images/posts/u23-ad-mens.png',

    // CTA points to the in-house /pickup guest funnel (Todo #13).
    // The `?ad=` param is preserved as leads.ad_id so we can attribute
    // signups to a specific creative in the Leads admin UI.
    ctaUrl:     'https://footballhome.org/pickup?ad=u23-mens',
    ctaType:    'SIGN_UP',
    // U23 Men specific targeting overrides
    defaultBudget: 20,
    // no defaultDays — runs until manually cancelled
    targeting: {
      geo_locations: {
        // Philadelphia city + 30mi radius covers Bucks, Montgomery, Delaware, Chester (PA) and Camden/Burlington (NJ)
        cities: [{ key: '2511940', radius: 30, distance_unit: 'mile' }],
      },
      age_min: 18,
      age_max: 25,
      genders: [1], // 1 = male
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'u23-womens': {
    name:    'U23 Womens Interest Form',
    imageUrl: 'https://footballhome.org/images/posts/u23-ad-womens.png',
    ctaUrl:   'https://footballhome.org/pickup?ad=u23-womens',
    ctaType:  'SIGN_UP',
    targeting: {
      geo_locations: { cities: [{ key: '2511940', radius: 30, distance_unit: 'mile' }] },
      age_min: 18,
      age_max: 25,
      genders: [2], // 2 = female
      publisher_platforms: ['instagram'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'grassroots-brazil': {
    name:    'Philly Grassroots Cup — Brazil',
    imageUrl: 'https://footballhome.org/images/posts/grassroots-cup-ad-brazil.png',
    ctaUrl:   'https://footballhome.org/pickup?ad=grassroots-brazil',
    ctaType:  'LEARN_MORE',
    targeting: {
      geo_locations: { cities: [{ key: '2511940', radius: 30, distance_unit: 'mile' }] },
      age_min: 18,
      age_max: 32,
      genders: [1], // 1 = male
      publisher_platforms: ['instagram'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'grassroots-puertorico': {
    name:    'Philly Grassroots Cup — Puerto Rico',
    imageUrl: 'https://footballhome.org/images/posts/grassroots-cup-ad-puertorico.png',
    ctaUrl:   'https://footballhome.org/pickup?ad=grassroots-puertorico',
    ctaType:  'LEARN_MORE',
    targeting: {
      geo_locations: { cities: [{ key: '2511940', radius: 30, distance_unit: 'mile' }] },
      age_min: 18,
      age_max: 32,
      genders: [1], // 1 = male
      publisher_platforms: ['instagram'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'youth-signup': {
    name:    'Lighthouse Youth Soccer — Now Enrolling (Grades 1–6)',
    imageUrl: 'https://footballhome.org/images/posts/youth-signup-ad.png',
    // Meta will typically show the attached native leadForm below on
    // click, but if the ad ever runs without one the CTA should still
    // land on our own guest funnel (Todo #13) rather than a link tree.
    ctaUrl:  'https://footballhome.org/pickup?ad=youth-signup',
    ctaType: 'LEARN_MORE',  // softer than SIGN_UP — typically lower CPL on youth/community
    defaultBudget: 8,    // ~$112 for a 14-day learning test
    defaultDays:   14,   // 2-week smoke test; renew with optimizations
    // Parent-only lead form — Meta Lead Ads policy prohibits collecting
    // information about minors / third parties. Coach captures kid details
    // on the follow-up call.
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    // 14-day learning test (defaultDays:14 above)
    targeting: {
      // 5-mile radius around 199 East Erie Avenue, Philadelphia
      // Coordinates verified via Nominatim geocode of the full address (June 2026)
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
      },
      age_min: 25,    // young parents through stepparents/older parents
      age_max: 55,
      // No gender filter — both parents
      // English-language speakers (US + UK English) — creative is English-only
      locales: [6, 24],
      // No detailed targeting (interests/behaviors) — let Meta's algorithm
      // find engaged parents from the geo+age pool. Meta has been retiring
      // parent-of-X-year-olds behavior IDs frequently in 2026.
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  // Club-wide player ad — one pooled audience covering all four programs.
  //
  // WHY ONE AD INSTEAD OF FOUR: splitting youth into separate Boys/Girls ads
  // historically cost $6.16 and $6.37 per lead, while the pooled youth ad runs
  // $3.72.  Four ad sets at $14/day each also never reach the ~50 conversions/
  // week needed to exit Learning Phase, so they stay permanently learning-
  // limited.  Pooling the audience and capturing the segment as a FORM ANSWER
  // ('program_interest' below) gets the routing data without paying the
  // fragmentation tax.
  //
  // WHY NO CHILD FIELDS: Meta Lead Ads policy prohibits collecting information
  // about minors / third parties, and the API blocks both optional fields
  // (is_optional -> "#3 Application does not have the capability") and
  // conditional branching (silently dropped — the form comes back with the
  // branch stripped).  Every instant-form question is REQUIRED.  So the form
  // stays short and the coach collects player details on the follow-up email,
  // which reaches ~100% of leads within a median of 4.8 hours.
  'club-wide': {
    name:    'Lighthouse 1893 — All Programs (Men · Women · Boys · Girls)',
    imageUrl: 'https://footballhome.org/images/posts/club-wide-ad.png',
    // Heritage-forward copy: this campaign recruits LONG-TERM members, not
    // quick signups, so the lead line is the club's 133-year record rather
    // than a season or a deadline.
    // Facebook renders this link's DOMAIN on the feed card even though the
    // CTA opens the native lead form, so it must be a domain a prospect
    // recognises as registration.  footballhome.org is our internal ops
    // tool and means nothing to a parent — LeagueApps is where registration
    // actually lives, and is what 14 of the account's other ads link to.
    // No ctaProgram here: club-wide spans all four categories, so there is
    // no single per-category registration URL to resolve.
    // Meta REQUIRES link_data.link even on a lead-form ad (verified: omitting
    // it fails with "The link field is required"), but nobody ever visits it —
    // the CTA opens the instant form in-app.  So this is the club's own site,
    // and `caption` below controls the text actually shown beside the button.
    ctaUrl:  'https://www.lighthouse1893.org/',
    // Meta rejects non-URL captions ("Link data caption field must be an
    // URL"), so this can only ever be a domain — not free text.
    ctaCaption: 'lighthouse1893.org',
    ctaType: 'LEARN_MORE',  // matches youth-signup — softer than SIGN_UP, lower CPL
    // $5/day = $35/wk = ~$1,825/yr.  This is an ALWAYS-ON presence ad, not a
    // burst campaign, so the budget is set at the practical floor for a
    // lead-optimized ad set rather than to hit a volume target.  The 5-mile
    // audience is ~1.3M people, so there is no creative-fatigue ceiling —
    // it can run year-round without burning the pool.  Do not drop much
    // below this: under ~$5/day Meta is buying less than one conversion per
    // day and delivery turns intermittent, which raises CPL.
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          // The one thing that cannot be recovered later: which program to
          // route them to.  leagueapps_programs.registration_url is keyed by
          // these same categories (men / women / boys / girls), so these
          // option keys are deliberately the category slugs.
          type:  'CUSTOM',
          key:   'program_interest',
          label: 'Which program are you interested in?',
          options: [
            { key: 'men',        value: "Men's team (18+)" },
            { key: 'women',      value: "Women's team (18+)" },
            { key: 'boys',       value: 'Boys (grades 1–6)' },
            { key: 'girls',      value: 'Girls (grades 1–6)' },
            { key: 'boys_girls', value: 'Boys & Girls (more than one child)' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      // 5-mile radius around 199 East Erie Avenue — same geo as youth-signup.
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
        // HOME ONLY — deliberately narrower than youth-signup's
        // ['home','recent'].  The club wants long-term members, not quick
        // signups, so people who merely passed through the area recently
        // (commuters, visitors) are the wrong audience.  This targets people
        // whose HOME is within 5 miles of the complex.
        location_types: ['home'],
      },
      age_min: 18,    // adult players themselves, through to parents
      age_max: 55,
      // No gender filter — the ad covers men's, women's, boys and girls.
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  // Year-round player ads (owner 2026-10-28) — three ads, not one: in the
  // club-wide ad Meta spent on parents (39 of 53 leads) and the adult
  // programs starved (Men 11 leads / 0 sign-ups, Women 3).  Boys and Girls
  // stay together — the pooled youth ad signed families at ~$54 each vs
  // ~$78 Boys alone, ~$155 Girls alone.  Images:
  // scripts/generate-year-round-cards.js.  Lead forms reuse the proven
  // best_time question; the leads page files each form under an existing
  // funnel label (formLabel) so the close/register links resolve as before.
  // $3/day each (owner 2026-10-28: "270 a month i can handle") — shift money
  // between the three by results rather than raising the total.
  'youth-year-round': {
    name:    'Lighthouse Youth — Soccer All Year Round (Boys & Girls)',
    imageUrl: 'https://footballhome.org/images/posts/youth-year-round-ad.png',
    ctaUrl:   'https://www.lighthouse1893.org/',
    ctaCaption: 'lighthouse1893.org',
    ctaType: 'LEARN_MORE',
    defaultBudget: 3,
    leadForm: YEAR_ROUND_FORM,
    targeting: {
      geo_locations: YEAR_ROUND_GEO,
      // Parents of 1st–9th graders (PPR indoor runs to U15 ≈ 9th grade).
      // 25–44 brought 389 of the old youth ad's 449 leads at ~$3.75 each;
      // 45–54 was as cheap ($3.64) and has the older kids' parents.
      age_min: 25,
      age_max: 50,
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'mens-year-round': {
    name:    'Lighthouse Mens Club — Soccer All Year Round',
    imageUrl: 'https://footballhome.org/images/posts/mens-year-round-ad.png',
    ctaProgram: { category: 'men', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=year_round_2026&utm_content=mens-year-round' },
    ctaType: 'SIGN_UP',
    defaultBudget: 3,
    leadForm: YEAR_ROUND_FORM,
    targeting: {
      geo_locations: YEAR_ROUND_GEO,
      // 18–23 (owner 2026-10-28): older men don't stick with the practice
      // regimen.  ~90K homes in the 5 mi — plenty at $3/day.
      age_min: 18,
      age_max: 23,
      genders: [1],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  // 🥁 The Lighthouse Keepers — supporters' section, Founding Members free (James 11/30 "should work just
  // like youth, men and women etc. goto leads page for supporters right?" · "ok founding keepers free").
  // Lead form → #leads column 'Lighthouse Keepers' (lead_form_funnels) → the lead gets the free LA page
  // (leagueapps_programs category 'supporters', is_membership false — never a player, mig 4153).
  // Words: message_templates tier 'supporters' (mig 4152).  Photo: drop it at the imageUrl path first.
  'supporters': {
    name:    'Lighthouse Keepers — Founding Members (free)',
    imageUrl: 'https://footballhome.org/images/posts/supporters-ad.png',   // also the video's cover frame
    // The light turning (scripts/generate-keepers-badge.js) — a video ad.
    videoUrl: 'https://footballhome.org/images/posts/supporters-ad.mp4',
    ctaProgram: { category: 'supporters', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=supporters_2027&utm_content=founding-keepers' },
    ctaType: 'SIGN_UP',
    defaultBudget: 3,
    leadForm: {
      questions: [{ type: 'FULL_NAME' }, { type: 'EMAIL' }, { type: 'PHONE' }],
      context_card:   { style: 'LIST_STYLE' },
      thank_you_page: { button_type: 'VIEW_WEBSITE' },
    },
    // The neighbourhoods, by ZIP (James 11/30 "our audience is hipsters that live in center city, northern
    // liberties, fishtown, east and west kensington, etc" + brewerytown, olde kensington): Center City
    // 19102/03/06/07 · Brewerytown 19121 · W Kensington/Olde Kensington 19122/19133 · NoLibs 19123 ·
    // Fishtown/E Kensington 19125 · Fairmount 19130 · Port Richmond/E Kensington 19134 · Grad Hospital 19146 ·
    // Queen Village/South St 19147.  21 and up (James 12/01 "21 and up"; 65 = Meta's 65+).
    targeting: {
      geo_locations: {
        zips: ['19102', '19103', '19106', '19107', '19121', '19122', '19123', '19125', '19130', '19133', '19134', '19146', '19147']
          .map(z => ({ key: `US:${z}` })),
        location_types: ['home'],
      },
      age_min: 21,
      age_max: 65,
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  // 🥁 The supporters' second proposed ad, "Imagine it." — paint the picture (Open Cup night at Front & Erie, Man
  // United 1952, Uhrik Truckers, the Hall of Famers), to compare with the Keepers' neighbourhood ad (James 12/01
  // "build both prposes ads and we can compare").  Same people, same lead form: build with
  // --form-id 1181995374216626 so its leads land in the 'Lighthouse Keepers' #leads column.  Words: message_templates
  // tier 'supporters-imagine' (mig 5241).  Card: scripts/generate-imagine-ad.js.  Still only (--no-video not needed).
  'supporters-imagine': {
    name:    'Supporters — Imagine It (Open Cup at Front & Erie)',
    imageUrl: 'https://footballhome.org/images/posts/supporters-imagine-ad.png',
    ctaProgram: { category: 'supporters', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=supporters_2027&utm_content=imagine' },
    ctaType: 'SIGN_UP',
    defaultBudget: 3,
    leadForm: null,   // filled from 'supporters' below — one form for both ads
    targeting: null,
  },
  'womens-year-round': {
    name:    "Lighthouse Women's Club 1895 — Soccer All Year Round",
    imageUrl: 'https://footballhome.org/images/posts/womens-year-round-ad.png',
    ctaProgram: { category: 'women', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=year_round_2026&utm_content=womens-year-round' },
    ctaType: 'SIGN_UP',
    defaultBudget: 3,
    leadForm: YEAR_ROUND_FORM,
    targeting: {
      geo_locations: YEAR_ROUND_GEO,
      age_min: 18,   // owner 2026-10-28: women 18–30
      age_max: 30,
      genders: [2],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'trial-pathway': {
    name:    'APSL & CASA Select — Summer Trial Pathway',
    imageUrl: 'https://footballhome.org/images/posts/trial-pathway-ad.png',
    ctaUrl:   'https://footballhome.org/pickup?ad=trial-pathway',
    ctaType:  'SIGN_UP',
    targeting: {
      geo_locations: { cities: [{ key: '2511940', radius: 30, distance_unit: 'mile' }] },
      age_min: 18,
      age_max: 32,
      genders: [1], // 1 = male
      publisher_platforms: ['instagram'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'mens-club': {
    name:    'Lighthouse Mens Club — APSL / Liga 1',
    // PAUSED 2026-06-20 — was a broken hybrid (OUTCOME_TRAFFIC w/ form attached).
    // Spec kept as a template; if relaunched it will build as a TRUE lead-form ad.
    imageUrl: 'https://footballhome.org/images/posts/mens-club-ad.png',
    ctaProgram: { category: 'men', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=mens-club' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        cities: [{ key: '2511940', radius: 10, distance_unit: 'mile' }],  // Philadelphia, explicit
      },
      age_min: 18,
      age_max: 40,
      genders: [1],  // male
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  // ── Trial-pathway lead-form ads (2026-07-04) ───────────────────────
  // Two ads, same underlying pool.  Both funnel to the SAME Men's Club
  // LeagueApps registration ($1 to capture card on file); differentiated
  // only by:
  //   • image (apsl-trials-ad.png vs liga1-trials-ad.png)
  //   • caption framing (semi-pro APSL vs CASA Select Liga 1)
  //   • utm_content=apsl-trials / liga1-trials  (LA-side attribution)
  //   • its own Meta lead form (form_id → funnelLabel on the Leads
  //     screen: 'APSL Trials' / 'LIGA 1 Trials')
  // Purpose: capture the "I want to earn a spot" crowd separately from
  // the "come play with us" crowd (mens-club spec) so touch-1 replies
  // can lead with "That's great that you want to trial with Lighthouse
  // Men's Soccer Club 1893…" instead of "…play for…".
  'apsl-trials': {
    name:    'Lighthouse APSL Trials — Fall 2026',
    imageUrl: 'https://footballhome.org/images/posts/apsl-trials-ad.png',
    ctaProgram: { category: 'men', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=apsl-trials' },
    ctaType: 'SIGN_UP',
    defaultBudget: 14, // raised from 5 → 14 on 2026-08-13 to match mens-club-LEADS/youth-signup
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        cities: [{ key: '2511940', radius: 10, distance_unit: 'mile' }],  // Philadelphia
      },
      age_min: 18,
      age_max: 40,
      genders: [1],  // male
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'liga1-trials': {
    name:    'Lighthouse CASA Select Liga 1 Trials — Fall 2026',
    imageUrl: 'https://footballhome.org/images/posts/liga1-trials-ad.png',
    ctaProgram: { category: 'men', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=liga1-trials' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        cities: [{ key: '2511940', radius: 10, distance_unit: 'mile' }],  // Philadelphia
      },
      age_min: 18,
      age_max: 40,
      genders: [1],  // male
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'womens-club': {
    name:    "Lighthouse Women's Club 1895 — Tri County Womens League — LEADS",
    // Relaunched 2026-08-13 as a proper LEADS-objective campaign — the
    // 6/13 "womens-club" campaign (now paused) had the same broken
    // OUTCOME_TRAFFIC + attached lead form hybrid that mens-club had
    // before its 6/25 LEADS relaunch. Copy also softened: dropped
    // "Open-tryout" (reads competitive/selective) for open-to-everyone
    // framing. League is "Tri County Womens League" (not just "Tri
    // County"), format is 11v11. Founding year is 1895 for the Women's
    // Club specifically — distinct from the overall club's 1893 (see
    // conversation). Gender targeting stays locked to female below —
    // only the tone changed, not the audience.
    imageUrl: 'https://footballhome.org/images/posts/womens-club-ad.png',
    ctaProgram: { category: 'women', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_leads_2026&utm_content=womens-club' },
    ctaType: 'SIGN_UP',
    defaultBudget: 14,
    // no defaultDays — runs until manually cancelled (matches mens-club-LEADS)
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        cities: [{ key: '2511940', radius: 10, distance_unit: 'mile' }],  // Philadelphia, explicit
      },
      age_min: 18,
      age_max: 50,
      genders: [2],  // female
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'boys-club': {
    name:    'Lighthouse Boys Club — Now Enrolling (K-12)',
    // PAUSED 2026-06-20 — was a broken hybrid (see mens-club). Spec kept as template.
    // Boys (Grades 1–6) + Boys U11/U12 + U23 Mens cover the active age bands.
    imageUrl: 'https://footballhome.org/images/posts/boys-club-k12-ad.png',
    ctaProgram: { category: 'boys', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=boys-club' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      // 5-mile pin at the complex (verified lat/lng)
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
        location_types: ['home'],
      },
      age_min: 25,
      age_max: 55,
      // No gender filter — both parents
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'girls-club': {
    name:    'Lighthouse Girls Club — Now Enrolling (K-12)',
    // PAUSED 2026-06-20 — was a broken hybrid (see mens-club). Spec kept as template.
    // Girls (Grades 1–6) + Girls U11/U12 cover the active age bands.
    imageUrl: 'https://footballhome.org/images/posts/girls-club-k12-ad.png',
    ctaProgram: { category: 'girls', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=girls-club' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        {
          type: 'CUSTOM',
          key: 'best_time',
          label: 'Best time for a coach to reach you?',
          options: [
            { key: 'morning',   value: 'Morning (8am–12pm)' },
            { key: 'afternoon', value: 'Afternoon (12pm–5pm)' },
            { key: 'evening',   value: 'Evening (5pm–9pm)' },
            { key: 'anytime',   value: 'Anytime' },
          ],
        },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      // 5-mile pin at the complex (verified lat/lng)
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
        location_types: ['home'],
      },
      age_min: 25,
      age_max: 55,
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'boys-u11u12-travel': {
    name:    'Lighthouse Boys U11/U12 — Travel Team (Fall 2026)',
    // Lead-form ad (same pattern as boys-club / girls-club form ads).
    // Parents submit name/email/phone + child grade in-app; a coach follows up.
    imageUrl: 'https://footballhome.org/images/posts/boys-u11u12-travel-ad.png',
    ctaProgram: { category: 'boys', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=boys-u11u12-travel' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    // no defaultDays — runs until manually cancelled
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
        location_types: ['home'],
      },
      // Parents of 10–12 year-olds typically skew 32–50 (avg first child ~28).
      // Tighter range than the K-12 ads to bias Meta's optimisation away from
      // the very-young-kid parent pool that's been over-converting on the
      // generic boys-club ad.
      age_min: 32,
      age_max: 50,
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
  'girls-u11u12-travel': {
    name:    'Lighthouse Girls U11/U12 — Travel Team (Fall 2026)',
    // Lead-form ad (same pattern as boys-club / girls-club form ads).
    // Parents submit name/email/phone + child grade in-app; a coach follows up.
    imageUrl: 'https://footballhome.org/images/posts/girls-u11u12-travel-ad.png',
    ctaProgram: { category: 'girls', utm: 'utm_source=meta&utm_medium=cpc&utm_campaign=club_direct_2026&utm_content=girls-u11u12-travel' },
    ctaType: 'SIGN_UP',
    defaultBudget: 5,
    leadForm: {
      questions: [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
      ],
      context_card: {
        style: 'LIST_STYLE',
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
      },
    },
    targeting: {
      geo_locations: {
        custom_locations: [{
          latitude:  40.0071,
          longitude: -75.1306,
          radius:    5,
          distance_unit: 'mile',
          address_string: '199 East Erie Avenue, Philadelphia, PA 19140',
        }],
        location_types: ['home'],
      },
      age_min: 32,
      age_max: 50,
      locales: [6, 24],
      publisher_platforms: ['facebook', 'instagram'],
      facebook_positions: ['feed'],
      instagram_positions: ['stream', 'explore'],
    },
  },
};
// One audience + one lead form for both supporters' ads, so the two compare like for like.
ADS['supporters-imagine'].targeting = ADS['supporters'].targeting;
ADS['supporters-imagine'].leadForm  = ADS['supporters'].leadForm;

// ── Arg parsing ───────────────────────────────────────────────────────
const args = process.argv.slice(2);
const adKey = args[0];

function getArg(flag, defaultVal) {
  const i = args.indexOf(flag);
  return i !== -1 ? args[i + 1] : defaultVal;
}

const dryRun  = args.includes('--dry-run');
const formIdArg = getArg('--form-id', null);  // skip form creation if provided

// ── Validate ──────────────────────────────────────────────────────────
if (!adKey || !ADS[adKey]) {
  console.error(`\nUsage: node scripts/ads/create-ad.js <ad-key> [options]\n`);
  console.error(`Available ad keys:\n  ${Object.keys(ADS).join('\n  ')}\n`);
  console.error(`Options:\n  --budget <USD/day>  (default: 5)\n  --days <n>          (default: 3)\n  --age-min <n>       (default: 16)\n  --age-max <n>       (default: 40)\n  --dry-run\n`);
  process.exit(1);
}
if (!AD_ACCOUNT_ID || !PAGE_ID || !ACCESS_TOKEN) {
  console.error('Missing META_AD_ACCOUNT_ID, META_PAGE_ID or META_ADS_TOKEN in env file.');
  process.exit(1);
}

const ad = ADS[adKey];
const dailyBudgetUSD     = parseFloat(getArg('--budget', ad.defaultBudget ?? '5'));
const days               = getArg('--days', ad.defaultDays ?? null);
const dailyBudgetCents   = Math.round(dailyBudgetUSD * 100);

// End date only if --days was specified
const endDateStr = days
  ? (() => { const d = new Date(); d.setDate(d.getDate() + parseInt(days, 10)); return d.toISOString().split('T')[0] + 'T23:59:59-0500'; })()
  : null;

const ageMin = parseInt(getArg('--age-min', '16'), 10);
const ageMax = parseInt(getArg('--age-max', '40'), 10);

// ── Targeting: use per-ad targeting if defined, else Philadelphia metro default ──
const targeting = ad.targeting ?? {
  geo_locations: {
    cities: [{ key: '2511940', radius: 25, distance_unit: 'mile' }],
  },
  age_min: ageMin,
  age_max: ageMax,
  publisher_platforms: ['facebook', 'instagram'],
  facebook_positions: ['feed'],
  instagram_positions: ['stream', 'explore'],
};

async function apiPost(path, params) {
  const body = new URLSearchParams({ ...params, access_token: ACCESS_TOKEN });
  const res = await fetch(`${API}/${path}`, { method: 'POST', body });
  return res.json();
}

// ── Registration URLs come from the DB, never from this file ─────────────
//
// Owner 2026-08-26: "no hardcoding" — and before that, "only link to share
// to public is the real member links".
//
// These CTAs used to be full literal LeagueApps URLs. That is the exact
// mistake migration 291 was written to end: a hardcoded copy drifts, and
// nobody notices, because a wrong LeagueApps URL still returns HTTP 200.
// The men's ads carried .../5039296-... for weeks — the LEAGUE page, which
// lists Membership and Pickup side by side with a Register button each —
// while the DB had been corrected. An ad spec now names a category and its
// own utm string; the URL is fetched at build time from the same endpoint
// the Leads screen and the flyers read, so all three cannot disagree.
//
// The endpoint serves member ('active') programmes only — pickup is not
// shared publicly yet — so an ad physically cannot be built pointing at a
// pickup checkout.
const REGISTRATION_LINKS_URL =
  process.env.FH_PUBLIC_BASE_URL
    ? `${process.env.FH_PUBLIC_BASE_URL.replace(/\/$/, '')}/api/public/leagueapps-registration-links`
    : 'https://footballhome.org/api/public/leagueapps-registration-links';

async function resolveCtaUrl(spec) {
  // Ads that point at our own site (pickup landing pages, link trees) keep
  // their literal ctaUrl — those are ours, not LeagueApps', and there is no
  // registry to read them from.
  if (spec.ctaUrl) return spec.ctaUrl;
  if (!spec.ctaProgram) return null;

  const { category, utm } = spec.ctaProgram;
  const res = await fetch(REGISTRATION_LINKS_URL);
  if (!res.ok) throw new Error(`registration links: HTTP ${res.status}`);
  const rows = (await res.json()).data || [];
  const row = rows.find(r => r.category === category && r.variant === 'active');
  if (!row || !row.registrationUrl) {
    // Fail the build rather than fall back to a club-wide link. A wrong
    // link in a paid ad costs money AND sends the lead to the programme
    // list, which is where they register for the wrong thing.
    throw new Error(
      `No active registration URL for category "${category}". ` +
      `Check leagueapps_programs.registration_url — refusing to build an ad without it.`);
  }
  return utm ? `${row.registrationUrl}?${utm}` : row.registrationUrl;
}

// The ad's wording — message_templates rows keyed by the ad key (migration
// 371); tier 'all' is the lead form of an ad that has none of its own.
// A missing caption stops the build: an ad is never created without copy.
const LIGHTHOUSE_CLUB_ID = 134;
async function loadAdCopy(key) {
  const { Client } = require('pg');
  const db = new Client({
    host: process.env.PGHOST || 'localhost',
    port: process.env.PGPORT || 5432,
    user: process.env.PGUSER || 'footballhome_user',
    password: process.env.PGPASSWORD || 'footballhome_pass',
    database: process.env.PGDATABASE || 'footballhome',
  });
  await db.connect();
  try {
    const { rows } = await db.query(
      `SELECT kind, tier, COALESCE(subject, '') AS subject, body
         FROM message_templates
        WHERE is_active AND kind LIKE 'meta\\_%' AND tier IN ($1, 'all', 'continue', 'follow')`, [key]);
    const pick = (kind, ...tiers) => {
      for (const t of tiers) {
        const r = rows.find(x => x.kind === kind && x.tier === t);
        if (r) return r;
      }
      return null;
    };
    const need = (r, what) => {
      if (!r) throw new Error(`No message_templates row for ${what} — refusing to build an ad without its copy.`);
      return r;
    };
    const caption = need(pick('meta_ad_caption', key), `meta_ad_caption/${key}`);
    const card    = need(pick('meta_context_card', key, 'all'), `meta_context_card/${key}`);
    const thanks  = need(pick('meta_thank_you', key, 'all'), `meta_thank_you/${key}`);
    const ig = await db.query(`SELECT url FROM club_forms WHERE club_id = $1 AND code = 'instagram'`, [LIGHTHOUSE_CLUB_ID]);
    if (!ig.rows.length) throw new Error("No club_forms row 'instagram'.");
    return {
      caption: caption.body,
      contextCard: { title: card.subject, content: card.body.split('\n').filter(Boolean) },
      thankYou: { title: thanks.subject, body: thanks.body },
      continueButton: need(pick('meta_button', 'continue'), 'meta_button/continue').body,
      followButton:   need(pick('meta_button', 'follow'), 'meta_button/follow').body,
      instagramUrl: ig.rows[0].url,
    };
  } finally {
    await db.end();
  }
}

async function run() {
  // Resolve before anything is created — a missing link or missing copy
  // should stop the build, not surface after the ad exists.
  ad.ctaUrl = await resolveCtaUrl(ad);
  const copy = await loadAdCopy(adKey);

  console.log(`\n📣 Creating Instagram Ad: ${ad.name}`);
  console.log(`   Budget: $${dailyBudgetUSD}/day${days ? ` for ${days} days ($${dailyBudgetUSD * days} total)` : ' (runs until cancelled)'}`);
  const genderLabel = targeting.genders ? (targeting.genders.includes(1) ? 'Male' : 'Female') : 'All';
  let geoLabel = 'Philadelphia +30mi';
  if (targeting.geo_locations) {
    if (targeting.geo_locations.custom_locations && targeting.geo_locations.custom_locations[0]) {
      const cl = targeting.geo_locations.custom_locations[0];
      geoLabel = `${cl.address_string || (cl.latitude + ',' + cl.longitude)} +${cl.radius}${cl.distance_unit === 'mile' ? 'mi' : 'km'}`;
    } else if (targeting.geo_locations.cities && targeting.geo_locations.cities[0]) {
      const c = targeting.geo_locations.cities[0];
      geoLabel = `City ${c.key} +${c.radius}${c.distance_unit === 'mile' ? 'mi' : 'km'}`;
    }
  }
  console.log(`   Audience: ${geoLabel}, ages ${targeting.age_min}–${targeting.age_max}, ${genderLabel}`);
  console.log(`   Mode: ${ad.mode === 'direct' ? 'DIRECT (→ landing page)' : 'LEAD FORM (→ IG form → thank-you)'}`);
  console.log(`   CTA: ${ad.ctaType} → ${ad.ctaUrl}`);
  console.log(`   Image: ${ad.imageUrl}`);
  console.log(`   Caption: ${copy.caption.split('\n')[0]}…`);
  console.log(`   Form: "${copy.contextCard.title}" → "${copy.thankYou.title}"`);

  if (dryRun) {
    console.log('\n[dry-run] No API calls made.\n');
    return;
  }

  // Step 3a: Create Lead Form (skipped for direct-mode ads)
  let leadForm;
  if (ad.mode === 'direct') {
    console.log('3️⃣  Skipping lead form (direct-to-landing-page mode)');
  } else if (formIdArg) {
    console.log('3️⃣  Using existing lead form ID:', formIdArg);
    leadForm = { id: formIdArg };
  } else {
    console.log('3️⃣  Creating lead form...');
    // Per-ad questions — falls back to the player-focused default if the
    // ad doesn't define its own.  The cards' wording is loadAdCopy()'s.
    const lf = {
      questions: (ad.leadForm && ad.leadForm.questions) || [
        { type: 'FULL_NAME' },
        { type: 'EMAIL' },
        { type: 'PHONE' },
        { type: 'DOB' },
        { type: 'GENDER' },
      ],
      context_card: {
        style: 'LIST_STYLE',
        ...((ad.leadForm && ad.leadForm.context_card) || {}),
        title: copy.contextCard.title,
        content: copy.contextCard.content,
        button_text: copy.continueButton,
      },
      thank_you_page: {
        button_type: 'VIEW_WEBSITE',
        ...((ad.leadForm && ad.leadForm.thank_you_page) || {}),
        title: copy.thankYou.title,
        body: copy.thankYou.body,
        button_text: copy.followButton,
        website_url: copy.instagramUrl,
      },
    };
  leadForm = await apiPost(`${PAGE_ID}/leadgen_forms`, {
    name: `${ad.name} — Lead Form — ${new Date().toISOString().replace(/[:.]/g, '-')}`,
    questions: JSON.stringify(lf.questions),
    privacy_policy: JSON.stringify({
      url: 'https://footballhome.org/privacy',
      link_text: 'Privacy Policy',
    }),
    context_card: JSON.stringify(lf.context_card),
    thank_you_page: JSON.stringify(lf.thank_you_page),
    locale: 'EN_US',
    follow_up_action_url: copy.instagramUrl,
  });
    if (leadForm.error) { console.error('Lead form error:', JSON.stringify(leadForm.error, null, 2)); process.exit(1); }
    console.log(`   Lead Form ID: ${leadForm.id}`);
  }

  // --form-only: just the lead form (a Meta form can't be edited — new wording = a new form; then point the
  // ads at it with swap-year-round-creative.js --form <id> and map it in lead_form_funnels).
  if (args.includes('--form-only')) {
    if (!leadForm || formIdArg) { console.error('--form-only needs a lead-form ad and no --form-id'); process.exit(1); }
    console.log(`\n✅ Lead form ${leadForm.id} — nothing else created.`);
    return;
  }

  // Step 1: Create Campaign
  console.log('\n1️⃣  Creating campaign...');
  const campaign = await apiPost(`${AD_ACCOUNT_ID}/campaigns`, {
    name: `${ad.name} — ${new Date().toLocaleDateString()}`,
    objective: ad.mode === 'direct' ? 'OUTCOME_TRAFFIC' : 'OUTCOME_LEADS',
    status: 'PAUSED',
    special_ad_categories: JSON.stringify([]),
    is_adset_budget_sharing_enabled: false,
  });
  if (campaign.error) { console.error('Campaign error:', JSON.stringify(campaign.error, null, 2)); process.exit(1); }
  console.log(`   Campaign ID: ${campaign.id}`);

  // Step 2: Create Ad Set
  console.log('2️⃣  Creating ad set...');
  const adSetParams = {
    name: `${ad.name} — Ad Set`,
    campaign_id: campaign.id,
    daily_budget: dailyBudgetCents,
    billing_event: 'IMPRESSIONS',
    optimization_goal: ad.mode === 'direct' ? 'LANDING_PAGE_VIEWS' : 'LEAD_GENERATION',
    bid_strategy: 'LOWEST_COST_WITHOUT_CAP',
    promoted_object: JSON.stringify({ page_id: PAGE_ID }),
    destination_type: ad.mode === 'direct' ? 'WEBSITE' : 'ON_AD',
    targeting: JSON.stringify({ ...targeting, targeting_automation: { advantage_audience: 0 } }),
    status: 'PAUSED',
  };
  if (endDateStr) adSetParams.end_time = endDateStr;
  const adSet = await apiPost(`${AD_ACCOUNT_ID}/adsets`, adSetParams);
  if (adSet.error) { console.error('Ad set error:', JSON.stringify(adSet.error, null, 2)); process.exit(1); }
  console.log(`   Ad Set ID: ${adSet.id}`);

  // Step 3b: Upload image to get hash
  console.log('   Uploading image...');
  const imgRes = await fetch(ad.imageUrl);
  if (!imgRes.ok) { console.error('Failed to fetch image:', ad.imageUrl); process.exit(1); }
  const imgBuffer = await imgRes.arrayBuffer();
  const imgForm = new FormData();
  imgForm.append('access_token', ACCESS_TOKEN);
  imgForm.append('filename', new Blob([imgBuffer], { type: 'image/png' }), 'ad.png');
  const imgUploadRes = await fetch(`${API}/${AD_ACCOUNT_ID}/adimages`, { method: 'POST', body: imgForm });
  const imgUpload = await imgUploadRes.json();
  if (imgUpload.error) { console.error('Image upload error:', JSON.stringify(imgUpload.error, null, 2)); process.exit(1); }
  const imageHash = Object.values(imgUpload.images)[0].hash;
  console.log(`   Image hash: ${imageHash}`);

  // Step 3b′: a video ad (spec.videoUrl) — Meta fetches the file from our
  // site, then processes it; the creative can only use it once it's ready.
  // The image above becomes its cover frame.
  // --no-video builds the still: 11/30 Meta answered every advideos upload
  // from this app with "(#1) An unknown error has occurred" (start phase too).
  let videoId = null;
  if (ad.videoUrl && !args.includes('--no-video')) {
    console.log('   Uploading video...');
    const up = await apiPost(`${AD_ACCOUNT_ID}/advideos`, { file_url: ad.videoUrl, name: `${ad.name} — Video` });
    if (up.error || !up.id) { console.error('Video upload error:', JSON.stringify(up.error || up, null, 2)); process.exit(1); }
    videoId = up.id;
    for (let i = 0; ; i++) {
      const st = await (await fetch(`${API}/${videoId}?fields=status&access_token=${ACCESS_TOKEN}`)).json();
      const vs = st.status && st.status.video_status;
      if (vs === 'ready') break;
      if (vs === 'error' || i >= 60) { console.error('Video processing failed:', JSON.stringify(st, null, 2)); process.exit(1); }
      await new Promise(r => setTimeout(r, 5000));
    }
    console.log(`   Video ID: ${videoId} (ready)`);
  }

  // Step 3c: Create Ad Creative (direct-to-landing or native lead form)
  console.log('   Creating ad creative...');
  const cta = ad.mode === 'direct'
    ? { type: ad.ctaType || 'SIGN_UP', value: { link: ad.ctaUrl } }
    : { type: 'SIGN_UP', value: { lead_gen_form_id: leadForm.id } };
  const creative = await apiPost(`${AD_ACCOUNT_ID}/adcreatives`, {
    name: `${ad.name} — Creative`,
    object_story_spec: JSON.stringify(videoId ? {
      page_id: PAGE_ID,
      video_data: {
        video_id: videoId,
        image_hash: imageHash,
        message: copy.caption,
        call_to_action: ad.mode === 'direct' ? cta : { ...cta, value: { ...cta.value, link: ad.ctaUrl } },
      },
    } : {
      page_id: PAGE_ID,
      link_data: {
        image_hash: imageHash,
        link: ad.ctaUrl,
        message: copy.caption,
        // Facebook prints the link's raw domain beside the CTA unless caption
        // overrides it.  On a lead-form ad the link is never visited, so this
        // is purely what the reader sees — keep it the club, not a vendor.
        ...(ad.ctaCaption ? { caption: ad.ctaCaption } : {}),
        call_to_action: ad.mode === 'direct'
          ? { type: ad.ctaType || 'SIGN_UP', value: { link: ad.ctaUrl } }
          : { type: 'SIGN_UP', value: { lead_gen_form_id: leadForm.id } },
      },
    }),
  });
  if (creative.error) { console.error('Creative error:', JSON.stringify(creative.error, null, 2)); process.exit(1); }
  if (!creative.id) { console.error('Creative response missing id:', JSON.stringify(creative, null, 2)); process.exit(1); }
  console.log(`   Creative ID: ${creative.id}`);

  // Step 4: Create Ad
  console.log('4️⃣  Creating ad...');
  const createdAd = await apiPost(`${AD_ACCOUNT_ID}/ads`, {
    name: `${ad.name} — Ad`,
    adset_id: adSet.id,
    creative: JSON.stringify({ creative_id: creative.id }),
    status: 'PAUSED',
  });
  if (createdAd.error) { console.error('Ad error:', JSON.stringify(createdAd.error, null, 2)); process.exit(1); }
  console.log(`   Ad ID: ${createdAd.id}`);

  console.log(`
✅ Ad created successfully (status: PAUSED)
   Review it at: https://adsmanager.facebook.com/adsmanager/manage/ads?act=${AD_ACCOUNT_ID.replace('act_', '')}

   When ready to go live, either:
   - Turn it on in Ads Manager, OR
  - Run: node scripts/ads/create-ad.js ${adKey} --budget ${dailyBudgetUSD} --days ${days}  (and activate in Ads Manager)
`);
}

run().catch(err => { console.error(err); process.exit(1); });
