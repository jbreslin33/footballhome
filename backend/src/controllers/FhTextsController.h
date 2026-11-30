#pragma once
#include <string>
#include "../core/Controller.h"

// FhTextsController — 📱 #fh-texts (mig 5143): every text to and from the club's Twilio number,
// read from sms_messages (mig 540). A text in also makes a "📱 Texts to answer" to-do (DB trigger).
//
//   GET /api/fh-texts   → {number, messages:[{id, dir:"in"|"out", at, digits, name, person_id,
//                          body, status, opt_out}]}  newest first, last 1000; club admins only
class FhTextsController : public Controller {
public:
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    Response handleList(const Request& request);
};
