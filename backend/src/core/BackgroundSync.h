#pragma once
#include <functional>
#include <string>

// BackgroundSync — "draw from the DB now, refresh the outside source in the
// background" for any source (owner 12/01: "pages should load w/o groupme …
// then assemble in later" · "failed sync in red with last date synced.
// syncing in yellow with last successful sync, synced in green with
// timestamp too" · "show all the things synced").
//
// A GET handler calls kick(key, …) instead of pulling the source inline.
// When the key's last try is older than freshSeconds and none runs, the
// work starts on its own thread; the handler answers from the DB at once.
// Every kick() in a request adds one entry to the X-Sync response header
// (main.cpp stamps it after the handler), which the page's top line
// (frontend components/sync-status.js) shows as 🟡 / 🟢 / 🔴 and, while one
// runs, waits on GET /api/sync/wait?t=<token> (≤ 30 s → red).  When the
// work reports `changed`, the page draws itself again.
//
// LeagueApps has its own cache (core/Controller.cpp LaCache, X-LA-* headers)
// because its handlers need the sync result itself, not just the DB.
class BackgroundSync {
public:
    // Work: return true on success; set `error` on failure; set `changed`
    // when what pages show is different now.
    using Work = std::function<bool(std::string& error, bool& changed)>;

    // label: the source's name for the line (DB copy key, e.g. "fixtures_casa").
    // seedSyncedAtIso: last good pull from the DB (ISO UTC), used until this
    // process has finished one itself.
    static void kick(const std::string& key, int freshSeconds, const std::string& seedSyncedAtIso, Work work);

    // Called by main.cpp around every request.
    static void beginRequest();
    static std::string takeHeader();   // "" when nothing kicked

    static std::string waitJson(const std::string& token, int timeoutSec);

    // Scheduled jobs (owner 12/01 "report whenever anything is not loading
    // from source to db to screen"): a heartbeat after every pass into
    // sync_health (mig 4165, fh_sync_beat).  Never throws.
    static void beat(const std::string& key, bool ok, const std::string& error = "");

    // GET /api/sync/health?screen=<nav key> → the scheduled sources feeding
    // that screen: [{key,label,state:'ok'|'failed'|'stale'|'unseen',
    // at (last good, ISO), checked_at}] (error text stays in sync_health).
    static std::string healthJson(const std::string& screen);
};
