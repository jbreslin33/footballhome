#include "BackgroundSync.h"
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace {

struct Entry {
    bool running = false;
    bool lastFailed = false;
    std::string error;
    std::string syncedAt;    // ISO UTC of the last good run (or the DB seed)
    std::chrono::steady_clock::time_point attemptedAt{};
    bool attempted = false;
    unsigned long long gen = 0, changes = 0;
};

std::mutex mu;
std::condition_variable cv;
std::unordered_map<std::string, Entry> entries;
thread_local std::string header;

std::string nowIso() {
    const std::time_t t = std::time(nullptr);
    char buf[32]; std::tm tm{}; gmtime_r(&t, &tm);
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

// Keys/errors go into a header and JSON: keep them to safe characters.
std::string clean(const std::string& s) {
    std::string o;
    for (char c : s) o += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ':') ? c : '_';
    return o;
}
std::string jsonEsc(const std::string& s) {
    std::string o;
    for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (static_cast<unsigned char>(c) < 0x20) o += ' '; else o += c; }
    return o;
}

} // namespace

void BackgroundSync::beginRequest() { header.clear(); }
std::string BackgroundSync::takeHeader() { std::string h; h.swap(header); return h; }

void BackgroundSync::kick(const std::string& rawKey, int freshSeconds, const std::string& seed, Work work) {
    const std::string key = clean(rawKey);
    std::string state, at;
    unsigned long long gen = 0, changes = 0;
    bool start = false;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto& e = entries[key];
        if (e.syncedAt.empty() || (!seed.empty() && seed > e.syncedAt)) e.syncedAt = seed;
        const auto now = std::chrono::steady_clock::now();
        if (!e.running && (!e.attempted || now - e.attemptedAt >= std::chrono::seconds(freshSeconds))) {
            e.running = true; start = true;
        }
        state = e.running ? "syncing" : e.lastFailed ? "failed" : "ok";
        at = e.syncedAt; gen = e.gen; changes = e.changes;
    }
    if (start) {
        std::thread([key, work]() {
            std::string error; bool changed = false, ok = false;
            try { ok = work(error, changed); }
            catch (const std::exception& ex) { error = ex.what(); }
            catch (...) { error = "unknown error"; }
            if (!ok && error.empty()) error = "sync failed";
            if (!ok) std::cerr << "[bg-sync " << key << "] " << error << std::endl;
            std::lock_guard<std::mutex> lk(mu);
            auto& e = entries[key];
            e.running = false; e.attempted = true; e.attemptedAt = std::chrono::steady_clock::now(); ++e.gen;
            if (ok) { e.lastFailed = false; e.error.clear(); e.syncedAt = nowIso(); if (changed) ++e.changes; }
            else    { e.lastFailed = true;  e.error = error; }
            cv.notify_all();
        }).detach();
    }
    // key|state|syncedAt|gen:changes   (entries joined by ';')
    if (!header.empty()) header += ';';
    header += key + '|' + state + '|' + at + '|' + std::to_string(gen) + ':' + std::to_string(changes);
}

// t = key|gen:changes   → {"done","ok","changed","synced_at","error"}
std::string BackgroundSync::waitJson(const std::string& token, int timeoutSec) {
    const auto bar = token.find('|');
    if (bar == std::string::npos) return "{\"done\":true,\"ok\":true,\"changed\":false,\"synced_at\":\"\",\"error\":\"\"}";
    const std::string key = clean(token.substr(0, bar));
    unsigned long long gen = 0, changes = 0;
    std::sscanf(token.c_str() + bar + 1, "%llu:%llu", &gen, &changes);
    std::unique_lock<std::mutex> lk(mu);
    const bool done = cv.wait_for(lk, std::chrono::seconds(timeoutSec), [&]() {
        auto it = entries.find(key);
        return it == entries.end() || (!it->second.running && it->second.gen > gen);
    });
    auto it = entries.find(key);
    if (it == entries.end()) return "{\"done\":true,\"ok\":true,\"changed\":false,\"synced_at\":\"\",\"error\":\"\"}";
    const auto& e = it->second;
    const bool ok = done && !e.lastFailed;
    return std::string("{\"done\":") + (done ? "true" : "false") + ",\"ok\":" + (ok ? "true" : "false")
         + ",\"changed\":" + (e.changes != changes ? "true" : "false")
         + ",\"synced_at\":\"" + e.syncedAt + "\",\"error\":\"" + jsonEsc(e.error) + "\"}";
}
