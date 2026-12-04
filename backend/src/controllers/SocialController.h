#pragma once
#include "../core/Controller.h"
#include "../database/Database.h"
#include <memory>
#include <regex>
#include <atomic>
#include <thread>

class SocialController : public Controller {
private:
    Database* db_;

    // Path parameter extraction helpers
    std::string extractMatchIdFromPath(const std::string& path);
    std::string extractTeamIdFromPath(const std::string& path);
    std::string extractPostIdFromPath(const std::string& path);

public:
    SocialController();
    ~SocialController();
    void registerRoutes(Router& router, const std::string& prefix) override;

    // Scheduler for auto-publishing scheduled promo posts
    void startScheduler();
    void stopScheduler();

private:
    // Post types
    Response handleGetPostTypes(const Request& request);

    // Social posts CRUD
    Response handleGetMatchPosts(const Request& request);
    Response handleGetTeamCalendar(const Request& request);
    Response handleCreateOrUpdatePost(const Request& request);
    Response handleDeletePost(const Request& request);
    Response handlePostToInstagram(const Request& request);
    Response publishMatchPost(const std::string& postId, const std::string& body);   // request-free (scheduler)
    bool finishGeneratedClip(const std::string& postId, const std::string& srcFile, std::string& errorOut);
    Response handleReopenPost(const Request& request);
    Response handleUploadMedia(const Request& request);

    // Raw-binary upload path (2026-08-28). handleUploadMedia takes the
    // media as base64 inside a JSON body, which is fine for the ~1MB
    // generated card but fails outright for a phone video: base64 adds
    // 33%, and building that string plus the JSON wrapper needs several
    // multiples of the file in memory at once. On mobile Chrome that
    // dies before the request is ever sent ("Failed to fetch", nothing
    // in nginx's log). These two take the bytes as-is instead.
    Response handleUploadMediaRaw(const Request& request);
    Response handleUploadOverlay(const Request& request);

    // Weekend slideshows (mig 1179) — Instagram carousel posts
    Response handleGetCarousels(const Request& request);
    Response handleSaveCarousel(const Request& request);
    Response handleUploadCarouselSlide(const Request& request);
    Response handlePublishCarousel(const Request& request);
    Response publishCarousel(const std::string& id, const std::string& body);   // request-free (scheduler)
    bool padCarouselClip(const std::string& src, const std::string& mp4Full, const std::string& pad);
    void checkScheduledCarousels();
    Response handleReopenCarousel(const Request& request);

    // Instagram collaborators (mig 1183)
    Response handleGetCollaborators(const Request& request);
    std::string collaboratorsParam(const std::string& body);
    std::string createContainer(const std::string& url, const std::string& data, const std::string& collab);

    // Schedule templates
    Response handleGetScheduleTemplates(const Request& request);
    Response handleSaveScheduleTemplates(const Request& request);

    // Apply schedule to a match (auto-generate posts with scheduled times)
    Response handleApplySchedule(const Request& request);

    // Holiday posts
    Response handleGetHolidayPosts(const Request& request);
    Response handleSaveHolidayPost(const Request& request);
    Response handleUploadHolidayMedia(const Request& request);
    Response handlePublishHolidayPost(const Request& request);
    std::string extractHolidayIdFromPath(const std::string& path);

    // Promotional posts
    Response handleGetPromoPosts(const Request& request);
    Response handleSavePromoPost(const Request& request);
    Response handleUploadPromoMedia(const Request& request);
    Response handlePublishPromoPost(const Request& request);
    Response handleDeletePromoPost(const Request& request);
    Response handleGetMatchStats(const Request& request);
    std::string extractPromoIdFromPath(const std::string& path);
    void ensureSocialSchema();
    void ensurePromotionalPostsSchema();
    bool publishPromoById(const std::string& promoId, std::string& errorOut, const std::string& body = "");

    // Content posts (user-uploaded media)
    Response handleGetContentPosts(const Request& request);
    Response handleSaveContentPost(const Request& request);
    Response handleUploadContentMedia(const Request& request);
    Response handlePublishContentPost(const Request& request);
    Response handleDeleteContentPost(const Request& request);
    std::string extractContentIdFromPath(const std::string& path);

    // Google Drive media browser
    Response handleListDriveMedia(const Request& request);
    Response handleDownloadDriveFile(const Request& request);
    Response handleLogoProxy(const Request& request);
    Response proxyLogo(const Request& request);   // no auth: allowlisted crest hosts only
    std::string extractUserIdFromJWT(const Request& request);
    std::string getGoogleAccessToken(const std::string& userId);
    std::string refreshGoogleToken(const std::string& userId, const std::string& refreshToken);

    // Instagram Graph API helpers
    std::string httpPost(const std::string& url, const std::string& postData);
    std::string httpGet(const std::string& url);

    // Scheduler internals
    std::atomic<bool> schedulerRunning_{false};
    std::thread schedulerThread_;
    void schedulerLoop();
    void checkScheduledPosts();
    void checkScheduledMatchPosts();

    // Utility
    std::string escapeSql(const std::string& input);
};
