package org.footballhome.texter;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.provider.Telephony;
import android.telephony.SmsMessage;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.LinkedHashMap;
import java.util.Map;

// v1.8 📥 (mig 3100): each text that arrives on this phone is passed to
// Football Home, which keeps it only when it's from a club member, a
// member's parent or a lead the club texted — and lets the AI answer the
// simple ones (owner 2026-11-28).  Short codes (bank / 2FA codes) never
// leave the phone: only 10-digit US numbers are sent.
//
// This app is not the default SMS app, so it can't mark anything read or
// hide it: every text still lands, unread, in Messages as before.
public class SmsInbox extends BroadcastReceiver {
    private static final String PENDING = "inbox_pending";
    private static final int MAX_PENDING = 200;

    @Override public void onReceive(Context c, Intent intent) {
        if (!Telephony.Sms.Intents.SMS_RECEIVED_ACTION.equals(intent.getAction())) return;
        if (!Api.paired(c)) return;
        SmsMessage[] parts = Telephony.Sms.Intents.getMessagesFromIntent(intent);
        if (parts == null) return;
        // A long text arrives in parts: join them per sender.
        Map<String, StringBuilder> bodies = new LinkedHashMap<>();
        Map<String, Long> when = new LinkedHashMap<>();
        for (SmsMessage m : parts) {
            if (m == null || m.getOriginatingAddress() == null) continue;
            String from = m.getOriginatingAddress();
            if (tenDigits(from) == null) continue;
            StringBuilder b = bodies.get(from);
            if (b == null) { b = new StringBuilder(); bodies.put(from, b); when.put(from, m.getTimestampMillis()); }
            b.append(m.getMessageBody() == null ? "" : m.getMessageBody());
        }
        if (bodies.isEmpty()) return;
        for (Map.Entry<String, StringBuilder> e : bodies.entrySet()) queue(c, e.getKey(), e.getValue().toString(), when.get(e.getKey()));
        final PendingResult done = goAsync();
        new Thread(() -> {
            try { flush(c); } finally { done.finish(); }
        }).start();
    }

    // The last ten digits of a US number, or null (short codes, email-to-text, abroad).
    static String tenDigits(String raw) {
        StringBuilder d = new StringBuilder();
        for (char ch : raw.toCharArray()) if (Character.isDigit(ch)) d.append(ch);
        if (d.length() == 11 && d.charAt(0) == '1') d.deleteCharAt(0);
        return d.length() == 10 ? d.toString() : null;
    }

    private static synchronized void queue(Context c, String from, String body, long at) {
        try {
            JSONArray q = new JSONArray(Api.prefs(c).getString(PENDING, "[]"));
            if (q.length() >= MAX_PENDING) q.remove(0);
            q.put(new JSONObject().put("from", from).put("body", body).put("received_at_ms", at));
            Api.prefs(c).edit().putString(PENDING, q.toString()).apply();
        } catch (Exception ignored) {}
    }

    // Send what's waiting, oldest first; whatever can't reach Football Home
    // stays for the next check-in (RelayService calls this every poll).
    static synchronized void flush(Context c) {
        try {
            JSONArray q = new JSONArray(Api.prefs(c).getString(PENDING, "[]"));
            if (q.length() == 0) return;
            JSONArray left = new JSONArray();
            for (int i = 0; i < q.length(); i++) {
                JSONObject t = q.getJSONObject(i);
                if (left.length() > 0) { left.put(t); continue; }   // keep the order once one fails
                Api.Result r = Api.post(c, "/device/inbox", t);
                if (r.status == 0 || r.status >= 500) left.put(t);   // offline / server trouble: try again
            }
            Api.prefs(c).edit().putString(PENDING, left.toString()).apply();
        } catch (Exception ignored) {}
    }

    static int pending(Context c) {
        try { return new JSONArray(Api.prefs(c).getString(PENDING, "[]")).length(); } catch (Exception e) { return 0; }
    }
}
