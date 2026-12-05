package org.footballhome.texter;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.view.WindowManager;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

// v1.9 📰 Newspaper pages (mig 5385).  Owner 12/05: "can we do newspapers.com
// lighthouse history from my phone like we did the books?" → "yes build it in
// fh assistant".  Newspapers.com runs in this screen's own browser (sign in
// once; the cookie stays).  Football Home hands over one page at a time
// (/api/paper-pages/device/next) with the step script that clicks Print/
// Download → Entire Page → Save as JPG; the JPG is caught here and sent to
// /device/save.  The server's answer is the receipt.  Same pace as the laptop
// runner: one page, a minute's gap, a long pause after 3 failures in a row.
// Keep the screen open (it keeps itself awake) and the phone on the charger.
// v1.11 (mig 5420): searches too — Football Home hands over a Newspapers.com
// search ("Lighthouse", "Light House" … in PA/NJ/DE papers) in turn with a page;
// the search script lists every hit and they go to /device/search-save, which
// adds the new pages to the download list.  Owner 12/05: "i think your missing stuff".
public class PapersActivity extends Activity {
    static final String ROOT = Api.ROOT + "/paper-pages";
    private static final String SIGN_IN = "https://www.newspapers.com/signin/";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private WebView web;
    private TextView status, counts;
    private Button go, signIn;
    private boolean running;
    private String current;            // image id on screen
    private String script;             // step script for it
    private JSONObject meta;           // its title / size / hit boxes
    private StringBuilder jpg;         // base64 arriving in parts
    private int fails, failsBeforePause = 3, gap = 60, loadTimeout = 180, failPause = 600;
    private int savedHere, searchedHere;
    private boolean isSearch;          // the job on screen is a search, not a page
    private int jobTimeout = 180, jobGap = 60;
    // v1.10: on a timeout, say what the page showed (title / address) — 1.9's first page just said "no answer".
    private final Runnable timeout = () -> {
        final String id = current;
        web.evaluateJavascript("(function(){try{return document.title+' | '+location.href+' | step '+(window.__fhStep||'never ran')}catch(e){return ''+e}})()",
                v -> { if (id != null && id.equals(current)) failed("no answer in " + jobTimeout + " s — page: " + v); });
    };
    // v1.10: 1.9 ran the step script once, on the first onPageFinished — a Cloudflare check page that then
    // reloaded (or a page whose ads never finish) killed it and it never ran again.  Now it is (re)run every
    // 10 s while the page is ours; the script ignores a second run in the same document (window.__fhStep).
    private final Runnable inject = new Runnable() {
        @Override public void run() {
            if (!running || current == null || meta != null) return;
            String url = web.getUrl();
            if (url != null && url.contains("newspapers.com")) web.evaluateJavascript(script.replace("__ID__", current), null);
            ui.postDelayed(this, 10000);
        }
    };
    private final Runnable next = this::next;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        int pad = dp(10);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(pad, pad, pad, 0);

        TextView title = new TextView(this);
        title.setText("📰 Newspaper pages");
        title.setTextSize(20);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        col.addView(title);

        status = new TextView(this);
        status.setTextSize(15);
        status.setTypeface(Typeface.DEFAULT_BOLD);
        col.addView(status);
        counts = new TextView(this);
        counts.setTextSize(13);
        col.addView(counts);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        go = button("▶ Start", "#15803D");
        go.setOnClickListener(v -> { if (running) stop("Stopped."); else start(); });
        signIn = button("Sign in to Newspapers.com", "#334155");
        signIn.setOnClickListener(v -> { stop("Sign in below, then tap ▶ Start."); web.loadUrl(SIGN_IN); });
        row.addView(go);
        row.addView(signIn);
        col.addView(row);

        web = new WebView(this);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        lp.topMargin = dp(8);
        web.setLayoutParams(lp);
        col.addView(web);
        setContentView(col);

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        // The step script was written for the desktop site: ask for it.
        s.setUserAgentString(s.getUserAgentString().replace("; wv", "").replace(" Mobile", ""));
        s.setUseWideViewPort(true);
        s.setLoadWithOverviewMode(true);
        s.setBuiltInZoomControls(true);
        s.setDisplayZoomControls(false);
        CookieManager.getInstance().setAcceptCookie(true);
        CookieManager.getInstance().setAcceptThirdPartyCookies(web, true);
        web.addJavascriptInterface(new Bridge(), "FH");
        web.setWebViewClient(new WebViewClient() {
            @Override public void onPageFinished(WebView v, String url) {
                CookieManager.getInstance().flush();
                if (running && current != null && meta == null && url != null && url.contains("newspapers.com"))
                    v.evaluateJavascript(script.replace("__ID__", current), null);
            }
        });
        // A real file download (not a blob) → fetch it here with the page's cookies.
        web.setDownloadListener((url, ua, disposition, mime, length) -> {
            if (current == null || url == null) return;
            if (url.startsWith("http")) fetchNative(current, url);
            else web.evaluateJavascript("window.__fhSend && window.__fhSend(" + JSONObject.quote(url) + ")", null);
        });

        web.loadUrl("https://www.newspapers.com/");
        show("Not running. Signed in to Newspapers.com? Then tap ▶ Start.", "#334155");
        counts.setText("");
    }

    @Override protected void onDestroy() {
        running = false;
        ui.removeCallbacksAndMessages(null);
        web.destroy();
        super.onDestroy();
    }

    private void start() {
        running = true;
        fails = 0;
        go.setText("■ Stop");
        go.setBackgroundColor(Color.parseColor("#7F1D1D"));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        next();
    }

    private void stop(String why) {
        running = false;
        current = null;
        ui.removeCallbacks(timeout);
        ui.removeCallbacks(next);
        ui.removeCallbacks(inject);
        go.setText("▶ Start");
        go.setBackgroundColor(Color.parseColor("#15803D"));
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        show(why, "#334155");
    }

    // Ask Football Home for the next page.
    private void next() {
        if (!running) return;
        show("Asking Football Home for the next page…", "#334155");
        new Thread(() -> {
            JSONObject ask = new JSONObject();
            try { ask.put("searches", true); } catch (Exception ignored) {}
            Api.Result r = Api.postUrl(this, ROOT + "/device/next", ask);
            ui.post(() -> {
                if (!running) return;
                if (!r.ok()) { failed("Football Home: " + r.error(), null); return; }
                JSONObject b = r.body;
                JSONObject pol = b.optJSONObject("policy");
                if (pol != null) {
                    gap = pol.optInt("gap_seconds", gap);
                    loadTimeout = pol.optInt("load_timeout_seconds", loadTimeout);
                    failPause = pol.optInt("fail_pause_seconds", failPause);
                    failsBeforePause = pol.optInt("fails_before_pause", failsBeforePause);
                }
                showCounts(b);
                if (b.has("off")) { stop("⏸ " + b.optString("off")); return; }
                JSONObject page = b.optJSONObject("page");
                JSONObject search = b.optJSONObject("search");
                if (page == null && search == null) { stop("✅ " + b.optString("none", "Nothing left on the list.")); return; }
                isSearch = search != null;
                JSONObject job = isSearch ? search : page;
                current = isSearch ? search.optString("id") : page.optString("image_id");
                script = job.optString("script");
                jobTimeout = isSearch ? search.optInt("timeout_seconds", 900) : loadTimeout;
                jobGap = isSearch ? search.optInt("gap_seconds", 20) : gap;
                meta = null;
                jpg = null;
                show(isSearch ? "🔎 Searching " + search.optString("label") + "…" : "Opening page " + current + "…", "#334155");
                ui.removeCallbacks(timeout);
                ui.postDelayed(timeout, jobTimeout * 1000L);
                ui.removeCallbacks(inject);
                ui.postDelayed(inject, 10000);
                web.loadUrl(job.optString("url"));
            });
        }).start();
    }

    private void showCounts(JSONObject b) {
        counts.setText(b.optLong("remaining") + " pages left · " + b.optLong("saved") + " in"
                + (savedHere > 0 ? " (" + savedHere + " from this phone)" : "")
                + (b.optLong("failed") > 0 ? " · " + b.optLong("failed") + " gave up" : "")
                + (b.has("searches_left") ? "\n🔎 " + b.optLong("searches_done") + " searches done · " + b.optLong("searches_left") + " to go" : ""));
    }

    // A search's hit list → Football Home (new pages join the download list there).
    private void searchSave(String id, String text) {
        if (!id.equals(current)) return;
        ui.removeCallbacks(timeout);
        ui.removeCallbacks(inject);
        show("Sending the search results to Football Home…", "#334155");
        new Thread(() -> {
            Api.Result r;
            try {
                JSONObject body = new JSONObject(text);
                body.put("search_id", id);
                r = Api.postUrl(this, ROOT + "/device/search-save", body);
            } catch (Exception e) {
                r = new Api.Result(0, null);
            }
            final Api.Result res = r;
            ui.post(() -> {
                if (!id.equals(current)) return;
                if (!res.ok()) { failed("couldn't save the search: " + res.error()); return; }
                fails = 0;
                searchedHere++;
                current = null;
                JSONObject a = res.body;
                show(a.optBoolean("split") ? "🔎 " + a.optLong("total") + " hits — too many at once, cut in two · next in " + jobGap + " s"
                        : "🔎 Listed " + a.optLong("listed") + " (" + a.optLong("new") + " new pages) · next in " + jobGap + " s", "#15803D");
                if (running) ui.postDelayed(next, jobGap * 1000L);
            });
        }).start();
    }

    // The JPG (base64) is complete → Football Home.
    private void upload(String id, String b64) {
        if (!id.equals(current)) return;
        ui.removeCallbacks(timeout);
        show("Sending page " + id + " to Football Home…", "#334155");
        final JSONObject m = meta;
        new Thread(() -> {
            Api.Result r;
            try {
                JSONObject body = new JSONObject().put("image_id", id).put("jpg_b64", b64);
                if (m != null) {
                    body.put("title", m.optString("title"));
                    if (!m.isNull("w")) body.put("w", m.opt("w"));
                    if (!m.isNull("h")) body.put("h", m.opt("h"));
                    body.put("hits", m.optJSONArray("hits") != null ? m.optJSONArray("hits") : new JSONArray());
                }
                r = Api.postUrl(this, ROOT + "/device/save", body);
            } catch (Exception e) {
                r = new Api.Result(0, null);
            }
            final Api.Result res = r;
            ui.post(() -> {
                if (!id.equals(current)) return;
                if (!res.ok()) { failed("couldn't save: " + res.error()); return; }
                fails = 0;
                savedHere++;
                current = null;
                show("✅ Saved " + res.body.optString("file") + " — next in " + gap + " s", "#15803D");
                counts.setText(res.body.optLong("remaining") + " pages left" + " (" + savedHere + " from this phone)");
                if (running) ui.postDelayed(next, gap * 1000L);
            });
        }).start();
    }

    // Save as JPG gave a real link: download it with the browser's cookies.
    private void fetchNative(String id, String url) {
        show("Downloading page " + id + "…", "#334155");
        final String cookies = CookieManager.getInstance().getCookie(url);
        final String ua = web.getSettings().getUserAgentString();
        new Thread(() -> {
            HttpURLConnection c = null;
            try {
                c = (HttpURLConnection) new URL(url).openConnection();
                c.setConnectTimeout(15000);
                c.setReadTimeout(120000);
                if (cookies != null) c.setRequestProperty("Cookie", cookies);
                c.setRequestProperty("User-Agent", ua);
                c.setRequestProperty("Referer", "https://www.newspapers.com/image/" + id + "/");
                int code = c.getResponseCode();
                if (code != 200) throw new Exception("HTTP " + code);
                ByteArrayOutputStream buf = new ByteArrayOutputStream();
                try (InputStream in = c.getInputStream()) {
                    byte[] chunk = new byte[65536];
                    int n;
                    while ((n = in.read(chunk)) > 0) buf.write(chunk, 0, n);
                }
                String b64 = Base64.encodeToString(buf.toByteArray(), Base64.NO_WRAP);
                ui.post(() -> upload(id, b64));
            } catch (Exception e) {
                ui.post(() -> { if (id.equals(current)) failed("download: " + e.getMessage()); });
            } finally {
                if (c != null) c.disconnect();
            }
        }).start();
    }

    private void failed(String why) { failed(why, current); }

    // One page didn't work: tell Football Home (back in the queue, given up
    // after max_attempts), then a minute's wait — or the long pause after
    // several in a row, the throttle that kept the laptop out of trouble.
    private void failed(String why, String id) {
        ui.removeCallbacks(timeout);
        if (id != null) {
            final String gone = id;
            new Thread(() -> {
                try { Api.postUrl(this, ROOT + "/device/fail", new JSONObject().put("image_id", gone).put("error", why)); }
                catch (Exception ignored) {}
            }).start();
        }
        current = null;
        if (!running) return;
        fails++;
        int wait = fails >= failsBeforePause ? failPause : 60;
        if (fails >= failsBeforePause) fails = 0;
        show("⚠ " + why + " — trying again " + (wait >= 120 ? "in " + wait / 60 + " min" : "in " + wait + " s"), "#B45309");
        ui.postDelayed(next, wait * 1000L);
    }

    private void show(String text, String color) {
        status.setText(text);
        status.setTextColor(Color.parseColor(color));
    }

    // window.FH — only ever answers for the page Football Home handed over.
    private final class Bridge {
        @JavascriptInterface public void event(String id, String kind, String text) {
            ui.post(() -> {
                if (current == null || !current.equals(id)) return;
                switch (kind) {
                    case "meta":
                        try { meta = new JSONObject(text); } catch (Exception e) { meta = null; }
                        show("Saving page " + id + (meta != null ? " — " + meta.optString("title") : "") + "…", "#334155");
                        break;
                    case "url": fetchNative(id, text); break;
                    case "results": searchSave(id, text); break;
                    case "signin": {
                        String gone = current;
                        current = null;
                        new Thread(() -> {   // not the page's fault: no attempt used up, just release it
                            try { Api.postUrl(PapersActivity.this, ROOT + "/device/fail",
                                    new JSONObject().put("image_id", gone).put("error", "signed out").put("no_attempt", true)); }
                            catch (Exception ignored) {}
                        }).start();
                        stop("🔑 " + text + " — tap \"Sign in to Newspapers.com\", then ▶ Start.");
                        break;
                    }
                    default: failed(text);
                }
            });
        }
        @JavascriptInterface public void begin(String id, int length) {
            ui.post(() -> { if (id.equals(current)) jpg = new StringBuilder(length); });
        }
        @JavascriptInterface public void chunk(String id, String part) {
            ui.post(() -> { if (id.equals(current) && jpg != null) jpg.append(part); });
        }
        @JavascriptInterface public void end(String id) {
            ui.post(() -> {
                if (!id.equals(current) || jpg == null) return;
                String b64 = jpg.toString();
                jpg = null;
                upload(id, b64);
            });
        }
    }

    private Button button(String text, String color) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setBackgroundColor(Color.parseColor(color));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(46), 1f);
        lp.rightMargin = dp(6);
        b.setLayoutParams(lp);
        return b;
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }
}
