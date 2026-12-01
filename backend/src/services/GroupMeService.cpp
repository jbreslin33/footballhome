#include "GroupMeService.h"
#include "../core/HttpClient.h"
#include "../third_party/json.hpp"
#include <cstdlib>
#include <random>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

using nlohmann::json;

namespace {
constexpr const char* kApiBase = "https://api.groupme.com/v3";
} // namespace

GroupMeService& GroupMeService::getInstance() {
    static GroupMeService instance;
    return instance;
}

GroupMeService::GroupMeService()
    : http_(std::make_unique<HttpClient>()) { http_->setTotalTimeoutSec(kTimeoutSec); }

GroupMeService::~GroupMeService() = default;

void GroupMeService::ensureConfigured() {
    if (configured_) return;
    const char* env = std::getenv("GROUPME_ACCESS_TOKEN");
    accessToken_ = env ? env : "";
    configured_ = true;
    if (accessToken_.empty()) {
        std::cerr << "[GroupMeService] WARNING: GROUPME_ACCESS_TOKEN not set"
                  << std::endl;
    }
}

std::vector<GroupMeService::Message>
GroupMeService::recentMessages(const std::string& externalGroupId, int limit) {
    std::unique_lock<std::mutex> lock(mutex_);
    ensureConfigured();
    if (accessToken_.empty()) {
        throw std::runtime_error("GROUPME_ACCESS_TOKEN not configured");
    }
    if (externalGroupId.empty()) {
        throw std::runtime_error("GroupMeService::recentMessages: empty group id");
    }

    const auto now = std::chrono::steady_clock::now();
    auto& e = cache_[externalGroupId];
    const bool fresh = now - e.fetchedAt < std::chrono::seconds(kCacheSeconds);
    if (fresh || e.fetching) {
        // Fresh, or another request is already asking GroupMe: answer with
        // what we have rather than queue behind it.
        if (!e.ok && e.messages.empty()) throw std::runtime_error(e.error.empty() ? "GroupMe feed unavailable" : e.error);
        if (e.fetching && e.messages.empty() && e.ok) throw std::runtime_error("GroupMe feed still loading");
        return e.messages;
    }
    e.fetching = true;
    lock.unlock();

    std::vector<Message> fresh_;
    std::string error;
    try {
        fresh_ = fetchMessages(externalGroupId, limit);
    } catch (const std::exception& ex) {
        error = ex.what();
    }

    lock.lock();
    auto& e2 = cache_[externalGroupId];
    e2.fetching = false;
    e2.fetchedAt = std::chrono::steady_clock::now();   // success or failure: one try per window
    if (error.empty()) {
        e2.ok = true; e2.error.clear(); e2.messages = fresh_;
        return fresh_;
    }
    // Never log the URL — it carries the token.
    std::cerr << "[GroupMeService] " << error << std::endl;
    e2.ok = false; e2.error = error;
    if (!e2.messages.empty()) return e2.messages;      // last good feed
    throw std::runtime_error(error);
}

std::string GroupMeService::postMessage(const std::string& externalGroupId, const std::string& text) {
    std::unique_lock<std::mutex> lock(mutex_);
    ensureConfigured();
    if (accessToken_.empty()) throw std::runtime_error("GROUPME_ACCESS_TOKEN not configured");
    if (externalGroupId.empty()) throw std::runtime_error("GroupMeService::postMessage: empty group id");
    if (text.empty()) throw std::runtime_error("GroupMeService::postMessage: empty text");

    // source_guid: GroupMe de-duplicates on it, so it must be fresh per post.
    std::random_device rd;
    std::ostringstream guid;
    guid << std::hex << std::setfill('0');
    for (int i = 0; i < 4; ++i) guid << std::setw(8) << rd();

    const json body = {{"message", {{"source_guid", "fh-" + guid.str()}, {"text", text}}}};
    const std::string url = std::string(kApiBase) + "/groups/"
                          + HttpClient::urlEncode(externalGroupId)
                          + "/messages?token=" + HttpClient::urlEncode(accessToken_);
    lock.unlock();   // the post itself runs outside the lock
    const HttpClient::Response r = http_->postJson(url, body.dump());
    if (!r.ok()) {
        // Never log the URL — it carries the token.
        throw std::runtime_error("GroupMe post failed (status=" + std::to_string(r.status)
                                 + (r.error.empty() ? "" : ", " + r.error) + ")");
    }
    std::string id;
    try {
        const json j = json::parse(r.body);
        if (j.contains("response") && j["response"].contains("message")
            && j["response"]["message"].contains("id") && j["response"]["message"]["id"].is_string()) {
            id = j["response"]["message"]["id"].get<std::string>();
        }
    } catch (...) { /* id stays empty — the post went through */ }
    lock.lock();
    if (auto it = cache_.find(externalGroupId); it != cache_.end() && !it->second.fetching) cache_.erase(it);
    return id;
}

std::vector<GroupMeService::Message>
GroupMeService::fetchMessages(const std::string& externalGroupId, int limit) {
    if (limit < 1)   limit = 1;
    if (limit > 100) limit = 100;
    const std::string url = std::string(kApiBase) + "/groups/"
                          + HttpClient::urlEncode(externalGroupId)
                          + "/messages?limit=" + std::to_string(limit)
                          + "&token=" + HttpClient::urlEncode(accessToken_);

    const HttpClient::Response r = http_->get(url);
    // 304 = group has no messages yet.
    if (r.error.empty() && r.status == 304) return {};
    if (!r.ok()) {
        throw std::runtime_error("GroupMe messages fetch failed (status="
                                 + std::to_string(r.status)
                                 + (r.error.empty() ? "" : ", " + r.error) + ")");
    }

    json j;
    try {
        j = json::parse(r.body);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("GroupMe JSON parse failed: ") + e.what());
    }
    if (!j.contains("response") || !j["response"].is_object()
        || !j["response"].contains("messages") || !j["response"]["messages"].is_array()) {
        throw std::runtime_error("GroupMe response missing `response.messages`");
    }

    std::vector<Message> out;
    for (const auto& m : j["response"]["messages"]) {
        Message msg;
        if (m.contains("id")   && m["id"].is_string())   msg.id   = m["id"].get<std::string>();
        if (m.contains("name") && m["name"].is_string()) msg.name = m["name"].get<std::string>();
        if (m.contains("text") && m["text"].is_string()) msg.text = m["text"].get<std::string>();
        if (m.contains("created_at") && m["created_at"].is_number())
            msg.createdAt = m["created_at"].get<long long>();
        if (m.contains("system") && m["system"].is_boolean())
            msg.isSystem = m["system"].get<bool>();
        if (m.contains("attachments") && m["attachments"].is_array()) {
            for (const auto& a : m["attachments"]) {
                if (a.contains("type") && a["type"] == "image"
                    && a.contains("url") && a["url"].is_string()) {
                    msg.imageUrl = a["url"].get<std::string>();
                    break;
                }
            }
        }
        if (!msg.id.empty()) out.push_back(std::move(msg));
    }
    return out;
}
