# 📥 Text bot — FH Assistant answers simple incoming texts

Migration 3100 (2026-11-28). The owner asked for it:

> "then the ai can answer my texts lol. for simple stuff. like if we sent are you interested
> message and the person said yes and we know they are lead then send close. also it could
> answer messages from players already members. like what time is practice and silly stuff. it
> would not answer if its not a lead or member or pickup member."
>
> "if ai don't understand the question it would leave it on unread if we cant leave on unread
> then it would show as a todo in fh"

## Flow

1. **Phone.** FH Assistant 1.8 (`phone-app/fh-texter`, `SmsInbox.java`) holds `RECEIVE_SMS`.
   Each incoming text from a 10-digit US number is posted to
   `POST /api/phone-relay/device/inbox {from, body, received_at_ms}`. Short codes (bank and 2FA
   codes) never leave the phone. If the phone is offline, texts wait in the app's preferences
   and go on the next check-in.
2. **Who is it.** `fh_text_bot_match(digits)` returns one of three kinds:
   - `member`: a current `person_la_memberships` row. Any program counts, pickup included.
   - `parent`: a guardian of a current member.
   - `lead`: a live lead the club has already texted (a `lead_contacts` row with channel `text`).

   For anyone else nothing is stored, not even the number.
3. **Wait for the burst.** `TextBotService` (C++) runs on its own thread and sleeps for
   `text_bot_policy.settle_seconds`. If a later text arrives from the same number, this one
   becomes `folded` and the last text answers for the whole burst.
4. **Guards.** A text that is only a STOP keyword adds a row to `sms_opt_outs`, and no reply is
   sent. If a number has already had `max_replies_per_day` answers, the new text becomes a to-do.
5. **Ask Claude.** The service reads `fh_text_bot_facts(id)`, which holds:
   - who is texting;
   - their posted, not-cancelled events for the next `week_days`, kids' events included for a
     parent (never a gcal title);
   - a lead's program facts (from the `lead_*` message templates);
   - the thread: FH Texter sends to that number, plus what they texted.

   The system prompt is `message_templates` kind `text_bot`, tier `system`. Claude's answer
   uses structured output, `{action, reply, why}`, and the action is one of:
   - `reply`: the answer is in the facts. The text goes out as written.
   - `close`: a lead said yes. Football Home sends `fh_lead_close_text()`, which is
     `lead_close_sms` filled with the member registration links from `leagueapps_programs`.
   - `none`: an "ok", "thanks" or 👍 that needs no answer.
   - `todo`: anything else. The prompt treats todo as the safe default.

   The model, effort and server-side refusal fallback (`fallbacks: "default"`) are set in
   `text_bot_policy`.
6. **Send.** `fh_text_bot_queue()` puts the reply on FH Texter's queue under the relay's
   guardrails: STOP, the daily cap, the 20-second gap and 30-minute expiry. `fh_text_bot_step()`
   runs on every phone check-in:
   - sent: the row is done, and a close is logged in `lead_contacts` (template `close`);
   - failed or expired: the text becomes a to-do.
7. **To-dos.** `fh_text_bot_todo()` adds a `person_todos` row for the owner in the
   **📱 Texts to answer** category (one box on the 🚦 band). The wording comes from
   `message_templates` kind `text_bot` (`todo`, `why_*`, `kind_*`).

## Unread

FH Assistant is not the default SMS app, so Android doesn't let it mark texts read or hide them.
Every incoming text stays unread in Messages, answered or not. The bot's reply shows in the same
thread, because Android writes texts sent by a non-default app into the provider. Anything the
bot didn't handle is on the to-do list.

## Off switch and tuning

```sql
UPDATE text_bot_policy SET is_on = false;               -- stops keeping and answering
UPDATE text_bot_policy SET max_replies_per_day = 2;     -- per number
UPDATE message_templates SET body = '…' WHERE kind = 'text_bot' AND tier = 'system';
```

Log: `SELECT * FROM phone_inbound_texts ORDER BY id DESC;` shows state, action, the AI's `why`,
the reply and the to-do.
