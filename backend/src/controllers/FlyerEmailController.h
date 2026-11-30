#pragma once
#include <string>
#include "../core/Controller.h"

// FlyerEmailController — ✉️ Email a flyer from #flyers (mig 5133).
// Owner 2026-11-29: "i should be able to email to vazquez and lopez" (the 🏫 school handout).
// The page renders the PNG (html2canvas, same as ⬇ Download) and posts it; the server mails it
// as an attachment, one email per recipient, Reply-To the sender's own email.
//
//   GET  /api/flyer-email?key=<preset>   → {recipients:[{person_id,name,email,last_sent_at}]}
//        the preset's flyer_email_recipients rows (who it usually goes to), club admins only
//   POST /api/flyer-email  {key, image:"data:image/png;base64,…", person_ids:[…]}
//        → {sent:[person_id…], failed:[{person_id,error}]}; every try logged in flyer_emails.
//        Words: message_templates kind 'flyer_email', tier = the preset key (subject + body,
//        {first} {sender}); no row for the key → 400.
class FlyerEmailController : public Controller {
public:
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    Response handleGet(const Request& request);
    Response handlePost(const Request& request);
};
