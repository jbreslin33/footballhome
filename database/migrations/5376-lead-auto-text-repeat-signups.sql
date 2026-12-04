-- 5376: a lead who signs up again is texted again.
-- Owner 2026-12-04: "if they register for leads 2x then they are fair game to send".
--
-- Mig 1834 skipped a lead whose number had been texted in the last 30 days, or that
-- shared a number with any earlier auto-texted lead — so a second sign-up (lead 195010,
-- same phone as 193553 texted 11/29) sat untouched on the 🚦 New leads band.
-- Now: no 30-day rule, and an earlier lead blocks only while its text is still in
-- flight (waiting / queued), so a double submit is still texted once.
-- The leads skipped under the old rule (not yet contacted by hand) are re-opened:
-- their skip row is removed and the next phone check-in decides afresh.
BEGIN;

CREATE OR REPLACE FUNCTION public.fh_lead_auto_text_step(p_device_id integer)
 RETURNS boolean
 LANGUAGE plpgsql
AS $function$
DECLARE
    v_pol    lead_auto_text_policy%ROWTYPE;
    v_relay  phone_relay_policy%ROWTYPE;
    v_user   integer;
    v_now    time := (now() AT TIME ZONE 'America/New_York')::time;
    v_quiet  boolean;
    v_today  integer;
    r        record;
    v_text   bigint;
BEGIN
    SELECT * INTO v_pol FROM lead_auto_text_policy WHERE id = 1;
    IF NOT FOUND OR NOT v_pol.is_on THEN RETURN false; END IF;
    IF NOT EXISTS (SELECT 1 FROM phone_relay_devices d WHERE d.id = p_device_id AND d.person_id = v_pol.sender_person_id AND d.revoked_at IS NULL) THEN
        RETURN false;
    END IF;
    SELECT * INTO v_relay FROM phone_relay_policy LIMIT 1;
    SELECT id INTO v_user FROM users WHERE person_id = v_pol.sender_person_id ORDER BY id LIMIT 1;

    -- 1. New leads → waiting, or skipped with the reason.
    INSERT INTO lead_auto_texts (lead_id, state, reason, body)
    SELECT l.id,
           CASE WHEN x.why IS NULL THEN 'waiting' ELSE 'skipped' END, x.why,
           CASE WHEN x.why IS NULL THEN x.body END
      FROM leads l
      CROSS JOIN LATERAL (SELECT right(regexp_replace(COALESCE(l.phone, ''), '[^0-9]', '', 'g'), 10) AS digits) d
      CROSS JOIN LATERAL (SELECT fh_lead_first_text(l.id, v_pol.sender_person_id) AS body) b
      CROSS JOIN LATERAL (SELECT CASE
               WHEN length(d.digits) <> 10 THEN 'no mobile number'
               WHEN EXISTS (SELECT 1 FROM sms_opt_outs o WHERE o.phone_digits = d.digits
                               AND NOT EXISTS (SELECT 1 FROM sms_opt_ins i WHERE i.phone_digits = d.digits AND i.consented_at > o.received_at))
                    THEN 'they replied STOP'
               WHEN EXISTS (SELECT 1 FROM person_phones pp WHERE right(regexp_replace(COALESCE(pp.phone_number, ''), '[^0-9]', '', 'g'), 10) = d.digits)
                    THEN 'the number is already on someone in the club'
               WHEN EXISTS (SELECT 1 FROM leads o JOIN lead_auto_texts a ON a.lead_id = o.id
                             WHERE o.id <> l.id AND a.state IN ('waiting', 'queued')
                               AND right(regexp_replace(COALESCE(o.phone, ''), '[^0-9]', '', 'g'), 10) = d.digits)
                    THEN 'another lead with this number is already being texted'
               WHEN b.body IS NULL THEN 'no first-touch wording for this form'
             END AS why, b.body) x
     WHERE l.created_at > v_pol.started_at
       AND l.dead_at IS NULL AND l.converted_at IS NULL
       AND EXISTS (SELECT 1 FROM lead_form_funnels f WHERE f.form_id = l.form_id)
       AND NOT EXISTS (SELECT 1 FROM lead_contacts c WHERE c.lead_id = l.id)
       AND NOT EXISTS (SELECT 1 FROM lead_auto_texts a WHERE a.lead_id = l.id)
    ON CONFLICT (lead_id) DO NOTHING;

    -- 2. Someone got there first, or the lead is closed: stand down.
    UPDATE lead_auto_texts a SET state = 'skipped', reason = 'contacted by hand first', done_at = now()
     WHERE a.state = 'waiting'
       AND (EXISTS (SELECT 1 FROM lead_contacts c WHERE c.lead_id = a.lead_id)
            OR EXISTS (SELECT 1 FROM leads l WHERE l.id = a.lead_id AND (l.dead_at IS NOT NULL OR l.converted_at IS NOT NULL)));

    -- 2b. One text in flight per number: a double submit is texted once; a later sign-up after
    --     the first text went out is texted again (owner 12/04, mig 5376).
    UPDATE lead_auto_texts a SET state = 'skipped', reason = 'another lead with this number is already being texted', done_at = now()
      FROM leads l
     WHERE a.state = 'waiting' AND l.id = a.lead_id
       AND EXISTS (SELECT 1 FROM lead_auto_texts o JOIN leads ol ON ol.id = o.lead_id
                    WHERE o.lead_id <> a.lead_id
                      AND (o.state = 'queued' OR (o.state = 'waiting' AND o.lead_id < a.lead_id))
                      AND right(regexp_replace(COALESCE(ol.phone, ''), '[^0-9]', '', 'g'), 10)
                        = right(regexp_replace(COALESCE(l.phone, ''), '[^0-9]', '', 'g'), 10));

    -- 3. Queue the ones whose contact is on this phone (or that waited long enough) — not at night.
    v_quiet := CASE WHEN v_pol.quiet_from > v_pol.quiet_until THEN v_now >= v_pol.quiet_from OR v_now < v_pol.quiet_until
                    ELSE v_now >= v_pol.quiet_from AND v_now < v_pol.quiet_until END;
    IF NOT v_quiet THEN
        PERFORM pg_advisory_xact_lock(667, v_pol.sender_person_id);   -- the relay's own lock: cap and gap cannot race
        FOR r IN
            SELECT a.lead_id, a.body, l.phone FROM lead_auto_texts a JOIN leads l ON l.id = a.lead_id
             WHERE a.state = 'waiting'
               AND (EXISTS (SELECT 1 FROM phone_contact_sync s WHERE s.device_id = p_device_id AND s.uid = 'fh-lead-' || a.lead_id)
                    OR a.created_at < now() - make_interval(secs => v_pol.contact_wait_seconds))
             ORDER BY a.created_at
        LOOP
            SELECT count(*) INTO v_today FROM phone_relay_texts t
             WHERE t.sender_person_id = v_pol.sender_person_id AND t.status <> 'expired'
               AND (t.created_at AT TIME ZONE 'America/New_York')::date = (now() AT TIME ZONE 'America/New_York')::date;
            EXIT WHEN v_today >= v_relay.daily_cap;   -- stays waiting; tomorrow, or by hand from the band
            INSERT INTO phone_relay_texts (device_id, sender_person_id, to_phone, body, purpose, not_before)
            VALUES (p_device_id, v_pol.sender_person_id,
                    '+1' || right(regexp_replace(r.phone, '[^0-9]', '', 'g'), 10), r.body, 'lead_auto:' || r.lead_id,
                    GREATEST(now(), COALESCE((SELECT max(t.not_before) FROM phone_relay_texts t WHERE t.device_id = p_device_id
                                                AND t.status IN ('queued', 'sending', 'sent', 'delivered')), now() - interval '1 day')
                                    + make_interval(secs => v_relay.min_gap_seconds)))
            RETURNING id INTO v_text;
            UPDATE lead_auto_texts SET state = 'queued', relay_text_id = v_text, queued_at = now() WHERE lead_id = r.lead_id;
        END LOOP;
    END IF;

    -- 4. What the phone reported: sent → the touch is logged (the lead leaves the band); failed / expired → by hand.
    FOR r IN
        SELECT a.lead_id, a.body, t.status FROM lead_auto_texts a JOIN phone_relay_texts t ON t.id = a.relay_text_id
         WHERE a.state = 'queued' AND t.status IN ('sent', 'delivered', 'failed', 'expired')
    LOOP
        IF r.status IN ('sent', 'delivered') THEN
            INSERT INTO lead_contacts (lead_id, channel, contacted_by, message_body, status, template)
            VALUES (r.lead_id, 'text', v_user, r.body, 'sent', 'first-touch');
            UPDATE lead_auto_texts SET state = 'sent', done_at = now() WHERE lead_id = r.lead_id;
        ELSE
            UPDATE lead_auto_texts SET state = 'failed', reason = 'the phone did not send it (' || r.status || ')', done_at = now() WHERE lead_id = r.lead_id;
        END IF;
    END LOOP;
    UPDATE lead_auto_texts SET state = 'failed', reason = 'the queued text is gone', done_at = now() WHERE state = 'queued' AND relay_text_id IS NULL;

    RETURN EXISTS (SELECT 1 FROM lead_auto_texts a WHERE a.state = 'waiting'
                      AND NOT EXISTS (SELECT 1 FROM phone_contact_sync s WHERE s.device_id = p_device_id AND s.uid = 'fh-lead-' || a.lead_id));
END $function$;

DELETE FROM lead_auto_texts a
 WHERE a.state = 'skipped'
   AND a.reason IN ('this number was texted in the last 30 days', 'another lead with this number is already being texted')
   AND NOT EXISTS (SELECT 1 FROM lead_contacts c WHERE c.lead_id = a.lead_id);

COMMIT;
