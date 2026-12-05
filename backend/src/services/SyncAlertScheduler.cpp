#include "SyncAlertScheduler.h"

#include <chrono>
#include <iostream>
#include <thread>

#include "../core/Mail.h"
#include "../database/Database.h"
#include "../models/MessageCopy.h"

namespace {
constexpr int kIntervalSeconds = 300;

std::string col(const pqxx::row& r, const char* name) {
    return r[name].is_null() ? std::string() : std::string(r[name].c_str());
}
}  // namespace

SyncAlertScheduler& SyncAlertScheduler::getInstance() {
    static SyncAlertScheduler instance;
    return instance;
}

void SyncAlertScheduler::start() {
    if (running_) return;
    running_ = true;
    std::thread(&SyncAlertScheduler::loop, this).detach();
    std::cout << "🛟 Sync alert scheduler started (every " << kIntervalSeconds << "s)" << std::endl;
}

void SyncAlertScheduler::loop() {
    std::this_thread::sleep_for(std::chrono::seconds(40));
    while (running_) {
        try {
            tick();
        } catch (const std::exception& e) {
            std::cerr << "[SyncAlertScheduler] tick failed: " << e.what() << std::endl;
        }
        for (int i = 0; i < kIntervalSeconds && running_; ++i) std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void SyncAlertScheduler::tick() {
    auto* db = Database::getInstance();
    for (const auto& a : db->query("SELECT * FROM fh_sync_alerts_tick()")) {
        const std::string id = a["alert_id"].c_str();
        const std::string key = col(a, "key");
        const std::string to = col(a, "to_email");
        std::string error;
        const auto copy = MessageCopy().render("sync_alert", key,
                                               {{"first", col(a, "first_name")}, {"label", col(a, "label")},
                                                {"reason", col(a, "reason")}, {"last_ok", col(a, "last_ok")},
                                                {"hours", col(a, "hours")}});
        if (!copy.ok()) error = "message_templates sync_alert/" + key + " missing (mig 5410)";
        else if (to.empty()) error = "no e-mail address on file";
        else if (!fh::mail::isConfigured()) error = "email not configured";
        else if (!fh::mail::send(to, copy.subject, copy.body)) error = "smtp send failed";
        db->query("UPDATE sync_alerts SET emailed_at = now(), email_ok = $2::boolean, email_error = NULLIF($3, '') "
                  " WHERE id = $1::bigint",
                  {id, error.empty() ? "true" : "false", error});
        std::cout << "[SyncAlertScheduler] " << key << ": " << col(a, "reason") << " — "
                  << (error.empty() ? "e-mailed" : "NOT e-mailed: " + error) << std::endl;
    }
}
