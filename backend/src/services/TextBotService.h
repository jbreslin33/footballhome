#pragma once
#include <string>

// 📥 The text bot (migration 3100).  FH Assistant 1.8 forwards each incoming
// text to /api/phone-relay/device/inbox; texts from a member, a member's
// parent or a texted lead are kept (fh_text_bot_match) and handed here.
// Owner 2026-11-28: the AI answers "simple stuff" — a lead's yes gets the
// close text, a member's "what time is practice" gets the time — and
// anything it doesn't understand becomes a ✅ to-do in Football Home.
//
// One text, on its own thread:
//   1. wait text_bot_policy.settle_seconds; a later text from the same
//      number answers the burst instead (this one is 'folded');
//   2. STOP-style keywords → sms_opt_outs, no reply;
//   3. per-number daily cap → to-do;
//   4. Claude reads fh_text_bot_facts() and returns {action, reply, why};
//   5. reply / close → fh_text_bot_queue (FH Texter's guardrails), none →
//      done, todo or any failure → fh_text_bot_todo.
// The text itself stays unread in the phone's Messages app either way —
// only the default SMS app can mark it read.
class TextBotService {
public:
    static TextBotService& getInstance();

    // Handle phone_inbound_texts row `inboundId` in the background.
    void handleAsync(long long inboundId);

private:
    TextBotService() = default;
    TextBotService(const TextBotService&) = delete;
    TextBotService& operator=(const TextBotService&) = delete;

    void handle(long long inboundId);
    // Claude's decision for one text: action reply|close|none|todo.
    struct Decision { std::string action, reply, why, error; };
    Decision ask(const std::string& model, const std::string& effort,
                 const std::string& system, const std::string& factsJson);
    void todo(long long inboundId, const std::string& why);

    static constexpr const char* kApiUrl = "https://api.anthropic.com/v1/messages";
    static constexpr const char* kApiVersion = "2023-06-01";
    static constexpr const char* kFallbackBeta = "server-side-fallback-2026-07-01";
};
