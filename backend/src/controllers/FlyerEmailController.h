#pragma once
#include <string>
#include "../core/Controller.h"

// FlyerEmailController — who a #flyers preset's ✉️ Email goes to (mig 5133).
// Since mig 5141 FH never mails the flyer: the page downloads the PNG and opens a Gmail
// compose to the ticked people (owner 2026-11-30 "i wanted it to open gmail").
//
//   GET  /api/flyer-email?key=<preset>   → {recipients:[{person_id,name,email,last_sent_at}]}
//        the preset's flyer_email_recipients rows, club admins only; last_sent_at = the two
//        server sends of 11/30 before the switch (flyer_emails).
class FlyerEmailController : public Controller {
public:
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    Response handleGet(const Request& request);
};
