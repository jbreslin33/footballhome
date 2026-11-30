-- 🥁 Supporters on LeagueApps without becoming players (James 11/30: "i just need a page for them on la" ·
-- "i can just dup the free pieckup one" · "ok founding keepers free, go ahead").  Every LA programme syncs
-- in as club PLAYING membership; a free "Lighthouse Keepers — Founding Member" programme would have made
-- each supporter a player (players row, "in LeagueApps", no-roster flag, unjoined-member chase, welcome
-- texts, text bot 'member').  leagueapps_programs.is_membership (default true — every existing programme
-- unchanged): false = synced for contacts / person linking only, never a member.  Every "is a member"
-- query checks it (these SQL functions + the C++ readers in the same commit).  The supporters' programme
-- row itself lands when its LA page exists.
BEGIN;
ALTER TABLE leagueapps_programs ADD COLUMN IF NOT EXISTS is_membership boolean NOT NULL DEFAULT true;
COMMENT ON COLUMN leagueapps_programs.is_membership IS
  'false = not club playing membership (supporters, mig 4153): synced for contacts only, never a player/member/dues';

-- Unknown programme id (not in the table) counts as membership, as before.
CREATE OR REPLACE FUNCTION fh_la_program_is_membership(p_program_id bigint)
 RETURNS boolean LANGUAGE sql STABLE AS $$
    SELECT COALESCE((SELECT lp.is_membership FROM leagueapps_programs lp WHERE lp.program_id = p_program_id LIMIT 1), true)
$$;

CREATE OR REPLACE FUNCTION public.fn_ensure_players_row_on_la_membership()
 RETURNS trigger
 LANGUAGE plpgsql
AS $function$
BEGIN
    -- Only meaningful for active memberships; end-dated inserts (historical
    -- backfill) don't need a players row.
    IF NEW.ended_at IS NOT NULL THEN
        RETURN NEW;
    END IF;
    -- A non-membership programme (supporters, mig 4153) is not a player.
    IF NOT fh_la_program_is_membership(NEW.la_program_id) THEN
        RETURN NEW;
    END IF;

    INSERT INTO players (person_id)
    VALUES (NEW.person_id)
    ON CONFLICT (person_id) DO NOTHING;

    RETURN NEW;
END;
$function$;

CREATE OR REPLACE FUNCTION public.fh_in_leagueapps(p_person_id integer)
 RETURNS boolean
 LANGUAGE sql
 STABLE
AS $function$
    SELECT EXISTS (SELECT 1 FROM person_la_memberships m
                     JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
                    WHERE m.person_id = p_person_id AND m.ended_at IS NULL
                      AND lp.variant = 'active' AND lp.is_membership)
$function$;

CREATE OR REPLACE FUNCTION public.fh_dues_balance_usd(p_person_id integer)
 RETURNS numeric
 LANGUAGE sql
 STABLE
AS $function$
  SELECT COALESCE(SUM(CASE WHEN m.la_amount_owed_cents > m.la_amount_paid_cents
                           THEN GREATEST(0, (m.la_amount_owed_cents - m.la_amount_paid_cents) / 100.0
                                            - fh_membership_pending_bank_usd(m.id))
                           ELSE 0 END), 0)
    FROM person_la_memberships m
    JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
   WHERE m.person_id = p_person_id AND m.ended_at IS NULL
     AND lp.variant IN ('active', 'inactive', 'pickup') AND lp.is_membership   -- pickup = club member for dues (mig 1240)
     AND fh_dues_free_reason(p_person_id) IS NULL         -- volunteers (704) owe nothing
$function$;

CREATE OR REPLACE FUNCTION public.fh_dues_scholarship(p_person integer)
 RETURNS boolean
 LANGUAGE sql
 STABLE
AS $function$
    SELECT bool_and(m.la_payment_status = 'NA_FREE')
      FROM person_la_memberships m
      JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
     WHERE m.person_id = p_person AND m.ended_at IS NULL
       AND lp.variant IN ('active', 'pickup') AND lp.is_membership
    HAVING count(*) > 0
$function$;

CREATE OR REPLACE FUNCTION public.fh_text_bot_match(p_digits text)
 RETURNS TABLE(who_kind text, person_id integer, lead_id integer)
 LANGUAGE sql
 STABLE
AS $function$
    WITH p AS (
        SELECT DISTINCT pp.person_id FROM person_phones pp
         WHERE right(regexp_replace(COALESCE(pp.phone_number, ''), '[^0-9]', '', 'g'), 10) = p_digits
    ), m AS (
        SELECT 'member'::text AS who_kind, p.person_id, NULL::integer AS lead_id, 1 AS rank
          FROM p WHERE EXISTS (SELECT 1 FROM person_la_memberships m WHERE m.person_id = p.person_id AND m.ended_at IS NULL AND fh_la_program_is_membership(m.la_program_id))
        UNION ALL
        SELECT 'parent', p.person_id, NULL, 2
          FROM p WHERE EXISTS (SELECT 1 FROM person_guardians g JOIN person_la_memberships m
                                   ON m.person_id = g.child_person_id AND m.ended_at IS NULL AND fh_la_program_is_membership(m.la_program_id)
                                WHERE g.guardian_person_id = p.person_id)
        UNION ALL
        SELECT 'lead', NULL, l.id, 3
          FROM leads l
         WHERE right(regexp_replace(COALESCE(l.phone, ''), '[^0-9]', '', 'g'), 10) = p_digits
           AND l.dead_at IS NULL AND l.converted_at IS NULL
           AND EXISTS (SELECT 1 FROM lead_contacts c WHERE c.lead_id = l.id AND c.channel = 'text')
    )
    SELECT who_kind, person_id, lead_id FROM m ORDER BY rank, person_id, lead_id DESC LIMIT 1
$function$;

CREATE OR REPLACE FUNCTION public.fh_text_bot_facts(p_inbound_id bigint)
 RETURNS jsonb
 LANGUAGE plpgsql
 STABLE
AS $function$
DECLARE
    v_in    phone_inbound_texts%ROWTYPE;
    v_pol   text_bot_policy%ROWTYPE;
    v_who   jsonb;
    v_ids   integer[];
    v_week  jsonb;
    v_lead  jsonb := NULL;
    v_label text;
    v_tz    text := 'America/New_York';
    v_thread jsonb;
BEGIN
    SELECT * INTO v_in FROM phone_inbound_texts WHERE id = p_inbound_id;
    IF NOT FOUND THEN RETURN NULL; END IF;
    SELECT * INTO v_pol FROM text_bot_policy WHERE id = 1;

    IF v_in.who_kind IN ('member', 'parent') THEN
        SELECT jsonb_build_object('kind', v_in.who_kind, 'first_name', p.first_name,
                   'children', CASE WHEN v_in.who_kind = 'parent' THEN
                       (SELECT jsonb_agg(c.first_name ORDER BY c.first_name) FROM person_guardians g JOIN persons c ON c.id = g.child_person_id
                         WHERE g.guardian_person_id = p.id
                           AND EXISTS (SELECT 1 FROM person_la_memberships m WHERE m.person_id = c.id AND m.ended_at IS NULL AND fh_la_program_is_membership(m.la_program_id))) END,
                   'teams', (SELECT jsonb_agg(DISTINCT t.name) FROM team_persons tp JOIN teams t ON t.id = tp.team_id
                              WHERE tp.removed_at IS NULL AND (tp.person_id = p.id OR tp.person_id IN
                                    (SELECT g.child_person_id FROM person_guardians g WHERE g.guardian_person_id = p.id))))
          INTO v_who FROM persons p WHERE p.id = v_in.person_id;
        v_ids := ARRAY[v_in.person_id] || COALESCE((SELECT array_agg(g.child_person_id) FROM person_guardians g
                                                    WHERE g.guardian_person_id = v_in.person_id), '{}');
        SELECT COALESCE(jsonb_agg(s.e ORDER BY s.at), '[]'::jsonb) INTO v_week FROM (
            SELECT DISTINCT ON (fe.id) ge.starts_at AS at, jsonb_build_object(
                       'for', CASE WHEN x.pid = v_in.person_id THEN 'them' ELSE (SELECT first_name FROM persons WHERE id = x.pid) END,
                       'kind', fe.kind,
                       'team', (SELECT string_agg(t.name, ' / ') FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id WHERE fet.fh_event_id = fe.id),
                       'starts', to_char(ge.starts_at AT TIME ZONE v_tz, 'Dy Mon DD HH12:MI AM'),
                       'ends',   to_char(ge.ends_at AT TIME ZONE v_tz, 'HH12:MI AM'),
                       'arrive_by', to_char(fe.arrival_at AT TIME ZONE v_tz, 'HH12:MI AM'),
                       'kickoff', to_char(fe.kickoff_at AT TIME ZONE v_tz, 'HH12:MI AM'),
                       'opponent', fe.opponent,
                       'home', fe.is_home,
                       'place', COALESCE(f.name, ''),
                       'address', ge.location) AS e
              FROM fh_events fe
              JOIN gcal_events ge ON ge.id = fe.gcal_event_id
              LEFT JOIN facilities f ON f.id = fe.facility_id
              CROSS JOIN LATERAL unnest(v_ids) AS x(pid)
             WHERE ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
               AND ge.starts_at >= now() - interval '2 hours'
               AND ge.starts_at <  now() + make_interval(days => v_pol.week_days)
               AND (fh_event_rsvps_open_at(fe.id) IS NULL OR fh_event_rsvps_open_at(fe.id) <= now())   -- posted only
               AND (EXISTS (SELECT 1 FROM fh_event_teams fet JOIN team_persons tp ON tp.team_id = fet.team_id
                             WHERE fet.fh_event_id = fe.id AND tp.person_id = x.pid AND tp.removed_at IS NULL
                               AND fh_roster_row_grants(tp.team_id, tp.invite_only, fe.id))
                    OR fh_event_invited(fe.id, x.pid))
             ORDER BY fe.id, (x.pid = v_in.person_id) DESC) s;
    ELSE
        v_label := fh_lead_funnel_label(v_in.lead_id);
        SELECT jsonb_build_object('kind', 'lead', 'first_name', initcap(split_part(btrim(COALESCE(l.name, '')), ' ', 1)),
                   'signed_up', to_char(l.created_at AT TIME ZONE v_tz, 'Mon DD'))
          INTO v_who FROM leads l WHERE l.id = v_in.lead_id;
        v_week := '[]'::jsonb;
        IF v_label IS NOT NULL THEN
            v_lead := jsonb_strip_nulls(jsonb_build_object(
                'program',    fh_lead_copy('lead_program', v_label),
                'practice',   fh_lead_copy('lead_practice', v_label),
                'practice_note', fh_lead_copy('lead_practice_note', v_label),
                'games_day',  fh_lead_copy('lead_games_day', v_label),
                'register_fee', fh_lead_copy('lead_fee', v_label),
                'monthly',    fh_lead_copy('lead_pricing', v_label),
                'field',      (SELECT body FROM message_templates WHERE kind = 'lead_venue' AND tier = 'outdoor_address' AND is_active ORDER BY sort_order, id LIMIT 1),
                'close_text_available', fh_lead_close_text(v_in.lead_id, v_pol.owner_person_id) IS NOT NULL));
        END IF;
    END IF;

    SELECT COALESCE(jsonb_agg(jsonb_build_object('from', m.who, 'at', to_char(m.at AT TIME ZONE v_tz, 'Dy Mon DD HH12:MI AM'), 'text', m.body)
                              ORDER BY m.at), '[]'::jsonb)
      INTO v_thread FROM (
        SELECT * FROM (
            SELECT 'us' AS who, COALESCE(t.sent_at, t.created_at) AS at, t.body FROM phone_relay_texts t
             WHERE right(regexp_replace(t.to_phone, '[^0-9]', '', 'g'), 10) = v_in.from_digits
               AND t.status IN ('sent', 'delivered', 'sending', 'queued')
            UNION ALL
            SELECT 'them', i.received_at, i.body FROM phone_inbound_texts i
             WHERE i.from_digits = v_in.from_digits AND i.received_at <= v_in.received_at
        ) a ORDER BY at DESC LIMIT v_pol.history_messages) m;

    RETURN jsonb_strip_nulls(jsonb_build_object(
        'now', to_char(now() AT TIME ZONE v_tz, 'Dy Mon DD YYYY HH12:MI AM'),
        'owner_first', (SELECT first_name FROM persons WHERE id = v_pol.owner_person_id),
        'who', v_who,
        'their_week', v_week,
        'lead_program', v_lead,
        'thread', v_thread));
END $function$;
COMMIT;
