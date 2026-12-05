#pragma once

// 🛟 SyncAlertScheduler (mig 5410) — a watched sync source that fails or goes silent e-mails its
// person and puts an item on their to-do list.
//
// Owner 12/05: "we need warning emailed to me and a todo listed if backup fails" — the off-site
// database backup had failed four nights running and only a red sync line said so.
//
// Every few minutes: SELECT * FROM fh_sync_alerts_tick().  The function does all the deciding and
// bookkeeping (who is watched: sync_alert_policies; failing = sync_health error or stale; one open
// to-do per failure, ticked done by itself when the source is good again; repeat every
// repeat_hours) and returns the e-mails to send now.  The words are message_templates rows
// (kind 'sync_alert', tier = the source key).  This class only sends and records the result.
class SyncAlertScheduler {
public:
    static SyncAlertScheduler& getInstance();
    void start();

private:
    SyncAlertScheduler() = default;
    SyncAlertScheduler(const SyncAlertScheduler&) = delete;
    SyncAlertScheduler& operator=(const SyncAlertScheduler&) = delete;

    void loop();
    void tick();
    bool running_ = false;
};
