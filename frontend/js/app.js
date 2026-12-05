// App - bootstrap and wire everything together
class App {
  constructor() {
    // Create core services
    this.auth = new Auth(); // Empty apiBase = nginx proxies /api
    this.screenManager = new ScreenManager('app');
    this.navigation = new NavigationStateMachine(this.screenManager, this.auth);

    // Install the delegated click handler that routes every
    // `.person-action` button (rendered by any card, on any screen,
    // via the shared PersonActions component) through
    // `navigation.goTo('person', …)`.  Idempotent — safe if this
    // constructor ever runs twice.
    if (window.PersonActions && typeof window.PersonActions.installGlobalHandler === 'function') {
      window.PersonActions.installGlobalHandler(this.navigation);
    }
    
    // Create all screen instances
    this.screens = {
      login: new LoginScreen(this.navigation, this.auth),
      oauthSuccess: new OAuthSuccessScreen(this.navigation, this.auth),
      mainMenu: new MainMenuScreen(this.navigation, this.auth),
      marketingHome: new MarketingHomeScreen(this.navigation, this.auth),
      clubSelection: new ClubSelectionScreen(this.navigation, this.auth),
      matchForm: new MatchFormScreen(this.navigation, this.auth),
      matchList: new MatchListScreen(this.navigation, this.auth),
      matchDetail: new MatchDetailScreen(this.navigation, this.auth),
      adminLevelSelection: new AdminLevelSelectionScreen(this.navigation, this.auth),
      adminEntityList: new AdminEntityListScreen(this.navigation, this.auth),
      adminSystem: new AdminSystemScreen(this.navigation, this.auth),
      adminClub: new AdminClubScreen(this.navigation, this.auth),
      gameModelAdmin: new GameModelAdminScreen(this.navigation, this.auth),
      gameModel: new GameModelScreen(this.navigation, this.auth),
      playerActions: new PlayerActionsScreen(this.navigation, this.auth),
      adminClubTeams: new AdminClubTeamsScreen(this.navigation, this.auth),
      tacticalBoard: new TacticalBoardScreen(this.navigation, this.auth),
      tacticalLive: new TacticalLiveScreen(this.navigation, this.auth),
      clubDirectory: new ClubDirectoryScreen(this.navigation, this.auth),
      clubDetail: new ClubDetailScreen(this.navigation, this.auth),
      gameCenter: new GameCenterScreen(this.navigation, this.auth),
      // Each game kind extends the base game (owner 11/18 "each extends game and adds or hides").
      mensGame: new MensGameScreen(this.navigation, this.auth),
      youthGame: new YouthGameScreen(this.navigation, this.auth),
      teamHub: new TeamHubScreen(this.navigation, this.auth),
      matchSocial: new MatchSocialScreen(this.navigation, this.auth),
      socialSchedule: new SocialScheduleScreen(this.navigation, this.auth),
      holidayPosts: new HolidayPostsScreen(this.navigation, this.auth),
      promoPosts: new PromotionalPostsScreen(this.navigation, this.auth),
      contentPosts: new ContentPostsScreen(this.navigation, this.auth),
      flyers: new FlyersScreen(this.navigation, this.auth),
      leads: new LeadsScreen(this.navigation, this.auth),
      leadsAnalytics: new LeadsAnalyticsScreen(this.navigation, this.auth),
      members: new MembersScreen(this.navigation, this.auth),
      peopleWorkbench: new PeopleWorkbenchScreen(this.navigation, this.auth),
      rosters: new RostersScreen(this.navigation, this.auth),
      person: new PersonScreen(this.navigation, this.auth),
      youthRoster: new YouthRosterScreen(this.navigation, this.auth),
      tuition: new TuitionScreen(this.navigation, this.auth),
      reports: new ReportsScreen(this.navigation, this.auth),
      kit: new KitBoardScreen(this.navigation, this.auth),
      jobs: new JobsScreen(this.navigation, this.auth),
      coachSchedule: new CoachScheduleScreen(this.navigation, this.auth),
      onboarding: new OnboardingScreen(this.navigation, this.auth),
      'league-registration': new LeagueRegistrationScreen(this.navigation, this.auth),
      study: new StudyScreen(this.navigation, this.auth),   // 🎓 mig 1937, people with a study plan
      awards: new AwardsScreen(this.navigation, this.auth),
      fundraising: new FundraisingScreen(this.navigation, this.auth),
      footballTaxonomy: new FootballTaxonomyScreen(this.navigation, this.auth),
      attendanceCalls: new AttendanceCallsScreen(this.navigation, this.auth),
      dualRostering: new DualRosteringScreen(this.navigation, this.auth),
      texts: new SmsOptInBoardScreen(this.navigation, this.auth),
      fhTexts: new FhTextsScreen(this.navigation, this.auth),
      contacts: new ContactsScreen(this.navigation, this.auth),
      leagueSchedules: new LeagueSchedulesScreen(this.navigation, this.auth),
      security: new SecurityScreen(this.navigation, this.auth),
      clubLogos: new ClubLogosScreen(this.navigation, this.auth),
      files: new FilesScreen(this.navigation, this.auth),
      invoices: new InvoicesScreen(this.navigation, this.auth),
      opponents: new OpponentsScreen(this.navigation, this.auth),
      casa: new CasaHubScreen(this.navigation, this.auth),
      casaContacts: new CasaContactsScreen(this.navigation, this.auth),
      casaSchedule: new CasaScheduleScreen(this.navigation, this.auth),
      casaScores: new CasaScoresScreen(this.navigation, this.auth),
      finances: new FinancesScreen(this.navigation, this.auth),
      groups: new FinancesScreen(this.navigation, this.auth, 'groups'),
      competitions: new FinancesScreen(this.navigation, this.auth, 'competitions'),
      clubWide: new FinancesScreen(this.navigation, this.auth, 'clubwide'),
      otherIncome: new FinancesScreen(this.navigation, this.auth, 'otherincome'),
      balance: new FinancesScreen(this.navigation, this.auth, 'balance'),
      inHouseProposal: new InHouseProposalScreen(this.navigation, this.auth),
      proposals: new ProposalsScreen(this.navigation, this.auth),
      projects: new ProjectsScreen(this.navigation, this.auth),
      fines: new FinesScreen(this.navigation, this.auth),
      film: new FilmScreen(this.navigation, this.auth),
      apslHub: new ApslHubScreen(this.navigation, this.auth),
      apslMessages: new ApslMessagesScreen(this.navigation, this.auth),
      apslPyramid: new ApslPyramidScreen(this.navigation, this.auth),
      weather: new WeatherScreen(this.navigation, this.auth),   // ⛅ mig 1837
      books: new CoachingBooksScreen(this.navigation, this.auth),   // 📚 mig 1928, owner only
      filmAnalysis: new FilmAnalysisScreen(this.navigation, this.auth),   // 🎥 mig 1993
      exercises: new ExercisesScreen(this.navigation, this.auth),   // 🏋️ mig 2191/2197
      tickets: new TicketsScreen(this.navigation, this.auth),   // 🎟 mig 1886
      cupRosters: new CupRostersScreen(this.navigation, this.auth),
      eventCenter: new EventCenterScreen(this.navigation, this.auth),
      // The EventScreen family (screens/event-screen.js): one opened event.
      event: new EventScreen(this.navigation, this.auth),
      practice: new PracticeScreen(this.navigation, this.auth),
      messages: new MessagesScreen(this.navigation, this.auth),
      rsvpEligibility: new RsvpEligibilityScreen(this.navigation, this.auth),
      lineups: new LineupsScreen(this.navigation, this.auth),
      adPreview: new AdPreviewScreen(this.navigation, this.auth),
      publicGameday: new PublicGamedayScreen(this.navigation, this.auth),
      publicLineup: new PublicLineupScreen(this.navigation, this.auth),
      publicSchedule: new PublicScheduleScreen(this.navigation, this.auth),
      publicTeamsList: new PublicTeamsListScreen(this.navigation, this.auth),
      publicOrg: new PublicOrgScreen(this.navigation, this.auth),
      publicProgramInfo: new PublicProgramInfoScreen(this.navigation, this.auth),
      gameCard: new GameCardScreen(this.navigation, this.auth),   // #card/<match>/<team>/<post> (mig 5353)
      carouselCard: new CarouselCardScreen(this.navigation, this.auth),   // #carousel/<post>/<m.t,…> (mig 5366)
      playerCalendar: new PlayerCalendarScreen(this.navigation, this.auth),
      playerRoster: new PlayerRosterScreen(this.navigation, this.auth),
      playerTeamRules: new PlayerTeamRulesScreen(this.navigation, this.auth)
    };
    // Expose certain screens globally for legacy inline onclick handlers
    window.adminSystemScreen = this.screens.adminSystem;
    
    // Register all screens with the manager
    this.screenManager.register('login', this.screens.login);
    this.screenManager.register('oauth-success', this.screens.oauthSuccess);
    this.screenManager.register('main-menu', this.screens.mainMenu);
    // The ⚽ Football pages (game model, practice plans, days & exercises, boards) are menu pills
    // (menu_pages, mig 1799); the #tactical tile hub that led to them is gone.
    this.screenManager.register('marketing-home', this.screens.marketingHome);
    this.screenManager.register('club-selection', this.screens.clubSelection);
    this.screenManager.register('match-form', this.screens.matchForm);
    this.screenManager.register('match-list', this.screens.matchList);
    this.screenManager.register('match-detail', this.screens.matchDetail);
    this.screenManager.register('admin-level-selection', this.screens.adminLevelSelection);
    this.screenManager.register('admin-entity-list', this.screens.adminEntityList);
    this.screenManager.register('admin-system', this.screens.adminSystem);
    this.screenManager.register('admin-club', this.screens.adminClub);
    this.screenManager.register('game-model-admin', this.screens.gameModelAdmin);
    this.screenManager.register('game-model', this.screens.gameModel);
    this.screenManager.register('player-actions', this.screens.playerActions);
    this.screenManager.register('admin-club-teams', this.screens.adminClubTeams);
    this.screenManager.register('tactical-board', this.screens.tacticalBoard);
    // Live meeting board (#tactical-live, mig 606) — players drag their own piece.
    this.screenManager.register('tactical-live', this.screens.tacticalLive);
    this.screenManager.register('club-directory', this.screens.clubDirectory);
    this.screenManager.register('club-detail', this.screens.clubDetail);
    // Game Center (#game-center) — the one page for a single game:
    // pills for Game Announcement / 20-Man Squad / Starters & Bench /
    // Match Result over one match load. 'game-lineup' stays registered
    // as a backward-compat alias for existing links and bookmarks,
    // same pattern as 'teams'/'rosters' above.
    this.screenManager.register('game-center', this.screens.gameCenter);
    this.screenManager.register(MensGameScreen.STATE, this.screens.mensGame);
    this.screenManager.register(YouthGameScreen.STATE, this.screens.youthGame);
    this.screenManager.register('game-lineup', this.screens.gameCenter);
    this.screenManager.register('game-day-roster', this.screens.gameCenter);
    this.screenManager.register('team-hub', this.screens.teamHub);
    this.screenManager.register('match-social', this.screens.matchSocial);
    this.screenManager.register('social-schedule', this.screens.socialSchedule);
    this.screenManager.register('holiday-posts', this.screens.holidayPosts);
    this.screenManager.register('promo-posts', this.screens.promoPosts);
    this.screenManager.register('content-posts', this.screens.contentPosts);
    this.screenManager.register('flyers', this.screens.flyers);
    this.screenManager.register('leads', this.screens.leads);
    this.screenManager.register('leads-analytics', this.screens.leadsAnalytics);
    // Unified Members board (URL: `#members`).
    this.screenManager.register('members', this.screens.members);
    this.screenManager.register('people-workbench', this.screens.peopleWorkbench);
    this.screenManager.register('rosters', this.screens.rosters);
    // 'teams' is the canonical name going forward (absorbs the old
    // #context-selection role=coach picker and #admin-club-teams — see
    // admin-club.js). 'rosters' kept as a backward-compat
    // alias for old bookmarks/links, same pattern as 'lineups' below.
    this.screenManager.register('teams', this.screens.rosters);
    // Universal person profile — reachable from any card that shows a
    // person (Members, Payments, Rosters, …).  See screens/person.js.
    this.screenManager.register('person', this.screens.person);
    this.screenManager.register('youth-roster', this.screens.youthRoster);
    // #tuition (mig 1293) — the menu already said Tuition; 'payments' kept as
    // an alias for old history entries (goTo maps it via RETIRED).
    this.screenManager.register('tuition', this.screens.tuition);
    this.screenManager.register('payments', this.screens.tuition);
    // Reports hub (#reports) — Attendance & RSVP report; Payments chip
    // hands off to #tuition. See screens/reports.js.
    this.screenManager.register('reports', this.screens.reports);
    // Jobs (#jobs, mig 625) — auto-assigned event jobs, default-done. See screens/jobs.js.
    this.screenManager.register('jobs', this.screens.jobs);
    // Coach Schedule (#coach-schedule, migs 955 / 1634) — sessions each coach covers, weekend duty, cover asks.
    this.screenManager.register('coach-schedule', this.screens.coachSchedule);
    // 🎓 Onboarding (#onboarding, mig 1526) — the volunteer → paid path.
    this.screenManager.register('onboarding', this.screens.onboarding);
    // 📝 League Registration (#league-registration, mig 1746) — a league entry as a checklist, forms pre-filled.
    this.screenManager.register('league-registration', this.screens['league-registration']);
    // #study (mig 1937): a person's study plan for a test (owner: Praxis Math 5165).
    this.screenManager.register('study', this.screens.study);
    // Awards (#awards, mig 800) — All-Stars to the league director + club awards. See screens/awards.js.
    this.screenManager.register('awards', this.screens.awards);
    // Fundraising (#fundraising, mig 5413) — fundraising projects. See screens/fundraising.js.
    this.screenManager.register('fundraising', this.screens.fundraising);
    // 🧬 Taxonomy of Football (#football-taxonomy, mig 1810) — every concept and how far it reaches. See screens/football-taxonomy.js.
    this.screenManager.register('football-taxonomy', this.screens.footballTaxonomy);
    // Attendance Calls (#attendance-calls, mig 1290) — every attendance call that went out. See screens/attendance-calls.js.
    this.screenManager.register('attendance-calls', this.screens.attendanceCalls);
    // Dual Rostering (#dual-rostering, mig 1774) — one name on two or three league rosters. See screens/dual-rostering.js.
    this.screenManager.register('dual-rostering', this.screens.dualRostering);
    // Uniforms & Kit (#kit) — uniform numbers + kit handed out. See screens/kit.js.
    this.screenManager.register('kit', this.screens.kit);
    // Texts (#texts, mig 537) — who has opted in to club texts, nudge the rest. See screens/texts.js.
    this.screenManager.register('texts', this.screens.texts);
    // FH Texts (#fh-texts, mig 5143) — every text to and from the club number. See screens/fh-texts.js.
    this.screenManager.register('fh-texts', this.screens.fhTexts);
    // Contacts (#contacts, mig 541) — the club's people into the operator's phone as a vCard. See screens/contacts.js.
    this.screenManager.register('contacts', this.screens.contacts);
    // League Schedules (#league-schedules, mig 566) — the leagues' own schedule pages as saved links. See screens/league-schedules.js.
    this.screenManager.register('league-schedules', this.screens.leagueSchedules);
    // Security (#security) — nightly gate photo check-in + alert log (mig 421/424). See screens/security.js.
    this.screenManager.register('security', this.screens.security);
    // Club Logos (#logos) — crests stored per club + opponent text -> club (mig 428). See screens/club-logos.js.
    this.screenManager.register('logos', this.screens.clubLogos);
    // Files (#files) — uploads kept, shared with members or published by link (mig 455).
    this.screenManager.register('files', this.screens.files);
    // Invoices (#invoices) — biweekly invoices to The Lighthouse, Inc. (mig 465).
    this.screenManager.register('invoices', this.screens.invoices);
    // Opponents (#opponents) — who to text/email at the clubs we play, by league › division (mig 483).
    this.screenManager.register('opponents', this.screens.opponents);
    // CASA commissioner section (#casa hub → #casa-contacts …), mig 486.
    this.screenManager.register('casa', this.screens.casa);
    this.screenManager.register('casa-contacts', this.screens.casaContacts);
    this.screenManager.register('casa-schedule', this.screens.casaSchedule);
    this.screenManager.register('casa-scores', this.screens.casaScores);
    // #finances (mig 489/490): summary, revenue and expense projections — billing stays on #payments.
    this.screenManager.register('finances', this.screens.finances);
    // #groups (mig 1753): the paying groups, one pill each + Total — member dues only (who pays, who doesn't).
    this.screenManager.register('groups', this.screens.groups);
    // #competitions (mig 1754): what each competition costs — facts, estimates, total.
    this.screenManager.register('competitions', this.screens.competitions);
    // #club-wide (mig 1764): every cost beyond a competition — coaching, kits, equipment, the field.
    this.screenManager.register('club-wide', this.screens.clubWide);
    // #other-income (mig 1765): money in that is not member dues — grants, sponsors, field rentals.
    this.screenManager.register('other-income', this.screens.otherIncome);
    // #balance (mig 1766): the year in one table — dues + other income less competitions + club-wide.
    this.screenManager.register('balance', this.screens.balance);
    // #cash-flow (mig 882): soccer money in from LeagueApps against invoices out.
    // #in-house-proposal (mig 900): the case for youth in-house.
    this.screenManager.register('in-house-proposal', this.screens.inHouseProposal);
    // 📑 #proposals[/<code>] (mig 1572): every club proposal on one page.
    this.screenManager.register('proposals', this.screens.proposals);
    // 🗂 #projects[/<code>] (mig 4102): a yes with a plan and its to-do checklist.
    this.screenManager.register('projects', this.screens.projects);
    // #fines (mig 534): the Men's fines by month and player, on their own page.
    this.screenManager.register('fines', this.screens.fines);
    // #film (mig 599): the league's game-film sheet, read-only, matched to games.
    this.screenManager.register('film', this.screens.film);
    // APSL section (#apsl hub → #apsl-messages, #apsl-pyramid), mig 833 — like #casa.
    this.screenManager.register('apsl', this.screens.apslHub);
    this.screenManager.register('apsl-messages', this.screens.apslMessages);
    // #apsl-pyramid (mig 819): the APSL pyramid — conferences, Tier 2 feeders, live tables, totals.
    this.screenManager.register('apsl-pyramid', this.screens.apslPyramid);
    // #weather (mig 1837): the forecast per facility, our events in it, U.S. Soccer's alert levels.
    this.screenManager.register('weather', this.screens.weather);
    // #books (mig 1928): the owner's coaching books — patterns + page images.
    this.screenManager.register('books', this.screens.books);
    // #film-analysis[/<clip>] (mig 1993): tracked game film — replay, mini-pitch, numbers.
    this.screenManager.register('film-analysis', this.screens.filmAnalysis);
    // #exercises[/<id>] (mig 2197): the exercise catalog — every exercise from every source.
    this.screenManager.register('exercises', this.screens.exercises);
    // #tickets (mig 1886): the gate (scan, sell, count) and the ticket list.
    this.screenManager.register('tickets', this.screens.tickets);
    // #cup-rosters (mig 556): the USASA / EPSA player pool sheet from the men's rosters.
    this.screenManager.register('cup-rosters', this.screens.cupRosters);
    // Attendance (#attendance) — the staff page for one calendar event of
    // any kind: who's coming, attendance, 🎟 invites.  See
    // screens/event-center.js.  Was #event-center until 2026-09-24; the old
    // name stays registered so saved history / links still open it.
    this.screenManager.register('attendance', this.screens.eventCenter);
    this.screenManager.register('event-center', this.screens.eventCenter);
    // One opened event (owner 2026-10-27: base class Event, Game / Practice
    // children) — screens/event-screen.js and screens/practice.js; a game is
    // Game Center's.  EventKindSwitch.open routes a tap by kind.
    this.screenManager.register('event', this.screens.event);
    this.screenManager.register('practice', this.screens.practice);
    this.screenManager.register('messages', this.screens.messages);
    this.screenManager.register('rsvp-eligibility', this.screens.rsvpEligibility);
    // Mens is the default; womens is the same screen with a gender param.
    // 'mens-lineups'/'womens-lineups' aliases removed 2026-08-15 — dead,
    // nothing ever linked to them; 'lineups' is the one actually in use.
    this.screenManager.register('lineups', this.screens.lineups);
    this.screenManager.register('ad-preview', this.screens.adPreview);
    this.screenManager.register('public-gameday', this.screens.publicGameday);
    this.screenManager.register('public-lineup', this.screens.publicLineup);
    this.screenManager.register('public-schedule', this.screens.publicSchedule);
    this.screenManager.register('public-program-info', this.screens.publicProgramInfo);
    this.screenManager.register('game-card', this.screens.gameCard);
    this.screenManager.register('carousel-card', this.screens.carouselCard);
    this.screenManager.register('teams-directory', this.screens.publicTeamsList);
    this.screenManager.register('public-org', this.screens.publicOrg);
    this.screenManager.register('player-calendar', this.screens.playerCalendar);
    this.screenManager.register('player-roster', this.screens.playerRoster);
    this.screenManager.register('player-team-rules', this.screens.playerTeamRules);
    this.screenManager.register('rules', this.screens.playerTeamRules);   // 📋 menu code (mig 4002)
    
    console.log('App initialized with screens:', Object.keys(this.screens));
  }
  
  start() {
    console.log('Starting app...');

    // Public team views: #t/<slug>/(gameday|lineup|schedule)
    // Anyone can hit these without logging in. We bypass the login redirect
    // and re-route on hashchange so navigating between the 3 sub-views
    // does NOT require a full reload.
    const routePublic = () => {
      const hash = window.location.hash || '';

      // Public flyer/QR-code landing pages: #info/youth, #info/adult.
      // Static content (no team slug, no API fetch) — see
      // frontend/js/screens/public-program-info.js.
      const infoMatch = hash.match(/^#info\/(youth|adult)$/);
      if (infoMatch) {
        this.screenManager.show('public-program-info', { audience: infoMatch[1] });
        return true;
      }

      // One game's Instagram card, signed out: #card/<match>/<team>/<post>
      // (screens/game-card.js — the pure lineup; the auto posts open it, mig 5353).
      const cardMatch = hash.match(/^#card\/(\d+)\/(\d+)\/(game_day|starters_bench)$/);
      if (cardMatch) {
        this.screenManager.show('game-card', { matchId: cardMatch[1], teamId: cardMatch[2], type: cardMatch[3] });
        return true;
      }
      // A weekend's games as one carousel: #carousel/<post>/<match.team>,<match.team>… (mig 5366).
      const carMatch = hash.match(/^#carousel\/(game_day|starters_bench)\/(\d+\.\d+(?:,\d+\.\d+)*)$/);
      if (carMatch) {
        this.screenManager.show('carousel-card', { type: carMatch[1], games: carMatch[2] });
        return true;
      }

      // Public schedule directory: #schedules — lists every active team
      // with a link to its own #t/<slug>/schedule page (see
      // public-teams-list.js). NOT #teams: that hash is the logged-in
      // rosters board (registered as 'teams' above), and matching it here
      // hijacked the board for coaches/admins (2026-09-03 → 09-05).
      if (hash === '#schedules') {
        this.screenManager.show('teams-directory', {});
        return true;
      }

      // The APSL pyramid is public (mig 870).  Signed in, it stays a normal
      // screen with its back stack — start() below opens it.
      // #pyramid/<league> (mig 1913; was #apsl-pyramid, still lands) opens on that league's pyramid.
      const pyramidHash = hash.match(/^#(?:apsl-)?pyramid(?:\/([a-z0-9-]+))?$/);
      if (pyramidHash && !this.auth.isLoggedIn()) {
        this.screenManager.show('apsl-pyramid', pyramidHash[1] ? { entity: pyramidHash[1] } : {});
        return true;
      }

      // footballhome.org/<slug> — a club / league page (mig 632).  Only
      // with no hash, so /lighthouse#info/youth etc. still reach the hash
      // routes above and the app.  A ?token= landing (/oauth-success) is a
      // sign-in, never a page.  An unknown slug sends the visitor to /.
      const orgMatch = !hash && !new URLSearchParams(window.location.search).has('token')
        && window.location.pathname.match(/^\/([a-z0-9]+(?:-[a-z0-9]+)*)$/i);
      if (orgMatch) {
        this.screenManager.show('public-org', { slug: orgMatch[1].toLowerCase() });
        return true;
      }

      const m = hash.match(/^#t\/([^\/]+)\/(gameday|lineup|schedule)$/);
      if (!m) return false;
      const slug = decodeURIComponent(m[1]);
      const view = m[2];
      const screenName = 'public-' + view;
      // Show directly via screenManager so we don't overwrite the pretty hash
      // that the user pinned/shared.
      this.screenManager.show(screenName, { slug });
      return true;
    };

    // FH-native magic-link landing — the legacy /#rsvp/<chatEventId>
    // route was removed 2026-07-17 with the pickup-RSVP rip.  Magic-link
    // verify now unconditionally redirects to /#calendar, so no explicit
    // hash routing is needed on the client side.

    window.addEventListener('hashchange', () => {
      if (routePublic()) return;
    });

    if (routePublic()) {
      console.log('Routed to public team view');
      return;
    }

    // Check if this is an OAuth callback redirect (has token in query string)
    const urlParams = new URLSearchParams(window.location.search);
    const hasOAuthToken = urlParams.has('token');
    
    if (hasOAuthToken) {
      console.log('OAuth callback detected, showing oauth-success screen');
      this.navigation.goTo('oauth-success');
      return;
    }
    
    // Check if user is already logged in
    if (this.auth.isLoggedIn()) {
      console.log('User already logged in:', this.auth.getUser());
      this.navigation.context.user = this.auth.getUser();
      // A link to one game — the squad game reminder (mig 383/384) sends
      // #game-center/<matchId>/<pill>, and a magic link lands on the same
      // hash — opens that game in the player view, like the #my door.
      // Everything else resumes at role selection.
      // One opened event, any kind — #event/<fh_event_id>/<pill>
      // (EventKindSwitch.hash, owner 2026-11-03): fetch it and open it by
      // kind, as a calendar tap does.  Home if it's gone or not visible.
      const evLink = EventKindSwitch.parseHash(window.location.hash);
      if (evLink) {
        EventKindSwitch.openById(this.navigation, this.auth, evLink.fhEventId, evLink.pill)
          .catch((err) => { console.warn('[app] event link failed:', err); this.navigation.goTo(this.navigation.home()); });
        return;
      }
      const game = (window.location.hash || '').match(/^#game-center\/(\d+)(?:\/([a-z_]+))?$/);
      if (game) {
        this.navigation.context.role = this.navigation.context.role || 'player';
        // Through its event, so the game opens as its kind (men's / youth).
        EventKindSwitch.openMatch(this.navigation, this.auth, Number(game[1]), game[2] || null);
        return;
      }
      // One player, full page — #person/<persons.id>[/<tab>] (the player
      // sheet's tabs, player-sheet.js).
      const personLink = (window.location.hash || '').match(/^#person\/(\d+)(?:\/([a-z]+))?$/);
      if (personLink) {
        this.navigation.goTo('person', { personId: personLink[1], entity: personLink[2] ? `${personLink[1]}/${personLink[2]}` : personLink[1], tab: personLink[2] || null });
        return;
      }
      // 🙋 A coach cover ask's text — #coach-schedule/cover/<id> (mig 1634)
      // opens the week holding that ask.
      const coverLink = (window.location.hash || '').match(/^#coach-schedule\/cover\/(\d+)$/);
      if (coverLink) {
        this.navigation.goTo('coach-schedule', { coverId: coverLink[1] });
        return;
      }
      // 📑 #proposals or #proposals/<code> (mig 1572).
      const proposalLink = (window.location.hash || '').match(/^#proposals(?:\/([a-z0-9-]+))?$/);
      if (proposalLink) {
        this.navigation.goTo('proposals', proposalLink[1] ? { entity: proposalLink[1] } : {});
        return;
      }
      // 🗂 #projects or #projects/<code> (mig 4102).
      const projectLink = (window.location.hash || '').match(/^#projects(?:\/([a-z0-9-]+))?$/);
      if (projectLink) {
        this.navigation.goTo('projects', projectLink[1] ? { entity: projectLink[1] } : {});
        return;
      }
      // 📱 #fh-texts/<10 digits> (mig 5143: a text's to-do ➡ Open) opens that conversation.
      const fhTextLink = (window.location.hash || '').match(/^#fh-texts\/(\d{10})$/);
      if (fhTextLink) {
        this.navigation.goTo('fh-texts', { entity: fhTextLink[1] });
        return;
      }
      // 🖨 #flyers/<preset key> (mig 5127: a to-do's ➡ Open) opens that flyer's preview.
      const flyerLink = (window.location.hash || '').match(/^#flyers\/([a-z0-9-]+)$/);
      if (flyerLink) {
        this.navigation.goTo('flyers', { entity: flyerLink[1] });
        return;
      }
            // 🏋️ #exercises or #exercises/<exercise id> (mig 2197).
      const exerciseLink = (window.location.hash || '').match(/^#exercises(?:\/(\d+))?$/);
      if (exerciseLink) {
        this.navigation.goTo('exercises', exerciseLink[1] ? { entity: exerciseLink[1] } : {});
        return;
      }
      // 🎥 #film-analysis or #film-analysis/<clip id> (mig 1993).
      const filmClipLink = (window.location.hash || '').match(/^#film-analysis(?:\/(\d+))?$/);
      if (filmClipLink) {
        this.navigation.goTo('film-analysis', filmClipLink[1] ? { entity: filmClipLink[1] } : {});
        return;
      }
      const pyramidLink = (window.location.hash || '').match(/^#(?:apsl-)?pyramid(?:\/([a-z0-9-]+))?$/);
      if (pyramidLink) {
        this.navigation.goTo('apsl-pyramid', pyramidLink[1] ? { entity: pyramidLink[1] } : {});
        return;
      }
      // 🎟 #tickets (mig 1886): the gate on match day.
      if (window.location.hash === '#tickets') {
        this.navigation.goTo('tickets');
        return;
      }
      // The one 📅 Calendar — #calendar (magic-link verify lands here) or an
      // old #event-center / #my bookmark.
      if (['#calendar', '#event-center', '#my'].includes(window.location.hash)) {
        this.navigation.goTo('event-center', { pick: true, kind: 'all' });
        return;
      }
      // Back within minutes of leaving (a REMIND text, an email) — the
      // phone reloaded the app; put the user back on that screen.
      const back = this.navigation.takeReturn();
      // …unless the address names another screen (owner 12/02 "the navigaion is all messed up"): a reload of
      // #football-taxonomy reopened the pyramid you'd left. The address wins; the return keeps its params when it
      // is the same screen.
      const named = (window.location.hash || '').match(/^#([a-z0-9-]+)$/);
      if (named && this.screenManager.screens[named[1]] && !(back && back.screen === named[1])) {
        this.navigation.goTo(named[1]);
        return;
      }
      if (back) {
        if (back.role) this.navigation.context.role = back.role;
        if (back.team) this.navigation.context.team = back.team;
        this.navigation.goTo(back.screen, back.params || {});
        return;
      }
      // Resume session — the role picker for everyone.
      this.navigation.goTo(this.navigation.home());
    } else {
      console.log('No active session, showing login');
      // A coach cover text opened signed out (mig 1634): land there after sign-in.
      const coverLink = (window.location.hash || '').match(/^#coach-schedule\/cover\/(\d+)$/);
      if (coverLink) this.navigation.stashAfterLogin('coach-schedule', { coverId: coverLink[1] });
      this.navigation.goTo('login');
    }
  }
}

// Initialize and start app when DOM is ready
window.addEventListener('DOMContentLoaded', () => {
  console.log('DOM loaded, initializing app...');
  
  try {
    window.app = new App();
    window.app.start();
  } catch (error) {
    console.error('Failed to start app:', error);
    document.getElementById('app').innerHTML = `
      <div class="screen screen-error">
        <div class="card">
          <h2>Failed to Start</h2>
          <p>Something went wrong: ${error.message}</p>
          <button onclick="location.reload()">Reload Page</button>
        </div>
      </div>
    `;
  }
});
