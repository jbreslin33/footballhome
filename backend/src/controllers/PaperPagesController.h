#pragma once
#include <string>
#include "../core/Controller.h"

// /api/paper-pages — 📰 FH Assistant fetches Newspapers.com full pages
// (migration 5385).  Owner 2026-12-05: "can we do newspapers.com lighthouse
// history from my phone like we did the books?" → "yes build it in fh
// assistant".  The app's own browser (signed in to Newspapers.com once) opens
// each page, runs the step script from paper_fetch_policy (the laptop page
// runner, scripts/profiles/lighthouse/page_runner.js, moved server-side), and
// sends the JPG here.  The server answering "saved" IS the receipt: no
// Downloads folder, no laptop sync, no arrived/ markers to wait on.
//
// Paired phone of a club admin (X-FH-Device):
//   POST /device/next   {}  → {page: {image_id, url, script, title?}, policy…, remaining} | {none} | {off}
//   POST /device/save   {image_id, title, w, h, hits, jpg_b64} → {file, remaining}
//   POST /device/fail   {image_id, error} → {attempts, given_up}   (image_id "s<id>" = a search)
// mig 5420 — the wider searches ("Lighthouse", "Light House" … in PA/NJ/DE papers, 1880 → today):
//   /device/next may hand over {search: {id: "s<id>", url, script, label, timeout_seconds, gap_seconds}} instead,
//   alternating with pages;  POST /device/search-save {search_id, total, split?, results} → {listed, new, searches_left}
// Public:  GET /public/summary → the download inventory + the pages left out, for the exhibit page.
// Pages land in archive/newspapers-fullres/<archive_subdir>/ under the name
// Newspapers.com's own Save as JPG uses, plus lh_hits_phone_<id>.json, so
// crop_pages.py and arrived_markers.py work on them unchanged.
class PaperPagesController : public Controller {
public:
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    bool requireAdminDevice(const Request& request, long long* deviceId, Response* error);
    Response handleNext(const Request& request);
    Response handleSave(const Request& request);
    Response handleFail(const Request& request);
    Response handleSearchSave(const Request& request);
    Response handlePublicSummary(const Request& request);
};
