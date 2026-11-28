#pragma once
#include <memory>
#include <string>
#include "../core/Controller.h"

class GameRoster;

// /api/game — the game page's attribute editor (migration 636). Signed-in
// members read a team's players + attributes; club admins save them.
class GameRosterController : public Controller {
public:
    GameRosterController();
    ~GameRosterController() override;
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    std::unique_ptr<GameRoster> model_;
    Response handleRoster(const Request& request);
    Response handlePlan(const Request& request);   // mig 5088: GET /plan?team=&against=
    Response handleSlotVariant(const Request& request);   // mig 5088: PUT /slot-variant (team sheet: which variant he plays)
    Response handleSavePlayer(const Request& request);
    Response handleSaveLineup(const Request& request);
    Response handleGameCenterLineups(const Request& request);
    Response handleImportGameCenter(const Request& request);
    bool requireAdmin(const Request& request, Response* error);
};
