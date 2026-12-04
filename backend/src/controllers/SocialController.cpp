#include "SocialController.h"
#include "../core/HttpClient.h"
#include <sstream>
#include <iostream>
#include <iomanip>
#include <regex>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <cstdio>   // popen/pclose/sscanf — ffprobe for the video overlay's size
#include <thread>
#include <chrono>
#include <sys/stat.h>
#include <unistd.h>   // access() — is an overlay already stored for this post?

// Every clip is re-encoded to H.264 at a fixed 30 fps.  The frame rate is
// not optional: the card clip the browser records (MediaRecorder webm)
// carries no frame rate, only a 1 ms timebase, so ffmpeg read it as
// 1000 fps and wrote ~30,000 frames for a 30 s clip — minutes of encoding,
// past nginx's 120 s proxy timeout ("upload failed … 504", 2026-09-30).
static const std::string kX264Args = " -r 30 -c:v libx264 -preset fast -crf 23 -pix_fmt yuv420p";

static std::string base64Decode(const std::string& encoded) {
    static const std::string chars =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T[static_cast<unsigned char>(chars[i])] = i;

    std::string decoded;
    int val = 0, valb = -8;
    for (unsigned char c : encoded) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            decoded.push_back(static_cast<char>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return decoded;
}

SocialController::SocialController() {
    db_ = Database::getInstance();
}

SocialController::~SocialController() {
    stopScheduler();
}

void SocialController::startScheduler() {
    if (schedulerRunning_) return;
    schedulerRunning_ = true;
    schedulerThread_ = std::thread(&SocialController::schedulerLoop, this);
    schedulerThread_.detach();
    std::cout << "⏰ Social post scheduler started (checks every 60s)" << std::endl;
}

void SocialController::stopScheduler() {
    schedulerRunning_ = false;
}

void SocialController::schedulerLoop() {
    while (schedulerRunning_) {
        try {
            checkScheduledPosts();
            checkScheduledMatchPosts();
            checkScheduledCarousels();
        } catch (const std::exception& e) {
            std::cerr << "⏰ Scheduler error: " << e.what() << std::endl;
        }
        // Sleep 60 seconds, checking every second so we can stop quickly
        for (int i = 0; i < 60 && schedulerRunning_; i++) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }
}

void SocialController::checkScheduledPosts() {
    ensurePromotionalPostsSchema();

    // Find promo posts that are due for publishing
    pqxx::result rows = db_->query(
        "SELECT id FROM promotional_posts "
        "WHERE status = 'scheduled' AND scheduled_at <= NOW() "
        "AND image_url IS NOT NULL "
        "ORDER BY scheduled_at ASC"
    );

    for (const auto& row : rows) {
        std::string promoId = std::to_string(row["id"].as<int>());
        std::cout << "⏰ Auto-publishing scheduled promo #" << promoId << std::endl;
        std::string errorMsg;
        bool ok = publishPromoById(promoId, errorMsg);
        if (ok) {
            std::cout << "⏰ ✅ Promo #" << promoId << " auto-published successfully" << std::endl;
        } else {
            std::cerr << "⏰ ❌ Promo #" << promoId << " auto-publish failed: " << errorMsg << std::endl;
        }
    }
}

// A generated card clip (webm, no audio) → post_<id>.mp4 + post_<id>.jpg poster, and the
// post row pointed at them.  Used by the upload handler and by the scheduler (the auto-post
// job leaves post_<id>_src.webm beside a scheduled post).  The source file is removed.
bool SocialController::finishGeneratedClip(const std::string& postId, const std::string& srcFile, std::string& errorOut) {
    const std::string mediaDir = "/app/images/posts";
    const std::string mp4File = mediaDir + "/post_" + postId + ".mp4";
    const std::string ffmpegCmd = "ffmpeg -y -i " + srcFile + kX264Args +
        " -movflags +faststart -an " + mp4File + " 2>&1";
    std::cout << "🎬 Converting video: " << ffmpegCmd << std::endl;
    int ffResult = system(ffmpegCmd.c_str());
    std::remove(srcFile.c_str());
    if (ffResult != 0) { errorOut = "FFmpeg conversion failed"; return false; }
    const std::string posterFile = mediaDir + "/post_" + postId + ".jpg";
    system(("ffmpeg -y -i " + mp4File + " -vframes 1 -q:v 2 " + posterFile + " 2>&1").c_str());
    const std::string videoFilename = "post_" + postId + ".mp4";
    const std::string imageFilename = "post_" + postId + ".jpg";
    db_->query(
        "UPDATE social_posts SET video_path = '" + escapeSql(videoFilename) +
        "', image_path = '" + escapeSql(imageFilename) +
        "', image_url = '" + escapeSql("https://footballhome.org/images/posts/" + imageFilename) +
        "', updated_at = NOW() WHERE id = " + postId);
    std::cout << "🎬 Video ready for post " << postId << ": " << mp4File << std::endl;
    return true;
}

// Game posts (social_posts) whose time has come: the 📅 Schedule button's, and the auto
// posts (mig 5352/5353 — scripts/auto-game-posts.js renders the card and leaves the clip as
// post_<id>_src.webm, or a still as post_<id>.jpg with image_url set).  A post with no media
// yet waits; one already publishing is left alone.
void SocialController::checkScheduledMatchPosts() {
    pqxx::result rows = db_->query(
        "SELECT id, image_url IS NOT NULL AS has_media FROM social_posts "
        "WHERE status = 'scheduled' AND scheduled_at <= NOW() ORDER BY scheduled_at ASC");
    for (const auto& row : rows) {
        const std::string postId = std::to_string(row["id"].as<int>());
        bool hasMedia = row["has_media"].as<bool>();
        const std::string clip = "/app/images/posts/post_" + postId + "_src.webm";
        std::ifstream probe(clip);
        if (probe.good()) {
            probe.close();
            std::string err;
            if (!finishGeneratedClip(postId, clip, err)) {
                db_->query("UPDATE social_posts SET status = 'error', error_message = '" + escapeSql(err) +
                           "', updated_at = NOW() WHERE id = " + postId);
                std::cerr << "⏰ ❌ Game post #" << postId << ": " << err << std::endl;
                continue;
            }
            hasMedia = true;
        }
        if (!hasMedia) continue;
        std::cout << "⏰ Auto-publishing scheduled game post #" << postId << std::endl;
        publishMatchPost(postId, "");
        pqxx::result st = db_->query("SELECT status, COALESCE(error_message, '') AS err FROM social_posts WHERE id = " + postId);
        if (!st.empty() && std::string(st[0]["status"].c_str()) == "posted") {
            std::cout << "⏰ ✅ Game post #" << postId << " published" << std::endl;
        } else {
            std::string err = st.empty() ? "post vanished" : std::string(st[0]["err"].c_str());
            // publishMatchPost leaves 'error' on an Instagram failure; anything else that
            // returned early (no media, no token) must not be retried every minute.
            db_->query("UPDATE social_posts SET status = 'error', error_message = COALESCE(NULLIF(error_message, ''), '" +
                       escapeSql(err.empty() ? "publish did not finish" : err) + "'), updated_at = NOW() "
                       "WHERE id = " + postId + " AND status <> 'posted'");
            std::cerr << "⏰ ❌ Game post #" << postId << " failed: " << err << std::endl;
        }
    }
}

static std::string postsMediaDir() { return "/app/images/posts"; }

// A slide's beam clip (webm) → 1080×1350 mp4, letterboxed in the card's edge colour (pad = RRGGBB)
// so the carousel never crops it.  The source is removed.  Upload handler + scheduler.
bool SocialController::padCarouselClip(const std::string& src, const std::string& mp4Full, const std::string& padIn) {
    static const std::regex hex(R"([0-9a-fA-F]{6})");
    const std::string pad = std::regex_match(padIn, hex) ? padIn : "000000";
    const std::string cmd = "ffmpeg -y -i " + src +
        " -vf \"scale=1080:1350:force_original_aspect_ratio=decrease,pad=1080:1350:(ow-iw)/2:(oh-ih)/2:color=0x" + pad + ",setsar=1\"" +
        kX264Args + " -an -movflags +faststart " + mp4Full + " > /dev/null 2>&1";
    const int rc = system(cmd.c_str());
    std::remove(src.c_str());
    return rc == 0;
}

// Weekend carousels whose time has come (mig 5366 — scripts/auto-game-posts.js builds them from the
// public #carousel page: slide stills already stored, each beam clip left as clip_src + clip_pad).
// Clips are converted here, then the carousel publishes with the default collaborators.
void SocialController::checkScheduledCarousels() {
    pqxx::result due = db_->query(
        "SELECT id FROM social_carousels WHERE status = 'scheduled' AND scheduled_at <= NOW() ORDER BY scheduled_at");
    for (const auto& row : due) {
        const std::string id = std::to_string(row["id"].as<int>());
        pqxx::result clips = db_->query(
            "SELECT position, clip_src, COALESCE(clip_pad, '') AS clip_pad FROM social_carousel_slides "
            " WHERE carousel_id = $1::int AND clip_src IS NOT NULL ORDER BY position", {id});
        const std::string dir = postsMediaDir();
        for (const auto& c : clips) {
            const std::string pos = c["position"].c_str();
            const std::string src = dir + "/" + std::string(c["clip_src"].c_str());
            const std::string mp4 = "carousel_" + id + "_" + pos + "_" +
                std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count()) + ".mp4";
            // A clip that fails to convert leaves the slide's still — it posts without the moving beam.
            if (padCarouselClip(src, dir + "/" + mp4, c["clip_pad"].c_str())) {
                db_->query("UPDATE social_carousel_slides SET video_path = $3, video_url = $4, clip_src = NULL, clip_pad = NULL "
                           " WHERE carousel_id = $1::int AND position = $2::smallint",
                           {id, pos, mp4, "https://footballhome.org/images/posts/" + mp4});
            } else {
                std::cerr << "⏰ ⚠️ carousel " << id << " slide " << pos << ": clip conversion failed, posting the still" << std::endl;
                db_->query("UPDATE social_carousel_slides SET clip_src = NULL, clip_pad = NULL "
                           " WHERE carousel_id = $1::int AND position = $2::smallint", {id, pos});
            }
        }
        std::cout << "⏰ Auto-publishing scheduled carousel #" << id << std::endl;
        publishCarousel(id, "");   // sets posted / error itself
    }
}

void SocialController::ensurePromotionalPostsSchema() {
    db_->query(
        "CREATE TABLE IF NOT EXISTS promotional_posts ("
        "id SERIAL PRIMARY KEY, "
        "title VARCHAR(200) NOT NULL, "
        "caption TEXT, "
        "image_path TEXT, "
        "image_url TEXT, "
        "status VARCHAR(20) NOT NULL DEFAULT 'draft', "
        "scheduled_at TIMESTAMPTZ, "
        "posted_at TIMESTAMPTZ, "
        "external_media_id VARCHAR(100), "
        "error_message TEXT, "
        "created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
        "updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ")"
    );

    db_->query(
        "CREATE INDEX IF NOT EXISTS idx_promotional_posts_status "
        "ON promotional_posts(status)"
    );

    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS heading VARCHAR(200)");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS subheading VARCHAR(200)");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS body_lines TEXT");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS footer VARCHAR(200)");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS overlay_logos TEXT");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS overlay_text VARCHAR(300)");
    db_->query("ALTER TABLE promotional_posts ADD COLUMN IF NOT EXISTS video_path TEXT");
}

void SocialController::ensureSocialSchema() {
    // Core social post type catalog
    db_->query(
        "CREATE TABLE IF NOT EXISTS social_post_types ("
        "id SERIAL PRIMARY KEY, "
        "name VARCHAR(100) NOT NULL UNIQUE, "
        "display_name VARCHAR(150) NOT NULL, "
        "description TEXT NOT NULL DEFAULT '', "
        "sort_order INT NOT NULL DEFAULT 0"
        ")"
    );

    // Team + match specific social posts
    db_->query(
        "CREATE TABLE IF NOT EXISTS social_posts ("
        "id SERIAL PRIMARY KEY, "
        "match_id UUID NOT NULL, "
        "team_id UUID NOT NULL, "
        "post_type_id INT NOT NULL REFERENCES social_post_types(id), "
        "platform VARCHAR(50) NOT NULL DEFAULT 'instagram', "
        "caption TEXT, "
        "image_path TEXT, "
        "image_url TEXT, "
        "video_path TEXT, "
        "status VARCHAR(20) NOT NULL DEFAULT 'draft', "
        "scheduled_at TIMESTAMPTZ, "
        "posted_at TIMESTAMPTZ, "
        "external_media_id VARCHAR(200), "
        "error_message TEXT, "
        "created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
        "updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
        "UNIQUE(match_id, team_id, post_type_id, platform)"
        ")"
    );

    db_->query(
        "CREATE INDEX IF NOT EXISTS idx_social_posts_match_team "
        "ON social_posts(match_id, team_id)"
    );

    db_->query(
        "CREATE INDEX IF NOT EXISTS idx_social_posts_status_sched "
        "ON social_posts(status, scheduled_at)"
    );

    // Team schedule templates for auto-scheduling post types
    db_->query(
        "CREATE TABLE IF NOT EXISTS social_schedule_templates ("
        "id SERIAL PRIMARY KEY, "
        "team_id UUID NOT NULL, "
        "post_type_id INT NOT NULL REFERENCES social_post_types(id), "
        "platform VARCHAR(50) NOT NULL DEFAULT 'instagram', "
        "days_before INT NOT NULL DEFAULT 0, "
        "post_time TIME NOT NULL DEFAULT '10:00', "
        "enabled BOOLEAN NOT NULL DEFAULT false, "
        "created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
        "updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
        "UNIQUE(team_id, post_type_id, platform)"
        ")"
    );

    db_->query(
        "INSERT INTO social_post_types (name, display_name, description, sort_order) VALUES "
        "('starters_bench', 'Starters & Bench', 'Starting XI and bench reveal — the team sheet post', 1),"
        "('game_day', 'Game Announcement', 'Game day promo post', 2),"
        "('lineup', '20-Man Squad', 'Lineup or squad reveal post', 3),"
        "('post_game', 'Match Result', 'Post-game result post', 4) "
        "ON CONFLICT (name) DO NOTHING"
    );
}

// ---------- Path Parameter Extraction ----------

std::string SocialController::extractMatchIdFromPath(const std::string& path) {
    // Matches /api/social/match/{id}/team/... or /api/social/schedule/apply/{id}/...
    std::regex r(R"(/api/social/(?:match|schedule/apply)/([^/]+))");
    std::smatch m;
    if (std::regex_search(path, m, r)) {
        return m[1].str();
    }
    return "";
}

std::string SocialController::extractTeamIdFromPath(const std::string& path) {
    // Matches /api/social/match/{matchId}/team/{teamId}
    //      or /api/social/calendar/team/{teamId}
    //      or /api/social/schedule/team/{teamId}
    //      or /api/social/schedule/apply/{matchId}/{teamId}
    std::regex r1(R"(/api/social/(?:calendar|schedule)/team/([^/]+))");
    std::smatch m;
    if (std::regex_search(path, m, r1)) {
        return m[1].str();
    }
    std::regex r2(R"(/api/social/match/[^/]+/team/([^/]+))");
    if (std::regex_search(path, m, r2)) {
        return m[1].str();
    }
    std::regex r3(R"(/api/social/schedule/apply/[^/]+/([^/]+))");
    if (std::regex_search(path, m, r3)) {
        return m[1].str();
    }
    return "";
}

std::string SocialController::extractPostIdFromPath(const std::string& path) {
    // Matches /api/social/posts/{id} or /api/social/posts/{id}/publish
    std::regex r(R"(/api/social/posts/(\d+))");
    std::smatch m;
    if (std::regex_search(path, m, r)) {
        return m[1].str();
    }
    return "";
}

void SocialController::registerRoutes(Router& router, const std::string& prefix) {
    ensureSocialSchema();

    std::cout << "Registering social routes with prefix: " << prefix << std::endl;

    // GET /api/social/post-types - List post types
    router.get(prefix + "/post-types", [this](const Request& request) {
        return this->handleGetPostTypes(request);
    });

    // GET /api/social/match/:matchId/team/:teamId - Get social posts for a match+team
    router.get(prefix + "/match/:matchId/team/:teamId", [this](const Request& request) {
        return this->handleGetMatchPosts(request);
    });

    // GET /api/social/calendar/team/:teamId - Get all posts across upcoming matches for calendar view
    router.get(prefix + "/calendar/team/:teamId", [this](const Request& request) {
        return this->handleGetTeamCalendar(request);
    });

    // POST /api/social/posts - Create or update a social post
    router.post(prefix + "/posts", [this](const Request& request) {
        return this->handleCreateOrUpdatePost(request);
    });

    // DELETE /api/social/posts/:postId - Delete a social post
    router.del(prefix + "/posts/:postId", [this](const Request& request) {
        return this->handleDeletePost(request);
    });

    // POST /api/social/posts/:postId/publish - Post to Instagram now
    router.post(prefix + "/posts/:postId/publish", [this](const Request& request) {
        return this->handlePostToInstagram(request);
    });

    // POST /api/social/posts/:postId/reopen - A posted post that was
    // deleted on Instagram becomes a fresh draft again (mig 503)
    router.post(prefix + "/posts/:postId/reopen", [this](const Request& request) {
        return this->handleReopenPost(request);
    });

    // POST /api/social/posts/:postId/media - Upload media (base64 video/image)
    router.post(prefix + "/posts/:postId/media", [this](const Request& request) {
        return this->handleUploadMedia(request);
    });

    // POST /api/social/posts/:postId/media-overlay - Store the club's
    // text/crest layer for a post (small base64 PNG, JSON body). Sent
    // before media-raw so the composite has something to burn on.
    router.post(prefix + "/posts/:postId/media-overlay", [this](const Request& request) {
        return this->handleUploadOverlay(request);
    });

    // POST /api/social/posts/:postId/media-raw - Upload media as raw
    // bytes, no base64 and no JSON wrapper. Content-Type carries the
    // media type. See the note in SocialController.h for why.
    router.post(prefix + "/posts/:postId/media-raw", [this](const Request& request) {
        return this->handleUploadMediaRaw(request);
    });

    // Weekend slideshows (mig 1179): one Instagram carousel, a slide per
    // game.  GET ?week_start=YYYY-MM-DD → that week's carousels + slides;
    // POST saves the slide list; a slide's image is raw image/jpeg bytes.
    router.get(prefix + "/collaborators", [this](const Request& request) {
        return this->handleGetCollaborators(request);
    });
    router.get(prefix + "/carousels", [this](const Request& request) {
        return this->handleGetCarousels(request);
    });
    router.post(prefix + "/carousels", [this](const Request& request) {
        return this->handleSaveCarousel(request);
    });
    router.post(prefix + "/carousels/:carouselId/slides/:position", [this](const Request& request) {
        return this->handleUploadCarouselSlide(request);
    });
    router.post(prefix + "/carousels/:carouselId/publish", [this](const Request& request) {
        return this->handlePublishCarousel(request);
    });
    router.post(prefix + "/carousels/:carouselId/reopen", [this](const Request& request) {
        return this->handleReopenCarousel(request);
    });

    // GET /api/social/schedule/team/:teamId - Get schedule templates for a team
    router.get(prefix + "/schedule/team/:teamId", [this](const Request& request) {
        return this->handleGetScheduleTemplates(request);
    });

    // POST /api/social/schedule/team/:teamId - Save schedule templates for a team
    router.post(prefix + "/schedule/team/:teamId", [this](const Request& request) {
        return this->handleSaveScheduleTemplates(request);
    });

    // POST /api/social/schedule/apply/:matchId/:teamId - Apply schedule to a match
    router.post(prefix + "/schedule/apply/:matchId/:teamId", [this](const Request& request) {
        return this->handleApplySchedule(request);
    });

    // ---------- Holiday Posts ----------

    // GET /api/social/holidays - List all holiday posts
    router.get(prefix + "/holidays", [this](const Request& request) {
        return this->handleGetHolidayPosts(request);
    });

    // POST /api/social/holidays - Create or update a holiday post
    router.post(prefix + "/holidays", [this](const Request& request) {
        return this->handleSaveHolidayPost(request);
    });

    // POST /api/social/holidays/:holidayId/media - Upload media for holiday post
    router.post(prefix + "/holidays/:holidayId/media", [this](const Request& request) {
        return this->handleUploadHolidayMedia(request);
    });

    // POST /api/social/holidays/:holidayId/publish - Publish holiday post to Instagram
    router.post(prefix + "/holidays/:holidayId/publish", [this](const Request& request) {
        return this->handlePublishHolidayPost(request);
    });

    // ---------- Promotional Posts ----------

    // GET /api/social/promos - List all promotional posts
    router.get(prefix + "/promos", [this](const Request& request) {
        return this->handleGetPromoPosts(request);
    });

    // POST /api/social/promos - Create or update a promo post
    router.post(prefix + "/promos", [this](const Request& request) {
        return this->handleSavePromoPost(request);
    });

    // POST /api/social/promos/:promoId/media - Upload media for promo post
    router.post(prefix + "/promos/:promoId/media", [this](const Request& request) {
        return this->handleUploadPromoMedia(request);
    });

    // POST /api/social/promos/:promoId/publish - Publish promo post to Instagram
    router.post(prefix + "/promos/:promoId/publish", [this](const Request& request) {
        return this->handlePublishPromoPost(request);
    });

    // DELETE /api/social/promos/:promoId - Delete a promotional post
    router.del(prefix + "/promos/:promoId", [this](const Request& request) {
        return this->handleDeletePromoPost(request);
    });

    // GET /api/social/match/:matchId/stats - Player stats (goals/assists/cards) for a match
    router.get(prefix + "/match/:matchId/stats", [this](const Request& request) {
        return this->handleGetMatchStats(request);
    });

    // ---------- Content Posts (User-uploaded media) ----------

    // GET /api/social/content - List all content posts
    router.get(prefix + "/content", [this](const Request& request) {
        return this->handleGetContentPosts(request);
    });

    // POST /api/social/content - Create or update a content post
    router.post(prefix + "/content", [this](const Request& request) {
        return this->handleSaveContentPost(request);
    });

    // POST /api/social/content/:contentId/media - Upload media for content post
    router.post(prefix + "/content/:contentId/media", [this](const Request& request) {
        return this->handleUploadContentMedia(request);
    });

    // POST /api/social/content/:contentId/publish - Publish content post to Instagram
    router.post(prefix + "/content/:contentId/publish", [this](const Request& request) {
        return this->handlePublishContentPost(request);
    });

    // DELETE /api/social/content/:contentId - Delete a content post
    router.del(prefix + "/content/:contentId", [this](const Request& request) {
        return this->handleDeleteContentPost(request);
    });

    // ---------- Google Drive Media Browser ----------

    // GET /api/social/drive/media - List photos/videos from Google Drive
    router.get(prefix + "/drive/media", [this](const Request& request) {
        return this->handleListDriveMedia(request);
    });

    // GET /api/social/drive/download?fileId=xxx - Download a file from Drive
    router.get(prefix + "/drive/download", [this](const Request& request) {
        return this->handleDownloadDriveFile(request);
    });

    // GET /api/social/logo-proxy?url=... - Proxy third-party team logos for canvas-safe rendering
    router.get("/api/public/logo-proxy", [this](const Request& request) {   // signed-out twin (mig 5353)
        return this->proxyLogo(request);
    });
    router.get(prefix + "/logo-proxy", [this](const Request& request) {
        return this->handleLogoProxy(request);
    });
}


std::string SocialController::escapeSql(const std::string& input) {
    std::string output;
    output.reserve(input.size());
    for (char c : input) {
        if (c == '\'') output += "''";
        else output += c;
    }
    return output;
}


// ---------- Post Types ----------

Response SocialController::handleGetPostTypes(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        pqxx::result result = db_->query(
            "SELECT id, name, display_name, description, sort_order "
            "FROM social_post_types ORDER BY sort_order"
        );

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"id\":" << row["id"].as<int>() << ",";
            json << "\"name\":\"" << escapeJson(row["name"].c_str()) << "\",";
            json << "\"display_name\":\"" << escapeJson(row["display_name"].c_str()) << "\",";
            json << "\"description\":\"" << escapeJson(row["description"].c_str()) << "\",";
            json << "\"sort_order\":" << row["sort_order"].as<int>();
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Post types", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Match Posts ----------

Response SocialController::handleGetMatchPosts(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string path = request.getPath();
        std::string matchId = extractMatchIdFromPath(path);
        std::string teamId = extractTeamIdFromPath(path);
        std::string quotedMatchId = "'" + escapeSql(matchId) + "'";
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        // Return all 4 post types with any existing post data joined in
        std::string query = R"(
            SELECT
                spt.id as post_type_id,
                spt.name as post_type,
                spt.display_name,
                spt.sort_order,
                sp.id as post_id,
                sp.image_path,
                sp.image_url,
                sp.caption,
                sp.status,
                sp.scheduled_at,
                sp.posted_at,
                sp.external_media_id,
                sp.error_message,
                sp.created_at,
                sp.updated_at
            FROM social_post_types spt
            LEFT JOIN social_posts sp ON sp.post_type_id = spt.id
                AND sp.match_id = )" + quotedMatchId + R"(
                AND sp.team_id = )" + quotedTeamId + R"(
                AND sp.platform = 'instagram'
            ORDER BY spt.sort_order
        )";

        pqxx::result result = db_->query(query);

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"post_type_id\":" << row["post_type_id"].as<int>() << ",";
            json << "\"post_type\":\"" << escapeJson(row["post_type"].c_str()) << "\",";
            json << "\"display_name\":\"" << escapeJson(row["display_name"].c_str()) << "\",";
            json << "\"sort_order\":" << row["sort_order"].as<int>() << ",";
            json << "\"post_id\":" << (row["post_id"].is_null() ? "null" : std::to_string(row["post_id"].as<int>())) << ",";
            json << "\"image_path\":" << (row["image_path"].is_null() ? "null" : "\"" + escapeJson(row["image_path"].c_str()) + "\"") << ",";
            json << "\"image_url\":" << (row["image_url"].is_null() ? "null" : "\"" + escapeJson(row["image_url"].c_str()) + "\"") << ",";
            json << "\"caption\":" << (row["caption"].is_null() ? "null" : "\"" + escapeJson(row["caption"].c_str()) + "\"") << ",";
            json << "\"status\":" << (row["status"].is_null() ? "\"draft\"" : "\"" + escapeJson(row["status"].c_str()) + "\"") << ",";
            json << "\"scheduled_at\":" << (row["scheduled_at"].is_null() ? "null" : "\"" + std::string(row["scheduled_at"].c_str()) + "\"") << ",";
            json << "\"posted_at\":" << (row["posted_at"].is_null() ? "null" : "\"" + std::string(row["posted_at"].c_str()) + "\"") << ",";
            json << "\"external_media_id\":" << (row["external_media_id"].is_null() ? "null" : "\"" + escapeJson(row["external_media_id"].c_str()) + "\"") << ",";
            json << "\"error_message\":" << (row["error_message"].is_null() ? "null" : "\"" + escapeJson(row["error_message"].c_str()) + "\"");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Match posts", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Team Calendar ----------

Response SocialController::handleGetTeamCalendar(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string teamId = extractTeamIdFromPath(request.getPath());
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        // Get all upcoming matches for this team with their social post statuses
        std::string query =
            "SELECT "
            "  m.id as match_id, "
            "  m.title as match_title, "
            "  m.match_date, "
            "  m.match_time, "
            "  m.home_score, "
            "  m.away_score, "
            "  m.home_team_id, "
            "  m.away_team_id, "
            "  ht.name as home_team_name, "
            "  ht.logo_url as home_team_logo, "
            "  at2.name as away_team_name, "
            "  at2.logo_url as away_team_logo, "
            "  v.name as venue_name, "
            "  ms.name as match_status, "
            "  spt.id as post_type_id, "
            "  spt.name as post_type, "
            "  spt.display_name, "
            "  spt.sort_order, "
            "  sp.id as post_id, "
            "  sp.status as post_status, "
            "  sp.scheduled_at, "
            "  sp.posted_at, "
            "  sp.caption "
            "FROM matches m "
            "LEFT JOIN teams ht ON m.home_team_id = ht.id "
            "LEFT JOIN teams at2 ON m.away_team_id = at2.id "
            "LEFT JOIN venues v ON m.venue_id = v.id "
            "LEFT JOIN match_statuses ms ON m.match_status_id = ms.id "
            "CROSS JOIN social_post_types spt "
            "LEFT JOIN social_posts sp ON sp.match_id = m.id "
            "  AND sp.team_id = " + quotedTeamId + " "
            "  AND sp.post_type_id = spt.id "
            "  AND sp.platform = 'instagram' "
            "WHERE (m.home_team_id = " + quotedTeamId + " "
            "  OR m.away_team_id = " + quotedTeamId + ") "
            "  AND m.match_date >= CURRENT_DATE - interval '7 days' "
            "ORDER BY m.match_date ASC, m.match_time ASC, spt.sort_order ASC";

        pqxx::result result = db_->query(query);

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"match_id\":" << row["match_id"].as<int>() << ",";
            json << "\"match_title\":" << (row["match_title"].is_null() ? "null" : "\"" + escapeJson(row["match_title"].c_str()) + "\"") << ",";
            json << "\"match_date\":\"" << row["match_date"].c_str() << "\",";
            json << "\"match_time\":" << (row["match_time"].is_null() ? "null" : "\"" + std::string(row["match_time"].c_str()) + "\"") << ",";
            json << "\"home_score\":" << (row["home_score"].is_null() ? "null" : std::to_string(row["home_score"].as<int>())) << ",";
            json << "\"away_score\":" << (row["away_score"].is_null() ? "null" : std::to_string(row["away_score"].as<int>())) << ",";
            json << "\"home_team_id\":" << row["home_team_id"].as<int>() << ",";
            json << "\"away_team_id\":" << row["away_team_id"].as<int>() << ",";
            json << "\"home_team_name\":" << (row["home_team_name"].is_null() ? "null" : "\"" + escapeJson(row["home_team_name"].c_str()) + "\"") << ",";
            json << "\"home_team_logo\":" << (row["home_team_logo"].is_null() ? "null" : "\"" + escapeJson(row["home_team_logo"].c_str()) + "\"") << ",";
            json << "\"away_team_name\":" << (row["away_team_name"].is_null() ? "null" : "\"" + escapeJson(row["away_team_name"].c_str()) + "\"") << ",";
            json << "\"away_team_logo\":" << (row["away_team_logo"].is_null() ? "null" : "\"" + escapeJson(row["away_team_logo"].c_str()) + "\"") << ",";
            json << "\"venue_name\":" << (row["venue_name"].is_null() ? "null" : "\"" + escapeJson(row["venue_name"].c_str()) + "\"") << ",";
            json << "\"match_status\":" << (row["match_status"].is_null() ? "null" : "\"" + escapeJson(row["match_status"].c_str()) + "\"") << ",";
            json << "\"post_type_id\":" << row["post_type_id"].as<int>() << ",";
            json << "\"post_type\":\"" << escapeJson(row["post_type"].c_str()) << "\",";
            json << "\"display_name\":\"" << escapeJson(row["display_name"].c_str()) << "\",";
            json << "\"sort_order\":" << row["sort_order"].as<int>() << ",";
            json << "\"post_id\":" << (row["post_id"].is_null() ? "null" : std::to_string(row["post_id"].as<int>())) << ",";
            json << "\"post_status\":" << (row["post_status"].is_null() ? "null" : "\"" + escapeJson(row["post_status"].c_str()) + "\"") << ",";
            json << "\"scheduled_at\":" << (row["scheduled_at"].is_null() ? "null" : "\"" + std::string(row["scheduled_at"].c_str()) + "\"") << ",";
            json << "\"posted_at\":" << (row["posted_at"].is_null() ? "null" : "\"" + std::string(row["posted_at"].c_str()) + "\"") << ",";
            json << "\"caption\":" << (row["caption"].is_null() ? "null" : "\"" + escapeJson(row["caption"].c_str()) + "\"");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Team calendar", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleCreateOrUpdatePost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string body = request.getBody();
        std::string matchId = extractJsonField(body, "match_id");
        std::string teamId = extractJsonField(body, "team_id");
        std::string postTypeId = extractJsonField(body, "post_type_id");
        std::string caption = extractJsonField(body, "caption");
        std::string imagePath = extractJsonField(body, "image_path");
        std::string imageUrl = extractJsonField(body, "image_url");
        std::string status = extractJsonField(body, "status");
        std::string scheduledAt = extractJsonField(body, "scheduled_at");

        if (matchId.empty() || teamId.empty() || postTypeId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "match_id, team_id, and post_type_id are required"));
        }

        std::string quotedMatchId = "'" + escapeSql(matchId) + "'";
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        if (status.empty()) status = "draft";

        // Upsert
        std::string query = R"(
            INSERT INTO social_posts (match_id, team_id, post_type_id, platform, caption, image_path, image_url, status, scheduled_at)
            VALUES ()" + quotedMatchId + ", " + quotedTeamId + ", " + postTypeId + R"(, 'instagram',
                )" + (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + R"(,
                )" + (imagePath.empty() ? "NULL" : "'" + escapeSql(imagePath) + "'") + R"(,
                )" + (imageUrl.empty() ? "NULL" : "'" + escapeSql(imageUrl) + "'") + R"(,
                ')" + escapeSql(status) + R"(',
                )" + (scheduledAt.empty() ? "NULL" : "'" + escapeSql(scheduledAt) + "'") + R"()
            ON CONFLICT (match_id, team_id, post_type_id, platform)
            DO UPDATE SET
                caption = EXCLUDED.caption,
                image_path = EXCLUDED.image_path,
                image_url = EXCLUDED.image_url,
                status = EXCLUDED.status,
                scheduled_at = EXCLUDED.scheduled_at,
                updated_at = NOW()
            RETURNING id
        )";

        pqxx::result result = db_->query(query);

        if (!result.empty()) {
            int postId = result[0]["id"].as<int>();
            return Response(HttpStatus::OK,
                createJSONResponse(true, "Post saved", "{\"id\":" + std::to_string(postId) + "}"));
        }

        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, "Failed to save post"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleDeletePost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string postId = extractPostIdFromPath(request.getPath());
        db_->query("DELETE FROM social_posts WHERE id = " + postId);
        return Response(HttpStatus::OK, createJSONResponse(true, "Post deleted"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// A published post cannot be edited on Instagram, only deleted there.
// Owner 2026-09-30: "we need to be able to regenerate post if we deleted it
// from insta. like have a button if it says posted that we can put that we
// deleted from insta so that it allows new post".  The row goes back to a
// bare draft — no Instagram id, caption or stored media — so the card
// rebuilds the caption and the graphic from today's data, and nothing of
// the old post can be sent again by accident.
Response SocialController::handleReopenPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string postId = extractPostIdFromPath(request.getPath());
        if (postId.empty()) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing post ID"));
        }
        auto rows = db_->query(
            "UPDATE social_posts SET status = 'draft', posted_at = NULL, external_media_id = NULL, "
            "scheduled_at = NULL, error_message = NULL, caption = NULL, image_path = NULL, image_url = NULL, "
            "video_path = NULL, video_url = NULL, media_type = 'image', updated_at = NOW() "
            "WHERE id = " + postId + " AND status = 'posted' RETURNING id");
        if (rows.empty()) {
            return Response(HttpStatus::CONFLICT, createJSONResponse(false, "That post is not marked as posted."));
        }
        return Response(HttpStatus::OK, createJSONResponse(true, "Post reopened"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// Shared by the two raw-upload handlers below: the media directory and
// this post's overlay path. Overlay lives beside the post's other files
// so a failed composite leaves something inspectable on disk.
static std::string overlayPathFor(const std::string& postId) {
    return postsMediaDir() + "/post_" + postId + "_overlay.png";
}

Response SocialController::handleUploadOverlay(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    std::string postId = extractPostIdFromPath(request.getPath());
    if (postId.empty()) {
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing post ID"));
    }
    try {
        const std::string body = request.getBody();
        size_t keyPos = body.find("\"data\"");
        if (keyPos == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing 'data' field"));
        }
        size_t colonPos = body.find(':', keyPos + 6);
        size_t quoteStart = body.find('"', colonPos + 1);
        size_t quoteEnd = body.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Invalid data format"));
        }
        std::string b64 = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
        size_t comma = b64.find(',');
        if (comma != std::string::npos) b64 = b64.substr(comma + 1);

        std::string bytes = base64Decode(b64);
        if (bytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Failed to decode overlay"));
        }
        mkdir(postsMediaDir().c_str(), 0755);
        std::ofstream out(overlayPathFor(postId), std::ios::binary);
        if (!out.is_open()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Failed to write overlay"));
        }
        out.write(bytes.data(), bytes.size());
        out.close();
        std::cout << "🖼️  Overlay stored for post " << postId << " (" << bytes.size() << " bytes)" << std::endl;
        return Response(HttpStatus::OK, createJSONResponse(true, "Overlay stored"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleUploadMediaRaw(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    std::string postId = extractPostIdFromPath(request.getPath());
    if (postId.empty()) {
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing post ID"));
    }
    try {
        // The body IS the file. No base64, no JSON, no copies.
        const std::string& mediaBytes = request.getBody();
        if (mediaBytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Empty body"));
        }

        std::string contentType = request.getHeader("Content-Type");
        bool isVideo = contentType.rfind("video/", 0) == 0;

        const std::string mediaDir = postsMediaDir();
        mkdir(mediaDir.c_str(), 0755);

        const std::string overlayFile = overlayPathFor(postId);
        bool hasOverlay = (access(overlayFile.c_str(), R_OK) == 0);

        if (!isVideo) {
            // A photo is already composited into the card by the browser,
            // so it lands as the post image unchanged.
            std::string filename = "post_" + postId + ".jpg";
            std::string filepath = mediaDir + "/" + filename;
            std::ofstream out(filepath, std::ios::binary);
            if (!out.is_open()) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Failed to write image"));
            }
            out.write(mediaBytes.data(), mediaBytes.size());
            out.close();
            if (hasOverlay) std::remove(overlayFile.c_str());
            std::string publicUrl = "https://footballhome.org/images/posts/" + filename;
            db_->query("UPDATE social_posts SET image_path = '" + escapeSql(filename) +
                       "', image_url = '" + escapeSql(publicUrl) +
                       "', media_type = 'image', video_path = NULL, updated_at = NOW() WHERE id = " + postId);
            return Response(HttpStatus::OK, createJSONResponse(true, "Media uploaded",
                "{\"image_url\":\"" + escapeJson(publicUrl) + "\",\"media_type\":\"image\"}"));
        }

        // Honest extension for the temp file; ffmpeg sniffs content anyway.
        std::string srcExt = "mp4";
        if (contentType.find("webm") != std::string::npos)      srcExt = "webm";
        else if (contentType.find("quicktime") != std::string::npos) srcExt = "mov";
        else if (contentType.find("x-matroska") != std::string::npos) srcExt = "mkv";

        std::string srcFile = mediaDir + "/post_" + postId + "_src." + srcExt;
        std::string mp4File = mediaDir + "/post_" + postId + ".mp4";
        {
            std::ofstream out(srcFile, std::ios::binary);
            if (!out.is_open()) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Failed to write video"));
            }
            out.write(mediaBytes.data(), mediaBytes.size());
            out.close();
        }

        // Same composite as the JSON path — see handleUploadMedia for why
        // the overlay's own dimensions drive the fit rather than a fixed
        // square (the card is 540x700 for the roster post types).
        int ovW = 1080, ovH = 1080;
        if (hasOverlay) {
            std::string probeCmd = "ffprobe -v error -select_streams v:0 "
                "-show_entries stream=width,height -of csv=p=0:s=x " + overlayFile + " 2>/dev/null";
            FILE* pipe = popen(probeCmd.c_str(), "r");
            if (pipe) {
                char buf[64] = {0};
                if (fgets(buf, sizeof(buf), pipe)) {
                    int w = 0, h = 0;
                    if (sscanf(buf, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) { ovW = w; ovH = h; }
                }
                pclose(pipe);
            }
            if (ovW % 2) ovW--;
            if (ovH % 2) ovH--;
        }

        std::string ffmpegCmd;
        if (hasOverlay) {
            const std::string dims = std::to_string(ovW) + ":" + std::to_string(ovH);
            ffmpegCmd = "ffmpeg -y -i " + srcFile + " -i " + overlayFile +
                " -filter_complex \"[0:v]scale=" + dims + ":force_original_aspect_ratio=increase,"
                "crop=" + dims + ",setsar=1[bg];[bg][1:v]overlay=0:0:format=auto\"" +
                kX264Args +
                " -movflags +faststart -c:a aac -b:a 128k " + mp4File + " 2>&1";
        } else {
            ffmpegCmd = "ffmpeg -y -i " + srcFile +
                kX264Args +
                " -movflags +faststart -c:a aac -b:a 128k " + mp4File + " 2>&1";
        }
        std::cout << "🎬 Converting raw upload (" << mediaBytes.size() << " bytes, overlay="
                  << (hasOverlay ? "yes" : "no") << "): " << ffmpegCmd << std::endl;
        int ffResult = system(ffmpegCmd.c_str());
        std::remove(srcFile.c_str());
        if (hasOverlay) std::remove(overlayFile.c_str());
        if (ffResult != 0) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "FFmpeg conversion failed"));
        }

        std::string videoFilename = "post_" + postId + ".mp4";
        std::string videoPublicUrl = "https://footballhome.org/images/posts/" + videoFilename;
        std::string posterFile = mediaDir + "/post_" + postId + ".jpg";
        system(("ffmpeg -y -i " + mp4File + " -vframes 1 -q:v 2 " + posterFile + " 2>&1").c_str());
        std::string imageFilename = "post_" + postId + ".jpg";
        std::string imagePublicUrl = "https://footballhome.org/images/posts/" + imageFilename;

        db_->query("UPDATE social_posts SET video_path = '" + escapeSql(videoFilename) +
                   "', image_path = '" + escapeSql(imageFilename) +
                   "', image_url = '" + escapeSql(imagePublicUrl) +
                   "', media_type = 'video', updated_at = NOW() WHERE id = " + postId);

        return Response(HttpStatus::OK, createJSONResponse(true, "Video uploaded and converted",
            "{\"video_url\":\"" + escapeJson(videoPublicUrl) +
            "\",\"image_url\":\"" + escapeJson(imagePublicUrl) + "\",\"media_type\":\"video\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleUploadMedia(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string postId = extractPostIdFromPath(request.getPath());
        if (postId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing post ID"));
        }

        std::string body = request.getBody();

        // Extract "data" field manually (efficient for large base64 payloads)
        size_t keyPos = body.find("\"data\"");
        if (keyPos == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing 'data' field"));
        }
        size_t colonPos = body.find(':', keyPos + 6);
        size_t quoteStart = body.find('"', colonPos + 1);
        size_t quoteEnd = body.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Invalid data format"));
        }
        std::string dataValue = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);

        // Optional "overlay": a transparent PNG of the club's text and
        // crests, sent alongside an uploaded video so ffmpeg can burn it
        // on below (2026-08-28, owner: "we need all posts to allow easy
        // upload of photo or video and you provide the other text
        // graphics etc"). Absent for a generated clip, whose graphics
        // are already part of every recorded frame, and absent for a
        // photo, which the browser composites into the card before
        // upload. Parsed the same manual way as "data" — these are
        // multi-megabyte base64 strings and a real JSON parse over them
        // is not worth the copies.
        std::string overlayValue;
        {
            size_t oKey = body.find("\"overlay\"");
            if (oKey != std::string::npos) {
                size_t oColon = body.find(':', oKey + 9);
                size_t oStart = (oColon == std::string::npos) ? std::string::npos : body.find('"', oColon + 1);
                size_t oEnd = (oStart == std::string::npos) ? std::string::npos : body.find('"', oStart + 1);
                if (oStart != std::string::npos && oEnd != std::string::npos) {
                    overlayValue = body.substr(oStart + 1, oEnd - oStart - 1);
                }
            }
        }

        // Detect media type from data URL prefix
        bool isVideo = (dataValue.find("data:video/") == 0);
        std::string mediaType = isVideo ? "video" : "image";

        // Strip data URL prefix (e.g. "data:image/png;base64," or "data:video/webm;base64,")
        std::string b64Data = dataValue;
        size_t commaPos = b64Data.find(',');
        if (commaPos != std::string::npos) {
            b64Data = b64Data.substr(commaPos + 1);
        }

        // Decode base64
        std::string mediaBytes = base64Decode(b64Data);
        if (mediaBytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Failed to decode media data"));
        }

        // Ensure directory exists
        const std::string mediaDir = "/app/images/posts";
        mkdir(mediaDir.c_str(), 0755);

        if (isVideo) {
            // Container hint from the data URL. The generated beam clip
            // is webm; a phone upload is mp4 or quicktime/mov. ffmpeg
            // sniffs content anyway, but an honest extension keeps the
            // temp files readable when something needs debugging.
            std::string srcExt = "webm";
            {
                size_t semi = dataValue.find(';');
                if (semi != std::string::npos && semi > 11) {
                    std::string sub = dataValue.substr(11, semi - 11);  // after "data:video/"
                    if (sub == "quicktime") srcExt = "mov";
                    else if (!sub.empty() && sub.find_first_not_of(
                                 "abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos) {
                        srcExt = sub;
                    }
                }
            }
            std::string srcFile = mediaDir + "/post_" + postId + "_src." + srcExt;
            std::string overlayFile = mediaDir + "/post_" + postId + "_overlay.png";
            std::string mp4File = mediaDir + "/post_" + postId + ".mp4";
            {
                std::ofstream outFile(srcFile, std::ios::binary);
                if (!outFile.is_open()) {
                    return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Failed to write video file"));
                }
                outFile.write(mediaBytes.data(), mediaBytes.size());
                outFile.close();
            }

            // Write the club's text/crest layer, if the client sent one.
            bool hasOverlay = false;
            if (!overlayValue.empty()) {
                std::string ob64 = overlayValue;
                size_t oComma = ob64.find(',');
                if (oComma != std::string::npos) ob64 = ob64.substr(oComma + 1);
                std::string overlayBytes = base64Decode(ob64);
                if (!overlayBytes.empty()) {
                    std::ofstream ov(overlayFile, std::ios::binary);
                    if (ov.is_open()) {
                        ov.write(overlayBytes.data(), overlayBytes.size());
                        ov.close();
                        hasOverlay = true;
                    }
                }
            }

            // The overlay is NOT always square — the card grows to
            // 700px tall for the roster-bearing post types — so the
            // video has to be fitted to whatever the browser actually
            // produced. Hardcoding 1080x1080 here would squash a tall
            // card. Ask ffprobe rather than guessing, and fall back to
            // a square only if it can't tell us.
            int ovW = 1080, ovH = 1080;
            if (hasOverlay) {
                std::string probeCmd = "ffprobe -v error -select_streams v:0 "
                    "-show_entries stream=width,height -of csv=p=0:s=x " + overlayFile + " 2>/dev/null";
                FILE* pipe = popen(probeCmd.c_str(), "r");
                if (pipe) {
                    char buf[64] = {0};
                    if (fgets(buf, sizeof(buf), pipe)) {
                        int w = 0, h = 0;
                        if (sscanf(buf, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
                            ovW = w;
                            ovH = h;
                        }
                    }
                    pclose(pipe);
                }
                // H.264 with yuv420p needs even dimensions.
                if (ovW % 2) ovW--;
                if (ovH % 2) ovH--;
            }

            // Convert to MP4 with ffmpeg (Instagram-compatible).
            std::string ffmpegCmd;
            if (hasOverlay) {
                // The coach's own footage with the club layer burned on.
                // Cover-fit to a 1080 square first so the overlay (which
                // the browser builds at that ratio) lines up whether the
                // clip came in portrait or landscape. overlay's default
                // eof_action=repeat holds the single still frame for the
                // whole clip, so the PNG needs no -loop. Audio is kept
                // here: it is the coach's own video and the sound is
                // usually the point.
                const std::string dims = std::to_string(ovW) + ":" + std::to_string(ovH);
                ffmpegCmd = "ffmpeg -y -i " + srcFile + " -i " + overlayFile +
                    " -filter_complex \"[0:v]scale=" + dims + ":force_original_aspect_ratio=increase,"
                    "crop=" + dims + ",setsar=1[bg];[bg][1:v]overlay=0:0:format=auto\"" +
                    kX264Args +
                    " -movflags +faststart -c:a aac -b:a 128k " + mp4File + " 2>&1";
            } else {
                // The generated clip: its graphics are already burned into
                // every recorded frame, and it carries no audio — the same
                // conversion the scheduler runs on a clip the auto-post job
                // left beside the post (finishGeneratedClip).
                std::string err;
                if (!finishGeneratedClip(postId, srcFile, err)) {
                    return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, err));
                }
                std::string v = "https://footballhome.org/images/posts/post_" + postId + ".mp4";
                std::string i = "https://footballhome.org/images/posts/post_" + postId + ".jpg";
                return Response(HttpStatus::OK,
                    createJSONResponse(true, "Video uploaded and converted",
                        "{\"video_url\":\"" + escapeJson(v) + "\",\"image_url\":\"" + escapeJson(i) +
                        "\",\"media_type\":\"video\"}"));
            }
            std::cout << "🎬 Converting video: " << ffmpegCmd << std::endl;
            int ffResult = system(ffmpegCmd.c_str());
            // Remove temps
            std::remove(srcFile.c_str());
            if (hasOverlay) std::remove(overlayFile.c_str());

            if (ffResult != 0) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "FFmpeg conversion failed"));
            }

            std::string videoFilename = "post_" + postId + ".mp4";
            std::string videoPublicUrl = "https://footballhome.org/images/posts/" + videoFilename;

            // Also save a poster image (first frame)
            std::string posterFile = mediaDir + "/post_" + postId + ".jpg";
            std::string posterCmd = "ffmpeg -y -i " + mp4File +
                " -vframes 1 -q:v 2 " + posterFile + " 2>&1";
            system(posterCmd.c_str());
            std::string imageFilename = "post_" + postId + ".jpg";
            std::string imagePublicUrl = "https://footballhome.org/images/posts/" + imageFilename;

            // Update DB
            db_->query(
                "UPDATE social_posts SET video_path = '" + escapeSql(videoFilename) +
                "', image_path = '" + escapeSql(imageFilename) +
                "', image_url = '" + escapeSql(imagePublicUrl) +
                "', updated_at = NOW() WHERE id = " + postId
            );

            std::cout << "🎬 Video uploaded for post " << postId << ": " << mp4File << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Video uploaded and converted",
                    "{\"video_url\":\"" + escapeJson(videoPublicUrl) +
                    "\",\"image_url\":\"" + escapeJson(imagePublicUrl) +
                    "\",\"media_type\":\"video\"}"));
        } else {
            // Image upload (existing flow)
            std::string filename = "post_" + postId + ".jpg";
            std::string filepath = mediaDir + "/" + filename;
            std::ofstream outFile(filepath, std::ios::binary);
            if (!outFile.is_open()) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "Failed to write image file"));
            }
            outFile.write(mediaBytes.data(), mediaBytes.size());
            outFile.close();

            std::string publicUrl = "https://footballhome.org/images/posts/" + filename;

            db_->query(
                "UPDATE social_posts SET image_path = '" + escapeSql(filename) +
                "', image_url = '" + escapeSql(publicUrl) +
                "', updated_at = NOW() WHERE id = " + postId
            );

            std::cout << "📸 Media uploaded for post " << postId << ": " << filepath << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Media uploaded",
                    "{\"image_url\":\"" + escapeJson(publicUrl) + "\",\"filename\":\"" + escapeJson(filename) + "\",\"media_type\":\"image\"}"));
        }
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

std::string SocialController::httpGet(const std::string& url) {
    // Routed through the shared HttpClient so timeout / redirect / TLS
    // policy live in one place.  Returns body on success or "" on
    // transport failure (logged below).
    HttpClient client;
    auto resp = client.get(url);
    if (!resp.error.empty()) {
        std::cerr << "❌ HttpClient GET failed: " << resp.error
                  << " (url=" << url << ")" << std::endl;
    }
    return resp.body;
}

std::string SocialController::httpPost(const std::string& url, const std::string& postData) {
    // Same wrapper as httpGet — the Meta Graph endpoints we call accept
    // application/x-www-form-urlencoded payloads built upstream.
    std::cout << "🌐 HttpClient POST to: " << url << std::endl;
    HttpClient client;
    auto resp = client.postForm(url, postData);
    if (!resp.error.empty()) {
        std::cerr << "❌ HttpClient POST failed: " << resp.error
                  << " (url=" << url << ")" << std::endl;
    }
    return resp.body;
}

Response SocialController::handlePostToInstagram(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    std::string postId = extractPostIdFromPath(request.getPath());
    if (postId.empty()) {
        return Response(HttpStatus::BAD_REQUEST,
            createJSONResponse(false, "Missing post ID"));
    }
    return publishMatchPost(postId, request.getBody());
}

// The Instagram publish of one game post (social_posts row), request-free so the
// scheduler can call it too (mig 5352/5353: game posts that publish on their own).
// body = the collaborator picks ({} → the default_on handles).
Response SocialController::publishMatchPost(const std::string& postId, const std::string& body) {
    try {
        // Get post from DB
        pqxx::result result = db_->query(
            "SELECT sp.*, spt.name as post_type "
            "FROM social_posts sp "
            "JOIN social_post_types spt ON spt.id = sp.post_type_id "
            "WHERE sp.id = " + postId
        );

        if (result.empty()) {
            return Response(HttpStatus::NOT_FOUND,
                createJSONResponse(false, "Post not found"));
        }

        const auto& row = result[0];
        std::string imageUrl = row["image_url"].is_null() ? "" : row["image_url"].c_str();
        std::string videoPath = row["video_path"].is_null() ? "" : row["video_path"].c_str();
        std::string videoUrl = videoPath.empty() ? "" : ("https://footballhome.org/images/posts/" + videoPath);
        std::string caption = row["caption"].is_null() ? "" : row["caption"].c_str();
        std::string mediaType = videoPath.empty() ? "image" : "video";

        if (mediaType == "video" && videoUrl.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "No video uploaded for this post. Upload media first."));
        }
        if (mediaType == "image" && imageUrl.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "No image uploaded for this post. Upload media first."));
        }

        // Get Instagram credentials from environment
        const char* accessToken = std::getenv("INSTAGRAM_ACCESS_TOKEN");
        const char* userId = std::getenv("INSTAGRAM_USER_ID");
        if (!accessToken || std::string(accessToken).empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "INSTAGRAM_ACCESS_TOKEN not configured"));
        }
        std::string igUserId = userId ? std::string(userId) : "26233831926285183";
        std::string igToken(accessToken);
        std::string apiBase = "https://graph.instagram.com/v21.0";

        // Mark as publishing
        db_->query(
            "UPDATE social_posts SET status = 'publishing', updated_at = NOW() "
            "WHERE id = " + postId
        );

        // Step 1: Create media container (URL-encode values for form POST)
        std::string createUrl = apiBase + "/" + igUserId + "/media";
        std::string createData;
        if (mediaType == "video") {
            // Instagram Reels API
            createData = "media_type=REELS"
                "&video_url=" + HttpClient::urlEncode(videoUrl) +
                "&caption=" + HttpClient::urlEncode(caption) +
                "&access_token=" + HttpClient::urlEncode(igToken);
            std::cout << "📤 Instagram: Creating REELS container for post " << postId << std::endl;
        } else {
            createData = "image_url=" + HttpClient::urlEncode(imageUrl) +
                "&caption=" + HttpClient::urlEncode(caption) +
                "&access_token=" + HttpClient::urlEncode(igToken);
            std::cout << "📤 Instagram: Creating image container for post " << postId << std::endl;
        }
        const std::string collab = collaboratorsParam(body);
        std::string createResponse = createContainer(createUrl, createData, collab);
        std::cout << "📤 Instagram create response: " << createResponse << std::endl;

        std::string creationId = extractJsonField(createResponse, "id");
        if (creationId.empty()) {
            // Check for error
            std::string errorMsg = extractJsonField(createResponse, "message");
            if (errorMsg.empty()) errorMsg = "Failed to create media container";
            db_->query(
                "UPDATE social_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + postId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        // Step 1.5: Poll for media container to be ready (Instagram needs processing time)
        // Video (Reels) takes longer to process — use more attempts with longer interval
        int maxAttempts = (mediaType == "video") ? 30 : 10;
        int pollInterval = (mediaType == "video") ? 5 : 3;
        bool containerReady = false;
        std::string statusUrl = apiBase + "/" + creationId + "?fields=status_code&access_token=" + igToken;
        for (int attempt = 0; attempt < maxAttempts; attempt++) {
            std::this_thread::sleep_for(std::chrono::seconds(pollInterval));
            std::string statusResp = httpGet(statusUrl);
            std::string statusCode = extractJsonField(statusResp, "status_code");
            std::cout << "📤 Instagram: Container status (attempt " << attempt+1 << "/" << maxAttempts << "): " << statusCode << std::endl;
            if (statusCode == "FINISHED") {
                containerReady = true;
                break;
            }
            if (statusCode == "ERROR") {
                break;
            }
        }

        if (!containerReady && mediaType == "video" && !imageUrl.empty()) {
            std::cout << "⚠️ Instagram: Video processing failed/timed out, falling back to image for post " << postId << std::endl;

            std::string fallbackCreateData = "image_url=" + HttpClient::urlEncode(imageUrl) +
                "&caption=" + HttpClient::urlEncode(caption) +
                "&access_token=" + HttpClient::urlEncode(igToken);

            std::string fallbackCreateResp = createContainer(createUrl, fallbackCreateData, collab);
            std::string fallbackCreationId = extractJsonField(fallbackCreateResp, "id");
            if (fallbackCreationId.empty()) {
                std::string fallbackErr = extractJsonField(fallbackCreateResp, "message");
                if (fallbackErr.empty()) fallbackErr = "Instagram media processing failed";
                db_->query("UPDATE social_posts SET status = 'error', error_message = '" + escapeSql(fallbackErr) + "', updated_at = NOW() WHERE id = " + postId);
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, fallbackErr));
            }

            std::string fallbackPublishData = "creation_id=" + fallbackCreationId + "&access_token=" + igToken;
            std::string fallbackPublishResp = httpPost(apiBase + "/" + igUserId + "/media_publish", fallbackPublishData);
            std::string fallbackMediaId = extractJsonField(fallbackPublishResp, "id");
            if (fallbackMediaId.empty()) {
                std::string fallbackErr = extractJsonField(fallbackPublishResp, "message");
                if (fallbackErr.empty()) fallbackErr = "Instagram media processing failed";
                db_->query("UPDATE social_posts SET status = 'error', error_message = '" + escapeSql(fallbackErr) + "', updated_at = NOW() WHERE id = " + postId);
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, fallbackErr));
            }

            db_->query(
                "UPDATE social_posts SET status = 'posted', external_media_id = '" +
                escapeSql(fallbackMediaId) + "', posted_at = NOW(), error_message = NULL, "
                "updated_at = NOW() WHERE id = " + postId
            );

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Posted to Instagram (image fallback)!",
                    "{\"media_id\":\"" + escapeJson(fallbackMediaId) + "\",\"fallback\":true}"));
        }

        // Step 2: Publish the container
        std::string publishUrl = apiBase + "/" + igUserId + "/media_publish";
        std::string publishData = "creation_id=" + creationId +
            "&access_token=" + igToken;

        std::cout << "📤 Instagram: Publishing container " << creationId << std::endl;
        std::string publishResponse = httpPost(publishUrl, publishData);
        std::cout << "📤 Instagram publish response: " << publishResponse << std::endl;

        std::string mediaId = extractJsonField(publishResponse, "id");
        if (mediaId.empty()) {
            std::string errorMsg = extractJsonField(publishResponse, "message");

            if (mediaType == "video" && !imageUrl.empty()) {
                std::cout << "⚠️ Instagram: Video publish failed, retrying as image for post " << postId << std::endl;
                std::string fallbackCreateData = "image_url=" + HttpClient::urlEncode(imageUrl) +
                    "&caption=" + HttpClient::urlEncode(caption) +
                    "&access_token=" + HttpClient::urlEncode(igToken);

                std::string fallbackCreateResp = createContainer(createUrl, fallbackCreateData, collab);
                std::string fallbackCreationId = extractJsonField(fallbackCreateResp, "id");
                if (!fallbackCreationId.empty()) {
                    std::string fallbackPublishData = "creation_id=" + fallbackCreationId + "&access_token=" + igToken;
                    std::string fallbackPublishResp = httpPost(publishUrl, fallbackPublishData);
                    std::string fallbackMediaId = extractJsonField(fallbackPublishResp, "id");
                    if (!fallbackMediaId.empty()) {
                        db_->query(
                            "UPDATE social_posts SET status = 'posted', external_media_id = '" +
                            escapeSql(fallbackMediaId) + "', posted_at = NOW(), error_message = NULL, "
                            "updated_at = NOW() WHERE id = " + postId
                        );
                        return Response(HttpStatus::OK,
                            createJSONResponse(true, "Posted to Instagram (image fallback)!",
                                "{\"media_id\":\"" + escapeJson(fallbackMediaId) + "\",\"fallback\":true}"));
                    }
                }
            }

            if (errorMsg.empty()) errorMsg = "Failed to publish to Instagram";
            db_->query(
                "UPDATE social_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + postId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        // Success - update DB
        db_->query(
            "UPDATE social_posts SET status = 'posted', external_media_id = '" +
            escapeSql(mediaId) + "', posted_at = NOW(), error_message = NULL, "
            "updated_at = NOW() WHERE id = " + postId
        );

        std::cout << "✅ Instagram: Post " << postId << " published! Media ID: " << mediaId << std::endl;

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Posted to Instagram!",
                "{\"media_id\":\"" + escapeJson(mediaId) + "\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Schedule Templates ----------

Response SocialController::handleGetScheduleTemplates(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string teamId = extractTeamIdFromPath(request.getPath());
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        std::string query = R"(
            SELECT
                spt.id as post_type_id,
                spt.name as post_type,
                spt.display_name,
                spt.sort_order,
                sst.id as template_id,
                COALESCE(sst.days_before, 0) as days_before,
                COALESCE(sst.post_time::text, '10:00') as post_time,
                COALESCE(sst.enabled, false) as enabled
            FROM social_post_types spt
            LEFT JOIN social_schedule_templates sst ON sst.post_type_id = spt.id
                AND sst.team_id = )" + quotedTeamId + R"(
                AND sst.platform = 'instagram'
            ORDER BY spt.sort_order
        )";

        pqxx::result result = db_->query(query);

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"post_type_id\":" << row["post_type_id"].as<int>() << ",";
            json << "\"post_type\":\"" << escapeJson(row["post_type"].c_str()) << "\",";
            json << "\"display_name\":\"" << escapeJson(row["display_name"].c_str()) << "\",";
            json << "\"sort_order\":" << row["sort_order"].as<int>() << ",";
            json << "\"template_id\":" << (row["template_id"].is_null() ? "null" : std::to_string(row["template_id"].as<int>())) << ",";
            json << "\"days_before\":" << row["days_before"].as<int>() << ",";
            json << "\"post_time\":\"" << escapeJson(row["post_time"].c_str()) << "\",";
            json << "\"enabled\":" << (row["enabled"].as<bool>() ? "true" : "false");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Schedule templates", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleSaveScheduleTemplates(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string teamId = extractTeamIdFromPath(request.getPath());
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        // Expect JSON array: [{post_type_id, days_before, post_time, enabled}, ...]
        // Parse manually since we don't have nlohmann/json in this controller pattern.
        // We'll accept individual fields for simplicity:
        std::string body = request.getBody();
        std::string postTypeId = extractJsonField(body, "post_type_id");
        std::string daysBefore = extractJsonField(body, "days_before");
        std::string postTime = extractJsonField(body, "post_time");
        std::string enabled = extractJsonField(body, "enabled");

        if (postTypeId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "post_type_id is required"));
        }

        if (daysBefore.empty()) daysBefore = "0";
        if (postTime.empty()) postTime = "10:00";
        if (enabled.empty()) enabled = "true";

        std::string query = R"(
            INSERT INTO social_schedule_templates (team_id, post_type_id, platform, days_before, post_time, enabled)
            VALUES ()" + quotedTeamId + ", " + postTypeId + R"(, 'instagram', )" + daysBefore + R"(, ')" + escapeSql(postTime) + R"(', )" + enabled + R"()
            ON CONFLICT (team_id, post_type_id, platform)
            DO UPDATE SET
                days_before = EXCLUDED.days_before,
                post_time = EXCLUDED.post_time,
                enabled = EXCLUDED.enabled,
                updated_at = NOW()
            RETURNING id
        )";

        pqxx::result result = db_->query(query);

        return Response(HttpStatus::OK, createJSONResponse(true, "Schedule template saved"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleApplySchedule(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string path = request.getPath();
        std::string matchId = extractMatchIdFromPath(path);
        std::string teamId = extractTeamIdFromPath(path);
        std::string quotedMatchId = "'" + escapeSql(matchId) + "'";
        std::string quotedTeamId = "'" + escapeSql(teamId) + "'";

        // Get match date
        pqxx::result matchResult = db_->query(
            "SELECT match_date, match_time FROM matches WHERE id = " + quotedMatchId
        );

        if (matchResult.empty()) {
            return Response(HttpStatus::NOT_FOUND,
                createJSONResponse(false, "Match not found"));
        }

        std::string matchDate = matchResult[0]["match_date"].c_str();

        // Get enabled templates for this team
        std::string query = R"(
            SELECT sst.post_type_id, sst.days_before, sst.post_time
            FROM social_schedule_templates sst
                        WHERE sst.team_id = )" + quotedTeamId + R"(
              AND sst.platform = 'instagram'
              AND sst.enabled = true
        )";

        pqxx::result templates = db_->query(query);

        int created = 0;
        for (const auto& row : templates) {
            int postTypeId = row["post_type_id"].as<int>();
            int daysBefore = row["days_before"].as<int>();
            std::string postTime = row["post_time"].c_str();

            // Calculate scheduled_at: match_date - days_before + post_time
            std::string insertQuery = R"(
                INSERT INTO social_posts (match_id, team_id, post_type_id, platform, status, scheduled_at)
                VALUES ()" + quotedMatchId + ", " + quotedTeamId + ", " + std::to_string(postTypeId) + R"(, 'instagram', 'scheduled',
                    (')" + matchDate + R"('::date - interval ')" + std::to_string(daysBefore) + R"( days')::date + ')" + escapeSql(postTime) + R"('::time
                )
                ON CONFLICT (match_id, team_id, post_type_id, platform)
                DO UPDATE SET
                    scheduled_at = EXCLUDED.scheduled_at,
                    status = CASE WHEN social_posts.status = 'posted' THEN 'posted' ELSE 'scheduled' END,
                    updated_at = NOW()
            )";

            db_->query(insertQuery);
            created++;
        }

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Schedule applied: " + std::to_string(created) + " posts scheduled"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Holiday Posts ----------

std::string SocialController::extractHolidayIdFromPath(const std::string& path) {
    std::regex r(R"(/api/social/holidays/(\d+))");
    std::smatch m;
    if (std::regex_search(path, m, r)) {
        return m[1].str();
    }
    return "";
}

Response SocialController::handleGetHolidayPosts(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        pqxx::result result = db_->query(
            "SELECT id, holiday_name, holiday_date, caption, image_path, image_url, "
            "status, scheduled_at, posted_at, external_media_id, error_message, "
            "created_at, updated_at "
            "FROM holiday_posts ORDER BY holiday_date DESC"
        );

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"id\":" << row["id"].as<int>() << ",";
            json << "\"holiday_name\":\"" << escapeJson(row["holiday_name"].c_str()) << "\",";
            json << "\"holiday_date\":\"" << row["holiday_date"].c_str() << "\",";
            json << "\"caption\":" << (row["caption"].is_null() ? "null" : "\"" + escapeJson(row["caption"].c_str()) + "\"") << ",";
            json << "\"image_path\":" << (row["image_path"].is_null() ? "null" : "\"" + escapeJson(row["image_path"].c_str()) + "\"") << ",";
            json << "\"image_url\":" << (row["image_url"].is_null() ? "null" : "\"" + escapeJson(row["image_url"].c_str()) + "\"") << ",";
            json << "\"status\":\"" << escapeJson(row["status"].c_str()) << "\",";
            json << "\"scheduled_at\":" << (row["scheduled_at"].is_null() ? "null" : "\"" + std::string(row["scheduled_at"].c_str()) + "\"") << ",";
            json << "\"posted_at\":" << (row["posted_at"].is_null() ? "null" : "\"" + std::string(row["posted_at"].c_str()) + "\"") << ",";
            json << "\"external_media_id\":" << (row["external_media_id"].is_null() ? "null" : "\"" + escapeJson(row["external_media_id"].c_str()) + "\"") << ",";
            json << "\"error_message\":" << (row["error_message"].is_null() ? "null" : "\"" + escapeJson(row["error_message"].c_str()) + "\"");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Holiday posts", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleSaveHolidayPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string body = request.getBody();
        std::string holidayName = extractJsonField(body, "holiday_name");
        std::string holidayDate = extractJsonField(body, "holiday_date");
        std::string caption = extractJsonField(body, "caption");
        std::string status = extractJsonField(body, "status");
        std::string scheduledAt = extractJsonField(body, "scheduled_at");

        if (holidayName.empty() || holidayDate.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "holiday_name and holiday_date are required"));
        }

        if (status.empty()) status = "draft";

        std::string query = R"(
            INSERT INTO holiday_posts (holiday_name, holiday_date, caption, status, scheduled_at)
            VALUES (')" + escapeSql(holidayName) + "', '" + escapeSql(holidayDate) + R"(',
                )" + (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + R"(,
                ')" + escapeSql(status) + R"(',
                )" + (scheduledAt.empty() ? "NULL" : "'" + escapeSql(scheduledAt) + "'") + R"()
            ON CONFLICT (holiday_name, holiday_date)
            DO UPDATE SET
                caption = EXCLUDED.caption,
                status = EXCLUDED.status,
                scheduled_at = EXCLUDED.scheduled_at,
                updated_at = NOW()
            RETURNING id
        )";

        pqxx::result result = db_->query(query);

        if (!result.empty()) {
            int id = result[0]["id"].as<int>();
            return Response(HttpStatus::OK,
                createJSONResponse(true, "Holiday post saved", "{\"id\":" + std::to_string(id) + "}"));
        }

        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, "Failed to save holiday post"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleUploadHolidayMedia(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string holidayId = extractHolidayIdFromPath(request.getPath());
        if (holidayId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing holiday ID"));
        }

        std::string body = request.getBody();

        size_t keyPos = body.find("\"data\"");
        if (keyPos == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing 'data' field"));
        }
        size_t colonPos = body.find(':', keyPos + 6);
        size_t quoteStart = body.find('"', colonPos + 1);
        size_t quoteEnd = body.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Invalid data format"));
        }
        std::string dataValue = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);

        std::string b64Data = dataValue;
        size_t commaPos = b64Data.find(',');
        if (commaPos != std::string::npos) {
            b64Data = b64Data.substr(commaPos + 1);
        }

        std::string imageBytes = base64Decode(b64Data);
        if (imageBytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Failed to decode image data"));
        }

        const std::string imageDir = "/app/images/posts";
        mkdir(imageDir.c_str(), 0755);

        std::string filename = "holiday_" + holidayId + ".jpg";
        std::string filepath = imageDir + "/" + filename;
        std::ofstream outFile(filepath, std::ios::binary);
        if (!outFile.is_open()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "Failed to write image file"));
        }
        outFile.write(imageBytes.data(), imageBytes.size());
        outFile.close();

        std::string publicUrl = "https://footballhome.org/images/posts/" + filename;

        db_->query(
            "UPDATE holiday_posts SET image_path = '" + escapeSql(filename) +
            "', image_url = '" + escapeSql(publicUrl) +
            "', updated_at = NOW() WHERE id = " + holidayId
        );

        std::cout << "📸 Holiday media uploaded for " << holidayId << ": " << filepath << std::endl;

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Media uploaded",
                "{\"image_url\":\"" + escapeJson(publicUrl) + "\",\"filename\":\"" + escapeJson(filename) + "\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handlePublishHolidayPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string holidayId = extractHolidayIdFromPath(request.getPath());
        if (holidayId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing holiday ID"));
        }

        pqxx::result result = db_->query(
            "SELECT * FROM holiday_posts WHERE id = " + holidayId
        );

        if (result.empty()) {
            return Response(HttpStatus::NOT_FOUND,
                createJSONResponse(false, "Holiday post not found"));
        }

        const auto& row = result[0];
        std::string imageUrl = row["image_url"].is_null() ? "" : row["image_url"].c_str();
        std::string caption = row["caption"].is_null() ? "" : row["caption"].c_str();

        if (imageUrl.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "No image uploaded. Upload media first."));
        }

        const char* accessToken = std::getenv("INSTAGRAM_ACCESS_TOKEN");
        const char* userId = std::getenv("INSTAGRAM_USER_ID");
        if (!accessToken || std::string(accessToken).empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "INSTAGRAM_ACCESS_TOKEN not configured"));
        }
        std::string igUserId = userId ? std::string(userId) : "26233831926285183";
        std::string igToken(accessToken);
        std::string apiBase = "https://graph.instagram.com/v21.0";

        db_->query(
            "UPDATE holiday_posts SET status = 'publishing', updated_at = NOW() "
            "WHERE id = " + holidayId
        );

        // Step 1: Create media container (URL-encode values for form POST)
        std::string createUrl = apiBase + "/" + igUserId + "/media";
        std::string createData = "image_url=" + HttpClient::urlEncode(imageUrl) +
            "&caption=" + HttpClient::urlEncode(caption) +
            "&access_token=" + HttpClient::urlEncode(igToken);

        std::cout << "📤 Instagram: Creating media container for holiday " << holidayId << std::endl;
        std::string createResponse = createContainer(createUrl, createData, collaboratorsParam(request.getBody()));
        std::cout << "📤 Instagram create response: " << createResponse << std::endl;

        std::string creationId = extractJsonField(createResponse, "id");
        if (creationId.empty()) {
            std::string errorMsg = extractJsonField(createResponse, "message");
            if (errorMsg.empty()) errorMsg = "Failed to create media container";
            db_->query(
                "UPDATE holiday_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + holidayId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        // Step 1.5: Poll for media container to be ready (Instagram needs processing time)
        std::string statusUrl = apiBase + "/" + creationId + "?fields=status_code&access_token=" + igToken;
        for (int attempt = 0; attempt < 10; attempt++) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            std::string statusResp = httpGet(statusUrl);
            std::string statusCode = extractJsonField(statusResp, "status_code");
            std::cout << "📤 Instagram: Container status (attempt " << attempt+1 << "): " << statusCode << std::endl;
            if (statusCode == "FINISHED") break;
            if (statusCode == "ERROR") {
                db_->query("UPDATE holiday_posts SET status = 'error', error_message = 'Instagram media processing failed', updated_at = NOW() WHERE id = " + holidayId);
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Instagram media processing failed"));
            }
        }

        // Step 2: Publish the container
        std::string publishUrl = apiBase + "/" + igUserId + "/media_publish";
        std::string publishData = "creation_id=" + creationId +
            "&access_token=" + igToken;

        std::cout << "📤 Instagram: Publishing holiday container " << creationId << std::endl;
        std::string publishResponse = httpPost(publishUrl, publishData);
        std::cout << "📤 Instagram publish response: " << publishResponse << std::endl;

        std::string mediaId = extractJsonField(publishResponse, "id");
        if (mediaId.empty()) {
            std::string errorMsg = extractJsonField(publishResponse, "message");
            if (errorMsg.empty()) errorMsg = "Failed to publish to Instagram";
            db_->query(
                "UPDATE holiday_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + holidayId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        // Success
        db_->query(
            "UPDATE holiday_posts SET status = 'posted', external_media_id = '" +
            escapeSql(mediaId) + "', posted_at = NOW(), error_message = NULL, "
            "updated_at = NOW() WHERE id = " + holidayId
        );

        std::cout << "✅ Instagram: Holiday " << holidayId << " published! Media ID: " << mediaId << std::endl;

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Posted to Instagram!",
                "{\"media_id\":\"" + escapeJson(mediaId) + "\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Promotional Posts ----------

std::string SocialController::extractPromoIdFromPath(const std::string& path) {
    std::regex r(R"(/api/social/promos/(\d+))");
    std::smatch m;
    if (std::regex_search(path, m, r)) {
        return m[1].str();
    }
    return "";
}

Response SocialController::handleGetPromoPosts(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        ensurePromotionalPostsSchema();

        pqxx::result result = db_->query(
            "SELECT id, title, caption, image_path, image_url, "
            "status, scheduled_at, posted_at, external_media_id, error_message, "
            "heading, subheading, body_lines, footer, overlay_logos, overlay_text, "
            "created_at, updated_at "
            "FROM promotional_posts ORDER BY created_at DESC"
        );

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"id\":" << row["id"].as<int>() << ",";
            json << "\"title\":\"" << escapeJson(row["title"].c_str()) << "\",";
            json << "\"caption\":" << (row["caption"].is_null() ? "null" : "\"" + escapeJson(row["caption"].c_str()) + "\"") << ",";
            json << "\"image_path\":" << (row["image_path"].is_null() ? "null" : "\"" + escapeJson(row["image_path"].c_str()) + "\"") << ",";
            json << "\"image_url\":" << (row["image_url"].is_null() ? "null" : "\"" + escapeJson(row["image_url"].c_str()) + "\"") << ",";
            json << "\"status\":\"" << escapeJson(row["status"].c_str()) << "\",";
            json << "\"scheduled_at\":" << (row["scheduled_at"].is_null() ? "null" : "\"" + std::string(row["scheduled_at"].c_str()) + "\"") << ",";
            json << "\"posted_at\":" << (row["posted_at"].is_null() ? "null" : "\"" + std::string(row["posted_at"].c_str()) + "\"") << ",";
            json << "\"external_media_id\":" << (row["external_media_id"].is_null() ? "null" : "\"" + escapeJson(row["external_media_id"].c_str()) + "\"") << ",";
            json << "\"error_message\":" << (row["error_message"].is_null() ? "null" : "\"" + escapeJson(row["error_message"].c_str()) + "\"") << ",";
            json << "\"heading\":" << (row["heading"].is_null() ? "null" : "\"" + escapeJson(row["heading"].c_str()) + "\"") << ",";
            json << "\"subheading\":" << (row["subheading"].is_null() ? "null" : "\"" + escapeJson(row["subheading"].c_str()) + "\"") << ",";
            json << "\"body_lines\":" << (row["body_lines"].is_null() ? "null" : "\"" + escapeJson(row["body_lines"].c_str()) + "\"") << ",";
            json << "\"footer\":" << (row["footer"].is_null() ? "null" : "\"" + escapeJson(row["footer"].c_str()) + "\"") << ",";
            json << "\"overlay_logos\":" << (row["overlay_logos"].is_null() ? "null" : "\"" + escapeJson(row["overlay_logos"].c_str()) + "\"") << ",";
            json << "\"overlay_text\":" << (row["overlay_text"].is_null() ? "null" : "\"" + escapeJson(row["overlay_text"].c_str()) + "\"");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Promotional posts", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleSavePromoPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        ensurePromotionalPostsSchema();

        std::string body = request.getBody();
        std::string title = extractJsonField(body, "title");
        std::string caption = extractJsonField(body, "caption");
        std::string status = extractJsonField(body, "status");
        std::string scheduledAt = extractJsonField(body, "scheduled_at");
        std::string id = extractJsonField(body, "id");
        std::string heading = extractJsonField(body, "heading");
        std::string subheading = extractJsonField(body, "subheading");
        std::string bodyLines = extractJsonField(body, "body_lines");
        std::string footer = extractJsonField(body, "footer");
        std::string overlayLogos = extractJsonField(body, "overlay_logos");
        std::string overlayText = extractJsonField(body, "overlay_text");

        if (title.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "title is required"));
        }

        if (status.empty()) status = "draft";

        std::string query;
        if (!id.empty()) {
            query = "UPDATE promotional_posts SET "
                "title = '" + escapeSql(title) + "', "
                "caption = " + (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + ", "
                "status = '" + escapeSql(status) + "', "
                "scheduled_at = " + (scheduledAt.empty() ? "NULL" : "'" + escapeSql(scheduledAt) + "'") + ", "
                "heading = " + (heading.empty() ? "NULL" : "'" + escapeSql(heading) + "'") + ", "
                "subheading = " + (subheading.empty() ? "NULL" : "'" + escapeSql(subheading) + "'") + ", "
                "body_lines = " + (bodyLines.empty() ? "NULL" : "'" + escapeSql(bodyLines) + "'") + ", "
                "footer = " + (footer.empty() ? "NULL" : "'" + escapeSql(footer) + "'") + ", "
                "overlay_logos = " + (overlayLogos.empty() ? "NULL" : "'" + escapeSql(overlayLogos) + "'") + ", "
                "overlay_text = " + (overlayText.empty() ? "NULL" : "'" + escapeSql(overlayText) + "'") + ", "
                "updated_at = NOW() "
                "WHERE id = " + escapeSql(id) + " RETURNING id";
        } else {
            query = "INSERT INTO promotional_posts (title, caption, status, scheduled_at, heading, subheading, body_lines, footer, overlay_logos, overlay_text) "
                "VALUES ('" + escapeSql(title) + "', " +
                (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + ", '" +
                escapeSql(status) + "', " +
                (scheduledAt.empty() ? "NULL" : "'" + escapeSql(scheduledAt) + "'") + ", " +
                (heading.empty() ? "NULL" : "'" + escapeSql(heading) + "'") + ", " +
                (subheading.empty() ? "NULL" : "'" + escapeSql(subheading) + "'") + ", " +
                (bodyLines.empty() ? "NULL" : "'" + escapeSql(bodyLines) + "'") + ", " +
                (footer.empty() ? "NULL" : "'" + escapeSql(footer) + "'") + ", " +
                (overlayLogos.empty() ? "NULL" : "'" + escapeSql(overlayLogos) + "'") + ", " +
                (overlayText.empty() ? "NULL" : "'" + escapeSql(overlayText) + "'") +
                ") RETURNING id";
        }

        pqxx::result result = db_->query(query);

        if (!result.empty()) {
            int newId = result[0]["id"].as<int>();
            return Response(HttpStatus::OK,
                createJSONResponse(true, "Promotional post saved", "{\"id\":" + std::to_string(newId) + "}"));
        }

        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, "Failed to save promotional post"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleUploadPromoMedia(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        ensurePromotionalPostsSchema();

        std::string promoId = extractPromoIdFromPath(request.getPath());
        if (promoId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing promo ID"));
        }

        std::string body = request.getBody();

        size_t keyPos = body.find("\"data\"");
        if (keyPos == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing 'data' field"));
        }
        size_t colonPos = body.find(':', keyPos + 6);
        size_t quoteStart = body.find('"', colonPos + 1);
        size_t quoteEnd = body.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Invalid data format"));
        }
        std::string dataValue = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);

        // Detect media type from data URL prefix
        bool isVideo = (dataValue.find("data:video/") == 0);

        std::string b64Data = dataValue;
        size_t commaPos = b64Data.find(',');
        if (commaPos != std::string::npos) {
            b64Data = b64Data.substr(commaPos + 1);
        }

        std::string mediaBytes = base64Decode(b64Data);
        if (mediaBytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Failed to decode media data"));
        }

        const std::string mediaDir = "/app/images/posts";
        mkdir(mediaDir.c_str(), 0755);

        if (isVideo) {
            std::string webmFile = mediaDir + "/promo_" + promoId + ".webm";
            std::string mp4File  = mediaDir + "/promo_" + promoId + ".mp4";
            {
                std::ofstream outFile(webmFile, std::ios::binary);
                if (!outFile.is_open()) {
                    return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Failed to write video file"));
                }
                outFile.write(mediaBytes.data(), mediaBytes.size());
                outFile.close();
            }

            std::string ffmpegCmd = "ffmpeg -y -i " + webmFile +
                kX264Args +
                " -movflags +faststart -an " + mp4File + " 2>&1";
            std::cout << "🎬 Converting promo video: " << ffmpegCmd << std::endl;
            int ffResult = system(ffmpegCmd.c_str());
            std::remove(webmFile.c_str());

            if (ffResult != 0) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "FFmpeg conversion failed"));
            }

            std::string videoFilename = "promo_" + promoId + ".mp4";
            std::string videoPublicUrl = "https://footballhome.org/images/posts/" + videoFilename;

            // Generate poster image (first frame) for preview
            std::string posterFile = mediaDir + "/promo_" + promoId + ".jpg";
            std::string posterCmd = "ffmpeg -y -i " + mp4File +
                " -vframes 1 -q:v 2 " + posterFile + " 2>&1";
            system(posterCmd.c_str());
            std::string imageFilename = "promo_" + promoId + ".jpg";
            std::string imagePublicUrl = "https://footballhome.org/images/posts/" + imageFilename;

            db_->query(
                "UPDATE promotional_posts SET video_path = '" + escapeSql(videoFilename) +
                "', image_path = '" + escapeSql(imageFilename) +
                "', image_url = '" + escapeSql(imagePublicUrl) +
                "', updated_at = NOW() WHERE id = " + promoId
            );

            std::cout << "🎬 Promo video uploaded for " << promoId << ": " << mp4File << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Video uploaded and converted",
                    "{\"video_url\":\"" + escapeJson(videoPublicUrl) +
                    "\",\"image_url\":\"" + escapeJson(imagePublicUrl) +
                    "\",\"media_type\":\"video\"}"));
        } else {
            std::string filename = "promo_" + promoId + ".jpg";
            std::string filepath = mediaDir + "/" + filename;
            std::ofstream outFile(filepath, std::ios::binary);
            if (!outFile.is_open()) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "Failed to write image file"));
            }
            outFile.write(mediaBytes.data(), mediaBytes.size());
            outFile.close();

            std::string publicUrl = "https://footballhome.org/images/posts/" + filename;

            db_->query(
                "UPDATE promotional_posts SET image_path = '" + escapeSql(filename) +
                "', image_url = '" + escapeSql(publicUrl) +
                "', updated_at = NOW() WHERE id = " + promoId
            );

            std::cout << "📸 Promo media uploaded for " << promoId << ": " << filepath << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Media uploaded",
                    "{\"image_url\":\"" + escapeJson(publicUrl) + "\",\"filename\":\"" + escapeJson(filename) + "\",\"media_type\":\"image\"}"));
        }
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handlePublishPromoPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        ensurePromotionalPostsSchema();

        std::string promoId = extractPromoIdFromPath(request.getPath());
        if (promoId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing promo ID"));
        }

        std::string errorMsg;
        bool ok = publishPromoById(promoId, errorMsg, request.getBody());
        if (!ok) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Posted to Instagram!"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

bool SocialController::publishPromoById(const std::string& promoId, std::string& errorOut, const std::string& body) {
    ensurePromotionalPostsSchema();

    pqxx::result result = db_->query(
        "SELECT * FROM promotional_posts WHERE id = " + escapeSql(promoId)
    );

    if (result.empty()) {
        errorOut = "Promotional post not found";
        return false;
    }

    const auto& row = result[0];
    std::string imageUrl  = row["image_url"].is_null()  ? "" : row["image_url"].c_str();
    std::string videoPath = row["video_path"].is_null() ? "" : row["video_path"].c_str();
    std::string videoUrl  = videoPath.empty() ? "" : ("https://footballhome.org/images/posts/" + videoPath);
    std::string caption   = row["caption"].is_null()   ? "" : row["caption"].c_str();
    bool isVideo = !videoPath.empty();

    if (imageUrl.empty() && videoUrl.empty()) {
        errorOut = "No media uploaded. Upload media first.";
        return false;
    }

    const char* accessToken = std::getenv("INSTAGRAM_ACCESS_TOKEN");
    const char* userId = std::getenv("INSTAGRAM_USER_ID");
    if (!accessToken || std::string(accessToken).empty()) {
        errorOut = "INSTAGRAM_ACCESS_TOKEN not configured";
        return false;
    }
    std::string igUserId = userId ? std::string(userId) : "26233831926285183";
    std::string igToken(accessToken);
    std::string apiBase = "https://graph.instagram.com/v21.0";

    db_->query(
        "UPDATE promotional_posts SET status = 'publishing', updated_at = NOW() "
        "WHERE id = " + escapeSql(promoId)
    );

    std::string createUrl = apiBase + "/" + igUserId + "/media";
    std::string createData;
    if (isVideo) {
        createData = "media_type=REELS"
            "&video_url=" + HttpClient::urlEncode(videoUrl) +
            "&caption=" + HttpClient::urlEncode(caption) +
            "&access_token=" + HttpClient::urlEncode(igToken);
    } else {
        createData = "image_url=" + HttpClient::urlEncode(imageUrl) +
            "&caption=" + HttpClient::urlEncode(caption) +
            "&access_token=" + HttpClient::urlEncode(igToken);
    }

    std::cout << "📤 Instagram: Creating media container for promo " << promoId << std::endl;
    std::string createResponse = createContainer(createUrl, createData, collaboratorsParam(body));
    std::cout << "📤 Instagram create response: " << createResponse << std::endl;

    std::string creationId = extractJsonField(createResponse, "id");
    if (creationId.empty()) {
        errorOut = extractJsonField(createResponse, "message");
        if (errorOut.empty()) errorOut = "Failed to create media container";
        db_->query(
            "UPDATE promotional_posts SET status = 'error', error_message = '" +
            escapeSql(errorOut) + "', updated_at = NOW() WHERE id = " + escapeSql(promoId)
        );
        return false;
    }

    std::string statusUrl = apiBase + "/" + creationId + "?fields=status_code&access_token=" + igToken;
    int maxAttempts  = isVideo ? 30 : 10;
    int pollInterval = isVideo ? 5  : 3;
    for (int attempt = 0; attempt < maxAttempts; attempt++) {
        std::this_thread::sleep_for(std::chrono::seconds(pollInterval));
        std::string statusResp = httpGet(statusUrl);
        std::string statusCode = extractJsonField(statusResp, "status_code");
        std::cout << "📤 Instagram: Container status (attempt " << attempt+1 << "): " << statusCode << std::endl;
        if (statusCode == "FINISHED") break;
        if (statusCode == "ERROR") {
            errorOut = "Instagram media processing failed";
            db_->query("UPDATE promotional_posts SET status = 'error', error_message = 'Instagram media processing failed', updated_at = NOW() WHERE id = " + escapeSql(promoId));
            return false;
        }
    }

    std::string publishUrl = apiBase + "/" + igUserId + "/media_publish";
    std::string publishData = "creation_id=" + creationId +
        "&access_token=" + igToken;

    std::cout << "📤 Instagram: Publishing promo container " << creationId << std::endl;
    std::string publishResponse = httpPost(publishUrl, publishData);
    std::cout << "📤 Instagram publish response: " << publishResponse << std::endl;

    std::string mediaId = extractJsonField(publishResponse, "id");
    if (mediaId.empty()) {
        errorOut = extractJsonField(publishResponse, "message");
        if (errorOut.empty()) errorOut = "Failed to publish to Instagram";
        db_->query(
            "UPDATE promotional_posts SET status = 'error', error_message = '" +
            escapeSql(errorOut) + "', updated_at = NOW() WHERE id = " + escapeSql(promoId)
        );
        return false;
    }

    db_->query(
        "UPDATE promotional_posts SET status = 'posted', external_media_id = '" +
        escapeSql(mediaId) + "', posted_at = NOW(), error_message = NULL, "
        "updated_at = NOW() WHERE id = " + escapeSql(promoId)
    );

    std::cout << "✅ Instagram: Promo " << promoId << " published! Media ID: " << mediaId << std::endl;
    return true;
}

// ========== Content Posts (User-uploaded media) ==========

Response SocialController::handleDeleteContentPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string contentId = extractContentIdFromPath(request.getPath());
        if (contentId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing content ID"));
        }

        // Delete associated files
        const std::string mediaDir = "/app/images/posts";
        std::string imgFile = mediaDir + "/content_" + contentId + ".jpg";
        std::string vidFile = mediaDir + "/content_" + contentId + ".mp4";
        std::remove(imgFile.c_str());
        std::remove(vidFile.c_str());

        db_->query("DELETE FROM content_posts WHERE id = " + escapeSql(contentId));

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Content post deleted"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

std::string SocialController::extractContentIdFromPath(const std::string& path) {
    std::regex re("/api/social/content/([^/]+)");
    std::smatch match;
    if (std::regex_search(path, match, re)) {
        return match[1].str();
    }
    return "";
}

Response SocialController::handleGetContentPosts(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        pqxx::result result = db_->query(
            "SELECT id, title, caption, format, original_path, original_url, "
            "image_path, image_url, video_path, video_url, media_type, "
            "include_sponsor, overlay_logos, status, scheduled_at, posted_at, "
            "external_media_id, error_message, created_at, updated_at "
            "FROM content_posts ORDER BY created_at DESC"
        );

        std::ostringstream json;
        json << "[";
        bool first = true;
        for (const auto& row : result) {
            if (!first) json << ",";
            first = false;
            json << "{";
            json << "\"id\":" << row["id"].as<int>() << ",";
            json << "\"title\":\"" << escapeJson(row["title"].c_str()) << "\",";
            json << "\"caption\":" << (row["caption"].is_null() ? "null" : "\"" + escapeJson(row["caption"].c_str()) + "\"") << ",";
            json << "\"format\":\"" << escapeJson(row["format"].c_str()) << "\",";
            json << "\"original_url\":" << (row["original_url"].is_null() ? "null" : "\"" + escapeJson(row["original_url"].c_str()) + "\"") << ",";
            json << "\"image_url\":" << (row["image_url"].is_null() ? "null" : "\"" + escapeJson(row["image_url"].c_str()) + "\"") << ",";
            json << "\"video_url\":" << (row["video_url"].is_null() ? "null" : "\"" + escapeJson(row["video_url"].c_str()) + "\"") << ",";
            json << "\"media_type\":\"" << escapeJson(row["media_type"].c_str()) << "\",";
            json << "\"include_sponsor\":" << (row["include_sponsor"].as<bool>() ? "true" : "false") << ",";
            json << "\"overlay_logos\":" << (row["overlay_logos"].is_null() ? "null" : "\"" + escapeJson(row["overlay_logos"].c_str()) + "\"") << ",";
            json << "\"status\":\"" << escapeJson(row["status"].c_str()) << "\",";
            json << "\"scheduled_at\":" << (row["scheduled_at"].is_null() ? "null" : "\"" + std::string(row["scheduled_at"].c_str()) + "\"") << ",";
            json << "\"posted_at\":" << (row["posted_at"].is_null() ? "null" : "\"" + std::string(row["posted_at"].c_str()) + "\"") << ",";
            json << "\"external_media_id\":" << (row["external_media_id"].is_null() ? "null" : "\"" + escapeJson(row["external_media_id"].c_str()) + "\"") << ",";
            json << "\"error_message\":" << (row["error_message"].is_null() ? "null" : "\"" + escapeJson(row["error_message"].c_str()) + "\"");
            json << "}";
        }
        json << "]";

        return Response(HttpStatus::OK, createJSONResponse(true, "Content posts", json.str()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleSaveContentPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string body = request.getBody();
        std::string title = extractJsonField(body, "title");
        std::string caption = extractJsonField(body, "caption");
        std::string format = extractJsonField(body, "format");
        std::string overlayLogos = extractJsonField(body, "overlay_logos");
        std::string includeSponsor = extractJsonField(body, "include_sponsor");
        std::string id = extractJsonField(body, "id");

        if (title.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "title is required"));
        }
        if (format.empty()) format = "post";
        // Backward compat: if overlay_logos not set, derive from include_sponsor
        if (overlayLogos.empty()) {
            overlayLogos = (includeSponsor != "false") ? "sponsor" : "";
        }
        bool sponsor = (overlayLogos.find("sponsor") != std::string::npos);

        std::string query;
        if (!id.empty()) {
            query = "UPDATE content_posts SET "
                "title = '" + escapeSql(title) + "', "
                "caption = " + (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + ", "
                "format = '" + escapeSql(format) + "', "
                "include_sponsor = " + (sponsor ? "true" : "false") + ", "
                "overlay_logos = " + (overlayLogos.empty() ? "NULL" : "'" + escapeSql(overlayLogos) + "'") + ", "
                "updated_at = NOW() "
                "WHERE id = " + escapeSql(id) + " RETURNING id";
        } else {
            query = "INSERT INTO content_posts (title, caption, format, include_sponsor, overlay_logos) "
                "VALUES ('" + escapeSql(title) + "', " +
                (caption.empty() ? "NULL" : "'" + escapeSql(caption) + "'") + ", '" +
                escapeSql(format) + "', " + (sponsor ? "true" : "false") + ", " +
                (overlayLogos.empty() ? "NULL" : "'" + escapeSql(overlayLogos) + "'") +
                ") RETURNING id";
        }

        pqxx::result result = db_->query(query);

        if (!result.empty()) {
            int newId = result[0]["id"].as<int>();
            return Response(HttpStatus::OK,
                createJSONResponse(true, "Content post saved", "{\"id\":" + std::to_string(newId) + "}"));
        }

        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, "Failed to save content post"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleDeletePromoPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        ensurePromotionalPostsSchema();

        std::string promoId = extractPromoIdFromPath(request.getPath());
        if (promoId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "promoId is required"));
        }

        // Delete the promotional post
        db_->query(
            "DELETE FROM promotional_posts WHERE id = " + escapeSql(promoId)
        );

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Promotional post deleted"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleUploadContentMedia(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string contentId = extractContentIdFromPath(request.getPath());
        if (contentId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing content ID"));
        }

        std::string body = request.getBody();

        size_t keyPos = body.find("\"data\"");
        if (keyPos == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing 'data' field"));
        }
        size_t colonPos = body.find(':', keyPos + 6);
        size_t quoteStart = body.find('"', colonPos + 1);
        size_t quoteEnd = body.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Invalid data format"));
        }
        std::string dataValue = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);

        bool isVideo = (dataValue.find("data:video/") == 0);

        std::string b64Data = dataValue;
        size_t commaPos = b64Data.find(',');
        if (commaPos != std::string::npos) {
            b64Data = b64Data.substr(commaPos + 1);
        }

        std::string mediaBytes = base64Decode(b64Data);
        if (mediaBytes.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Failed to decode media data"));
        }

        const std::string mediaDir = "/app/images/posts";
        mkdir(mediaDir.c_str(), 0755);

        if (isVideo) {
            // Save raw video to temp file
            std::string tempFile = mediaDir + "/content_" + contentId + "_raw.mp4";
            std::string mp4File = mediaDir + "/content_" + contentId + ".mp4";
            {
                std::ofstream outFile(tempFile, std::ios::binary);
                if (!outFile.is_open()) {
                    return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                        createJSONResponse(false, "Failed to write video file"));
                }
                outFile.write(mediaBytes.data(), mediaBytes.size());
                outFile.close();
            }

            // Re-encode to Instagram-compatible MP4
            std::string ffmpegCmd = "ffmpeg -y -i " + tempFile +
                kX264Args +
                " -movflags +faststart -an " + mp4File + " 2>&1";
            std::cout << "🎬 Converting content video: " << ffmpegCmd << std::endl;
            int ffResult = system(ffmpegCmd.c_str());
            std::remove(tempFile.c_str());

            if (ffResult != 0) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "FFmpeg conversion failed"));
            }

            std::string videoFilename = "content_" + contentId + ".mp4";
            std::string videoPublicUrl = "https://footballhome.org/images/posts/" + videoFilename;

            // Generate poster image
            std::string posterFile = mediaDir + "/content_" + contentId + ".jpg";
            std::string posterCmd = "ffmpeg -y -i " + mp4File +
                " -vframes 1 -q:v 2 " + posterFile + " 2>&1";
            system(posterCmd.c_str());
            std::string imageFilename = "content_" + contentId + ".jpg";
            std::string imagePublicUrl = "https://footballhome.org/images/posts/" + imageFilename;

            db_->query(
                "UPDATE content_posts SET "
                "original_path = '" + escapeSql(videoFilename) + "', "
                "original_url = '" + escapeSql(videoPublicUrl) + "', "
                "video_path = '" + escapeSql(videoFilename) + "', "
                "video_url = '" + escapeSql(videoPublicUrl) + "', "
                "image_path = '" + escapeSql(imageFilename) + "', "
                "image_url = '" + escapeSql(imagePublicUrl) + "', "
                "media_type = 'video', "
                "updated_at = NOW() WHERE id = " + contentId
            );

            std::cout << "🎬 Content video uploaded: " << mp4File << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Video uploaded",
                    "{\"video_url\":\"" + escapeJson(videoPublicUrl) +
                    "\",\"image_url\":\"" + escapeJson(imagePublicUrl) +
                    "\",\"media_type\":\"video\"}"));
        } else {
            // Image upload
            std::string filename = "content_" + contentId + ".jpg";
            std::string filepath = mediaDir + "/" + filename;
            std::ofstream outFile(filepath, std::ios::binary);
            if (!outFile.is_open()) {
                return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                    createJSONResponse(false, "Failed to write image file"));
            }
            outFile.write(mediaBytes.data(), mediaBytes.size());
            outFile.close();

            std::string publicUrl = "https://footballhome.org/images/posts/" + filename;

            db_->query(
                "UPDATE content_posts SET "
                "original_path = '" + escapeSql(filename) + "', "
                "original_url = '" + escapeSql(publicUrl) + "', "
                "image_path = '" + escapeSql(filename) + "', "
                "image_url = '" + escapeSql(publicUrl) + "', "
                "media_type = 'image', "
                "updated_at = NOW() WHERE id = " + contentId
            );

            std::cout << "📸 Content image uploaded: " << filepath << std::endl;

            return Response(HttpStatus::OK,
                createJSONResponse(true, "Image uploaded",
                    "{\"image_url\":\"" + escapeJson(publicUrl) +
                    "\",\"media_type\":\"image\"}"));
        }
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handlePublishContentPost(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string contentId = extractContentIdFromPath(request.getPath());
        if (contentId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing content ID"));
        }

        pqxx::result result = db_->query(
            "SELECT * FROM content_posts WHERE id = " + contentId
        );

        if (result.empty()) {
            return Response(HttpStatus::NOT_FOUND,
                createJSONResponse(false, "Content post not found"));
        }

        const auto& row = result[0];
        std::string imageUrl = row["image_url"].is_null() ? "" : row["image_url"].c_str();
        std::string videoUrl = row["video_url"].is_null() ? "" : row["video_url"].c_str();
        std::string mediaType = row["media_type"].c_str();
        std::string caption = row["caption"].is_null() ? "" : row["caption"].c_str();
        std::string format = row["format"].c_str();

        if (imageUrl.empty() && videoUrl.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "No media uploaded. Upload media first."));
        }

        const char* accessToken = std::getenv("INSTAGRAM_ACCESS_TOKEN");
        const char* userId = std::getenv("INSTAGRAM_USER_ID");
        if (!accessToken || std::string(accessToken).empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "INSTAGRAM_ACCESS_TOKEN not configured"));
        }
        std::string igUserId = userId ? std::string(userId) : "26233831926285183";
        std::string igToken(accessToken);
        std::string apiBase = "https://graph.instagram.com/v21.0";

        db_->query(
            "UPDATE content_posts SET status = 'publishing', updated_at = NOW() "
            "WHERE id = " + contentId
        );

        std::string createUrl = apiBase + "/" + igUserId + "/media";
        std::string createData;

        bool isVideoPost = (mediaType == "video");

        if (isVideoPost) {
            // Video: use REELS media type
            createData = "media_type=REELS"
                "&video_url=" + HttpClient::urlEncode(videoUrl) +
                "&caption=" + HttpClient::urlEncode(caption) +
                "&access_token=" + HttpClient::urlEncode(igToken);
        } else if (format == "story") {
            // Story: use STORIES media type
            createData = "media_type=STORIES"
                "&image_url=" + HttpClient::urlEncode(imageUrl) +
                "&access_token=" + HttpClient::urlEncode(igToken);
        } else {
            // Regular image post
            createData = "image_url=" + HttpClient::urlEncode(imageUrl) +
                "&caption=" + HttpClient::urlEncode(caption) +
                "&access_token=" + HttpClient::urlEncode(igToken);
        }

        std::cout << "📤 Instagram: Creating media container for content " << contentId << " (format: " << format << ")" << std::endl;
        std::string createResponse = createContainer(createUrl, createData,
            (!isVideoPost && format == "story") ? "" : collaboratorsParam(request.getBody()));
        std::cout << "📤 Instagram create response: " << createResponse << std::endl;

        std::string creationId = extractJsonField(createResponse, "id");
        if (creationId.empty()) {
            std::string errorMsg = extractJsonField(createResponse, "message");
            if (errorMsg.empty()) errorMsg = "Failed to create media container";
            db_->query(
                "UPDATE content_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + contentId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        // Poll for processing completion
        int maxAttempts = isVideoPost ? 30 : 10;
        int waitSeconds = isVideoPost ? 5 : 3;
        std::string statusUrl = apiBase + "/" + creationId + "?fields=status_code&access_token=" + igToken;
        for (int attempt = 0; attempt < maxAttempts; attempt++) {
            std::this_thread::sleep_for(std::chrono::seconds(waitSeconds));
            std::string statusResp = httpGet(statusUrl);
            std::string statusCode = extractJsonField(statusResp, "status_code");
            std::cout << "📤 Instagram: Container status (attempt " << attempt+1 << "): " << statusCode << std::endl;
            if (statusCode == "FINISHED") break;
            if (statusCode == "ERROR") {
                db_->query("UPDATE content_posts SET status = 'error', error_message = 'Instagram media processing failed', updated_at = NOW() WHERE id = " + contentId);
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Instagram media processing failed"));
            }
        }

        std::string publishUrl = apiBase + "/" + igUserId + "/media_publish";
        std::string publishData = "creation_id=" + creationId +
            "&access_token=" + igToken;

        std::cout << "📤 Instagram: Publishing content container " << creationId << std::endl;
        std::string publishResponse = httpPost(publishUrl, publishData);
        std::cout << "📤 Instagram publish response: " << publishResponse << std::endl;

        std::string mediaId = extractJsonField(publishResponse, "id");
        if (mediaId.empty()) {
            std::string errorMsg = extractJsonField(publishResponse, "message");
            if (errorMsg.empty()) errorMsg = "Failed to publish to Instagram";
            db_->query(
                "UPDATE content_posts SET status = 'error', error_message = '" +
                escapeSql(errorMsg) + "', updated_at = NOW() WHERE id = " + contentId
            );
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, errorMsg));
        }

        db_->query(
            "UPDATE content_posts SET status = 'posted', external_media_id = '" +
            escapeSql(mediaId) + "', posted_at = NOW(), error_message = NULL, "
            "updated_at = NOW() WHERE id = " + contentId
        );

        std::cout << "✅ Instagram: Content " << contentId << " published! Media ID: " << mediaId << std::endl;

        return Response(HttpStatus::OK,
            createJSONResponse(true, "Posted to Instagram!",
                "{\"media_id\":\"" + escapeJson(mediaId) + "\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ============ Google Drive Media Browser ============

std::string SocialController::extractUserIdFromJWT(const Request& request) {
    std::string authHeader = request.getHeader("authorization");
    if (authHeader.empty() || authHeader.substr(0, 7) != "Bearer ") {
        return "";
    }
    std::string token = authHeader.substr(7);

    // JWT is header.payload.signature — decode the payload (second part)
    size_t dot1 = token.find('.');
    size_t dot2 = token.find('.', dot1 + 1);
    if (dot1 == std::string::npos || dot2 == std::string::npos) return "";

    std::string payloadB64 = token.substr(dot1 + 1, dot2 - dot1 - 1);

    // Convert base64url back to standard base64
    for (auto& c : payloadB64) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    // Add padding
    while (payloadB64.size() % 4 != 0) payloadB64 += '=';

    std::string payload = base64Decode(payloadB64);
    // Extract userId from {"userId":"<id>", ...}
    std::string key = "\"userId\":\"";
    size_t pos = payload.find(key);
    if (pos == std::string::npos) return "";
    pos += key.size();
    size_t end = payload.find('"', pos);
    if (end == std::string::npos) return "";
    return payload.substr(pos, end - pos);
}

std::string SocialController::getGoogleAccessToken(const std::string& userId) {
    try {
        pqxx::result result = db_->query(
            "SELECT access_token, refresh_token, expires_at FROM user_google_tokens "
            "WHERE user_id = " + db_->escape(userId)
        );
        if (result.empty()) return "";

        std::string accessToken = result[0]["access_token"].c_str();
        std::string refreshToken = result[0]["refresh_token"].is_null() ? "" : result[0]["refresh_token"].c_str();

        // Check if token is expired
        pqxx::result timeCheck = db_->query(
            "SELECT CASE WHEN expires_at < NOW() THEN 1 ELSE 0 END AS expired "
            "FROM user_google_tokens WHERE user_id = " + db_->escape(userId)
        );
        if (!timeCheck.empty() && timeCheck[0]["expired"].as<int>() == 1) {
            if (refreshToken.empty()) return "";
            return refreshGoogleToken(userId, refreshToken);
        }

        return accessToken;
    } catch (const std::exception& e) {
        std::cerr << "Error getting Google access token: " << e.what() << std::endl;
        return "";
    }
}

std::string SocialController::refreshGoogleToken(const std::string& userId, const std::string& refreshToken) {
    const char* clientId = std::getenv("GOOGLE_OAUTH_CLIENT_ID");
    const char* clientSecret = std::getenv("GOOGLE_OAUTH_CLIENT_SECRET");
    if (!clientId || !clientSecret) return "";

    std::string postData = "grant_type=refresh_token";
    postData += "&refresh_token=" + HttpClient::urlEncode(refreshToken);
    postData += "&client_id=" + HttpClient::urlEncode(std::string(clientId));
    postData += "&client_secret=" + HttpClient::urlEncode(std::string(clientSecret));

    HttpClient client;
    auto resp = client.postForm("https://oauth2.googleapis.com/token", postData);

    if (!resp.error.empty()) {
        std::cerr << "Token refresh failed: " << resp.error << std::endl;
        return "";
    }

    std::string newAccessToken = extractJsonField(resp.body, "access_token");
    if (newAccessToken.empty()) {
        std::cerr << "Token refresh response missing access_token: " << resp.body << std::endl;
        return "";
    }

    int expSec = 3600;
    std::string expiresIn = extractJsonField(resp.body, "expires_in");
    if (!expiresIn.empty()) {
        try { expSec = std::stoi(expiresIn); } catch (...) {}
    }

    try {
        db_->query(
            "UPDATE user_google_tokens SET access_token = " + db_->escape(newAccessToken) +
            ", expires_at = NOW() + INTERVAL '" + std::to_string(expSec) + " seconds'"
            ", updated_at = NOW() WHERE user_id = " + db_->escape(userId)
        );
    } catch (...) {}

    return newAccessToken;
}

Response SocialController::handleListDriveMedia(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string userId = extractUserIdFromJWT(request);
        if (userId.empty()) {
            return Response(HttpStatus::UNAUTHORIZED,
                createJSONResponse(false, "Not authenticated"));
        }

        std::string accessToken = getGoogleAccessToken(userId);
        if (accessToken.empty()) {
            return Response(HttpStatus::UNAUTHORIZED,
                createJSONResponse(false, "Google Drive not connected. Please log in again."));
        }

        std::string pageToken = request.getQueryParam("pageToken");

        // Build Drive API query — list images and videos
        std::string query = "(mimeType contains 'image/' or mimeType contains 'video/')";
        query += " and trashed = false";

        std::string url = "https://www.googleapis.com/drive/v3/files"
            "?q=" + HttpClient::urlEncode(query) +
            "&fields=" + HttpClient::urlEncode("nextPageToken,files(id,name,mimeType,thumbnailLink,createdTime,size)") +
            "&orderBy=createdTime desc"
            "&pageSize=50";
        if (!pageToken.empty()) {
            url += "&pageToken=" + HttpClient::urlEncode(pageToken);
        }

        HttpClient client;
        auto driveResp = client.get(url, {{"Authorization", "Bearer " + accessToken}});

        if (!driveResp.error.empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "Failed to fetch Drive files"));
        }

        Response resp(HttpStatus::OK, driveResp.body);
        resp.setHeader("Content-Type", "application/json");
        return resp;
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleDownloadDriveFile(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        std::string userId = extractUserIdFromJWT(request);
        if (userId.empty()) {
            return Response(HttpStatus::UNAUTHORIZED,
                createJSONResponse(false, "Not authenticated"));
        }

        std::string fileId = request.getQueryParam("fileId");
        if (fileId.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing fileId parameter"));
        }

        std::string accessToken = getGoogleAccessToken(userId);
        if (accessToken.empty()) {
            return Response(HttpStatus::UNAUTHORIZED,
                createJSONResponse(false, "Google Drive not connected"));
        }

        // Validate fileId format (alphanumeric, hyphens, underscores only)
        for (char c : fileId) {
            if (!std::isalnum(c) && c != '-' && c != '_') {
                return Response(HttpStatus::BAD_REQUEST,
                    createJSONResponse(false, "Invalid file ID"));
            }
        }

        HttpClient client;
        HttpClient::Headers authHeaders{{"Authorization", "Bearer " + accessToken}};

        // Get file metadata
        std::string metaUrl = "https://www.googleapis.com/drive/v3/files/" + fileId
            + "?fields=id,name,mimeType,size";

        auto metaResp = client.get(metaUrl, authHeaders);
        if (!metaResp.error.empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "Failed to get file metadata"));
        }

        std::string mimeType = extractJsonField(metaResp.body, "mimeType");
        std::string fileName = extractJsonField(metaResp.body, "name");

        // Download the actual file content
        std::string downloadUrl = "https://www.googleapis.com/drive/v3/files/" + fileId + "?alt=media";
        auto downloadResp = client.get(downloadUrl, authHeaders);

        if (!downloadResp.error.empty()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR,
                createJSONResponse(false, "Failed to download file"));
        }

        Response resp(HttpStatus::OK, downloadResp.body);
        resp.setHeader("Content-Type", mimeType);
        resp.setHeader("Content-Disposition", "inline; filename=\"" + fileName + "\"");
        return resp;
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleLogoProxy(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    return proxyLogo(request);
}

// The crest fetch itself.  Also served signed-out as GET /api/public/logo-proxy (mig 5353): the
// public game card (#card/…, the auto posts) draws the same crests.  Safe to open because the
// allowlist below is three crest hosts — it can never fetch a caller-chosen URL.
Response SocialController::proxyLogo(const Request& request) {
    try {
        std::string url = request.getQueryParam("url");
        if (url.empty()) {
            return Response(HttpStatus::BAD_REQUEST,
                createJSONResponse(false, "Missing url parameter"));
        }

        // Restrict proxying to a small allowlist of trusted team-logo
        // hosts (2026-08-22: added apslsoccer.com — Lighthouse's own crest
        // lives there — and r2.thesportsdb.com, the opponent_logo_cache
        // auto-lookup host, e.g. Real Central NJ). Without proxying,
        // html2canvas's cross-origin <img> fetch has no CORS headers to
        // work with, so it either renders as a blank box or hangs the
        // whole image-generation step waiting on a server that never
        // sends an Access-Control-Allow-Origin header — this is every
        // host actually present in teams.logo_url / opponent_logo_cache
        // today (verified via DB query), so this closes the gap
        // completely, not just for one opponent. Never widen this to
        // arbitrary caller-supplied URLs — this is an admin-authenticated
        // endpoint that fetches server-side, so an open allowlist would
        // be an SSRF hole.
        static const std::vector<std::string> allowedPrefixes = {
            "https://se-team-service-production.s3.amazonaws.com/",
            "https://www.apslsoccer.com/",
            "https://r2.thesportsdb.com/",
        };
        bool allowed = false;
        for (const auto& prefix : allowedPrefixes) {
            if (url.rfind(prefix, 0) == 0) { allowed = true; break; }
        }
        if (!allowed) {
            return Response(HttpStatus::FORBIDDEN,
                createJSONResponse(false, "This logo host is not on the trusted allowlist"));
        }

        HttpClient client;
        auto logoResp = client.get(url);

        if (!logoResp.error.empty() || logoResp.status != 200 || logoResp.body.empty()) {
            return Response(HttpStatus::NOT_FOUND,
                createJSONResponse(false, "Logo fetch failed"));
        }

        Response resp(HttpStatus::OK, logoResp.body);
        resp.setHeader("Content-Type", "image/png");
        resp.setHeader("Cache-Control", "public, max-age=86400");
        resp.setCorsHeaders();
        return resp;
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

Response SocialController::handleGetMatchStats(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        // Extract matchId from /api/social/match/:matchId/stats
        std::string path = request.getPath();
        std::regex r(R"(/api/social/match/(\d+)/stats)");
        std::smatch m;
        if (!std::regex_search(path, m, r)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Invalid match ID"));
        }
        std::string matchId = m[1].str();

        // Goals and assists per player per team
        pqxx::result rows = db_->query(
            "SELECT "
            "  p.id as player_id, "
            "  COALESCE(pe.first_name || ' ' || pe.last_name, pe.last_name) as player_name, "
            "  me.team_id, "
            "  t.name as team_name, "
            "  met.name as event_type, "
            "  me.minute, "
            "  COALESCE(ape.first_name || ' ' || ape.last_name, ape.last_name) as assist_player_name "
            "FROM match_events me "
            "JOIN players p ON me.player_id = p.id "
            "JOIN persons pe ON pe.id = p.person_id "
            "JOIN teams t ON me.team_id = t.id "
            "JOIN match_event_types met ON me.event_type_id = met.id "
            "LEFT JOIN players ap ON me.assisted_by_player_id = ap.id "
            "LEFT JOIN persons ape ON ape.id = ap.person_id "
            "WHERE me.match_id = " + matchId +
            "  AND met.name IN ('goal','assist','yellow_card','red_card','own_goal') "
            "ORDER BY me.minute ASC"
        );

        std::ostringstream json;
        json << "{\"success\":true,\"data\":[";
        for (size_t i = 0; i < rows.size(); i++) {
            if (i > 0) json << ",";
            json << "{"
                 << "\"player_id\":" << rows[i]["player_id"].c_str() << ","
                 << "\"player_name\":\"" << escapeJson(rows[i]["player_name"].c_str()) << "\","
                 << "\"team_id\":" << rows[i]["team_id"].c_str() << ","
                 << "\"team_name\":\"" << escapeJson(rows[i]["team_name"].c_str()) << "\","
                 << "\"event_type\":\"" << escapeJson(rows[i]["event_type"].c_str()) << "\","
                 << "\"minute\":" << rows[i]["minute"].c_str() << ","
                 << "\"assist_player_name\":" << (rows[i]["assist_player_name"].is_null() ? "null" : "\"" + escapeJson(rows[i]["assist_player_name"].c_str()) + "\"")
                 << "}";
        }
        json << "]}";
        return Response(HttpStatus::OK, json.str());
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR,
            createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Weekend slideshows (mig 1179) ----------
//
// One Instagram carousel per (post type, week): a slide per game.  The
// browser draws every slide with SocialPostCard.buildCardHtml — the same
// drawing as the single posts — pads it to 4:5 and uploads it as JPEG;
// this side stores the files and publishes the carousel.

#include "../third_party/json.hpp"

namespace {

std::string carouselIdFromPath(const std::string& path) {
    std::smatch m;
    static const std::regex r(R"(/api/social/carousels/(\d+))");
    return std::regex_search(path, m, r) ? m[1].str() : "";
}

std::string carouselPositionFromPath(const std::string& path) {
    std::smatch m;
    static const std::regex r(R"(/api/social/carousels/\d+/slides/(\d+))");
    return std::regex_search(path, m, r) ? m[1].str() : "";
}

bool isIsoDate(const std::string& s) {
    static const std::regex r(R"(\d{4}-\d{2}-\d{2})");
    return std::regex_match(s, r);
}

} // namespace

Response SocialController::handleGetCarousels(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        const std::string week = request.getQueryParam("week_start");
        if (!isIsoDate(week)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "week_start must be YYYY-MM-DD"));
        }
        pqxx::result rows = db_->query(
            "SELECT c.id, spt.name AS post_type, c.caption, c.status, c.posted_at, c.error_message, "
            "       COALESCE(json_agg(json_build_object('position', s.position, 'match_id', s.match_id, "
            "                 'slide_type', st.name, 'image_url', s.image_url) ORDER BY s.position) "
            "                 FILTER (WHERE s.position IS NOT NULL), '[]') AS slides "
            "  FROM social_carousels c "
            "  JOIN social_post_types spt ON spt.id = c.post_type_id "
            "  LEFT JOIN social_carousel_slides s ON s.carousel_id = c.id "
            "  LEFT JOIN social_post_types st ON st.id = s.slide_post_type_id "
            " WHERE c.week_start = $1::date AND c.platform = 'instagram' "
            " GROUP BY c.id, spt.name",
            {week});
        nlohmann::json list = nlohmann::json::array();
        for (const auto& r : rows) {
            list.push_back({
                {"id", r["id"].as<int>()},
                {"post_type", r["post_type"].c_str()},
                {"caption", r["caption"].is_null() ? "" : r["caption"].c_str()},
                {"status", r["status"].c_str()},
                {"posted_at", r["posted_at"].is_null() ? nlohmann::json(nullptr) : nlohmann::json(r["posted_at"].c_str())},
                {"error_message", r["error_message"].is_null() ? nlohmann::json(nullptr) : nlohmann::json(r["error_message"].c_str())},
                {"slides", nlohmann::json::parse(r["slides"].c_str())},
            });
        }
        return Response(HttpStatus::OK, createJSONResponse(true, "OK", list.dump()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// Body: {post_type, week_start, caption, slides:[{match_id, slide_type}]}.
// Replaces the slide list (images cleared — the browser uploads fresh ones
// right after).  A posted carousel is left alone until it is reopened.
Response SocialController::handleSaveCarousel(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        nlohmann::json body = nlohmann::json::parse(request.getBody());
        const std::string postType = body.value("post_type", "");
        const std::string week = body.value("week_start", "");
        const std::string caption = body.value("caption", "");
        const auto slides = body.value("slides", nlohmann::json::array());
        if (postType.empty() || !isIsoDate(week)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "post_type and week_start are required"));
        }
        if (!slides.is_array() || slides.empty() || slides.size() > 10) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "A slideshow takes 1 to 10 slides"));
        }

        pqxx::result c = db_->query(
            "INSERT INTO social_carousels (post_type_id, week_start, caption) "
            "SELECT id, $2::date, $3 FROM social_post_types WHERE name = $1 "
            "ON CONFLICT (post_type_id, week_start, platform) DO UPDATE "
            "   SET caption = EXCLUDED.caption, updated_at = NOW(), "
            "       status = CASE WHEN social_carousels.status = 'error' THEN 'draft' ELSE social_carousels.status END, "
            "       error_message = NULL "
            " WHERE social_carousels.status NOT IN ('posted', 'publishing') "
            "RETURNING id",
            {postType, week, caption});
        if (c.empty()) {
            return Response(HttpStatus::CONFLICT,
                createJSONResponse(false, "This slideshow is already posted (or publishing) — reopen it first"));
        }
        const std::string id = c[0]["id"].c_str();

        db_->query("DELETE FROM social_carousel_slides WHERE carousel_id = $1::int", {id});
        int pos = 0;
        for (const auto& s : slides) {
            ++pos;
            const std::string matchId = std::to_string(s.value("match_id", 0));
            const std::string slideType = s.value("slide_type", postType);
            db_->query(
                "INSERT INTO social_carousel_slides (carousel_id, position, match_id, slide_post_type_id) "
                "SELECT $1::int, $2::smallint, $3::int, id FROM social_post_types WHERE name = $4",
                {id, std::to_string(pos), matchId, slideType});
        }
        return Response(HttpStatus::OK, createJSONResponse(true, "Saved", "{\"id\":" + id + "}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// The body IS the JPEG (same raw-bytes path as handleUploadMediaRaw).  The
// file name carries a stamp so Instagram never fetches a stale copy.
Response SocialController::handleUploadCarouselSlide(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        const std::string id = carouselIdFromPath(request.getPath());
        const std::string pos = carouselPositionFromPath(request.getPath());
        const std::string& bytes = request.getBody();
        if (id.empty() || pos.empty()) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing carousel or slide"));
        }
        const bool isVideo = request.getHeader("Content-Type").rfind("video/", 0) == 0;
        if (!isVideo && (bytes.size() < 4 || static_cast<unsigned char>(bytes[0]) != 0xFF || static_cast<unsigned char>(bytes[1]) != 0xD8)) {
            return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Slide must be a JPEG or a video"));
        }
        pqxx::result slide = db_->query(
            "SELECT s.image_path, s.video_path FROM social_carousel_slides s JOIN social_carousels c ON c.id = s.carousel_id "
            " WHERE s.carousel_id = $1::int AND s.position = $2::smallint AND c.status NOT IN ('posted', 'publishing')",
            {id, pos});
        if (slide.empty()) {
            return Response(HttpStatus::NOT_FOUND, createJSONResponse(false, "No such slide (or the slideshow is posted)"));
        }

        const std::string dir = postsMediaDir();
        mkdir(dir.c_str(), 0755);
        const std::string stem = "carousel_" + id + "_" + pos + "_" +
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());

        // The beam clip (mig 1182): the card at its own size, padded here to
        // 1080×1350 in the card's edge colour (?pad=RRGGBB) so the carousel
        // never crops it.
        if (isVideo) {
            std::string pad = request.getQueryParam("pad");
            static const std::regex hex(R"([0-9a-fA-F]{6})");
            if (!std::regex_match(pad, hex)) pad = "000000";
            const std::string src = dir + "/" + stem + "_src.webm";
            const std::string mp4 = stem + ".mp4";
            {
                std::ofstream vout(src, std::ios::binary);
                if (!vout.is_open()) return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Failed to write slide video"));
                vout.write(bytes.data(), bytes.size());
            }
            if (!padCarouselClip(src, dir + "/" + mp4, pad))
                return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Video conversion failed"));
            if (!slide[0]["video_path"].is_null()) std::remove((dir + "/" + slide[0]["video_path"].c_str()).c_str());
            const std::string vurl = "https://footballhome.org/images/posts/" + mp4;
            db_->query("UPDATE social_carousel_slides SET video_path = $3, video_url = $4 "
                       " WHERE carousel_id = $1::int AND position = $2::smallint",
                       {id, pos, mp4, vurl});
            return Response(HttpStatus::OK, createJSONResponse(true, "Slide video stored",
                "{\"video_url\":\"" + escapeJson(vurl) + "\"}"));
        }

        const std::string filename = stem + ".jpg";
        std::ofstream out(dir + "/" + filename, std::ios::binary);
        if (!out.is_open()) {
            return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, "Failed to write slide"));
        }
        out.write(bytes.data(), bytes.size());
        out.close();
        if (!slide[0]["image_path"].is_null()) {
            std::remove((dir + "/" + slide[0]["image_path"].c_str()).c_str());
        }
        const std::string url = "https://footballhome.org/images/posts/" + filename;
        db_->query("UPDATE social_carousel_slides SET image_path = $3, image_url = $4 "
                   " WHERE carousel_id = $1::int AND position = $2::smallint",
                   {id, pos, filename, url});
        return Response(HttpStatus::OK, createJSONResponse(true, "Slide stored",
            "{\"image_url\":\"" + escapeJson(url) + "\"}"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// Instagram carousel: a container per slide (is_carousel_item), then a
// CAROUSEL container naming them, then media_publish.  One slide posts as
// a plain image — Instagram wants at least two for a carousel.
Response SocialController::handlePublishCarousel(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    const std::string id = carouselIdFromPath(request.getPath());
    if (id.empty()) {
        return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing carousel ID"));
    }
    return publishCarousel(id, request.getBody());
}

// The carousel publish itself, request-free so the scheduler can run it (mig 5366: the weekend
// carousels the auto-post job builds).  body = collaborator picks ("" → the default_on handles).
Response SocialController::publishCarousel(const std::string& id, const std::string& body) {
    auto fail = [&](const std::string& msg, HttpStatus code = HttpStatus::INTERNAL_SERVER_ERROR) {
        db_->query("UPDATE social_carousels SET status = 'error', error_message = $2, updated_at = NOW() "
                   " WHERE id = $1::int", {id, msg});
        return Response(code, createJSONResponse(false, msg));
    };
    try {
        // Claim it: only a draft/error carousel moves to publishing, so a
        // double tap can't post twice.
        pqxx::result claim = db_->query(
            "UPDATE social_carousels SET status = 'publishing', updated_at = NOW() "
            " WHERE id = $1::int AND status IN ('draft', 'error', 'scheduled') RETURNING caption",
            {id});
        if (claim.empty()) {
            return Response(HttpStatus::CONFLICT, createJSONResponse(false, "Already posted or publishing"));
        }
        const std::string caption = claim[0]["caption"].is_null() ? "" : claim[0]["caption"].c_str();
        // Collaborators (mig 1183) go on the post's own container, never a slide.
        const std::string collabParam = collaboratorsParam(body);
        pqxx::result slides = db_->query(
            "SELECT position, image_url, video_url FROM social_carousel_slides WHERE carousel_id = $1::int ORDER BY position",
            {id});
        std::vector<std::string> urls, videos;
        for (const auto& s : slides) {
            if (s["image_url"].is_null()) return fail("Slide " + std::string(s["position"].c_str()) + " has no image yet", HttpStatus::BAD_REQUEST);
            urls.push_back(s["image_url"].c_str());
            videos.push_back(s["video_url"].is_null() ? "" : s["video_url"].c_str());
        }
        if (urls.empty()) return fail("No slides", HttpStatus::BAD_REQUEST);

        const char* accessToken = std::getenv("INSTAGRAM_ACCESS_TOKEN");
        const char* userId = std::getenv("INSTAGRAM_USER_ID");
        if (!accessToken || std::string(accessToken).empty()) return fail("INSTAGRAM_ACCESS_TOKEN not configured");
        const std::string igUserId = userId ? std::string(userId) : "26233831926285183";
        const std::string igToken(accessToken);
        const std::string apiBase = "https://graph.instagram.com/v21.0";
        const std::string createUrl = apiBase + "/" + igUserId + "/media";

        auto waitFinished = [&](const std::string& containerId, int attempts) {
            const std::string statusUrl = apiBase + "/" + containerId + "?fields=status_code&access_token=" + igToken;
            for (int i = 0; i < attempts; i++) {
                std::this_thread::sleep_for(std::chrono::seconds(2));
                const std::string code = extractJsonField(httpGet(statusUrl), "status_code");
                if (code == "FINISHED") return true;
                if (code == "ERROR") return false;
            }
            return false;
        };
        auto igError = [&](const std::string& resp, const std::string& fallback) {
            std::string m = extractJsonField(resp, "message");
            return m.empty() ? fallback : m;
        };

        // withCollab drops to "" if Instagram refuses the collaborators, so
        // the post still goes out, just untagged.
        std::string withCollab = collabParam;
        // A slide goes up as its beam video when it has one; if Instagram
        // won't take the video, that slide falls back to its still.
        auto imageChild = [&](size_t i, bool item) {
            const std::string resp = httpPost(createUrl,
                "image_url=" + HttpClient::urlEncode(urls[i]) +
                (item ? "&is_carousel_item=true" : "&caption=" + HttpClient::urlEncode(caption) + withCollab) +
                "&access_token=" + HttpClient::urlEncode(igToken));
            return extractJsonField(resp, "id");
        };
        auto videoChild = [&](size_t i, bool item) {
            const std::string resp = httpPost(createUrl,
                std::string(item ? "media_type=VIDEO&is_carousel_item=true" : "media_type=REELS&caption=" + HttpClient::urlEncode(caption) + withCollab) +
                "&video_url=" + HttpClient::urlEncode(videos[i]) +
                "&access_token=" + HttpClient::urlEncode(igToken));
            return extractJsonField(resp, "id");
        };

        std::string creationId;
        if (urls.size() == 1) {
            if (!videos[0].empty()) {
                creationId = videoChild(0, false);
                if (!creationId.empty() && !waitFinished(creationId, 45)) creationId.clear();
            }
            if (creationId.empty()) creationId = imageChild(0, false);
            if (creationId.empty() && !withCollab.empty()) { withCollab.clear(); creationId = imageChild(0, false); }
            if (creationId.empty()) return fail("Failed to create the post container");
        } else {
            // Create every child first, then wait: Instagram processes the
            // videos side by side, so ten slides take about as long as one.
            std::vector<std::string> ids(urls.size());
            std::vector<bool> isVid(urls.size(), false);
            for (size_t i = 0; i < urls.size(); i++) {
                if (!videos[i].empty()) { ids[i] = videoChild(i, true); isVid[i] = !ids[i].empty(); }
                if (ids[i].empty()) ids[i] = imageChild(i, true);
                if (ids[i].empty()) return fail("Slide " + std::to_string(i + 1) + ": Instagram refused it");
            }
            std::string children;
            for (size_t i = 0; i < urls.size(); i++) {
                if (!waitFinished(ids[i], isVid[i] ? 60 : 15)) {
                    if (!isVid[i]) return fail("Slide " + std::to_string(i + 1) + ": Instagram could not process the image");
                    std::cout << "⚠️ Instagram: carousel " << id << " slide " << i + 1 << " video failed, using the still" << std::endl;
                    ids[i] = imageChild(i, true);
                    if (ids[i].empty() || !waitFinished(ids[i], 15))
                        return fail("Slide " + std::to_string(i + 1) + ": Instagram could not process it");
                }
                children += (children.empty() ? "" : ",") + ids[i];
            }
            std::cout << "📤 Instagram: carousel " << id << " children " << children << std::endl;
            auto parent = [&]() {
                return httpPost(createUrl,
                    "media_type=CAROUSEL&children=" + HttpClient::urlEncode(children) +
                    "&caption=" + HttpClient::urlEncode(caption) + withCollab +
                    "&access_token=" + HttpClient::urlEncode(igToken));
            };
            std::string resp = parent();
            creationId = extractJsonField(resp, "id");
            if (creationId.empty() && !withCollab.empty()) {
                std::cout << "⚠️ Instagram: carousel " << id << " collaborators refused (" << resp << "), posting untagged" << std::endl;
                withCollab.clear();
                resp = parent();
                creationId = extractJsonField(resp, "id");
            }
            if (creationId.empty()) return fail(igError(resp, "Failed to create the carousel container"));
        }
        if (!waitFinished(creationId, 45)) return fail("Instagram did not finish processing the post");

        const std::string pubResp = httpPost(apiBase + "/" + igUserId + "/media_publish",
            "creation_id=" + creationId + "&access_token=" + HttpClient::urlEncode(igToken));
        const std::string mediaId = extractJsonField(pubResp, "id");
        if (mediaId.empty()) return fail(igError(pubResp, "Failed to publish to Instagram"));

        db_->query("UPDATE social_carousels SET status = 'posted', external_media_id = $2, posted_at = NOW(), "
                   "       error_message = NULL, updated_at = NOW() WHERE id = $1::int", {id, mediaId});
        std::cout << "✅ Instagram: carousel " << id << " published (" << urls.size() << " slides) media " << mediaId << std::endl;
        return Response(HttpStatus::OK, createJSONResponse(true, "Posted to Instagram!",
            "{\"media_id\":\"" + escapeJson(mediaId) + "\"}"));
    } catch (const std::exception& e) {
        return fail(std::string("Error: ") + e.what());
    }
}

// Deleted on Instagram → back to a draft so a fresh one can go out (same
// idea as handleReopenPost).
Response SocialController::handleReopenCarousel(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        const std::string id = carouselIdFromPath(request.getPath());
        if (id.empty()) return Response(HttpStatus::BAD_REQUEST, createJSONResponse(false, "Missing carousel ID"));
        db_->query("UPDATE social_carousels SET status = 'draft', posted_at = NULL, external_media_id = NULL, "
                   "       error_message = NULL, updated_at = NOW() WHERE id = $1::int AND status <> 'publishing'", {id});
        return Response(HttpStatus::OK, createJSONResponse(true, "Reopened"));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// ---------- Instagram collaborators (mig 1183) ----------

// GET /api/social/collaborators → the list each post panel ticks from.
Response SocialController::handleGetCollaborators(const Request& request) {
    if (!requireAdminLevel(request, {"club", "super", "marketing"})) {
        return Response(denialStatus(request), createJSONResponse(false, "Unauthorized"));
    }
    try {
        nlohmann::json out = nlohmann::json::array();
        for (const auto& r : db_->query(
                "SELECT username, default_on FROM social_collaborators "
                " WHERE platform = 'instagram' AND is_active ORDER BY sort_order, username")) {
            out.push_back({{"username", r["username"].c_str()}, {"default_on", r["default_on"].as<bool>()}});
        }
        return Response(HttpStatus::OK, createJSONResponse(true, "OK", out.dump()));
    } catch (const std::exception& e) {
        return Response(HttpStatus::INTERNAL_SERVER_ERROR, createJSONResponse(false, std::string("Error: ") + e.what()));
    }
}

// "&collaborators=[...]" for a post's container, or "".  A publish body
// carrying {"collaborators":[...]} is the panel's ticks — only names on the
// active list count; no such key (scheduled posts, screens without the
// ticks) = the default_on names.  Instagram takes at most 3.
std::string SocialController::collaboratorsParam(const std::string& body) {
    try {
        nlohmann::json picked;
        bool fromBody = false;
        if (!body.empty()) {
            auto j = nlohmann::json::parse(body, nullptr, false);
            if (j.is_object() && j.contains("collaborators") && j["collaborators"].is_array()) {
                picked = j["collaborators"];
                fromBody = true;
            }
        }
        std::vector<std::string> names;
        for (const auto& r : db_->query(
                "SELECT username, default_on FROM social_collaborators "
                " WHERE platform = 'instagram' AND is_active ORDER BY sort_order, username")) {
            const std::string u = r["username"].c_str();
            const bool want = fromBody
                ? std::any_of(picked.begin(), picked.end(), [&](const nlohmann::json& v) { return v.is_string() && v.get<std::string>() == u; })
                : r["default_on"].as<bool>();
            if (want && names.size() < 3) names.push_back(u);
        }
        if (names.empty()) return "";
        return "&collaborators=" + HttpClient::urlEncode(nlohmann::json(names).dump());
    } catch (const std::exception& e) {
        std::cerr << "⚠️ collaborators lookup failed: " << e.what() << std::endl;
        return "";
    }
}

// Create a media container with the collaborators; if Instagram refuses
// (a renamed or private account), the post still goes out untagged.
std::string SocialController::createContainer(const std::string& url, const std::string& data, const std::string& collab) {
    if (collab.empty()) return httpPost(url, data);
    std::string resp = httpPost(url, data + collab);
    if (!extractJsonField(resp, "id").empty()) return resp;
    std::cout << "⚠️ Instagram: collaborators refused (" << resp << "), posting untagged" << std::endl;
    return httpPost(url, data);
}
