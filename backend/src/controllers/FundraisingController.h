#pragma once
#include <string>
#include "../core/Controller.h"

// FundraisingController — /api/fundraising, behind the #fundraising page
// (mig 5413).  Each fundraiser is its own project (fundraising_projects)
// with lines (fundraising_items): to-dos, money in, money out.  A ticked
// money line is money actually in / paid; unticked = expected.
//
//   GET  /api/fundraising/board
//   POST /api/fundraising/project          { id?, name, icon?, summary?, venue?, cadence?, status?, goal?, next_date?, notes? }
//   POST /api/fundraising/project/archive  { id }
//   POST /api/fundraising/item             { project_id, kind: todo|income|cost, label, amount? }
//   POST /api/fundraising/item/tick        { id, on }
//   POST /api/fundraising/item/delete      { id }
//
// Club admins only (403 for anyone else signed in).
class FundraisingController : public Controller {
public:
    void registerRoutes(Router& router, const std::string& prefix) override;

private:
    bool gate(const Request& request, Response* error, long long* personId);

    Response handleBoard(const Request& request);
    Response handleProject(const Request& request);
    Response handleArchive(const Request& request);
    Response handleItem(const Request& request);
    Response handleTick(const Request& request);
    Response handleDelete(const Request& request);
};
