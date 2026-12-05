package org.footballhome.texter;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

// The one screen: permissions, the pairing code from Football Home, and
// whether the phone is ready.  After pairing nobody needs to open it.
public class MainActivity extends Activity {
    private TextView status;
    private EditText code;
    private Button pair, battery, reconnect, settings, unpair, contactsAllow, contactsAccount, update, papers;
    private TextView contactsStatus;
    // While this screen is open the status line re-reads the service's
    // last check-in every 2 seconds, so "on and working" is live.
    private final Handler tick = new Handler(Looper.getMainLooper());
    private final Runnable ticker = new Runnable() {
        @Override public void run() { refresh(); tick.postDelayed(this, 2000); }
    };

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        int pad = dp(20);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("FH Assistant");
        title.setTextSize(26);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        col.addView(title);

        TextView about = new TextView(this);
        about.setText("Sends the texts you click Send on in Football Home, from this phone's number — "
                + "it never sends anything on its own — and keeps every club contact in your Google contacts. "
                + "Keep this phone on and online.");
        about.setPadding(0, dp(6), 0, dp(14));
        col.addView(about);

        // ⬆ v1.5: a newer build → one button (and the notification opens here).
        update = button("⬆ Update", "#7C3AED");
        update.setOnClickListener(v -> status.setText(Updater.start(this)));
        col.addView(update);

        status = new TextView(this);
        status.setTextSize(17);
        status.setTypeface(Typeface.DEFAULT_BOLD);
        status.setPadding(0, 0, 0, dp(14));
        col.addView(status);

        code = new EditText(this);
        code.setHint("Code from Football Home (8 characters)");
        code.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS);
        code.setFilters(new InputFilter[]{new InputFilter.AllCaps(), new InputFilter.LengthFilter(9)});
        code.setTextSize(22);
        code.setGravity(Gravity.CENTER);
        col.addView(code);

        pair = button("Pair with Football Home", "#0284C7");
        pair.setOnClickListener(v -> doPair());
        col.addView(pair);

        battery = button("Let FH Assistant run in the background", "#334155");
        battery.setOnClickListener(v -> askBattery());
        col.addView(battery);

        // v1.2 (11/5): opening the app showed only Unpair while it sat
        // offline for 1h40m — now there's a way to kick it and to reach
        // the data / SMS settings that usually cause it.
        reconnect = button("Reconnect now", "#15803D");
        reconnect.setOnClickListener(v -> {
            status.setText("Reconnecting…");
            status.setTextColor(Color.parseColor("#334155"));
            RelayService.reconnect(this);
        });
        col.addView(reconnect);

        settings = button("Data settings", "#334155");
        settings.setOnClickListener(v -> openAppSettings());
        col.addView(settings);

        // v1.4 👤 Contacts → Google (owner 11/20 "adds them to my phone contacts(google)").
        TextView ch = new TextView(this);
        ch.setText("👤 Contacts");
        ch.setTextSize(20);
        ch.setTypeface(Typeface.DEFAULT_BOLD);
        ch.setPadding(0, dp(22), 0, dp(4));
        col.addView(ch);
        contactsStatus = new TextView(this);
        contactsStatus.setTextSize(15);
        col.addView(contactsStatus);
        contactsAllow = button("Allow contacts", "#0284C7");
        contactsAllow.setOnClickListener(v -> requestPermissions(new String[]{
                Manifest.permission.READ_CONTACTS, Manifest.permission.WRITE_CONTACTS, Manifest.permission.GET_ACCOUNTS}, 2));
        col.addView(contactsAllow);
        contactsAccount = button("Choose Google account", "#0284C7");
        contactsAccount.setOnClickListener(v -> chooseAccount());
        col.addView(contactsAccount);

        // v1.9 📰 (mig 5385): Newspapers.com pages for Lighthouse in the Papers.
        TextView ph = new TextView(this);
        ph.setText("📰 Newspaper pages");
        ph.setTextSize(20);
        ph.setTypeface(Typeface.DEFAULT_BOLD);
        ph.setPadding(0, dp(22), 0, dp(4));
        col.addView(ph);
        papers = button("Open newspaper pages", "#0284C7");
        papers.setOnClickListener(v -> startActivity(new Intent(this, PapersActivity.class)));
        col.addView(papers);

        unpair = button("Unpair this phone", "#7F1D1D");
        unpair.setOnClickListener(v -> {
            RelayService.stop(this);
            Api.forget(this);
            refresh();
        });
        col.addView(unpair);

        ScrollView scroll = new ScrollView(this);
        scroll.addView(col);
        setContentView(scroll);
        askPermissions();
    }

    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        setIntent(i);
    }

    @Override protected void onResume() {
        super.onResume();
        // Opened from "Update available": start it straight away.
        if (getIntent() != null && getIntent().getBooleanExtra("update", false)) {
            getIntent().removeExtra("update");
            Api.prefs(this).edit().remove("update_trouble").apply();
            status.setText(Updater.start(this));
        }
        refresh();
        if (Api.paired(this) && hasSms()) RelayService.start(this);
        tick.postDelayed(ticker, 2000);
    }

    @Override protected void onPause() {
        tick.removeCallbacks(ticker);
        super.onPause();
    }

    private void refresh() {
        boolean paired = Api.paired(this);
        if (!hasSms()) {
            status.setText("⚠ Allow \"Send SMS\" so it can send your texts.\nTap \"SMS settings\" → Permissions → SMS → Allow."
                    + "\n(Greyed out? ⋮ at the top right → Allow restricted settings first.)");
            status.setTextColor(Color.parseColor("#B45309"));
        } else if (!hasReceive()) {
            status.setText("⚠ Allow \"Receive SMS\" so Football Home can answer members' and leads' simple texts.\nTap \"SMS settings\" → Permissions → SMS → Allow.");
            status.setTextColor(Color.parseColor("#B45309"));
        } else if (!hasPhone()) {
            status.setText("⚠ Allow \"Phone\" too — Samsung won't send texts without it.\nTap \"SMS settings\" → Permissions → Phone → Allow.");
            status.setTextColor(Color.parseColor("#B45309"));
        } else if (paired) {
            String who = Api.prefs(this).getString("first_name", "");
            long ok = Api.prefs(this).getLong("last_ok_at", 0);
            long ago = (System.currentTimeMillis() - ok) / 1000;
            String trouble = Api.prefs(this).getString("trouble", "");
            if (ok > 0 && ago < 60) {
                status.setText("✅ On and working" + (who.isEmpty() ? "" : " — paired to " + who)
                        + "\nLast check-in " + ago + "s ago. You can close this app.");
                status.setTextColor(Color.parseColor("#15803D"));
            } else {
                status.setText("⚠ Not reaching Football Home" + (ok > 0 ? " since " + RelayService.clock(ok) : " yet")
                        + "\n" + RelayService.network(this)
                        + (trouble.isEmpty() ? "" : "\n(" + trouble + ")") + "\nIt keeps retrying — or tap Reconnect now.");
                status.setTextColor(Color.parseColor("#B45309"));
            }
        } else {
            status.setText("Not paired yet. On the computer, open Football Home → a text → Set up FH Assistant, then type the code here.");
            status.setTextColor(Color.parseColor("#B45309"));
        }
        code.setVisibility(paired ? android.view.View.GONE : android.view.View.VISIBLE);
        pair.setVisibility(paired ? android.view.View.GONE : android.view.View.VISIBLE);
        unpair.setVisibility(paired ? android.view.View.VISIBLE : android.view.View.GONE);
        reconnect.setVisibility(paired && hasSms() ? android.view.View.VISIBLE : android.view.View.GONE);
        settings.setText(hasSms() ? "Data settings" : "SMS settings");
        refreshContacts(paired);
        papers.setVisibility(paired ? android.view.View.VISIBLE : android.view.View.GONE);
        boolean up = Updater.available(this);
        update.setVisibility(up ? android.view.View.VISIBLE : android.view.View.GONE);
        update.setText("⬆ Update to " + Updater.name(this) + " — tap, then Install");
        String upTrouble = Api.prefs(this).getString("update_trouble", "");
        if (up && !upTrouble.isEmpty()) update.setText("⬆ Update to " + Updater.name(this) + " (last try: " + upTrouble + ")");
        PowerManager pm = getSystemService(PowerManager.class);
        boolean free = pm != null && pm.isIgnoringBatteryOptimizations(getPackageName());
        battery.setVisibility(free ? android.view.View.GONE : android.view.View.VISIBLE);
    }

    private void refreshContacts(boolean paired) {
        boolean perm = ContactSync.hasPermission(this);
        String acct = ContactSync.account(this);
        long last = Api.prefs(this).getLong("contacts_last_at", 0);
        int n = Api.prefs(this).getInt("contacts_written", 0);
        String trouble = Api.prefs(this).getString("contacts_trouble", "");
        String line;
        if (!paired) line = "Pair first — then every club contact (leads, members, parents, coaches, opponents, league people) goes into your Google contacts.";
        else if (!perm) line = "Allow contacts so it can add the club's people to your phone. (Greyed out? Settings → Apps → FH Assistant → ⋮ → Allow restricted settings.)";
        else if (acct.isEmpty()) line = "Pick the Google account they go into — they sync to Google Contacts and follow you to any phone.";
        else line = "✅ Into " + acct + (last > 0 ? " — checked " + RelayService.clock(last) + ", " + n + " added or updated so far." : " — first run starting…")
                + "\nNew leads and members come every 15 minutes." + (trouble.isEmpty() ? "" : "\n⚠ " + trouble);
        contactsStatus.setText(line);
        contactsStatus.setTextColor(Color.parseColor(paired && perm && !acct.isEmpty() && trouble.isEmpty() ? "#15803D" : "#B45309"));
        contactsAllow.setVisibility(paired && !perm ? android.view.View.VISIBLE : android.view.View.GONE);
        contactsAccount.setVisibility(paired && perm ? android.view.View.VISIBLE : android.view.View.GONE);
        contactsAccount.setText(acct.isEmpty() ? "Choose Google account" : "Change Google account");
    }

    private void chooseAccount() {
        Intent i = android.accounts.AccountManager.newChooseAccountIntent(null, null,
                new String[]{ContactSync.GOOGLE}, null, null, null, null);
        try { startActivityForResult(i, 3); } catch (Exception e) { contactsStatus.setText("Couldn't open the account picker: " + e.getMessage()); }
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != 3 || res != RESULT_OK || data == null) return;
        String name = data.getStringExtra(android.accounts.AccountManager.KEY_ACCOUNT_NAME);
        if (name == null || name.isEmpty()) return;
        Api.prefs(this).edit().putString("contacts_account", name).remove("contacts_trouble").apply();
        refresh();
        RelayService.reconnect(this);   // run the contacts now, not in 15 minutes
    }

    private void doPair() {
        String c = code.getText().toString().replaceAll("[^A-Za-z0-9]", "").toUpperCase();
        if (c.length() != 8) { status.setText("The code is 8 letters and numbers."); return; }
        pair.setEnabled(false);
        status.setText("Pairing…");
        new Thread(() -> {
            String msg;
            boolean ok = false;
            try {
                JSONObject b = new JSONObject().put("code", c)
                        .put("name", Build.MANUFACTURER + " " + Build.MODEL).put("app_version", Api.VERSION);
                Api.Result r = Api.post(this, "/device/pair", b);
                if (r.ok()) {
                    Api.prefs(this).edit().putString("token", r.body.getString("token"))
                            .putString("first_name", r.body.optString("first_name", "")).apply();
                    ok = true;
                    msg = "";
                } else msg = r.error();
            } catch (Exception e) { msg = e.getMessage(); }
            final boolean done = ok;
            final String m = msg;
            runOnUiThread(() -> {
                pair.setEnabled(true);
                if (done) { RelayService.start(this); refresh(); }
                else status.setText("Couldn't pair: " + m);
            });
        }).start();
    }

    private void askPermissions() {
        List<String> want = new ArrayList<>();
        if (!hasSms()) want.add(Manifest.permission.SEND_SMS);
        // v1.3: Samsung's SMS stack needs Phone (getGroupIdLevel1) to send.
        if (!hasPhone()) want.add(Manifest.permission.READ_PHONE_STATE);
        // v1.8 📥: incoming texts → Football Home's text bot (mig 3100).
        if (!hasReceive()) want.add(Manifest.permission.RECEIVE_SMS);
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            want.add(Manifest.permission.POST_NOTIFICATIONS);
        if (!want.isEmpty()) requestPermissions(want.toArray(new String[0]), 1);
    }

    @Override public void onRequestPermissionsResult(int req, String[] perms, int[] results) {
        refresh();
        if (Api.paired(this) && hasSms()) RelayService.start(this);
    }

    // Without this, Android may pause the app while the phone sleeps and
    // texts would wait until you pick it up.
    private void askBattery() {
        Intent i = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:" + getPackageName()));
        try { startActivity(i); } catch (Exception e) { startActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)); }
    }

    // This app's own Android settings page: Mobile data (background data,
    // Data saver) and Permissions → SMS both live there.
    private void openAppSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
        } catch (Exception e) { startActivity(new Intent(Settings.ACTION_SETTINGS)); }
    }

    static boolean hasPhone(android.content.Context c) {
        return c.checkSelfPermission(Manifest.permission.READ_PHONE_STATE) == PackageManager.PERMISSION_GRANTED;
    }

    private boolean hasPhone() { return hasPhone(this); }

    private boolean hasReceive() {
        return checkSelfPermission(Manifest.permission.RECEIVE_SMS) == PackageManager.PERMISSION_GRANTED;
    }

    private boolean hasSms() {
        return checkSelfPermission(Manifest.permission.SEND_SMS) == PackageManager.PERMISSION_GRANTED;
    }

    private Button button(String text, String color) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setBackgroundColor(Color.parseColor(color));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(52));
        lp.topMargin = dp(10);
        b.setLayoutParams(lp);
        return b;
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }
}
