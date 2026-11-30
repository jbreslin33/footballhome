#include "MetaAdsService.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "../core/HttpClient.h"

using json = nlohmann::json;

namespace {

std::string envOr(const char* name, const std::string& fallback = {}) {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string{v} : fallback;
}

// JSON-encode an array of strings into a single Meta-acceptable param
// (e.g. `["abc","def"]`).  Used for the adimages?hashes=... call.
std::string jsonStringArray(const std::vector<std::string>& items) {
    json arr = json::array();
    for (const auto& s : items) arr.push_back(s);
    return arr.dump();
}

// Nested-field lookup + string accessor, mirroring AdsController's local
// helpers of the same name/shape.
const json* dig(const json& root, std::initializer_list<const char*> path) {
    const json* p = &root;
    for (auto* k : path) {
        if (!p || !p->is_object() || !p->contains(k)) return nullptr;
        p = &(*p)[k];
    }
    return p;
}

std::string strOrEmpty(const json* j) {
    return (j && j->is_string()) ? j->get<std::string>() : std::string{};
}

} // namespace

MetaAdsService& MetaAdsService::getInstance() {
    static MetaAdsService instance;
    return instance;
}

void MetaAdsService::ensureConfigured() {
    std::lock_guard<std::mutex> lk(mutex_);
    if (configured_) return;

    // Node: `process.env.META_ADS_TOKEN || process.env.META_LEADS_TOKEN`.
    token_ = envOr("META_ADS_TOKEN", envOr("META_LEADS_TOKEN"));
    // Node: hard-coded fallback if env unset.
    adAccountId_ = envOr("META_AD_ACCOUNT_ID", "act_1792823854148245");

    if (!http_) http_ = std::make_unique<HttpClient>();
    configured_ = true;
}

bool MetaAdsService::hasToken() {
    ensureConfigured();
    std::lock_guard<std::mutex> lk(mutex_);
    return !token_.empty();
}

std::string MetaAdsService::graphUrl(const std::string& path) const {
    return std::string{kApiBase} + "/" + path;
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/preview backend
// ────────────────────────────────────────────────────────────────────────────
json MetaAdsService::fetchAdsForPreview() {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN configuration");
    }

    const std::string fields =
        "name,status,effective_status,created_time,"
        "creative{name,body,title,image_url,object_story_spec}";

    const std::string url = graphUrl(adAccountId_ + "/ads")
        + "?fields=" + HttpClient::urlEncode(fields)
        + "&limit=50"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return json::array();
    }
    return parsed["data"];
}

std::vector<std::pair<std::string, std::string>>
MetaAdsService::fetchImageUrlsByHash(const std::vector<std::string>& hashes) {
    std::vector<std::pair<std::string, std::string>> out;
    if (hashes.empty()) return out;

    ensureConfigured();
    if (token_.empty()) return out;

    const std::string url = graphUrl(adAccountId_ + "/adimages")
        + "?hashes=" + HttpClient::urlEncode(jsonStringArray(hashes))
        + "&fields=hash,url"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) return out;
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (...) { return out; }
    if (!parsed.contains("data") || !parsed["data"].is_array()) return out;

    for (const auto& img : parsed["data"]) {
        if (img.contains("hash") && img.contains("url") &&
            img["hash"].is_string() && img["url"].is_string()) {
            out.emplace_back(img["hash"].get<std::string>(),
                             img["url"].get<std::string>());
        }
    }
    return out;
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/targeting backend
// ────────────────────────────────────────────────────────────────────────────
json MetaAdsService::fetchAdsForTargeting() {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN");
    }

    const std::string fields =
        "id,name,effective_status,configured_status,"
        "adset{id,name,daily_budget,start_time,effective_status,targeting},"
        "creative{object_story_spec{link_data{link,call_to_action}}},"
        "insights.date_preset(maximum){spend,impressions,clicks,actions}";

    const std::string url = graphUrl(adAccountId_ + "/ads")
        + "?fields=" + HttpClient::urlEncode(fields)
        + "&limit=200"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return json::array();
    }
    return parsed["data"];
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/live backend — the ads delivering right now, with their ad set
// (budget + targeting) and three insight windows aliased onto each ad
// (Graph field aliases must be words: week / month / life).
// ────────────────────────────────────────────────────────────────────────────
json MetaAdsService::fetchLiveAds() {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN");
    }

    const std::string ins = "{spend,reach,impressions,frequency,clicks,inline_link_clicks,actions}";
    const std::string fields =
        "id,name,status,created_time,"
        "adset{id,name,daily_budget,start_time,targeting},"
        "insights.date_preset(last_7d).as(week)" + ins + ","
        "insights.date_preset(last_30d).as(month)" + ins + ","
        "insights.date_preset(maximum).as(life)" + ins;

    const std::string url = graphUrl(adAccountId_ + "/ads")
        // Live = delivering, or switched on and in Meta's review after an
        // edit (a creative swap re-reviews the ad; it is still our live ad).
        + "?effective_status=" + HttpClient::urlEncode(
              "[\"ACTIVE\",\"IN_PROCESS\",\"PENDING_REVIEW\",\"PREAPPROVED\",\"WITH_ISSUES\"]")
        + "&fields=" + HttpClient::urlEncode(fields)
        + "&limit=50"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return json::array();
    }
    return parsed["data"];
}

// ────────────────────────────────────────────────────────────────────────────
// Leads screen Active/Inactive pills backend
// ────────────────────────────────────────────────────────────────────────────
std::vector<MetaAdsService::AdFormStatus> MetaAdsService::fetchAdFormStatuses() {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN");
    }

    const std::string fields =
        "effective_status,"
        "creative{object_story_spec{link_data{call_to_action}}}";

    const std::string url = graphUrl(adAccountId_ + "/ads")
        + "?fields=" + HttpClient::urlEncode(fields)
        + "&limit=200"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }

    std::vector<AdFormStatus> out;
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return out;
    }

    for (const auto& ad : parsed["data"]) {
        const json* cta = dig(ad, {"creative", "object_story_spec", "link_data", "call_to_action"});
        std::string formId = cta ? strOrEmpty(dig(*cta, {"value", "lead_gen_form_id"})) : std::string{};
        if (formId.empty()) continue;  // not a lead-form ad (e.g. LeagueApps direct-link CTA)
        out.push_back({formId, strOrEmpty(dig(ad, {"effective_status"}))});
    }
    return out;
}

json MetaAdsService::fetchRegionInsights(const std::string& adId) {
    ensureConfigured();
    if (token_.empty()) return json::array();

    const std::string url = graphUrl(adId + "/insights")
        + "?breakdowns=region"
        + "&fields=impressions,clicks,actions"
        + "&date_preset=last_30d"
        + "&limit=50"
        + "&access_token=" + token_;

    // Best-effort.  Per-ad transport or graph errors are swallowed so the
    // /api/ads/targeting response still ships with `regions: []` for the
    // failing ad (mirrors Node's try/catch around the Promise.all entry).
    auto resp = http_->get(url);
    if (!resp.error.empty()) return json::array();
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (...) { return json::array(); }
    if (parsed.contains("error")) return json::array();
    if (!parsed.contains("data") || !parsed["data"].is_array()) return json::array();
    return parsed["data"];
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/spend backend
// ────────────────────────────────────────────────────────────────────────────
json MetaAdsService::fetchAdsForSpend() {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN configuration");
    }

    const std::string fields =
        "id,name,effective_status,configured_status,"
        "adset{id,daily_budget,start_time,end_time,effective_status,configured_status},"
        "creative{object_story_spec{link_data{call_to_action}}},"
        "insights.date_preset(maximum){spend,date_start,date_stop}";

    const std::string url = graphUrl(adAccountId_ + "/ads")
        + "?fields=" + HttpClient::urlEncode(fields)
        + "&limit=200"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return json::array();
    }
    return parsed["data"];
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/spend-breakdown backend
//
// Same shape as `fetchAdsForSpend()` but the caller supplies a
// `date_preset` so the Leads Analytics screen can pill through Today /
// Last 7d / Last 30d / Last 90d / Lifetime.  Also asks Meta for the
// full insights bundle (impressions, clicks, actions) so CPL, CTR, and
// per-window lead counts can be rendered without a second round-trip.
//
// Whitelisted presets mirror Meta's enum — anything else falls back to
// "maximum" so a bad query string just returns lifetime numbers rather
// than a Meta 400.
// ────────────────────────────────────────────────────────────────────────────
json MetaAdsService::fetchAdsSpendBreakdown(const std::string& datePreset) {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN configuration");
    }

    static const std::vector<std::string> kAllowed = {
        "today", "yesterday",
        "this_week_mon_sun", "this_week_sun_sat",
        "last_7d", "last_14d", "last_28d", "last_30d", "last_90d",
        "this_month", "last_month", "this_quarter", "last_quarter",
        "this_year", "last_year",
        "maximum",
    };
    std::string preset = datePreset;
    if (preset.empty() ||
        std::find(kAllowed.begin(), kAllowed.end(), preset) == kAllowed.end()) {
        preset = "maximum";
    }

    const std::string fields =
        "id,name,effective_status,configured_status,created_time,"
        "adset{id,name,daily_budget,start_time,end_time,effective_status,configured_status},"
        "creative{object_story_spec{link_data{call_to_action}}},"
        "insights.date_preset(" + preset + "){"
            "spend,impressions,clicks,reach,frequency,ctr,cpc,cpm,actions,"
            "date_start,date_stop"
        "}";

    const std::string url = graphUrl(adAccountId_ + "/ads")
        + "?fields=" + HttpClient::urlEncode(fields)
        + "&limit=200"
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    if (!parsed.contains("data") || !parsed["data"].is_array()) {
        return json::array();
    }
    return parsed["data"];
}

// ────────────────────────────────────────────────────────────────────────────
// /api/ads/:adId/preview backend
// ────────────────────────────────────────────────────────────────────────────
std::string MetaAdsService::fetchAdImageUrl(const std::string& adId) {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN on server.");
    }

    const std::string url = graphUrl(adId)
        + "?fields=" + HttpClient::urlEncode("creative{image_url}")
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(std::string{"Meta API: "} + resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(std::string{"Meta API: "}
            + parsed["error"].value("message", "unknown error"));
    }
    if (parsed.contains("creative") && parsed["creative"].is_object()
        && parsed["creative"].contains("image_url")
        && parsed["creative"]["image_url"].is_string()) {
        return parsed["creative"]["image_url"].get<std::string>();
    }
    return std::string{};
}

std::string MetaAdsService::fetchPreviewIframeSrc(const std::string& adId,
                                                  const std::string& adFormat) {
    ensureConfigured();
    if (token_.empty()) {
        throw std::runtime_error("Missing META_ADS_TOKEN on server.");
    }

    const std::string url = graphUrl(adId + "/previews")
        + "?ad_format=" + HttpClient::urlEncode(adFormat)
        + "&access_token=" + token_;

    auto resp = http_->get(url);
    if (!resp.error.empty()) {
        throw std::runtime_error(std::string{"Meta API: "} + resp.error);
    }
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(std::string{"Meta API: "}
            + parsed["error"].value("message", "unknown error"));
    }

    if (!parsed.contains("data") || !parsed["data"].is_array()
        || parsed["data"].empty()) {
        throw std::runtime_error(
            "Meta returned no preview body (placement may not apply to this ad).");
    }

    const auto& first = parsed["data"][0];
    if (!first.contains("body") || !first["body"].is_string()) {
        throw std::runtime_error(
            "Meta returned no preview body (placement may not apply to this ad).");
    }

    const std::string body = first["body"].get<std::string>();
    // Node: const m = body.match(/src="([^"]+)"/);
    const auto pos = body.find("src=\"");
    if (pos == std::string::npos) {
        throw std::runtime_error("Could not extract iframe src from Meta response.");
    }
    const auto start = pos + 5;
    const auto end = body.find('"', start);
    if (end == std::string::npos) {
        throw std::runtime_error("Could not extract iframe src from Meta response.");
    }
    std::string src = body.substr(start, end - start);

    // Node: m[1].replace(/&amp;/g, '&')
    std::string decoded;
    decoded.reserve(src.size());
    for (size_t i = 0; i < src.size(); ) {
        if (src.compare(i, 5, "&amp;") == 0) {
            decoded += '&';
            i += 5;
        } else {
            decoded += src[i++];
        }
    }
    return decoded;
}

// ────────────────────────────────────────────────────────────────────────────
// Ads state buttons (mig 4150): switch an ad on (with its ad set + campaign)
// or pause it.
// ────────────────────────────────────────────────────────────────────────────
namespace {
json parseGraph(const HttpClient::Response& resp) {
    if (!resp.error.empty()) throw std::runtime_error(resp.error);
    json parsed;
    try { parsed = json::parse(resp.body); }
    catch (const std::exception& e) {
        throw std::runtime_error(std::string{"Meta returned malformed JSON: "} + e.what());
    }
    if (parsed.contains("error") && parsed["error"].is_object()) {
        throw MetaApiError(parsed["error"].value("message", "Meta API error"));
    }
    return parsed;
}
} // namespace

void MetaAdsService::setDelivery(const std::string& adId, bool on) {
    ensureConfigured();
    if (token_.empty()) throw std::runtime_error("Missing META_ADS_TOKEN configuration");
    const std::string status = on ? "ACTIVE" : "PAUSED";
    auto setStatus = [&](const std::string& id) {
        parseGraph(http_->postForm(graphUrl(id),
            "status=" + status + "&access_token=" + HttpClient::urlEncode(token_)));
    };
    if (on) {
        json ad = parseGraph(http_->get(graphUrl(adId)
            + "?fields=adset_id,campaign_id&access_token=" + token_));
        const std::string campaign = strOrEmpty(dig(ad, {"campaign_id"}));
        const std::string adset    = strOrEmpty(dig(ad, {"adset_id"}));
        if (!campaign.empty()) setStatus(campaign);
        if (!adset.empty())    setStatus(adset);
    }
    setStatus(adId);
}
