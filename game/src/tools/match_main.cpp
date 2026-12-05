// game/src/tools/match_main.cpp — fh-game-match (G4.43; rewritten lean G5.23, DESIGN §8.121)
//
// N full matches of the REAL matchup through the live daemon's own path
// (server::loadMatchFromDb → GameServer, a no-op network). Every line is a
// number we hold a real one for — StatsBomb PL 2015/16 events or DFL
// tracking — printed with the real figure in brackets where it is one number.
// The old harness (3,500 lines measuring the deleted brain) is gone.
//
//   fh-game-match [matches=30] [minutes=90]
//
// Env: POSTGRES_HOST / _DB / _USER / _PASSWORD, GAME_TEAM_HOME / _AWAY,
// GAME_MATCH_SEED (base; match m plays seed base+m — a fixed sample); fixtures rotate
// over every team (round-robin, §8.133) unless GAME_TEAM_HOME / GAME_TEAM_AWAY pin one,
// GAME_PARAMS="key=value,..." (game_model_params numbers for the run; the DB
// is never written), GAME_DEAD_TRACE=1 (a stalled dead ball, every 10 s),
// GAME_HOLD_TRACE=1 (full-backs and wide men holding shape at 5 Hz: spot, velocity, intent; §8.128;
// =all: every role), GAME_SHOT_TRACE=1 (every shot: the opponents where they stand; §8.186),
// GAME_GS_TRACE=1 (the defending side at 5 Hz with the ball inside 12 m of its goal: each man
// pos>target@speed/toward target/asked and his order; =all: out to 30 m; §8.186),
// GAME_GOAL_TRACE=<path> (12/01, record only: every executed action, ownership change, restart and goal, one line
// each, for scripts/benchmarks_sim_goals_vs_real.py — how each sim goal was made, vs PL 2015/16).
// GAME_KEEPER_TRACE=1 (12/01, record only, stderr "KT": their loose ball in the last 45 m, every 3 ticks — ball, the
// defending keeper, his orders' why and target). GAME_CROSS_TRACE=1 (12/02, record only, stderr "CX": an open-play cross
// coming down through 2.4 m in the box — the ball and every outfielder: side, where, why).

#include "ai/concepts/TechniqueOf.hpp"
#include "ai/Brain.hpp"
#include "ai/Players.hpp"
#include "ai/Reads.hpp"
#include "core/Clock.hpp"
#include "net/INetworkTransport.hpp"
#include "persistence/FormationStore.hpp"
#include "server/GameServer.hpp"
#include "server/MatchSetup.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "taxonomy/Behaviour.hpp"

using namespace fh::game;

namespace {

const char* envOr(const char* k, const char* d) {
    const char* v = std::getenv(k);
    return v && *v ? v : d;
}

class NullTransport final : public net::INetworkTransport {
public:
    void setOnConnect(OnConnectFn) override {}
    void setOnDisconnect(OnDisconnectFn) override {}
    void setOnMessage(OnMessageFn) override {}
    bool send(ClientId, std::span<const std::uint8_t>) override { return true; }
    void disconnect(ClientId) override {}
    std::size_t clientCount() const override { return 0; }
    void poll(int) override {}
};

const char* const kRoleName[ai::kRoleCount] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
const char* const kDistName[4] = {"<12 m", "12-18", "18-25", "25+"};
const char* const kOutName[5] = {"goal", "keeper", "blocked", "off target", "other"};

// Everything counted, across all matches.
struct Stats {
    std::vector<double> top_speed;   // mig 5096: each outfield man's best smooth 1-s speed a match (DFL benchmarks_tracking_topspeed.py)
    long goals[2] = {}, w = 0, d = 0, l = 0, woodwork = 0, frame = 0, yel = 0, yel2 = 0, red = 0, abandoned = 0;   // Law 12.4 (mig 5384) cards   // Law 10 (mig 5382): shots off the frame; every contact
    // §8.198 REWIN: the win (side changes in play, the loser had it 1 s+) by the loser's nearest [5 bins] / the ball's kind [3]: n, given back by 3 s, dead by 3 s; the loser's nearest 1 s on
    long ct_loss[3] = {}, ct_win = 0, ct_back = 0;
    long bt_t[5] = {}, bt_e[5][4] = {}; std::vector<double> bt_len[5];   // §8.203 WHERE THE BALL LIVES
    long ps_a[6][3] = {}, ps_by[6][6] = {}, ps_d[6][3] = {}; std::vector<double> ps_nd[6], ps_db[6], ps_dl[6], ps_bl, ps_cd[6];   double pw_y[6][10] = {}, pw_x[6][10] = {}; long pw_n[6][10] = {};   // §8.204 POSSESSION WIDTH   // §8.204 PRESS SHAPE [their role][on/shadow/free], [their role][our coverer role]; [our role][on/shadow/neither]
    std::vector<double> fc_d[6][3][3], fc_cb[6]; std::vector<double> fc_bl[6]; long fc_cb3[6] = {}, fc_why[6][ai::kWhyCount] = {};   // §8.216 FORWARDS ON THEIR CBS [carrier role][ST/AM/WIDE][to CB / to ball / off our line]
    long ob_n[4] = {}, ob_e[4][3] = {}, ob_z[5] = {}, ob_zo[5][4] = {}, ob_ze[5][3] = {}; std::vector<double> ob_d[4], ob_c[4], ob_o1[4];   // §8.202 ON THE BALL by options at the start; end mate / theirs / dead
    long fl_n[3] = {}, fl_o[3][5] = {}, fl_os[3][5] = {}, fl_o3[3][5] = {}; std::vector<double> fl_fl[3], fl_nd[3][5], fl_vd[3], fl_va[3], fl_cl[3], fl_u[3], fl_g[3], fl_rd[3][6], fl_rl[3][6], fl_ry[3], fl_ryr[3][6]; long fl_rr[3][6] = {}, sl_n2[4][6] = {}, fl_wy[3][3] = {}, fl_wy3[3][3] = {}, fl_wys[3][3] = {}, fl_ln[3][2][2] = {}, pi_n[3] = {}, pi_f[3] = {}, pi_m[3] = {}, pi_o[3] = {}, pi_near[3] = {}, pi_wide[3] = {}, pi_lone[3] = {}, pi_fwd[3] = {}; std::vector<double> pi_g[3][4], pi_x[3][4]; std::vector<double> spc[3], spc_r[3][6], spc_p[3][2]; /* §8.219 SPACING */ long nb_n[3][5] = {}, nb_f[3][5] = {}; std::vector<double> ay_r[3][6], ay_b[3], ay_yb[4][6], in_c[3][3], in_p[3][3]; double sl_s2[4][6] = {}; long fl_sn[3] = {}, fl_bs[3] = {}, fl_gs[3] = {}, fl_bf[3][2] = {}, fl_bn[3][2] = {};   // §8.217 THE PASS IN FLIGHT [band][offset −0.8…+0.8 s]
    std::vector<double> rw_pc[8][6], rw_pg[8][6], rw_ly[8][6], rw_lnr[8][6], rw_lfr[8][6], rw_lcy[6]; long rw_ln[8][6] = {}, rw_lb[8][6] = {}, rw_lsp[6] = {}, rw_lsk[6] = {};   // §8.221 ROLE WIDTH [ball |y| 4 m bin][role]
    long wm_f[3] = {}, wm_k[3][4] = {}, wm_r[3][6] = {}, wm_car[3][6] = {}; std::vector<double> wm_ah[3], wm_in[3], wm_rah[3][6], wm_rin[3][6];   // §8.226 WING MATES [ball 0-18 / 18-35 / 35-52 wide]
    long rx_n[3][2][6] = {}, rx_f[3][2][6] = {}, rx_sp[3] = {}; std::vector<double> rx_m[3][2][6], rx_nd[3][2];   // §8.205 RACE OPTIONS [ball band 0-35/35-52/52+][by role / by distance][idx]: mates, free; margin when theirs; nearest opponent [free]
    std::vector<double> pp_t[2][2][4], pp_c[2][4];
    long cr2_n[4][2] = {}, cr2_ok[4][2] = {}, cr2_opt[2][5] = {}, cr2_mn[4] = {}, cr2_mok[4] = {};   // §8.200 CRUDE RACE [length band][theirs first]; options the passer had   // §8.199 PASS PACE [all, controlled][other, mate's pass][travel band]: s release->touch   // §8.198 CONTROL SPELLS
    long rw_n[5] = {}, rw_back[5] = {}, rw_dead[5] = {}, rw_kn[3] = {}, rw_kb[3] = {}, rw_n1[5] = {}, rw_b1[5] = {}; std::vector<double> rw_dL, rw_dW, rw_kdL[3], rw_kdW[3], rw_d1[5];
    // Shots (G5.23): by distance band; how each ended (first thing after it).
    long shots[2] = {}, shot_band[4] = {}, shot_out[5] = {}, band_goal[4] = {};
    long sbk[2][5] = {}; long np_k[2][5] = {}, np_dk[2][7][2] = {}, np_dg[2][7][2] = {}, np_rz[3][7] = {}; long lgs_n[4] = {}, lgs_k[4][5] = {}, lgs_le1[4][5] = {}; double lgs_g[4][5] = {}; long lr_cnt = 0, lr_n[6] = {}, lr_g[6] = {}; std::vector<double> tr_t[4]; long tr_none[4] = {}, tr_skip[4] = {}, tr_loss = 0; long trr_n[6][2] = {}, trr_none[6][2] = {}, trr_w1[6][2] = {}; long md_n[2] = {}, md_dbl[2] = {}, md_free[2] = {}, md_dn[12] = {}, md_dd[12] = {}, md_bn[3] = {}, md_bd[3] = {}, md_xn[3] = {}, md_xk[3] = {}, md_x2[3] = {}, os_n[3] = {}, os_k[3] = {}; std::vector<double> ln_d[3], ln_g[3]; long ln_rn[2][8] = {}, ln_rw[2][8][8] = {}; std::vector<double> ln_lag[2][2], ln_lag3[2][2]; std::vector<double> tl_v[4][5]; std::vector<double> tl_a[3][5], tl_t[3][5]; long ln3_n[3][5] = {};   /* [cb/fbb/fbf][hold mark press chase other]: actual / target m above the line, ball 35+ */   /* THE LINE: cb, fb_ball, fb_far, spread x band */   /* 12/04 MARK OVERLAP */   // §8.371 TURN REACTION (+ 12/04 by role, ahead / behind the ball)
 std::vector<double> lr_m[6], lr_y[6], lr_b[6], lr_bm, lr_by;   // §8.315 LOSS ROLES   // §8.314 LOSS THEN GOAL-SIDE   // §8.312 NO-PASS shots by goal-side 0-1 / 2+: rebound / off their clearance / off a deflection-block-keeper / regain <5 s / other   // §8.310 shots by aim (on / off target) ending: a defender's touch at <0.3 / 0.3-1 / 1-2 / 2+ s after the strike, out untouched
    long fr_n[4][4] = {}, fr_c[4][4] = {};   // §8.295 FOOT RELEASES by zone (own box / own third / mid / their third) x nearest opponent (<1.2 / 1.2-3 / 3-6 / 6+), clears
    long pwz_n[3] = {}, pwz_q[3] = {}, pwz_g[3] = {}; long pwz_k[2][6] = {};
    long lb_n[4] = {}, lb_o2[4] = {}, lb_both[4] = {}, lb_none[4] = {}, lb_lost[4] = {}; double lb_c[4][4] = {}; std::vector<double> lb_a[4], lb_d[4], lb_la[4], lb_ld[4], lb_own[4], lb_ay[4], lb_fl[4], lb_od[4], lb_ox[4], lb_oy[4];   // §8.317 LONG BALL FROM THE BACK [30-40 / 40-50 / 50+ / all]
    long od_n[5] = {}, od_z[5][10][3] = {}, od_l[5][6][3] = {};   // §8.316 OWN-THIRD PASS DIRECTION: [origin][end zone / length][n, high, not completed]
    long nk_n[5] = {};   // §8.335 releases that were no kick, by who has it next (the man himself / their outfielder / their keeper / out / a mate)
    long sf_why[32] = {}, sf_defl[2] = {}, sf_n = 0; std::vector<double> sf_s, sf_d, sf_md;   // §8.335 a pass the kicker has next himself: by his order, deflected or not, s after, m from the kick, the ball's furthest m from him
    long fw_n[4][2][4] = {}, fw_bad[4][2][4] = {};   // §8.336 FORWARD PASSES [band][ground / high][<10, 10-20, 20-30, 30+]
    long ml_who[4][2][5] = {};   // §8.335 not completed, ending under 10 m / beyond: who has it next
    long mr_n[5][2][2][2] = {}, mr_cd[5][5] = {}, mr_cv[5][4] = {}, mr_end[5][2] = {}, mr_len[5][3] = {}; std::vector<double> mr_off[5], mr_along[5];   // §8.334 PASS READ BY BAND
    long ml_n[4][10] = {}, ml_bad[4][10] = {};   // §8.333 MIDFIELD LOSSES: [18-35 / 35-52 / 52-70 / 70+][all, ground, high, <10, 10-20, 20-30, 30+, fwd, square, back]
    long mqh_w[32][2] = {}, mqh_l[4][2] = {}, mqg_u[5][2] = {}, mqg_w[32][2] = {};   // §8.340 square midfield: high by order / length [tried, lost]; ground by their nearest at the kick / order [tried, blocked <8 m]
    long ma_n[6][5] = {}, ma_h[6][5] = {}, ma_bad[6][5] = {};   // §8.342 midfield passes 5 m+ [angle 0-30 / 30-45 / 45-60 / 60-90 / 90-120 / 120+][5-10 / 10-20 / 20-30 / 30-40 / 40+ m]: tried, high, not completed
    long orl_n[5][4] = {}, orl_bad[5][4] = {}, orl_fn[2][4] = {}, orl_fbad[2][4] = {};   // §8.343 own-third passes [GK / CB / FB / DM-CM / other][fwd ground / fwd high / square / back]; the FB's [wide / inside]
    long fbl_n = 0, fbl_line[3] = {}, fbl_ins = 0, fbl_role[6] = {}, fbl_lo3 = 0; std::vector<double> fbl_opp, fbl_ah, fbl_insd, fbl_lo;   // §8.344 FB ON THE LINE
    long fbp_n = 0, fbp_d[5] = {}, fbp_r[6] = {}, fbp_still = 0, fbp_in3 = 0; std::vector<double> fbp_d1, fbp_cl, fbp_len;   // §8.345 THE PRESS ON HIM
    long fps_n = 0, fps_b[4] = {}, fps_onp = 0; std::vector<double> fps_fl, fps_len, fps_dk, fps_vk, fps_vr, fps_pace, fps_cl, fps_cls, fps_d0, fps_str, fps_ak, fps_a0, fhb_d[5]; long ec_n[3][2][4] = {}, ec_o[3][2][4] = {}, of2[2][3] = {}, of2_short[2] = {}; std::vector<double> of2_s[2];   /* §8.349 */   /* §8.348 */ long w3_n = 0, w3_e[7] = {}, w3_r[7] = {}, zo_n[5][2] = {}, zo_o[5][2] = {};   /* §8.347 */ long fhb_n[5] = {}, fhb_3[5] = {}, fwn_n[3] = {}, fwn_3[3] = {}, fwn_s[3] = {}; long fps_w[5] = {}; double fps_wc[5] = {}, fps_wp[5] = {};   // §8.346 THE PRESSER'S START
    long mq_t[3][2] = {};   // §8.340 … tried [dir][ground / high]
    long mq_n[3][6] = {};   // §8.340 midfield (35-70 m) passes not completed [fwd / square / back][blocked <8 m / deflected beyond / taken clean by theirs / out / the kicker or other / high]
    long tl_n[2][5] = {}, tl_h[2][5] = {}, tl_b[2][5] = {}, tl_o[2][5] = {}, tl_d[2][3] = {};   // §8.350 BLOCKED BY THE TOUCHLINE [0-5 / 5-14 m off it][direction]: passes / high / blocked / blocked then out; the blocker's m off the passer
    long mt_n[5] = {}, mt_z[5][3][2] = {}, mt_18[5] = {}, mt_35[5] = {};   // §8.352 A MATE THERE [ball band]
    long bz_n[2][5] = {}, bz_nx[2][5] = {}, bz_bx[2][5] = {};   // §8.351: open-play passes struck there / of them crosses / crosses blocked
    long bz_b[2][5] = {}, bz_t[2][5] = {}, bz_c[2][5] = {};   // §8.349 BLOCKED BY WHERE [wide][band of the kick]: blocked / then a throw-in / then a corner
    long bk_n[3][3] = {};   // §8.339 passes their man deflected [kick 0-35 / 35-70 / 70+ m off the line attacked][next: a mate / the kicker / theirs]
    std::vector<double> pc_v[2][4], pc_t[2][4];   // §8.337 PASS PACE [ground / off the ground][5-10, 10-20, 20-30, 30+ m]
    long hwb_n[5][5] = {}, hwb_s[5][5] = {};   // §8.359 HOW A STINT BEGAN [band][same man again / off a mate / a mate's ball that travelled / theirs before / play stopped before]
    long wbk_l[5] = {}, wbk_3[5] = {}, wbk_5[5] = {};
    long ea_n[3][2][3] = {}, ea_o[3][2][3] = {};   // §8.363 THE TACKLER'S ANGLE [touchline band][a second within 5 m][front / side / behind]   // §8.361 WON BACK: losses by band, its own again within 3 / 5 s
    long nx_n[5] = {}, nx_to[5][5] = {}, nx_air[5][5] = {}, nx_lost[5] = {}, nx_dead[5] = {}; std::vector<double> nx_d[5];   // §8.332 NEXT STINT
    long bt_on[5] = {}, bt_tr[5] = {}, bt_k[5] = {}, bt_ks[5] = {}, bt_k3[5] = {}; std::vector<double> bt_bo[5], bt_bt[5], bt_ms[5];   // §8.330 BAND TIME
    long cha_n[2] = {}, cha_a[2] = {}, cha_d[2] = {}, cha_a0[2] = {}, cha_d0[2] = {}, cha_on[2] = {}, cha_o3[2] = {}, cha_t3[2] = {}, cha_r[2][6] = {}; std::vector<double> cha_na[2], cha_nd[2], cha_rm[2][6];   // §8.329 THE CHANNEL AHEAD [ball in the middle / wide]
    std::vector<double> dx_n[6], dx_f[6], dx_1[6], dx_w, dx_c; long dx_p[6] = {};   // §8.328 the other side across on a deep wide ball: a role's pair near / far, a lone man; the outfield's width, mean
    std::vector<double> dg_bm[3], dg_gap[3][6]; long dg_why[3][6][2] = {};   // §8.327 by the spell's age: the ball's m off the attackers' line; by role his order's target depth minus his own (+ = his spot is further up); hold-shape orders / all
    long da_n[3] = {}, da_d[3] = {}; std::vector<double> da_near[3], da_deep[3], da_ro[3][6], dc_ro[6], dc_rm[6], dw_rm[6];   // §8.326 by the spell's age; the deep ball in the middle by role
    long dr_n[6] = {}, dr_k[6] = {}; std::vector<double> dr_d[6], dr_o[6], dr_y[6];   // §8.325 the other side by role on a deep wide ball
    long dc_n = 0, dc_dn0 = 0; std::vector<double> dc_near, dc_deep;   // §8.324 the same deep ball in the middle
    long dw_dn[4] = {}; std::vector<double> dw_near, dw_deep, dw_gap;   // §8.323 the other side's block on a deep wide ball
    long dw_n = 0, dw_t[2] = {}, dw_none = 0, dw_r[2] = {}, dw_l[2][5] = {}; std::vector<double> dw_y[2], dw_m[2], dw_o[2];   // §8.321 DEEP WIDE BALL [ST / WIDE]
    long la_n[6] = {}, la_c[6][5][2] = {}; std::vector<double> la_ay[6], la_dx[6];   // §8.319 LONG PASS ACROSS: [kicker centre / half / wide / 30-40 / 40-50 / 50+][lane][n, not completed]
    long or_n[2][2][2] = {}, or_cd[2][5] = {}, or_cv[2][4] = {}, or_why[4] = {}, or_rw[2][4] = {}, or_nv[2][4] = {}, or_nc[3][2] = {}, or_ns[3][2] = {}, or_z[2][2] = {}, or_zk[2][2] = {}, or_zw[2][2][2] = {};   // §8.309 OWN-THIRD PASS READ: [read at kick][read as kicked][kept / lost]; lost-but-read-ours by cutter metres / pace at the kick, by why the read missed   // §8.308 won 0-18 / 18-35 by the losing side's last touch: pass / clearance (foot or head) / block / header pass / ball forward (in behind, space) / other
   // §8.307 POSSESSIONS WON in open play by m off the goal attacked 0-18 / 18-35 / 35+; quick shots (5 s); goals
    long sch_n[4][4] = {}, sch_s[4][4] = {};   // §8.292 SHOT CHOICE: open-play releases by band (<12 / 12-18 / 18-25 / 25-35) x goal-side (0-1 / 2-3 / 4-5 / 6+), shots
    long so_n[6][4] = {}, so_g[6][4] = {}; std::vector<double> so_dt[6];   // §8.291 SHOT ORIGIN [direct fk / corner / free kick / throw-in / other / penalty][band]
    long rel_n[5] = {}, rel_shot[5] = {};
    long goal_by[ai::kWhyCount + 1] = {}, goal_own = 0;
    std::vector<double> near_band[5]; long near_n[5] = {}, near_gs[5] = {};
    long near_why[2][ai::kWhyCount] = {}, near_cvn[2] = {}; double near_cv[2] = {}, near_held[2] = {};
    long pz_n[10] = {}, pz_to[10][10] = {};
    long lfw_n[5][6] = {}, ch_n[6] = {}, ch_p[6][4] = {}; std::vector<double> ch_pk[6], ch_ld[6], ch_hr[6];   // §8.259 CHIP HEIGHT   // §8.256 LOFT FLIGHT by carry band x pass / clear / keeper / cross / other kick / header-deflection
    long fb_live = 0, fb_end[2][3] = {}; std::vector<double> fb_d[2];   // §8.254 FREE BALL [struck / touch][same / other / dead]
    long rcz_n[6] = {}, ctt_n[5][3] = {};   // ctt_: §8.253 CONTESTED TOUCH [opponent band][kept / theirs / neither]   // §8.252 REWIN by cause: none / tackled / shot / other ball action / pass completed / pass failed
    long plk_n[3][5] = {}, pl10[6] = {}, shp_n[5][3] = {}, shp_ok[5][3] = {};   // shp_: §8.249 SHORT PASSES <20 m by band x forward/lateral/back   // §8.248 PASS LENGTH: [outfield open / keeper open / goal kick][0-20/20-40/40-50/50-70/70+ m]
    long pro_n[2][7][8] = {};   // §8.243 PASS ROLES: [own half?][passer role, GK = 6][receiver role + 1, 0 = none]
    long pwhy_n[ai::kWhyCount + 1] = {}, rwhy_n[3][ai::kWhyCount] = {}, clr_out[3] = {}; std::vector<double> clr_dx[3], clr_ay[3];   // §8.243: passes by why; open-play releases by why and third; a clearance's end (mate / theirs / out)
    long zm_f[15] = {}, zm_n[15][15] = {}, zm_0[15][15] = {}; long zm_r[15][15][ai::kRoleCount] = {}, zm_c[15][ai::kRoleCount] = {}; double zm_tl[15][15][ai::kRoleCount] = {}, zm_ay[15][15][ai::kRoleCount] = {};   // §8.190: where they stand   // §8.189: by role, and who has it   // §8.160: mates by zone, by the ball's zone
    long bx_gf[2][2] = {}, bx_g[2][2][5] = {}; long bx_lf[6][2] = {}, bx_li[6][2] = {}, bx_lst[6][2] = {}; double bx_lsd[6][2] = {}; long bx_sf[6][3] = {}, bx_si[6][3] = {}; long bx_ch[6] = {}, bx_i2[6] = {}, bx_was[6] = {}; double bx_mv[6] = {};   // §8.162: in the box now, there 2 s before, moved
     long bx_f[6] = {}, bx_in[6] = {}, bx_run[6] = {}; double bx_run_tl[6] = {}, bx_ln[6] = {}, bx_lead[6] = {}, bx_deep[6] = {}, bx_cbm[6] = {}, bx_gap2[6] = {}; long bx_drole[6][ai::kRoleCount] = {};   // ours in the box zone (0-18 m, |y| < 20.16) by the ball's zone (DFL box)   // passes as played: origin zone → end zone (the pass policy's grid)   // the nearest defender to the man on the ball, by band (DFL press)   // each goal by the last kick's why (+ none), own goals   // balls let go in open play by distance (<12, 12-18, 18-25, 25-35, 35+), and shots
    // Concept acts, StatsBomb's cuts (G5.17).
    long pass_ok = 0;
    // In behind (G5.27, benchmarks_tracking_behind.py): passes met past their line as it stood at the kick.
    long tkl[2][3] = {};
    long tke[2][4] = {}, tkb_n[4] = {}, tkb_out[4] = {}, tkq_n[2] = {}, tkq_out[2] = {}, tkq_got[2][2] = {}; double tkq_d[2] = {};   // §8.367 squirts <5 m off the line: [toward the line?] n / out / taken by [same side as tackler?] / m rolled before taken;   // + by m off the touchline: won tackles, squirted out of play   // §8.367 TACKLE ENDS: clean / squirt x next ball tackler live / tackler restart / carrier live / carrier restart
    long tick_n = 0, tick_live = 0, dead_n[15] = {}, out_by[3][ai::kWhyCount + 1] = {}; std::vector<double> dead_s[15]; long fouls = 0, pens = 0, pen_goals = 0, tkl_area = 0, area_rec = 0, area_ticks = 0;
    long tk_spells = 0, tk_frames = 0, tk_press = 0, tk_takeon = 0, tk_press_z[5] = {};
    long press_why[ai::kWhyCount] = {}, press_d[5] = {}, gap_h[10] = {}, led = 0, bh_pass = 0, bh_n = 0, bh_ok = 0, bh_air = 0, bh_fwd = 0, bh_frun = 0, bh_z[10] = {};
    struct ArR { double gs, dl, deep, db, drop, fast; bool ok = false; double bl = 0, ay = 0; }; std::vector<ArR> ar[5];   // §8.225 ARRIVE
    long fn_gs[5][4] = {}, fn_bg[4][3][4] = {}; std::vector<double> fn_gk[4][3];   // §8.223 FINISH: goal / saved / blocked / off by goal-side
    long sx_gs[5] = {}, sx_gs_g[5] = {}, sx_tb[4] = {}, sx_tb_g[4] = {}; std::vector<int> sx_tb_gs[4], sx_bd_gs[4];   // §8.186 SHOT CONTEXT
    long gsd_n[4] = {}, gsd_k[4][4] = {}; std::vector<int> gsd_g[4]; std::vector<double> gsd_deep[4];   // §8.186 GOAL-SIDE
    double sl_xy[ai::kRoleCount] = {}, sl_xx[ai::kRoleCount] = {}; long sl_n[ai::kRoleCount] = {}; std::vector<double> sl_w[ai::kRoleCount][2];   // §8.189 SLIDE BY ROLE
    long xz_n[4][3] = {}, xz_c[4][3] = {}; long ar_carry = 0, ar_pass = 0, ar_pass_wide = 0, ar_within = 0; long rce_n[4] = {}, rce_ok[4] = {}, rce_role[ai::kRoleCount] = {}, rce_won_by[ai::kRoleCount + 1] = {}; std::vector<double> rce_me, rce_def, rce_gk, rce_vt; long dwl_n[ai::kWhyCount] = {}, dwl_ok[ai::kWhyCount] = {}, dwl_out[ai::kWhyCount] = {}, dwl_gk[ai::kWhyCount] = {}; std::vector<double> dwl_len[ai::kWhyCount];   // §8.191 DOWN THE LINE by kind   // §8.191 ARRIVE in the crossing zone (their line 0-18 m, |y| 14+)   // §8.188 RELEASES BY ZONE: open-play passes by origin (their line 0-6/6-18/18-30/30+ x |y| 24+/14-24/centre), crosses
    double iw_n[2][3] = {}, iw_dy[2][3] = {}, iw_dx[2][3] = {}; long iw_e[2][3] = {};   // §8.188 INWARD [carried / passed][centre / mid / wide]
    long gc_n[3][3] = {}, gc_g[3][3] = {}, gc_box[3][3] = {}, gc_dl[3][3] = {}, gc_tg[3][3] = {}, gc_tbox[3][3] = {};   // §8.292 BY THE BALL'S CELL [m off the line][|y|]
    std::vector<int> gsd_tbox[4], gsd_tg[4]; long gsd_ow[4][ai::kWhyCount + 1] = {}, gsd_on[4] = {};   // §8.292: by their order targets; the order of each man outside the box
    std::vector<int> gsd_dl[4], gsd_box[4]; std::vector<double> gsd_ay[4], gsd_by[4];   // §8.187: deeper than the ball, in the box, across from the ball
    long bt_n[2][2] = {}, bt_shot[2][2] = {}, bt_goal[2][2] = {};   // §8.186 IN BEHIND THEN [high][completed]
    std::vector<double> bh_gap, bh_spd, bh_vx, bh_lead, bh_t, bh_len, bh_past, bh_mtl;
    double up_sum = 0;   // §8.264
    long bblk = 0;   // §8.269 body blocks (any ball)
    struct WpCell { std::vector<double> d0, dt[5], vt[5], tt, pace, peak; long far0 = 0, reach = 0; };   // §8.275 WIDE PACE
    WpCell wp[3][2][3][2]; std::vector<double> wp_dur[2];
    int wps_tm = -1, wps_won = 0; long wps_k0 = 0;
    std::vector<double> fbd_a[2][3][3], fbd_o[2][3][3], fbd_a5[2][3][3];   // §8.280 FB DEPTH [near/far][ball band][age]: m ahead of the ball, off his line; ahead, those within 5 m
    long cl_n[8] = {}, cl_c[8] = {}, cl_t[8] = {}, hc_n[8] = {}, hc_c[8] = {}, hc_t[8] = {};
    long atk_n[3] = {}; double atk_c[3][5] = {};   // §8.289 AT THE KICK [corner / fk 18-35 into box / fk 35-52 into box]: attackers, defenders in their box, defenders in the 6-yd box, attackers / defenders within 25 m (box's width)
    long bxh[6] = {}, fkb_n[8] = {}, fkb_box[8] = {}, fkb_shot[8] = {}, fkb_all = 0, fkb_lost = 0; std::vector<double> fkb_hold;   // §8.288 + FREE KICKS by spot (0-25/25-35/35-52/52+ x inside/wide): into their box / shot   // §8.288 BOX HEADERS by delivery: cross / corner / free kick / long ball / throw-in / other
    long hdr_n[10] = {}, hdr_k[10][3] = {}, hdr_nod_own[10] = {}, hdr_nod_end[10] = {};   // §8.287 HEADERS by spot (5 bands x inside/wide): kind clear / at goal / nod; a nod's next owner ours / anyone   // §8.286 foot clearances by spot; their corner / throw-in
    long bs_st[4] = {}, bs_runs[4] = {}; std::vector<int> bs_len[4];   // §8.285 BALL STATE: on a man / contested / travelling / loose (5 Hz)
    long wng[2][4] = {}, ib_n[3][3] = {}, ib_k[3][3] = {};   // §8.281 INTO THE BOX FROM WIDE   // §8.278 WING [centre / wide origin][n, far, far wing occupied, far and occupied]
    long swf_n[4] = {}, swf_k[4] = {}, swf_w[4] = {}, swf_nz[3][4] = {}, swf_kz[3][4] = {};   // §8.278 SWITCH BY FAR WIDEST
    long th_n = 0, th_end[6] = {}, th_got = 0; std::vector<double> th_dur, th_dur_got, th_t5, th_d_end, th_gap, th_gx, th_gy, th_v, th_age[3], th_ta[3], th_ma[3], th_ln[3];   // §8.277 TOUCH HOLD: rolled FB episodes; end: spell / band / side / order / branch / other   // §8.276: the WIDE PACE spell now (side, won, first tick)
    long ws_zn[3][3] = {}, ws_in[3][2][3] = {}, ws_wn[3][2] = {}, ws_win[3][2] = {}; std::vector<double> ws_age; long ws_rn[3][3][2][3] = {}, ws_r5[3][3][2][3] = {};   // §8.276 ws_r*: [FB/DM/WIDE][ball band][near/far][age] WIDEST BY SPELL AGE [age 0-3/3-8/8+][near/far][ball band]; [age][restart/won]   // [FB/DM/WIDE][restart/won][ball band off the goal line attacked][near/far]
    long ch_tl[4] = {}, ch_gl[4] = {}, ch_rtl[4] = {}, ch_wide[2][4] = {}, ch_r0f[4] = {}; long wk_n[3] = {}, wk_b[2][3][4] = {}, wk_r[2][3][8] = {}; std::vector<double> wk_rw[3][3][2], wk_ft[3][2]; long wk_fw[3][32] = {};   // §8.274 [FB/DM/WIDE][ball band][near/far]; FB's Hold target off the line, FB's order [FB/DM/WIDE][ball band][near/far]   // §8.272 kicks by touchline / goal-line band
    long ch_k = 0, ch_kept = 0, ch_loose = 0, chb_k[4][5] = {}, chb_kept[4][5] = {}, chb_loose[4][5] = {};   // §8.271 PASSES CHARGED DOWN
    long bp_where[2][4] = {}, bp_out[2][4][3] = {};   // §8.272 blocked passes by [touchline band | goal-line band][band] and corner / throw-in / goal kick
    long bs_n[2] = {}, bs_end[2][5] = {}; std::vector<double> bs_t[2], bs_d[2];   // [shot, pass]   // §8.270 BLOCKED SHOTS: corner / other out / attackers / defenders / keeper; in-play next touch time, distance
    long bhh_n[2] = {}, bhh_ok[2] = {}, bhh_who[2][3] = {}; std::vector<double> bhh_tl[2];   // §8.266 IN BEHIND BY HEIGHT
    long spd_n[3] = {}, spd_g[3] = {}, spd_k[3][5] = {}; std::vector<double> spd_b2[3], spd_b4[3];   // §8.265 SHOTS PAST THE DEFENCE
    long side_press[2] = {}, side_press_hi[2] = {}, side_pass[2] = {};   // the coach-model VS test (benchmarks_lfc_coach_change.py): per side (0 home, 1 away)
    long ppda_pass[2] = {}, ppda_act[2] = {};
    std::map<std::string, long> tq_n, tq_ok;
    std::map<std::string, long> pq_n, pq_ok;   // R3 check: per PLAYER "team|name|technique" — passes aimed at a mate and kept   // R2 (11/30): our executed actions named as taxonomy techniques (ai/concepts/TechniqueOf) — GAME_TECHNIQUES   // 11/30 PPDA per side (benchmarks_team_manager_profiles.py): passes in the passer's own 60 % / the other side's tackles + interceptions + fouls there
    long press = 0, cpress = 0, passes = 0, switches = 0, crosses = 0, crosses_ok = 0, crosses_why = 0, cutbacks = 0, takeon = 0, takeon_ok = 0, fc[5] = {}, dm_sp[6] = {}, dm_cnt[6] = {}, dmp_cnt[6][5] = {}, dm_men = 21, stall_n = 0, stall_10 = 0; double stall_s = 0, dm_sum[6] = {}, dm_mov[6] = {}, dmp_sum[6][5] = {}, dmp_mov[6][5] = {}; long stall_pad = 0,   /* G5.262 (§8.368) FACED: past him / lost clean / knocked loose / kicked it away / other */ toe_n[5][4] = {}, toe_x[5][4] = {}, toe_why[64] = {}, tko_n[5] = {}, tko_ok[5] = {},   // §8.366 TAKE-ON ENDS: failed by cause x next ball; by band
         ret = 0, ret_base = 0, carry10 = 0;
    // Phases (G5.21).
    long ph[ai::kPhaseCount] = {}, ph_n = 0;
    // 12/03 PHASE AGREEMENT (game/CONCEPTS.md "The player's brain" slice 2, game-brains.md §10c): each outfielder's own read
    // of whose ball it is (Brain::phaseOfPlayer) against his team's, 5 Hz. Samples / agreeing; team samples / all ten
    // agreeing; team-minutes / with a split; each split's length (s). Per-match state: pa_since, pa_min_*.
    long pa_n = 0, pa_agree = 0, pa_team_n = 0, pa_team_all = 0, pa_min_n = 0, pa_min_split = 0;
    long pa_since[2] = {-1, -1}, pa_min_at = -1; bool pa_min_any[2] = {false, false}; std::vector<double> pa_split_s;
    // Entries inside 30 m and the carry through the block (G5.19b / G5.20).
    long en = 0, en_spd[3] = {}, en3 = 0; double en_gs = 0, en_deep = 0, en3_b = 0, en3_gs = 0, en3_deep = 0, en3_line = 0;
    long cy = 0, cy_first[8][2] = {}, cy_rn[ai::kRoleCount] = {}, cy_rgs[ai::kRoleCount] = {};
    double cy_du = 0, cy_m = 0, cy_gs0 = 0, cy_pass = 0, cy_gs1 = 0, cy_near0 = 0, cy_close = 0, cy_eng = 0, cy_w5 = 0,
           cy_rd[ai::kRoleCount] = {};
    // Shapes by ball band (DFL): defending, metres off its own line; in possession, off THEIR line.
    long ds_f[10] = {}, ds_n[10][ai::kRoleCount] = {}; double ds_mid[10] = {}, ds_s[10][ai::kRoleCount] = {};
    long dt_n[10][ai::kRoleCount] = {}; double dt_s[10][ai::kRoleCount] = {}, dt_v[10][ai::kRoleCount] = {}, dt_a[10][ai::kRoleCount] = {};   // holders' targets and speed toward their own line
    long ps_f[10] = {}, ps_n[10][ai::kRoleCount] = {};
    double ps_back[10] = {}, ps_mid[10] = {}, ps_front[10] = {}, ps_s[10][ai::kRoleCount] = {};
    double fit_n = 0, fit_b = 0, fit_m = 0, fit_bb = 0, fit_bm = 0, gap_s[ai::kRoleCount] = {}; long gap_n[ai::kRoleCount] = {};
    // RECOVERY (§8.128, benchmarks_tracking_recover.py): the side without it, by s since it lost it.
    long rc_n[5] = {}, rc_s[5][3] = {}, rc_fb[5] = {}; double rc_v[5] = {}, rc_back[5] = {};
    long rc_fast[ai::kWhyCount][3] = {}, rc_fast_role[ai::kRoleCount] = {}, rc_hold_near[3] = {};   // + holders with the ball inside 40 m of their goal
    long rc_zn[2] = {}, rc_z[2][3] = {}, rc_zk[2][5] = {}, rc_zkb[2][5] = {};   // + by s since lost: steps, 5+ back
    long rc_gap[4] = {}, rc_gapb[4] = {};
    // §8.187 HOLD SPOT: the side without it, holders, 5 Hz — his spot's speed (target moved over 0.2 s, same
    // order both ends) v his own, by the ball [0 carried by them / 1 free]; lag added by the spot / closed by him.
    std::vector<double> hs_rl[2][ai::kRoleCount];
    long hs_n[2] = {}, hs_sp[2][4] = {}, hs_mv[2][4] = {}; double hs_lag[2] = {}, hs_add[2] = {}, hs_close[2] = {}, hs_jump_add[2] = {};
    long pc_n[13] = {}, pc_g[13] = {}, pc_k[13] = {}, pc_p[13] = {};
    long sc_n[4][7] = {}, sc_s[4][7] = {};
    long ln_n[4] = {}, ln_b[4] = {}; std::vector<double> ln_near;
    long lo_f = 0, lo_1 = 0, lo_k[4] = {}, cb_n = 0; double cb_gap = 0, cb_mid = 0;
    long wg_n[4][10] = {}; double wg[4][10] = {};   // settled CB / FB pair gaps by band   // §8.138: the lane in open play, the CB pair
    std::vector<double> sh_near, sh_held; long sh_gs = 0;   // at the strike: nearest opponent to the shooter, s on the ball   // §8.138: bodies in the ±1 m lane at the strike; blocked by count   // the save curve: aimed on target, saved (held/parried) or scored, by band x keeper gap   // §8.135: shots by aimed cell ([0] = aimed off): n, goals, keeper holds, keeper parries
    long sh_n[5][ai::kRoleCount][3] = {}; double sh_at[5][ai::kRoleCount][3] = {}, sh_tg[5][ai::kRoleCount][3] = {};   // §8.143: possession side, ball still: holders / box runners / other, at v target
    std::vector<double> st_short[10];   // §8.144: every ST's metres short of their line
    long gb_f[4] = {}, gb_k[4][11] = {}; double gb_v[4][11] = {};   // §8.145: men by gap short of their line (2 m bins from -4), speed at goal
    long rn_n[4] = {}, rn_r[ai::kRoleCount] = {}, rn_past = 0; std::vector<double> rn_g0, rn_min, rn_len;   // §8.145: runs
    std::vector<float> rq[4][ai::kRoleCount];   // §8.145: each role's gap short of their line
    long lg_n[2][5] = {}, lg_m[2][5][ai::kRoleCount + 1] = {}; double lg_dA[2][5][ai::kRoleCount + 1] = {}, lg_dg[2][5][ai::kRoleCount + 1] = {};   // §8.146: their line moves
    double lg_xy[2][ai::kRoleCount + 1] = {}, lg_xx[2][ai::kRoleCount + 1] = {}, lg_sx[2][ai::kRoleCount + 1] = {}, lg_sy[2][ai::kRoleCount + 1] = {}; long lg_s1[2][ai::kRoleCount + 1] = {};
    std::vector<float> lg_g[2][5][ai::kRoleCount + 1], lg_f[2][5];
    long ro_n[ai::kRoleCount] = {}, ro_sides = 0;
    long is_n = 0, is_bn = 0, is_got[5] = {}; double is_best = 0, is_t = 0, is_spot = 0, is_rd0 = 0, is_od0 = 0;   // §8.156: balls into space: got by him / a mate / them / out / nobody
    long ws_n = 0, ws_from[6] = {}, ws_as[9] = {}, ws_ok[9] = {};
    long fn_reach[4] = {}, fn_end[4][4] = {}, fn_entry[4][2] = {};   // §8.228 FUNNEL: spells reaching each band (52+ / 35-52 / 18-35 / 0-18 m off their line); by deepest band, shot / lost pass / lost on the ball / dead
    long sp_vb[8] = {}, ps_h[15] = {}, pe_n[3] = {}; double pe_v[3] = {}; double sp_since[10] = {}, sp_before[5] = {}, sp_net[4] = {}, sp_path[4] = {}, sp_dur[4] = {}; long sp_since_n[10] = {}, sp_before_n[5] = {}, sp_n[4] = {};   // §8.232 SPELL PACE
    double rp_pre[2][5] = {}, rp_f0[2] = {}; long rp_n[2] = {}, rp_slow[2] = {}, rp_hin[2][7] = {}, rp_hf0[2][7] = {}, rp_why[2][3][32] = {}, rp_bn[2][3] = {}; double rp_len[3] = {}, rp_ft[3] = {}; long rp_kk[3][4] = {}, rp_lh[3][8] = {}, rp_l3[3] = {}, ob_h[4] = {}, rv_n[4] = {}, rv_still[4] = {}, tf_n[3] = {}, tf_s[3][5] = {}, pk_a[4] = {}, pk_p[4] = {}, ob_w[32][4] = {}, hq_sv[5] = {}, hq_gap[5] = {}, hq_n = 0; double hq_sv_m = 0, hq_gap_m = 0, hq_v_by_sv[5] = {}; long hq_v_by_sv_n[5] = {}, hq_j[5] = {}, hq_dir[4] = {}, obc[3][4] = {}, obd[4][4] = {}, hq_br[5] = {}, hq_brj[2][5] = {}; double rv_v[4] = {}, rv_away[4] = {}, tf_v[3][5] = {}; double rp_v0[3][4] = {}, rp_va[3][4] = {}, rp_kl[3][4] = {};   // §8.234 RECEIPT PACE: [won / loose, pass received]
    struct { long n = 0, chase = 0, wfull = 0, steps = 0, contact = 0; double wish = 0, after = 0, desire = 0, gait = 0, top = 0, vw = 0, v0 = 0, v1 = 0, ang = 0; long vb[8] = {}, vwb[8] = {}; } cd;   // §8.233 (World's Fixed64 sums, summed over matches as doubles here)
    long cw_n[ai::kWhyCount] = {}, cw_flip = 0, cw_fn = 0; double cw_cos[ai::kWhyCount] = {}, cw_v[ai::kWhyCount] = {}, cw_turn = 0;   // §8.233 by his why: cos(vel, his move), speed; tick-to-tick turn of his move
    long ov_n[5] = {}, ov_why[ai::kWhyCount] = {}, ov_ticks = 0, ov_spells = 0; double ov_sum = 0, ov_drawn = 0, ov_act = 0;   // §8.232 HOLD OVERRUN: spell time past the drawn hold
    long fo_n[5] = {}, fo_past[5] = {}, fo_lost[5] = {}, fo_kept[5] = {};   // §8.231 FACED outcomes by zone (benchmarks_tracking_takeon.py)
    long cl_h[10][2][12] = {}, cl_atg[10][2] = {}; double cl_len[10][2] = {};   // §8.229 CARRY LINE [zone][pressed][sector in 0-5 / out 6-11]
    long ct_n[2][3] = {}, ct_n10[2][3] = {}; double ct_len[2][3] = {}, ct_fw[2][3] = {}, ct_s[2][3] = {}, ct_mlen[2][3] = {}, ct_ms[2][3] = {};   // §8.228 CARRY BY THIRD [pressed][own/middle/final third]
    std::vector<double> hz_t[10][2], hz_d[10][2], hz_in[10][2], hz_fw[10][2];   // §8.227 HOLD BY ZONE [receipt zone][pressed]: s on the ball, m let go from the receipt; of 5 m+ in / forward   // §8.155: spells starting wide (|y| 14+) 18-35 m out: let go from / as
    long lq_h[6][61] = {};   // §8.152b: their line (min with the ball) by whole metres, by the ball's zone
    long ft_c[9] = {}; double ft_g[9] = {}; double ft_tg = 0, ft_v = 0, ft_lv = 0, ft_cmd = 0; std::vector<float> ft_age;   // §8.151: the front man 4+ m short (ball 20-50 out): what he is
    int rn_wh[32] = {}; long rn_whn[ai::kWhyCount + 2] = {}; std::vector<double> rn_wm[ai::kWhyCount + 2], rn_wt[ai::kWhyCount + 2]; double rn_tg[32] = {}; std::string rn_tr[32];   // §8.193 GAME_RUN_TRACE: the run's frames
    double rn_vs[32] = {}, rn_vx[32] = {}; std::vector<double> rn_mv, rn_pk;   // §8.194 run speed: mean, peak   // §8.193: every run by his order at its start: where it got to, and his target's gap then   // §8.150: a ball-still run by his order at its start (+ front man, second man)   // §8.148: outfield starters by role
    long sp_id = 0, sp_last_k = -100, sp_of[32] = {}; int sp_att = -1; double sp_s[32] = {}, sp_ss[32] = {}; long sp_k[32] = {};   // §8.146: each man's spell
    std::vector<double> sp_mean[ai::kRoleCount]; double sp_w[ai::kRoleCount] = {}; long sp_wn[ai::kRoleCount] = {};
    long rn_k[32] = {}, rn_last[32] = {}; double rn_s0[32] = {}, rn_sm[32] = {}; int rn_z[32] = {}, rn_b[32] = {}; long rn_nb[2] = {}; std::vector<double> rn_minb[2]; long run_why = 0, run_el[ai::kRoleCount] = {}, run_st[ai::kRoleCount] = {}, run_was[32] = {}, run_c[4] = {};
    double tn_as[25] = {}; long tn_an[25] = {}, tn_n[4] = {}, tn_z[4] = {}; std::vector<double> tn_L[4], tn_b[4], tn_f[4], tn_d[4]; std::vector<std::pair<int, double>> tn_g[4], tn_gk[4]; long tn_nk[4] = {}; std::vector<double> tn_dk[4]; long hb_n[3] = {}, hb_both[3] = {}, hb_o2[3] = {}, hb_none[3] = {}, hb_lost[3] = {}; std::vector<double> hb_a[3], hb_d[3], hb_cd[3], hb_ct[3], hb_rd[3], hb_cv[3]; long hb_c[3] = {}, hb_why[3][ai::kWhyCount + 1] = {}; std::vector<double> hb_from[3]; long aer_d = 0, aer_l = 0, aer_c = 0, aer_g = 0, wsp_n[4] = {}, wsp_l[4][3] = {}, lk_n[3][3] = {}, lk_k[3][3] = {}; std::vector<double> wsp_f[4][2]; long mk_n[2][3] = {}, mk_2[2][3] = {}, mk_35[2][3] = {}, mk_5[2][3] = {}; std::vector<double> mk_r[2][3], mk_pa[2][3], mk_len[2][3], mk_al[2][3]; std::vector<double> mf_d[2][4][2]; long mf_n[2][4][2] = {}, mf_2[2][4][2] = {}, mf_gs[2][4][2] = {}; std::vector<double> mf_cb[3][5]; long mf_cn[3][5] = {}, mf_c3[3][5] = {}, mf_mk[4] = {}, mf_mgs[4] = {}, mf_all[4] = {}; std::vector<double> mf_md[4]; long hn_why[3][ai::kWhyCount] = {}; long hp_n[3] = {}, hp_ok[3] = {}, hp_du[3] = {}, hp_duc[3] = {}; std::vector<double> hp_len[3]; long hl_n[3][6] = {}, hl_h[3][6] = {}, hl_hc[3][6] = {}, hl_gc[3][6] = {}; std::vector<double> hn_d[3][ai::kWhyCount]; long hm_n[3] = {}, hm_on[3] = {}; std::vector<double> hm_d[3]; long pk_n[3] = {}, pk_k[3] = {}, pk_near[3] = {}, pk_w2[3] = {}, pk_same[3] = {}; double pk_even[3] = {}, pk_drc[3] = {}, pk_dm[3] = {}; long hd_n[3][3][6] = {}, hd_h[3][3][6] = {}, gp_n[10] = {}, gp_k[10] = {}, gp_h[10] = {}, gp_ok[10] = {}; std::vector<double> gp_len[10]; std::vector<double> ev_acc[9], ev_brk[9], ev_lat[9], ev_rad[9]; long ev_n[9] = {}; std::vector<double> cr_ah[7], cr_sd[7], cr_iv[7], cr_pk[7]; long cr_t[7] = {}, cr_f[7] = {}; long cr_lost = 0, cr_steal = 0; long kf_n[2][3] = {}, kf_ok[2][3] = {}, kw_n[4] = {}, kw_ok[4] = {}, kf_wait = 0, kf_wt = 0, kf_cancel = 0; std::vector<double> ft_r, ft_g5, ft_g10; long ft_n = 0, ft_kept = 0; long pt_n = 0, pt_rel[4] = {}, pt_near = 0; std::vector<double> pt_q5; long hp_oc[3][7] = {}; std::vector<double> lf_ang[5], lf_pk[5], lf_dn[5], lf_ld[5], lf_v[5]; long lf_n[5] = {}; std::vector<double> hf_d[3][8], hf_t[3][8], hf_v[3][8]; long hf_n[3][8] = {}, hf_w[3][8][ai::kWhyCount + 1] = {}, hf_bj[3][8][5] = {}; std::vector<double> hf_cd[3][8], hf_cv[3][8], hf_c0[3]; long hf_never[3] = {}, hf_all[3] = {}, wc_n[3] = {}, wc_me[3] = {}, wc_none[3] = {}, wc_nbj[3][5] = {}, wc_ow[3][ai::kWhyCount + 1] = {}, wc_owd[3][ai::kWhyCount + 1] = {}, wc_kc[3] = {}, wc_ta[3] = {}; std::vector<double> wc_od1[3], wc_odn[3], wc_nd1[3], wc_ca[3], wc_cn[3], wc_cc[3]; std::vector<double> hl_d[3], hl_a[3], hl_da[3], hl_t[3], hl_v[3]; long mp_av[2][3][5] = {}, mp_pk[2][3][5] = {}, mp_n[2][3] = {}; std::vector<double> rs_t[2], rs_r[2], rs_c[2], rs_dt[2]; long rs_in3[2] = {}, rs_far[2] = {}, rs_why[2][ai::kWhyCount] = {}, rs_kind[2][2] = {}, rs_kin3[2][2] = {}, rs_zn[3] = {}, rs_z3[3] = {}, rs_ln[2][4] = {}, rs_lt3[2][4] = {}, rs_lr3[2][4] = {}, rs_sn[2][4] = {}, rs_s3[2][4] = {}; std::vector<double> rs_sc[2][4];   // §8.184 MARKED PICK [all, completed]   // §8.183 RECEIVER SPACE   // §8.182 PRESSED TOUCH   // §8.181 FIRST TOUCH   // §8.180 KICK FOOT   // §8.179 CARRY   // §8.178 BODY ENVELOPE   // §8.177 TO OUR KEEPER   // §8.176 HIGH BY DIRECTION   // §8.175 PASS PICK   // §8.174 the nearest defender's job at the drop   // §8.173 MARKING, EVERY FRAME   // §8.173: the receiver's marker at the kick
    // §8.172: the side in possession's own line, all frames and as it loses the ball
    std::vector<double> fs_1[5], fs_2[5], ft_L[4], ft_A[4], bk_top[10];   // bk_top §8.171: the block's most advanced man   // §8.171: the front two by seconds since the spell began
    long fj_t = 0, fj_why[5] = {}, fe_why[6] = {}; std::vector<double> fj_ten, fj_end, fj_new, fj_old, fj_mv, fe_ten, fe_new, fe_mv;   // §8.164: the front man's tenure (benchmarks_tracking_frontjob.py)
    long fm_n[10] = {}, fm_w1[10] = {}, fm_w2[10] = {}, fm_w4[10] = {}, fm_past[10] = {}, fm_r[10][ai::kRoleCount] = {}; double fm_gap[10] = {}, fm_gap2[10] = {}, fm_dy[10] = {};   // §8.144: the front man v their line
    long pl_n[5][4] = {}; long pl_k[5][4][ai::kRoleCount] = {}; double pl_s[5][4][ai::kRoleCount] = {}, pl_line[5][4] = {}, pl_front[5][4] = {};   // §8.143: the side in possession, the same split
    long dl_n[10][4] = {}; long dl_k[10][4][ai::kRoleCount] = {}; double dl_s[10][4][ai::kRoleCount] = {};   // §8.142: settled shape by band x the ball's speed at them over 1 s
    long dp_n[2][10][ai::kRoleCount] = {}; double dp_s[2][10][ai::kRoleCount] = {};   // §8.131: shape settled (6 s+ since lost) / transition   // holders in danger by metres off their spot: steps, 5+ back   // the ball inside 40 m of their goal / further: steps, 5+ back / up / across   // 5+ m/s: by why × back / up / across, by role
};

int distBand(double d) { return d < 12 ? 0 : d < 18 ? 1 : d < 25 ? 2 : 3; }

}  // namespace

int main(int argc, char** argv) {
    const int matches = argc > 1 ? std::atoi(argv[1]) : 30;
    const int minutes = argc > 2 ? std::atoi(argv[2]) : 90;

    server::GameServer::Config base{};
    base.match_id = 1;
    base.slot_count = 22;
    persistence::DbConfig db;
    db.host = envOr("POSTGRES_HOST", "localhost");
    db.dbname = envOr("POSTGRES_DB", "footballhome");
    db.user = envOr("POSTGRES_USER", "footballhome_user");
    db.password = envOr("POSTGRES_PASSWORD", "");
    server::MatchNames names;
    names.team_home = envOr("GAME_TEAM_HOME", names.team_home.c_str());
    names.team_away = envOr("GAME_TEAM_AWAY", names.team_away.c_str());
    server::loadMatchFromDb(base, db, names, true);
    // Mig 5090: GAME_PLAN_DB = the database the teams' PLANS come from (the club DB), physics staying in POSTGRES_DB —
    // with GAME_PARAMS=physics.plan.drive=1 the match plays its plans; without, nothing changes.
    if (const char* pdb = std::getenv("GAME_PLAN_DB")) { persistence::DbConfig pc = db; pc.dbname = pdb; base.plan_db = pc; }
    base.report_usage = std::getenv("GAME_REPORT_USAGE") != nullptr;   // mig 5132: harness runs write mined-piece usage only when asked
    if (const char* gp = std::getenv("GAME_PARAMS")) {
        std::string s = gp;
        std::size_t at = 0;
        while (at < s.size()) {
            std::size_t end = s.find(',', at);
            if (end == std::string::npos) end = s.size();
            const std::string item = s.substr(at, end - at);
            const std::size_t eq = item.find('=');
            if (eq != std::string::npos) {
                base.model_params.setMilli(item.substr(0, eq), std::llround(std::atof(item.c_str() + eq + 1) * 1000));
                std::printf("param: %s\n", item.c_str());
            }
            at = end + 1;
        }
    }
    const long ticks = static_cast<long>(minutes) * 60 * core::kTickRate;
    const std::uint64_t seed0 = std::strtoull(envOr("GAME_MATCH_SEED", "1000"), nullptr, 10);
    const bool dead_trace = std::getenv("GAME_DEAD_TRACE") != nullptr;
    Stats S;
    // G5.35: rotating fixtures — James: "so you test with various matchups". Unless
    // GAME_TEAM_HOME / GAME_TEAM_AWAY pin one pairing, match m plays game m of a
    // round-robin over every team (circle method: round m/10, game m%10; home and
    // away swap by round), so 8 matches are 8 fixtures, 16 different sides.
    struct Side { persistence::DemoTeam team; ai::FormationSpec spec; };
    std::vector<Side> sides;
    const bool rotate = !std::getenv("GAME_TEAM_HOME") && !std::getenv("GAME_TEAM_AWAY") && base.team_names.size() >= 2;
    if (rotate) {
        for (const auto& n : base.team_names) {
            auto t = persistence::loadDemoTeam(db, n);
            if (!t) continue;
            Side sd{std::move(*t), base.formation_home};
            if (!sd.team.formation_code.empty())
                if (auto f = persistence::loadFormation(db, sd.team.formation_code)) sd.spec = std::move(*f);
            sides.push_back(std::move(sd));
        }
        if (sides.size() % 2) sides.pop_back();   // the circle wants an even count
    }
    std::vector<std::string> fixtures;
    ai::Possession::PassDiag s_last_pdiag{};   // §8.284 summed over the matches

    // Mig 5132 calibration (GAME_PIECE_RATES=<path>): per defending club, per mined-piece situation (their role / zone /
    // lane / moment, the engine's codes) the spells and how many had OUR man of each role make a pressure (this harness's
    // cut) within 3 s — the engine's own rates, which the pieces are calibrated against.
    std::map<std::string, std::vector<long>> pr_chances, pr_presses;
    FILE* gt = std::getenv("GAME_GOAL_TRACE") ? std::fopen(std::getenv("GAME_GOAL_TRACE"), "w") : nullptr;   // 12/01 record only
    for (int m = 0; m < matches; ++m) {
        server::GameServer::Config cfg = base;
        cfg.match_seed = seed0 + static_cast<std::uint64_t>(m);
        // §8.250: two halves with the referee's added time (Law 7), to full time; GAME_FLAT_CLOCK=1 = the old untimed run
        cfg.half_length_ticks = std::getenv("GAME_FLAT_CLOCK") ? 0u : static_cast<std::uint32_t>(ticks / 2);
        // Law 8.1 (mig 5381): the ends kept here unless GAME_CHANGE_ENDS=1 — every statistic below reads "home attacks +x"
        // (the field is symmetric: the same play); the live daemon changes them.
        cfg.change_ends = std::getenv("GAME_CHANGE_ENDS") != nullptr;
        if (sides.size() >= 2) {
            const int n = static_cast<int>(sides.size()), rounds = n - 1, per = n / 2;
            const int r = (m / per) % rounds, g = m % per;
            auto at = [&](int k) { return k == 0 ? 0 : 1 + (k - 1 + r) % (n - 1); };   // 0 fixed, the rest turn
            int a = at(g), b = at(n - 1 - g);
            if (r % 2) std::swap(a, b);
            cfg.roster_home = sides[a].team; cfg.formation_home = sides[a].spec;
            cfg.roster_away = sides[b].team; cfg.formation_away = sides[b].spec;
            fixtures.push_back(sides[a].team.name + " v " + sides[b].team.name);
        }
        NullTransport t;
        server::GameServer s{cfg, t};
        const auto& W = s.world();
        const double hx = W.pitchHalfX().toDouble();
        const double hy = W.pitchHalfY().toDouble();   // §8.272
        const std::uint8_t N = W.playerCount();
        int gt_team = -1;   // GAME_GOAL_TRACE: the side last on the ball
        if (gt) std::fprintf(gt, "M %d %llu %s|%s %.2f %.2f\n", m, static_cast<unsigned long long>(cfg.match_seed),
                             cfg.roster_home.name.c_str(), cfg.roster_away.name.c_str(), hx, hy);
        // §8.143: the brain's role (formation role name, then number) — by number a "ten" in an 8 shirt was a DM here
        auto role = [&](std::uint8_t j) { return static_cast<int>(s.brain().roleOf(j)); };
        int lt_kind[2] = {0, 0}, lt_hc[2] = {0, 0}, lt_hp[2] = {0, 0}, lt_bb[2] = {0, 0}, rc_prev = -1;   // §8.306: each side's last touch kind; the losing side's at the change
        long lr_k[2] = {-999, -999}; int lr_why[2] = {-1, -1};   // §8.312 each side's last release
        int rc_team = -1; long rc_k = 0; double rc_bx = 0, rc_by = 0;   // the last touch's side, and since when; where (§8.305)
        long lb_live0 = -1; struct LbP { long k; int team, band; }; std::vector<LbP> lb_p;   // §8.317
        bool hb_rose = false; double hb_pz = 0; struct HbP { long k; int po, z; }; std::vector<HbP> hb_p;   // §8.172: high balls coming down
        long hl_k = -1; double hl_x[32] = {}, hl_y[32] = {};   // §8.185: every man at the launch
        struct Lf { bool on = false; long k0 = 0; int kicker = -1; double x0 = 0, y0 = 0, pk = 0, down = -1, ang = 0, v = 0, lz = 0, lx = 0, ly = 0; int what = 0; } lf;   // §8.185 LOFT FLIGHT
        struct HlF { long k; float x[32], y[32], tx[32], ty[32], v[32]; std::uint8_t why[32], bj[32]; float cax[2], cay[2]; }; std::vector<HlF> hl_f;   // §8.185 the flight, 5 Hz
        long tn_k = -1; int tn_a = -1; double tn_bb = 0, tn_L = 0, tn_fw = 1e9, tn_du = 0; long tp_k = -1; int tp_w = -1, tp_z = 0, tp_b5 = 0; double tp_L = 0, tp_du = 0; long ws_k = -1, ws_last = -1; int ws_a = -1, ws_z = 0; double ws_b = 0, ws_f3 = 1e9, ws_f6 = 1e9; double pb_x[2] = {}, pb_y[2] = {}, pb_z = 0; long pb_k = -1; int tp_kind = 0, tp_ab = 0; long ct_prev = -1, ct_since = -1, ct_ck = -1, ct_won = -1; int ct_side = -1, ct_cand = -1;
        struct FlF { long k; float x[32], y[32], tx[32], bx, by, bz; int a = 0; unsigned char why[32], rd[32]; }; std::vector<FlF> fl_f;   // §8.217 every live 5 Hz frame this match
        struct ShSp { int pid = -1, team = -1, n = 0, o0 = 0, o1 = 0, z = 0; long k0 = 0, k1 = 0; double x0 = 0, y0 = 0, x1 = 0, y1 = 0; }; ShSp sh_run, sh_pend; long sh_prev = -1; struct RoM { int r, b; bool fr; double m, nd; }; std::vector<RoM> ro_stage; int ro_z = 0;   /* §8.205 */  /* §8.202 */ long bt_prev = -1; int bt_side = -1, bt_band = -1, bt_n = 0;  /* §8.203 */ long rw_k = -1, rw_last = -1; int rw_a = -1, rw_b = 0, rw_kd = 0, rw_b1 = -1;   // §8.172 (tp_: a loss pending its winner keeping it 2 s): the last 5 Hz frame's possession side, ball, line
        struct Mk { int ob = 0; /* §8.334: the kicker's band — 0 his own third, 1 52-70 / 2 35-52 / 3 18-35 / 4 0-18 m off the line attacked */ bool on = false; int p = -1, team = -1, to = -1; long k0 = 0; int why[32] = {}; double vx[32] = {}, vy[32] = {}; bool raced = false; long pt[32] = {}; int nsafe = 0, csafe = -1, nmates = 0, tf = -1, lb = 0, opt = 0; bool o3 = false, oraced = false; int okr = -1, oak = -1, ons = 0, oz = 1; double ov = 0; std::uint64_t olt = 0; long ot[32] = {}; double mg = -9; double peak = 0, x[32] = {}, y[32] = {}; } mk;   // §8.173: every man where he stood at the release
        struct Bt { int team; long k0; bool high, ok; }; std::vector<Bt> bt_rec; std::vector<long> bt_shotk[2], bt_goalk[2];   // §8.186
        bool pen_on = false; long pen_k = -1;   // §8.140: a penalty awarded / kicked at
        double sl_b[32] = {}, sl_y[32] = {}, sl_bb[32] = {}, sl_by[32] = {}; long sl_c[32] = {};   // §8.189 per man this match
        long iw_k = -1; int iw_a = -1; double iw_x = 0, iw_y = 0;   // §8.188
        int ar_own = -1; bool ar_in = false;   // §8.191: the carrier, and whether he was in the crossing zone
        long hs_k[32]; double hs_tx[32] = {}, hs_ty[32] = {}, hs_px[32] = {}, hs_py[32] = {}; for (long& x : hs_k) x = -1;   // §8.187
        // Per-match state.
        struct Shot { bool on = false; int team = 0, band = 0; long tick = 0; int cell = -1; int gap = -1; int lane = 0; int gsk = 0, tb = 0, gg = 0, kp = 4, orig = 4, pwq = -1, dk = -1, dus = 0; } shot;
        // §8.291 SHOT ORIGIN: the side's possession (ends when the other side has a man on the ball, as StatsBomb's) and the
        // restart that began it — 1 corner, 2 free kick (offside's too), 3 throw-in, 4 other, 5 penalty; its taker, and whether
        // anyone else has had the ball since (a direct free kick = the taker's shot, nobody else on it)
        int so_zone = 2, so_c6 = 6;   // §8.307; §8.312 the regain's losing last touch (6 = not measured, 35+)
        int so_team = -1, so_kind = 4, so_taker = -1, so_prt = 0xFF; bool so_other = true, so_direct = false; long so_k = 0;
        core::MatchEventType so_prk = core::MatchEventType::Kickoff;
        int kp_to = -1, kp_kind = 4; long kp_k = -1;   // §8.265 the last completed pass: its receiver and kind (through ball / cross / cut-back / other)
        long fin_k = 0;   // §8.310: the tick, for fin
        auto fin = [&](int kd) { if (kd <= 1) {   // per keeper: shots on target faced / saved (11/30)
                const int per = static_cast<int>(N) / 2;
                for (int j = 0; j < static_cast<int>(N); ++j) {
                    if (!W.isKeeper(static_cast<std::uint8_t>(j)) || W.player(static_cast<std::uint8_t>(j)).team == shot.team) continue;
                    const auto& team = j < per ? cfg.roster_home : cfg.roster_away;
                    const int k2 = j < per ? j : j - per;
                    if (k2 < static_cast<int>(team.players.size())) {
                        const std::string key = team.name + "|" + team.players[static_cast<std::size_t>(k2)].name + "|gk-save";
                        ++S.pq_n[key]; if (kd == 1) ++S.pq_ok[key];
                    }
                    break;
                }
            }
            if (kd >= 2) { const double ts = (fin_k - shot.tick) / 30.0; ++S.sbk[shot.cell >= 0 ? 0 : 1][kd == 3 ? 4 : ts < 0.3 ? 0 : ts < 1 ? 1 : ts < 2 ? 2 : 3]; } ++S.fn_gs[shot.gsk][kd]; ++S.fn_bg[shot.band][shot.gg][kd]; ++S.spd_n[shot.gg]; S.spd_g[shot.gg] += kd == 0; ++S.spd_k[shot.gg][shot.kp]; if (kd == 0 && shot.dk >= 0) ++S.np_dg[shot.gg == 0 ? 0 : 1][shot.dk][shot.dus]; };
        int last_kick_why = ai::kWhyCount, last_kick_team = -1; long last_kick_k = -1000; double last_kick_own = 0;
        int cl_band = -1, hc_band = -1; int hc_prev = 0;
        bool fk_wait = false, fk_just = false; int fk_slot = -1; long fk_k = 0;   // §8.288 a free kick (or offside FK) pending; its taker, once on the ball
        int dk_team = -1, dk_why = -1; long dk_k = -100000; double dk_x = 0, dk_y = 0;   // §8.288 the last kick: side, why, tick, spot
        int hdr_prev = 0, hdr_cprev = 0, hdr_gprev = 0, hdr_nod = -1, hdr_team = -1;   // §8.287   // §8.286 + the last headed clearance's band   // §8.286 the last foot clearance's band (m off own goal 0-6/6-18/18-35/35+ x inside/wide), -1 = none since
        const bool bh_trace = std::getenv("GAME_BEHIND_TRACE") != nullptr;
        struct Bh { bool led = false, space = false; double rd0 = 0, od0 = 0; double tx = 0, ty = 0; bool on = false, geo = false, behind = false, air = false; int team = -1, r = -1, runners = 0, z = 0; long k0 = 0, bk = 0;
                    double line = 0, gap = 0, spd = 0, vx = 0, bx = 0, by = 0, rx = 0, ry = 0, best = 1e9, mrx = 0, mry = 0; } bh;
        int ps_sit = -1, ps_def = -1; long ps_k0 = 0; unsigned ps_mask = 0; long ps_turn_k[2] = {-1000, -1000};   // mig 5132 calibration spell
        const char* last_tq[32] = {};   // R3 check: each man's last kick's technique (TechniqueOf), for its outcome
        int owner = -1, owner_team = -1; long owner_got = 0; double own_sx = 0, own_px = 0, own_py = 0, own_sy = 0; bool own_pr = false, own_live0 = false; long own_hu = 0; double own_lx = 0, own_ly = 0, own_path = 0, own_v[5] = {}, own_ss = 0, own_e = 0; int own_nv = 0, own_sn = 0;
        double pos_ring[32][31][2] = {}; double own_pre[5] = {}, own_f0 = 0, own_plen = 0, own_ft = 0, last_plen = 0, last_ft = 0, kv0 = 0, own_v0 = 0, own_va = 0, last_v0 = 0, last_va = 0, free_v = 0; int own_got = -1, own_why = 0, kkind = 0, own_kk = 0, last_kk = 0; double hq_tx[32] = {}, hq_ty[32] = {}, hq_bx = 0, hq_by = 0; int hq_own = -1; long hq_k[32] = {}; int hq_b[32] = {}; bool hq_ok[32] = {}; double ring5[32][24][2] = {}, own_fl[5] = {}; long rl_k = -1; bool own_fl_ok = false; double rk_vx[32] = {}, rk_vy[32] = {}, rk_px = 0, rk_py = 0, rl_vx[32] = {}, rl_vy[32] = {}, rl_px = 0, rl_py = 0;   /* §8.237: every man's 0.2 s velocity at the last kick */   // §8.234: every man's last 30 ticks; his pace into the receipt
        bool own_set = false; int own_rk = -1;   // own_rk: §8.248 the restart he has the ball for
        bool hz_on = false; int hz_z = 0, hz_pr = 0; double hz_x0 = 0, hz_y0 = 0;   // §8.227
        struct Hp { bool on = false; double pz = 0; int kicker = -1, team = -1, z = 0; long k0 = 0; int duels0 = 0; bool duel = false, high = false; int oz = 0, lb = 0, gk = -1; double tx = 0, ty = 0; } hp;   // §8.174 HIGH PASSES
        struct Rel { int p = -1, team = -1; double x = 0, y = 0; bool set = false, cross = false, shot = false, ws = false, weak = false; int wait = 0; int why = -1; double rc_tx = 0, rc_ty = 0, rc_me = -1, rc_def = -1, rc_gk = -1, rc_vt = 0; int rc_who = -1, rc_role = -1; int mp_rb = -1, mp_pb = -1; int mp_av[5] = {}; int pr = -1, rr = -1; int to = -1, act = 0, rk = -1; bool gk = false; double fl_min = 99, fl_v = 0, fl_z = 0, fl_rv = 0; int fl_why = -1; double upd = 99; int sw_fb = -1, sw_wp = -1, sw_occ = 0; bool kick = true; /* §8.335: it left him by a kick, not a touch that got away */ } rel;   // fl_: §8.246 the flight past the man it is for   // mp_: §8.184 MARKED PICK
        bool ws_on = false;   // §8.155: this spell began wide 18-35 m out
        int fn_team = -1, fn_deep = -1, fn_holder = -1, fn_last = -1; long fn_k0 = 0; bool fn_owned = false;   // §8.228 the side's spell: deepest band its man had the ball in
        int from[32]; long from_t[32], pressed_in[32]; int facing[32], facing_z[32] = {}; int fo_pend_team = -1, fo_pend_z = 0;   // §8.231
        int tk_pend = -1, tk_band = 0, tk_q = -1; double tk_x0 = 0, tk_y0 = 0;   // §8.367: a squirted tackle's side, until the next owner or restart
        int tf_pend = -1, tf_pend_team = -1, tf_px = 0; long tf_k[4] = {-100, -100, -100, -100}; std::uint32_t tf_pv_nick = 0, tf_pv_steal = 0, tf_pv_lost = 0;   // §8.366: tackle won / nick / steal / heavy touch, last tick
        for (int j = 0; j < 32; ++j) { from[j] = -1; from_t[j] = -1000; pressed_in[j] = -1; facing[j] = 0; }
        long loss_tick[2] = {-1000, -1000};
        // 5 Hz ring for "3 s before" (ball x, every man's x).
        int fj_hold = -1, fe_hold = -1; long fj_since = 0, fe_since = 0, fj_pk = -100; int fj_pa = -1; bool fe_was[32] = {};
        long dead_last = 0; long rk[16]; double rbx[16], rpx[16][32], rpy[16][32]; int rat[16] = {}; for (long& v : rk) v = -1;
        bool en_arm[2] = {false, false}; double en_prev[2] = {0, 0}; long en_pk[2] = {-100, -100};
        long dead_k0 = -1; int dead_kind = 0, dead_why = 0; char out_note[256] = "";
        struct Tk { int car = -1; long last = -100000; bool faced = false; std::uint32_t pressed = 0; double prev[32]; bool has[32]; } tk{};
        struct Carry { bool on = false, done = false; int pid = -1, att = -1, miss = 0, fr = 0, eng = 0, first = -1; long k0 = 0, last = 0;
                       double btl0 = 0, near0 = 0, close = 0, w5 = 0; bool gs[32] = {}; int r[32] = {}; double rd[32] = {}; } cy;

        struct Env { double x[32][29], y[32][29]; bool live[29]; } env{};   // §8.178: the last 29 ticks of every man
        struct Cr { std::uint32_t touches = 0; long last_k = -1000; int last_o = -1; double peak = 0; } cr{};   // §8.179
        struct Ft { long k0; int who; double vin, r = -1; int q = -1; double qd = 99, qx = 0, qy = 0; int rel = -1; double qa = 99; } ;   // qa: §8.253 his nearest opponent at any distance   // q: his nearest opponent inside 3 m at the touch (§8.182)
        std::vector<Ft> fts; int ft_prev_owner = -1; double ft_pbx = 0, ft_pby = 0, ft_bvx = 0, ft_bvy = 0;   // §8.181
        // §8.183 RECEIVER SPACE, as benchmarks_tracking_firsttouch.py: the ball free (nobody within 1.5 m, on the
        // ground, in play) 0.4 s+, then a man within 1.5 m; his closest tick over the next 0.32 s within 1 m = the
        // touch; his nearest opponent there and at the release (the first free tick); controlled = the ball's
        // speed 0.13-0.33 s after the touch < 0.7 x the incoming (over the 0.2 s before it)
        struct Rs { long k0, km; int who; double dm, vin, opp, opp0; long kf = 0; int oj = -1, ow = -1, pass = 0; double rx = 0, fx = 0, fy = 0, len = 0, same0 = 99, come = 0; double px0[32], py0[32]; double bx[12], by[12]; int nb = 0; };
        std::vector<Rs> rss; long rs_free = -1, rs_last = -1000; int rs_lt = -1; double rs_bx0 = 0, rs_by0 = 0; double rs_px[32] = {}, rs_py[32] = {}; double rs_hx[8] = {}, rs_hy[8] = {};
        auto rs_nearOpp = [&](int who) { double best = 99; const auto& rp = W.player(static_cast<std::uint8_t>(who));
            for (std::uint8_t j = 0; j < W.playerCount(); ++j) if (W.player(j).team != rp.team) best = std::min(best, std::hypot(W.player(j).pos.x.toDouble() - rp.pos.x.toDouble(), W.player(j).pos.y.toDouble() - rp.pos.y.toDouble()));
            return best; };
        std::vector<std::uint8_t> rd_tos(N); for (std::uint8_t j = 0; j < N; ++j) rd_tos[j] = W.player(j).team;
        ai::Reads rd(&rd_tos, W.pitchHalfX(), W.pitchHalfY()); rd.configure(cfg.model_params);   // §8.199 the race read, replayed on the ball as kicked
        const bool cut_trace = std::getenv("GAME_CUT_TRACE") != nullptr;
        long fb_start = -1; int fb_side = -1; double fb_v0 = 0, fb_px = 0, fb_py = 0; bool fb_has = false;   // §8.254
        long rc_own_k[2] = {-1000, -1000}, rc_tkl_k[2] = {-1000, -1000};   // §8.252: each side's last tick on the ball; its last tackle won
        int mg[2] = {0, 0}; bool ft = false, dead_skip = false;   // §8.250: goals this match (the World resets at full time); a half-time kick-off isn't a dead spell (DFL: within halves)
        const long kmax = cfg.half_length_ticks ? ticks * 2 : ticks;
        double ts_x[32][31] = {}, ts_y[32][31] = {}, ts_best[32] = {};   // mig 5096 TOP SPEED
        for (long k = 0; k < kmax && !ft; ++k) {
            fin_k = k;
            const auto before = W.ball().owner;
            s.tickOnce();
            {   // mig 5096 TOP SPEED: every man's position, 30 Hz; his best 1-s distance whose two halves agree (as the DFL cut)
                for (std::uint8_t j = 0; j < N && j < 32; ++j) { ts_x[j][k % 31] = W.player(j).pos.x.toDouble(); ts_y[j][k % 31] = W.player(j).pos.y.toDouble(); }
                if (k >= 30)
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                        const int a0 = (k - 30) % 31, am = (k - 15) % 31, a1 = k % 31;
                        const double v = std::hypot(ts_x[j][a1] - ts_x[j][a0], ts_y[j][a1] - ts_y[j][a0]);
                        const double v1 = std::hypot(ts_x[j][am] - ts_x[j][a0], ts_y[j][am] - ts_y[j][a0]) * 2, v2 = std::hypot(ts_x[j][a1] - ts_x[j][am], ts_y[j][a1] - ts_y[j][am]) * 2;
                        if (v > ts_best[j] && v < 10.8 && std::fabs(v1 - v2) < 1.5) ts_best[j] = v;
                    }
            }
            if (W.ball().owner) rc_own_k[W.player(*W.ball().owner).team & 1] = k;   // §8.252
            {   // §8.291 SHOT ORIGIN: the possession and its restart
                const int rt = W.restartTeam();
                const auto& bo = W.ball();
                if (so_prt != 0xFF && rt == 0xFF) {   // the restart is taken
                    using MT = core::MatchEventType;
                    so_team = so_prt; so_k = static_cast<long>(k); so_other = false; so_direct = so_prk == MT::FreeKick;
                    so_kind = so_prk == MT::Corner ? 1 : (so_prk == MT::FreeKick || so_prk == MT::Offside) ? 2 : so_prk == MT::ThrowIn ? 3 : so_prk == MT::Penalty ? 5 : 4;
                    so_taker = bo.owner ? static_cast<int>(*bo.owner) : (bo.last_kicker != 0xFF ? static_cast<int>(bo.last_kicker) : -1);
                } else if (rt == 0xFF && bo.owner) {
                    const int o = *bo.owner, ot = W.player(*bo.owner).team;
                    if (ot != so_team) { so_team = ot; so_kind = 4; so_taker = -1; so_k = static_cast<long>(k); so_other = true;
                        const double gxa = ot == 0 ? hx : -hx, xo = std::fabs(gxa - bo.pos.x.toDouble());   // §8.307
                        so_zone = xo < 18 ? 0 : xo < 35 ? 1 : 2; ++S.pwz_n[so_zone]; so_c6 = 6;
                        if (so_zone < 2) {   // §8.308: the losing side's last touch (lt_kind: 1 head clear, 2 head pass, 3 block, 10+why a kick)
                            const int lk = lt_kind[(ot ^ 1) & 1];
                            const int c6 = lk == 10 + static_cast<int>(ai::Why::Pass) ? 0 : (lk == 1 || lk == 10 + static_cast<int>(ai::Why::Clear)) ? 1 : lk == 3 ? 2 : lk == 2 ? 3
                                         : (lk == 10 + static_cast<int>(ai::Why::InBehind) || lk == 10 + static_cast<int>(ai::Why::IntoSpace)) ? 4 : 5;
                            ++S.pwz_k[so_zone][c6]; so_c6 = c6;
                        } }
                    else if (o != so_taker) so_other = true;
                }
                so_prt = rt; if (rt != 0xFF) so_prk = W.restartKind();
            }
            if (std::getenv("GAME_CHARGE_TRACE")) {   // §8.271: each charged-down kick — why, pace, aim, the man who touched it
                static long ck_k = -1; static int ck_why = 0, ck_kicker = -1, ck_ft = 0; static double ck_x = 0, ck_y = 0, ck_vx = 0, ck_vy = 0, ck_vz = 0, ck_tx = 0, ck_ty = 0;
                static double ck_ox[32], ck_oy[32]; static long ck_prev = 0;
                const auto& bb = W.ball();
                if (before && !bb.owner && bb.last_kicker == *before && W.outStage() == 0) {
                    const auto& o = s.lastOrders()[*before];
                    ck_k = k; ck_why = static_cast<int>(o.why); ck_kicker = *before; ck_ft = o.first_time; ck_x = bb.pos.x.toDouble(); ck_y = bb.pos.y.toDouble();
                    ck_vx = bb.vel.x.toDouble(); ck_vy = bb.vel.y.toDouble(); ck_vz = bb.vel.z.toDouble(); ck_tx = o.target.x.toDouble(); ck_ty = o.target.y.toDouble();
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) { ck_ox[j] = W.player(j).pos.x.toDouble(); ck_oy[j] = W.player(j).pos.y.toDouble(); }
                }
                const long cn = W.chargeDiag().kept + W.chargeDiag().loose;
                if (k == 0) ck_prev = cn;
                if (cn != ck_prev && ck_k >= 0) {
                    // the toucher: the opponent nearest the ball now
                    int tj = -1; double td = 99;
                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != W.player(static_cast<std::uint8_t>(ck_kicker)).team) { const double e = std::hypot(W.player(j).pos.x.toDouble() - bb.pos.x.toDouble(), W.player(j).pos.y.toDouble() - bb.pos.y.toDouble()); if (e < td) { td = e; tj = j; } }
                    const double sp = std::hypot(ck_vx, ck_vy), ux = ck_vx / sp, uy = ck_vy / sp;
                    const double ax = ck_tx - ck_x, ay = ck_ty - ck_y, al = std::hypot(ax, ay);
                    const double err = al > 0.1 ? std::acos(std::max(-1.0, std::min(1.0, (ax * ux + ay * uy) / al))) * 57.2958 : -1;
                    // where the toucher stood at the kick, along / across the kicked line and the aimed line
                    const double rx = ck_ox[tj] - ck_x, ry = ck_oy[tj] - ck_y;
                    const double along = rx * ux + ry * uy, across = -rx * uy + ry * ux;
                    const double aacr = al > 0.1 ? (-rx * ay + ry * ax) / al : 0;
                    std::fprintf(stderr, "CHARGE m%d %s%s v%.1f vz%.1f aim %.0fm err %.1f° | he stood %.1f m off (along %.1f, across kicked %.2f, across aimed %.2f) | touched %.2fs %.1f m on, %s\n", m,
                                 ai::kWhyNames[ck_why], ck_ft ? " first-time" : "", sp, ck_vz, al, err, std::hypot(rx, ry), along, across, aacr,
                                 (k - ck_k) / 30.0, std::hypot(bb.pos.x.toDouble() - ck_x, bb.pos.y.toDouble() - ck_y), bb.owner ? "kept" : "loose");
                }
                ck_prev = cn;
            }
            if (k % 6 == 0) {   // §8.254 FREE BALL, as benchmarks_tracking_freeball.py: 5 Hz, nobody within 2 m, in play
                const auto& fb = W.ball(); const double fx = fb.pos.x.toDouble(), fy = fb.pos.y.toDouble();
                const bool fl = W.outStage() == 0 && W.restartTeam() == 0xFF;
                if (!fl) { if (fb_start >= 0 && fb_side >= 0) { S.fb_d[fb_v0 >= 8 ? 0 : 1].push_back((k - fb_start) / 30.0); ++S.fb_end[fb_v0 >= 8 ? 0 : 1][2]; } fb_start = -1; fb_side = -1; fb_has = false; }
                else {
                    ++S.fb_live;
                    double nd = 99; int nw = -1;
                    for (std::uint8_t j = 0; j < N; ++j) { const double e = std::hypot(W.player(j).pos.x.toDouble() - fx, W.player(j).pos.y.toDouble() - fy); if (e < nd) { nd = e; nw = j; } }
                    if (nd <= 2.0) {
                        const int sd = W.player(static_cast<std::uint8_t>(nw)).team;
                        if (fb_start >= 0 && fb_side >= 0) { const int q = fb_v0 >= 8 ? 0 : 1; S.fb_d[q].push_back((k - fb_start) / 30.0); ++S.fb_end[q][sd == fb_side ? 0 : 1]; }
                        fb_start = -1; fb_side = sd;
                    } else if (fb_start < 0 && fb_side >= 0) { fb_start = k; fb_v0 = fb_has ? std::hypot(fx - fb_px, fy - fb_py) * 5 : 0.0; }
                    fb_px = fx; fb_py = fy; fb_has = true;
                }
            }
            for (const auto& e : s.lastEvents()) { if (e.type == core::MatchEventType::TackleWon && e.team < 2) rc_tkl_k[e.team] = k; if (e.type == core::MatchEventType::FullTime) ft = true; else if (e.type == core::MatchEventType::HalfTime) dead_skip = true; else if (e.type == core::MatchEventType::Goal && e.team < 2) ++mg[e.team]; }
            if (rel.p >= 0 && rel.to >= 0 && !W.ball().owner) {   // §8.246: closest the ball comes to the man it is for
                const auto& q = W.player(static_cast<std::uint8_t>(rel.to)); const auto& bb = W.ball();
                const double d = std::hypot(bb.pos.x.toDouble() - q.pos.x.toDouble(), bb.pos.y.toDouble() - q.pos.y.toDouble());
                if (d < rel.fl_min) { rel.fl_min = d; rel.fl_v = std::hypot(bb.vel.x.toDouble(), bb.vel.y.toDouble()); rel.fl_z = bb.pos.z.toDouble();
                                      rel.fl_rv = std::hypot(q.vel.x.toDouble(), q.vel.y.toDouble()); rel.fl_why = static_cast<int>(s.lastOrders()[rel.to].why); }
            }
            if (cut_trace && mk.on && !mk.raced && mk.to >= 0 && !W.ball().owner && k > mk.k0) {
                ai::Reads::RaceBall rb; rb.pos = W.ball().pos; rb.vel = W.ball().vel; rb.kicker = static_cast<core::SlotIndex>(mk.p);
                rb.lockout = std::max(0, core::kKickerLockoutTicks - static_cast<int>(W.tickCount() - W.flightTick())); rb.ours = static_cast<std::uint8_t>(mk.team);
                rb.since = static_cast<std::int64_t>(W.tickCount() - W.flightTick()); rb.offside = false; rb.opp_margin = math::Fixed64::fromFraction(1, 2); rb.first_only = false;
                ai::Reads::FlightRead fr; rd.race(W, rb, fr);
                for (std::uint8_t j = 0; j < N && j < 32; ++j) mk.pt[j] = fr.tick[j] < 0 ? -1 : fr.tick[j] + (k - mk.k0);
                mk.raced = true;
            }
            if (mk.on && mk.o3 && !mk.oraced && !W.ball().owner && k > mk.k0) {   // §8.309: the same read on the ball as kicked (the decision's margin)
                ai::Reads::RaceBall rb; rb.pos = W.ball().pos; rb.vel = W.ball().vel; rb.kicker = static_cast<core::SlotIndex>(mk.p);
                rb.lockout = std::max(0, core::kKickerLockoutTicks - static_cast<int>(W.tickCount() - W.flightTick())); rb.ours = static_cast<std::uint8_t>(mk.team);
                rb.since = static_cast<std::int64_t>(W.tickCount() - W.flightTick()); rb.offside = false;
                rb.opp_margin = math::Fixed64::one() > W.controlRadius() ? math::Fixed64::one() - W.controlRadius() : math::Fixed64::zero(); rb.first_only = false;
                ai::Reads::FlightRead fr; rd.race(W, rb, fr);
                for (std::uint8_t j = 0; j < N && j < 32; ++j) mk.ot[j] = fr.tick[j] < 0 ? -1 : fr.tick[j] + (k - mk.k0);
                const int mi = fr.first[mk.team & 1], th = fr.first[(mk.team ^ 1) & 1];
                mk.oak = mi >= 0 && (th < 0 || fr.tick[mi] < fr.tick[th]) ? 1 : 0; mk.oraced = true;
                mk.ov = std::hypot(W.ball().vel.x.toDouble(), W.ball().vel.y.toDouble()); mk.olt = W.deflectedTick();
            }
            if (cut_trace && mk.on && mk.raced && mk.to >= 0 && mk.pt[mk.to] >= 0 && !W.ball().owner && std::getenv("GAME_MISS_TRACE")) {   // §8.199 the receiver around the read's tick
                const long rel = (k - mk.k0) - mk.pt[mk.to];
                if (rel >= -8 && rel <= 12) {
                    const auto& rq = W.player(static_cast<std::uint8_t>(mk.to)); const auto& bb = W.ball();
                    std::fprintf(stderr, "MISS_TRACE m%d k%ld rel=%ld gil=%d gil_d=%.2f fr_t=%d fr_d=%.2f d=%.2f bv=%.2f bz=%.2f rv=%.2f why=%d ctl=%d tgt=%.2f\n", m, mk.k0, rel,
                                 [&]{ math::Vec2 at{}; return rd.getInLine(static_cast<core::SlotIndex>(mk.to), W, at) ? 1 : 0; }(),
                                 [&]{ math::Vec2 at{}; if (!rd.getInLine(static_cast<core::SlotIndex>(mk.to), W, at)) return -1.0; return std::hypot(at.x.toDouble() - rq.pos.x.toDouble(), at.y.toDouble() - rq.pos.y.toDouble()); }(),
                                 static_cast<int>(rd.flightRead(W).tick[mk.to]),
                                 [&]{ const auto& f = rd.flightRead(W); if (f.tick[mk.to] < 0) return -1.0; return std::hypot(f.at[mk.to].x.toDouble() - rq.pos.x.toDouble(), f.at[mk.to].y.toDouble() - rq.pos.y.toDouble()); }(),
                                 std::hypot(rq.pos.x.toDouble() - bb.pos.x.toDouble(), rq.pos.y.toDouble() - bb.pos.y.toDouble()), std::hypot(bb.vel.x.toDouble(), bb.vel.y.toDouble()), bb.pos.z.toDouble(),
                                 std::hypot(rq.vel.x.toDouble(), rq.vel.y.toDouble()), static_cast<int>(s.lastOrders()[mk.to].why), W.skillOf(static_cast<std::uint8_t>(mk.to)).control_speed_mps,
                                 std::hypot(rq.pos.x.toDouble() - s.lastOrders()[mk.to].target.x.toDouble(), rq.pos.y.toDouble() - s.lastOrders()[mk.to].target.y.toDouble()));
                }
            }
            {   // §8.181 FIRST TOUCH, as benchmarks_tracking_firsttouch.py: a free ground ball 3 m/s+ becomes
                // his (not a keeper's): off-touch speed / incoming 0.13-0.33 s on, his gap at 0.5 s and 1 s,
                // kept 1 s (still his, within 1.5 m); controlled = off-touch < 0.7 x incoming
                const auto& bb = W.ball();
                const double bx = bb.pos.x.toDouble(), by = bb.pos.y.toDouble();
                const int ow = bb.owner ? static_cast<int>(*bb.owner) : -1;
                const bool live = W.outStage() == 0 && W.restartTeam() == 0xFF;
                if (ow >= 0 && ft_prev_owner < 0 && live && !W.isKeeper(static_cast<std::uint8_t>(ow)) && bb.pos.z.toDouble() < 0.5) {
                    const double vin = std::hypot(ft_bvx, ft_bvy);
                    if (vin >= 3) {
                        Ft f{k, ow, vin};
                        const auto& rp = W.player(static_cast<std::uint8_t>(ow));
                        for (std::uint8_t j = 0; j < W.playerCount(); ++j) {
                            if (W.player(j).team == rp.team) continue;
                            const double ex = W.player(j).pos.x.toDouble() - rp.pos.x.toDouble(), ey = W.player(j).pos.y.toDouble() - rp.pos.y.toDouble();
                            const double e = std::hypot(ex, ey);
                            f.qa = std::min(f.qa, e);
                            if (e < 3 && e < f.qd) { f.qd = e; f.q = j; f.qx = ex / std::max(e, 1e-6); f.qy = ey / std::max(e, 1e-6); }
                        }
                        fts.push_back(f);
                    }
                }
                for (std::size_t i = 0; i < fts.size();) {
                    Ft& f = fts[i]; const long dk = k - f.k0;
                    const auto& pp = W.player(static_cast<std::uint8_t>(f.who));
                    const double gap = std::hypot(bx - pp.pos.x.toDouble(), by - pp.pos.y.toDouble());
                    if (dk == 7) {
                        f.r = std::hypot(ft_bvx, ft_bvy) / f.vin;
                        const double vo = std::hypot(ft_bvx, ft_bvy);
                        if (f.q >= 0) f.rel = vo < 0.5 ? 3 : [&] { const double cq = (ft_bvx * f.qx + ft_bvy * f.qy) / vo; return cq > 0.5 ? 0 : cq < -0.5 ? 2 : 1; }();
                    }
                    if (dk == 15 && f.r >= 0 && f.r < 0.7) {
                        S.ft_g5.push_back(gap);
                        if (f.q >= 0 && f.rel >= 0) {   // §8.182 PRESSED TOUCH
                            const auto& qp = W.player(static_cast<std::uint8_t>(f.q));
                            const double q5 = std::hypot(bx - qp.pos.x.toDouble(), by - qp.pos.y.toDouble());
                            ++S.pt_n; ++S.pt_rel[f.rel]; if (q5 < gap) ++S.pt_near; S.pt_q5.push_back(q5);
                        }
                    }
                    if (dk == 30) {
                        {   // §8.253 CONTESTED TOUCH, as benchmarks_tracking_firsttouch.py: 1 s on, the nearest man within 1.5 m of the ball
                            int nw = -1; double nd = 1.5;
                            for (std::uint8_t j = 0; j < W.playerCount(); ++j) { const double e = std::hypot(bx - W.player(j).pos.x.toDouble(), by - W.player(j).pos.y.toDouble()); if (e <= nd) { nd = e; nw = j; } }
                            const int cb = f.qa < 1 ? 0 : f.qa < 2 ? 1 : f.qa < 3 ? 2 : f.qa < 5 ? 3 : 4;
                            const int oc = nw == f.who ? 0 : (nw >= 0 && W.player(static_cast<std::uint8_t>(nw)).team != pp.team) ? 1 : 2;
                            ++S.ctt_n[cb][oc];
                        }
                        if (f.r >= 0 && f.r < 0.7) { ++S.ft_n; S.ft_r.push_back(f.r); S.ft_g10.push_back(gap); if (ow == f.who && gap < 1.5) ++S.ft_kept; }
                        fts.erase(fts.begin() + static_cast<long>(i)); continue;
                    }
                    ++i;
                }
                ft_bvx = (bx - ft_pbx) * 30; ft_bvy = (by - ft_pby) * 30; ft_pbx = bx; ft_pby = by;
                ft_prev_owner = live ? ow : -1;
                {   // §8.183 RECEIVER SPACE
                    for (int h = 7; h > 0; --h) { rs_hx[h] = rs_hx[h - 1]; rs_hy[h] = rs_hy[h - 1]; }
                    rs_hx[0] = bx; rs_hy[0] = by;
                    int nw = -1; double nd = 1.5;
                    for (std::uint8_t j = 0; j < W.playerCount(); ++j) {
                        const double e = std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by);
                        if (e < nd) { nd = e; nw = j; }
                    }
                    for (std::size_t i = 0; i < rss.size();) {
                        Rs& r = rss[i];
                        if (k <= r.k0 + 9) {
                            const auto& pp = W.player(static_cast<std::uint8_t>(r.who));
                            const double e = std::hypot(bx - pp.pos.x.toDouble(), by - pp.pos.y.toDouble());
                            if (e < r.dm) { r.dm = e; r.km = k; r.opp = rs_nearOpp(r.who); r.nb = 0;
                                r.oj = -1; for (std::uint8_t j = 0; j < W.playerCount(); ++j) if (W.player(j).team != pp.team && std::hypot(W.player(j).pos.x.toDouble() - pp.pos.x.toDouble(), W.player(j).pos.y.toDouble() - pp.pos.y.toDouble()) <= r.opp + 1e-9) r.oj = j;
                                r.ow = r.oj >= 0 ? static_cast<int>(s.lastOrders()[r.oj].why) : -1;
                                const double ox = pp.pos.x.toDouble(); r.rx = pp.team == 0 ? ox + hx : hx - ox; r.len = std::hypot(bx - r.fx, by - r.fy); r.come = std::hypot(r.px0[r.who] - r.fx, r.py0[r.who] - r.fy) - std::hypot(pp.pos.x.toDouble() - r.fx, pp.pos.y.toDouble() - r.fy);
                                if (r.oj >= 0) r.same0 = std::hypot(r.px0[r.oj] - r.px0[r.who], r.py0[r.oj] - r.py0[r.who]); }
                        }
                        if (k > r.km && r.nb < 12) { r.bx[r.nb] = bx; r.by[r.nb] = by; ++r.nb; }
                        if (k >= r.k0 + 9 && r.nb >= 10) {
                            if (r.dm <= 1.0 && !W.isKeeper(static_cast<std::uint8_t>(r.who))) {
                                const double vo = std::hypot(r.bx[9] - r.bx[3], r.by[9] - r.by[3]) * 5;   // ticks +4..+10
                                const int c = vo / r.vin < 0.7 ? 1 : 0;
                                for (int g = 0; g <= c; ++g) {
                                    S.rs_t[g].push_back(r.opp); S.rs_r[g].push_back(r.opp0); S.rs_c[g].push_back(r.opp0 - r.opp); S.rs_dt[g].push_back((r.km - r.kf) / 30.0);
                                    ++S.rs_kind[g][r.pass];
                                    if (r.pass && r.oj >= 0) { const int sb = r.same0 < 5 ? 0 : r.same0 < 10 ? 1 : r.same0 < 15 ? 2 : 3; ++S.rs_sn[g][sb]; S.rs_sc[g][sb].push_back(r.same0 - r.opp); if (r.opp < 3) ++S.rs_s3[g][sb]; }
                                    if (r.pass) S.pp_c[g][r.len < 10 ? 0 : r.len < 20 ? 1 : r.len < 30 ? 2 : 3].push_back(r.come);
                                    S.pp_t[g][r.pass ? 1 : 0][r.len < 10 ? 0 : r.len < 20 ? 1 : r.len < 30 ? 2 : 3].push_back((r.km - r.kf) / 30.0);
                                    if (r.pass) { const int lb = r.len < 10 ? 0 : r.len < 20 ? 1 : r.len < 30 ? 2 : 3; ++S.rs_ln[g][lb]; if (r.opp < 3) ++S.rs_lt3[g][lb]; if (r.opp0 < 3) ++S.rs_lr3[g][lb]; }
                                    if (r.opp < 3) { ++S.rs_in3[g]; ++S.rs_kin3[g][r.pass]; if (r.opp0 >= 5) ++S.rs_far[g]; if (r.ow >= 0 && r.ow < ai::kWhyCount) ++S.rs_why[g][r.ow]; }
                                    if (g == 1) { const int z = r.rx < 35 ? 0 : r.rx < 70 ? 1 : 2; ++S.rs_zn[z]; if (r.opp < 3) ++S.rs_z3[z]; }
                                }
                            }
                            rss.erase(rss.begin() + static_cast<long>(i)); continue;
                        }
                        ++i;
                    }
                    if (bb.owner) rs_lt = static_cast<int>(W.player(*bb.owner).team);
                    if (!live || bb.pos.z.toDouble() >= 0.5) rs_free = -1;
                    else if (nw >= 0) {
                        const double vin = std::hypot(rs_hx[1] - rs_hx[7], rs_hy[1] - rs_hy[7]) * 5;
                        if (rs_free >= 0 && k - rs_free >= 12 && k - rs_last > 30 && vin >= 3) {
                            Rs r{k, k, nw, 99, vin, 99, 99}; r.kf = rs_free; for (int j = 0; j < 32; ++j) { r.px0[j] = rs_px[j]; r.py0[j] = rs_py[j]; } r.fx = rs_bx0; r.fy = rs_by0; r.pass = rs_lt == static_cast<int>(W.player(static_cast<std::uint8_t>(nw)).team) ? 1 : 0;
                            const auto& rp = W.player(static_cast<std::uint8_t>(nw));
                            for (std::uint8_t j = 0; j < W.playerCount(); ++j) if (W.player(j).team != rp.team) r.opp0 = std::min(r.opp0, std::hypot(rs_px[j] - rs_px[nw], rs_py[j] - rs_py[nw]));
                            rss.push_back(r);
                        }
                        if (rs_free >= 0 && k - rs_free >= 12) rs_last = k;
                        rs_free = -1;
                    } else if (rs_free < 0) {
                        rs_free = k; rs_bx0 = bx; rs_by0 = by;
                        for (std::uint8_t j = 0; j < W.playerCount(); ++j) { rs_px[j] = W.player(j).pos.x.toDouble(); rs_py[j] = W.player(j).pos.y.toDouble(); }
                    }
                }
            }
            {   // §8.179 CARRY, as benchmarks_tracking_carry.py: the carrier 1 m/s+, ball on the ground, in
                // play — the ball's gap ahead along his travel and across it, by his speed; the engine's touches
                const auto& bb = W.ball();
                const bool live = W.outStage() == 0 && W.restartTeam() == 0xFF;
                if (bb.owner && live && !W.isKeeper(*bb.owner) && bb.pos.z.toDouble() < 0.5) {
                    const auto& o = W.player(*bb.owner);
                    const double vx = o.vel.x.toDouble(), vy = o.vel.y.toDouble(), sp = std::hypot(vx, vy);
                    const double bx = bb.pos.x.toDouble() - o.pos.x.toDouble(), by = bb.pos.y.toDouble() - o.pos.y.toDouble();
                    if (sp >= 1.0) {
                        const int bi = std::min(6, static_cast<int>(sp) - 1);
                        const double ux = vx / sp, uy = vy / sp, ah = bx * ux + by * uy;
                        S.cr_ah[bi].push_back(ah); S.cr_sd[bi].push_back(std::fabs(-bx * uy + by * ux)); ++S.cr_f[bi];
                        if (static_cast<int>(*bb.owner) == cr.last_o) cr.peak = std::max(cr.peak, ah);
                        if (W.dribbleTouches() != cr.touches) {
                            ++S.cr_t[bi];
                            if (static_cast<int>(*bb.owner) == cr.last_o && k - cr.last_k < 90) { S.cr_iv[bi].push_back((k - cr.last_k) / 30.0); S.cr_pk[bi].push_back(cr.peak); }
                            cr.last_k = k; cr.last_o = static_cast<int>(*bb.owner); cr.peak = ah;
                        }
                    }
                } else cr.last_o = -1;
                cr.touches = W.dribbleTouches();
                if (ft || k == kmax - 1) { S.cr_lost += W.dribbleLost(); S.cr_steal += W.steals(); S.kf_wait += W.kicksWaited(); S.kf_wt += W.kickWaitTicks(); S.kf_cancel += W.kicksCancelled(); }
            }
            {   // §8.178 BODY ENVELOPE, as benchmarks_tracking_envelope.py: v = central difference over +-7 ticks
                // (0.233 s ~ DFL's +-3 frames at 25 Hz), a = the same of v, outfielders, ball in play
                const int r = static_cast<int>(k % 29);
                const int np = std::min<int>(32, W.playerCount());
                for (int i = 0; i < np; ++i) { env.x[i][r] = W.player(static_cast<std::uint8_t>(i)).pos.x.toDouble(); env.y[i][r] = W.player(static_cast<std::uint8_t>(i)).pos.y.toDouble(); }
                env.live[r] = W.outStage() == 0 && W.restartTeam() == 0xFF;
                if (k >= 28 && k % 2 == 0) {
                    auto at = [&](long kk) { return static_cast<int>(((kk % 29) + 29) % 29); };
                    const long c = k - 14;
                    if (env.live[at(c)]) {
                        const double h = 14.0 / 30.0;
                        for (int i = 0; i < np; ++i) {
                            if (W.isKeeper(static_cast<std::uint8_t>(i))) continue;
                            auto vel = [&](long m) { return std::pair<double, double>{(env.x[i][at(m + 7)] - env.x[i][at(m - 7)]) / h, (env.y[i][at(m + 7)] - env.y[i][at(m - 7)]) / h}; };
                            const auto v = vel(c), v0 = vel(c - 7), v1 = vel(c + 7);
                            const double sp = std::hypot(v.first, v.second);
                            const int bnd = std::min(8, static_cast<int>(sp));
                            ++S.ev_n[bnd];
                            if (sp < 0.5) continue;
                            const double ax = (v1.first - v0.first) / h, ay = (v1.second - v0.second) / h;
                            const double ux = v.first / sp, uy = v.second / sp, al = ax * ux + ay * uy, la = std::fabs(-ax * uy + ay * ux);
                            (al > 0 ? S.ev_acc : S.ev_brk)[bnd].push_back(std::fabs(al));
                            S.ev_lat[bnd].push_back(la);
                            if (la > 0.3) S.ev_rad[bnd].push_back(sp * sp / la);
                        }
                    }
                }
            }
            const auto& b = W.ball();
            {   // STALL (11/25 owner report "one player dwelling on ball and everyone just watching"): one man on it, the ball
                // within 1 m of where it was, 5 s+ — print the spell (first 40 a run) when it ends
                static int st_own = -1; static long st_k0 = 0; static double st_x = 0, st_y = 0; static int st_printed = 0;
                const int ow = b.owner ? static_cast<int>(*b.owner) : -1;
                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                const bool moved = std::hypot(bx - st_x, by - st_y) > 1.0;
                if (ow != st_own || moved || ow < 0) {
                    const double du = (static_cast<long>(k) - st_k0) / static_cast<double>(core::kTickRate);
                    if (st_own >= 0 && du >= 5) { ++S.stall_n; S.stall_s += du; if (du >= 10) ++S.stall_10;
                        if (st_printed++ < 40) std::printf("STALL %.1f s: slot %d keeper %d, ended %s, at (%.1f, %.1f), match tick %ld\n", du, st_own, W.isKeeper(static_cast<core::SlotIndex>(st_own)) ? 1 : 0, ow == st_own ? "moved" : ow < 0 ? "released" : "taken", st_x, st_y, k); }
                    st_own = ow; st_k0 = static_cast<long>(k); st_x = bx; st_y = by;
                } else if (static_cast<long>(k) - st_k0 == 5 * core::kTickRate && st_printed < 40) {
                    double nd = 99; for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != W.player(static_cast<std::uint8_t>(ow)).team) nd = std::min(nd, std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by));
                    std::printf("STALL at 5 s: slot %d keeper %d order why %d action %d, restart team %d out stage %d, nearest opponent %.1f m, his speed %.2f; hold left %lld ticks, control left %lld, recovery %d, held restart %d, ball off him %.2f m; move order (%.2f, %.2f), free-kick spell %d; the other men mean speed %.2f m/s, %d moving 1 m/s+\n", ow, W.isKeeper(static_cast<core::SlotIndex>(ow)) ? 1 : 0,
                                static_cast<int>(s.lastOrders()[ow].why), static_cast<int>(s.lastOrders()[ow].action), W.restartTeam(), W.outStage(), nd, std::hypot(W.player(static_cast<std::uint8_t>(ow)).vel.x.toDouble(), W.player(static_cast<std::uint8_t>(ow)).vel.y.toDouble()),
                                static_cast<long long>(W.holdUntilTick()) - static_cast<long long>(W.tickCount()), static_cast<long long>(W.controlUntilTick()) - static_cast<long long>(W.tickCount()),
                                static_cast<int>(W.player(static_cast<std::uint8_t>(ow)).recovery_ticks), W.heldRestart() ? 1 : 0,
                                std::hypot(bx - W.player(static_cast<std::uint8_t>(ow)).pos.x.toDouble(), by - W.player(static_cast<std::uint8_t>(ow)).pos.y.toDouble()), s.lastOrders()[ow].move.move.x.toDouble(), s.lastOrders()[ow].move.move.y.toDouble(), W.freeKickSpell(static_cast<core::SlotIndex>(ow)) ? 1 : 0, [&]{ double t = 0; for (std::uint8_t j = 0; j < N; ++j) if (j != ow) t += std::hypot(W.player(j).vel.x.toDouble(), W.player(j).vel.y.toDouble()); return t / (N - 1); }(),
                                [&]{ int m = 0; for (std::uint8_t j = 0; j < N; ++j) if (j != ow && std::hypot(W.player(j).vel.x.toDouble(), W.player(j).vel.y.toDouble()) >= 1) ++m; return m; }());
                }
            }
            {   // G5.263 (§8.369) DEAD MOVE (benchmarks_tracking_deadmove.py): the ball dead (a restart held, or a free-kick taker
                // standing on it), every second, the 21 men off the ball's speed over the second before; the last 5 s before it is
                // played go in by the restart's kind
                static bool dm_on = false; static int dm_kind = 0, dm_n = 0; static double dm_v[5], dm_m[5]; static std::vector<double> dm_px, dm_py;
                const bool dead = W.restartTeam() != 0xFF || (b.owner && W.freeKickSpell(*b.owner));
                if (dead) {
                    if (!dm_on) { dm_on = true; dm_n = 0; dm_kind = static_cast<int>(W.restartKind()); dm_px.assign(N, 0); dm_py.assign(N, 0);
                        for (std::uint8_t j = 0; j < N; ++j) { dm_px[j] = W.player(j).pos.x.toDouble(); dm_py[j] = W.player(j).pos.y.toDouble(); } }
                    else if (k % core::kTickRate == 0) {
                        const int ow = b.owner ? static_cast<int>(*b.owner) : -1; double sv = 0; int mv = 0, nn = 0;
                        for (std::uint8_t j = 0; j < N; ++j) {
                            const double x = W.player(j).pos.x.toDouble(), y = W.player(j).pos.y.toDouble(), v = std::hypot(x - dm_px[j], y - dm_py[j]);
                            dm_px[j] = x; dm_py[j] = y; if (j == ow) continue; sv += v; mv += v >= 1.0; ++nn; }
                        dm_v[dm_n % 5] = sv; dm_m[dm_n % 5] = mv; ++dm_n; S.dm_men = nn;
                        { const int kz = dm_kind == 2 ? 0 : dm_kind == 3 ? 1 : dm_kind == 4 ? 2 : (dm_kind == 12 || dm_kind == 10) ? 3 : dm_kind == 5 ? 4 : 5;
                          const int bk = dm_n <= 3 ? 0 : dm_n <= 6 ? 1 : dm_n <= 10 ? 2 : dm_n <= 20 ? 3 : dm_n <= 30 ? 4 : -1;
                          if (bk >= 0) { S.dmp_sum[kz][bk] += sv; S.dmp_mov[kz][bk] += mv; S.dmp_cnt[kz][bk] += nn; } }
                    }
                } else if (dm_on) {
                    dm_on = false; const int kz = dm_kind == 2 ? 0 : dm_kind == 3 ? 1 : dm_kind == 4 ? 2 : (dm_kind == 12 || dm_kind == 10) ? 3 : dm_kind == 5 ? 4 : 5;
                    if (dm_n > 0) { ++S.dm_sp[kz]; for (int q = 0; q < std::min(5, dm_n); ++q) { S.dm_sum[kz] += dm_v[q]; S.dm_mov[kz] += dm_m[q]; S.dm_cnt[kz] += S.dm_men; } }
                }
            }
            {   // §8.366: what took the ball off its man this tick (a nick also counts as a steal: nick first)
                if (W.nicks() != tf_pv_nick) tf_k[1] = static_cast<long>(k);
                else if (W.steals() != tf_pv_steal) tf_k[2] = static_cast<long>(k);
                if (W.dribbleLost() != tf_pv_lost) tf_k[3] = static_cast<long>(k);
                tf_pv_nick = W.nicks(); tf_pv_steal = W.steals(); tf_pv_lost = W.dribbleLost();
                for (const auto& e : s.lastEvents()) if (e.type == core::MatchEventType::TackleWon) tf_k[0] = static_cast<long>(k);
                if (tk_pend >= 0 && W.restartTeam() != 0xFF) { ++S.tke[1][W.restartTeam() == tk_pend ? 1 : 3]; ++S.tkb_out[tk_band]; if (tk_q >= 0) ++S.tkq_out[tk_q]; tk_pend = -1; tk_q = -1; }   // §8.367
                if (tf_pend >= 0 && W.restartTeam() != 0xFF) { ++(tf_px ? S.toe_x : S.toe_n)[tf_pend][W.restartTeam() == tf_pend_team ? 2 : 3]; tf_pend = -1; }   // dead before anyone had it
            }
            if (gt) {   // GAME_GOAL_TRACE (12/01, record only): each action with its nearest outfield opponent, pressure, men in the lane
                for (const auto& r : W.actionLog()) {
                    const int tm = W.player(r.slot).team;
                    const double fx = r.from.x.toDouble(), fy = r.from.y.toDouble(), gxx = tm == 0 ? hx : -hx;
                    double nd = 99; int lane = 0, up = 0;
                    auto sgn = [](double ax, double ay, double bx, double by, double cx, double cy) { return (ax - cx) * (by - cy) - (bx - cx) * (ay - cy); };
                    for (std::uint8_t j = 0; j < N; ++j) {
                        const auto& d = W.player(j);
                        if (d.team == tm || W.isKeeper(j)) continue;
                        const double px = d.pos.x.toDouble(), py = d.pos.y.toDouble(), dd = std::hypot(px - fx, py - fy);
                        nd = std::min(nd, dd);
                        // pressure as this harness counts it: within 4.5 m closing at 1 m/s+ (or within 2 m)
                        if (dd < 2.0 || (dd < 4.5 && dd > 0.01 && (d.vel.x.toDouble() * (fx - px) + d.vel.y.toDouble() * (fy - py)) / dd >= 1.0)) up = 1;
                        const double d1 = sgn(px, py, fx, fy, gxx, -3.66), d2 = sgn(px, py, gxx, -3.66, gxx, 3.66), d3 = sgn(px, py, gxx, 3.66, fx, fy);
                        if (!((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0))) ++lane;
                    }
                    std::fprintf(gt, "A %ld %d %d %d %d %d %d %.2f %.2f %.2f %.2f %.1f %.1f %d %d %d %d %d %.2f %d %d\n", k, r.slot, tm,
                                 static_cast<int>(r.done), static_cast<int>(r.act), static_cast<int>(r.restart), static_cast<int>(s.lastOrders()[r.slot].why),
                                 fx, fy, r.to.x.toDouble(), r.to.y.toDouble(), r.speed.toDouble(), r.rise.toDouble(),
                                 r.die ? 1 : 0, r.beyond_line ? 1 : 0, r.first_time ? 1 : 0, r.ok ? 1 : 0, W.isKeeper(r.slot) ? 1 : 0, nd, lane, up);
                }
                const int ot = b.owner ? W.player(*b.owner).team : -1;
                if (ot >= 0 && ot != gt_team) std::fprintf(gt, "O %ld %d %d %.2f %.2f\n", k, static_cast<int>(*b.owner), ot, b.pos.x.toDouble(), b.pos.y.toDouble());
                if (ot >= 0) gt_team = ot;
                for (const auto& e : s.lastEvents()) {
                    const int et = static_cast<int>(e.type);
                    if (et == 1 || et == 2 || et == 3 || et == 4 || et == 5 || et == 10 || et == 12 || et == 13 || et == 14)
                        std::fprintf(gt, "E %ld %d %d %.2f %.2f %d\n", k, et, e.team, b.pos.x.toDouble(), b.pos.y.toDouble(), last_kick_team);
                }
            }
            for (const auto& r : W.actionLog()) {   // R2: every executed action, named as its technique
                const auto tg = ai::concepts::techniqueOf(r, s.lastOrders()[r.slot].why, W.attackDir(W.player(r.slot).team), W.pitchHalfX());
                if (r.done == core::Done::Kick && tg.primary && r.slot < 32) last_tq[r.slot] = tg.primary;   // R3 check: his kick's technique, for its outcome
                if (tg.primary) { ++S.tq_n[tg.primary]; if (r.done == core::Done::TackleWon || ((r.done == core::Done::Receive || r.done == core::Done::Intercept || r.done == core::Done::KeeperSave) && r.ok)) ++S.tq_ok[tg.primary]; }
                if (tg.second) ++S.tq_n[tg.second];
                if ((r.done == core::Done::TackleWon || r.done == core::Done::TackleLost) && r.slot < 32) {   // per man: tackles won / tried (11/30)
                    const int per = static_cast<int>(N) / 2;
                    const auto& team = r.slot < per ? cfg.roster_home : cfg.roster_away;
                    const int k2 = r.slot < per ? r.slot : r.slot - per;
                    if (k2 < static_cast<int>(team.players.size())) {
                        const std::string key = team.name + "|" + team.players[static_cast<std::size_t>(k2)].name + "|defending-tackles-and-duels";
                        ++S.pq_n[key]; if (r.done == core::Done::TackleWon) ++S.pq_ok[key];
                    }
                }
                if (r.duel && r.beaten < 32 && r.slot < 32) {   // per man: aerial duels won / fought (11/30)
                    const int per = static_cast<int>(N) / 2;
                    for (int side = 0; side < 2; ++side) {
                        const int sl = side == 0 ? r.slot : r.beaten;
                        const auto& team = sl < per ? cfg.roster_home : cfg.roster_away;
                        const int k2 = sl < per ? sl : sl - per;
                        if (k2 >= static_cast<int>(team.players.size())) continue;
                        const std::string key = team.name + "|" + team.players[static_cast<std::size_t>(k2)].name + "|def-aerial-duel";
                        ++S.pq_n[key]; if (side == 0) ++S.pq_ok[key];
                    }
                }
            }
            for (const auto& e : s.lastEvents()) {
                if (e.type == core::MatchEventType::Foul) { ++S.fouls; if (b.pos.x.toDouble() * (e.team == 0 ? 1.0 : -1.0) + hx > 42) ++S.ppda_act[e.team & 1]; }   // PPDA: in their 60 %
                if (e.type == core::MatchEventType::Penalty) { ++S.pens; pen_k = -1; pen_on = true; }   // §8.140
                if (e.type == core::MatchEventType::TackleWon || e.type == core::MatchEventType::TackleLost) {
                    const double tx = b.pos.x.toDouble() * (e.team == 0 ? 1.0 : -1.0) + hx;   // metres from the tackler's own goal
                    ++S.tkl[e.type == core::MatchEventType::TackleWon ? 0 : 1][tx < 35 ? 0 : tx < 70 ? 1 : 2];
                    if (tx > 42) ++S.ppda_act[e.team & 1];   // PPDA: a tackle in their 60 %
                    if (e.type == core::MatchEventType::TackleWon) {   // §8.367: clean (his now) or squirted loose
                        { const double tl = hy - std::fabs(b.pos.y.toDouble()); tk_band = tl < 5 ? 0 : tl < 12 ? 1 : tl < 20 ? 2 : 3; ++S.tkb_n[tk_band]; }
                        if (b.owner && W.player(*b.owner).team == e.team) ++S.tke[0][0]; else { tk_pend = e.team; tk_q = -1;
                            if (tk_band == 0) { tk_q = b.vel.y.toDouble() * b.pos.y.toDouble() > 0 ? 1 : 0; ++S.tkq_n[tk_q]; tk_x0 = b.pos.x.toDouble(); tk_y0 = b.pos.y.toDouble(); } }
                    }
                    if (tx < 16.5 && std::fabs(b.pos.y.toDouble()) < 20.16) ++S.tkl_area;   // §8.140: in his own penalty area
                }
            }
            if (b.owner && W.restartTeam() == 0xFF) {   // §8.141: their man on the ball in our area
                const std::uint8_t at = W.player(*b.owner).team;
                const double ax = b.pos.x.toDouble() * (at == 0 ? 1.0 : -1.0);
                if (ax > hx - 16.5 && std::fabs(b.pos.y.toDouble()) < 20.16) {
                    ++S.area_ticks;
                    if (!before || W.player(*before).team != at) ++S.area_rec;
                }
            }
            if (pen_on && pen_k < 0 && W.restartTeam() == 0xFF) {   // the penalty is kicked
                pen_k = static_cast<long>(k);
                if (std::getenv("GAME_PEN_TRACE")) {
                    const double gx = b.pos.x.toDouble() > 0 ? hx : -hx;
                    std::fprintf(stderr, "pen kicked: ball %.1f,%.1f;", b.pos.x.toDouble(), b.pos.y.toDouble());
                    for (std::uint8_t j = 0; j < N; ++j)
                        std::fprintf(stderr, " %s%d:%.1f,%.1f", W.isKeeper(j) ? "GK" : "", j, std::fabs(gx - W.player(j).pos.x.toDouble()), W.player(j).pos.y.toDouble());
                    std::fprintf(stderr, "\n");
                }
            }
            if (pen_on && pen_k >= 0 && static_cast<long>(k) - pen_k > 150) pen_on = false;
            for (const auto& e : s.lastEvents())
                if (e.type == core::MatchEventType::Goal) {
                    if (pen_on && pen_k >= 0) { ++S.pen_goals; pen_on = false; }
                    ++S.goals[e.team]; bt_goalk[e.team].push_back(static_cast<long>(k));
                    if (last_kick_team >= 0 && last_kick_team != e.team) ++S.goal_own;
                    ++S.goal_by[last_kick_why];
                    if (shot.on && shot.team == e.team) {
                        ++S.shot_out[0]; ++S.band_goal[shot.band]; ++S.pc_g[shot.cell + 1]; ++S.so_g[shot.orig][shot.band]; if (shot.pwq >= 0) ++S.pwz_g[shot.pwq];
                        ++S.sx_gs_g[shot.gsk]; ++S.sx_tb_g[shot.tb]; fin(0);
                        if (shot.gap >= 0) ++S.sc_n[shot.band][shot.gap];
                        shot.on = false;
                    }
                }
            // 12/01 GAME_KEEPER_TRACE (record only): their loose ball in the last 45 m of a side's half, every 3 ticks — the ball,
            // the defending keeper (where, his orders' why and target) — to see why a lofted pass drops past him untouched.
            if (std::getenv("GAME_KEEPER_TRACE") && k % 3 == 0 && !b.owner && W.restartTeam() == 0xFF && W.outStage() == 0) {
                const double bx = b.pos.x.toDouble(), hx = W.pitchHalfX().toDouble();
                const int def = bx < 0 ? 0 : 1;   // team 0 defends -x
                if (std::fabs(bx) > hx - 45 && W.lastTouchTeam() != def)
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (W.isKeeper(j) && W.player(j).team == def) {
                            const auto& o = s.lastOrders()[j];
                            std::fprintf(stderr, "KT m%d t%lu ball %.1f,%.1f,%.2f v %.1f,%.1f,%.1f gk %.1f,%.1f d %.1f why %d tgt %.1f,%.1f\n", m,
                                         static_cast<unsigned long>(k), bx, b.pos.y.toDouble(), b.pos.z.toDouble(), b.vel.x.toDouble(),
                                         b.vel.y.toDouble(), b.vel.z.toDouble(), W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble(),
                                         std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - b.pos.y.toDouble()),
                                         static_cast<int>(o.why), o.target.x.toDouble(), o.target.y.toDouble());
                        }
            }
            // 12/02 GAME_CROSS_TRACE (record only): an open-play cross (a lofted kick the brain ordered as a cross), its first
            // tick coming down through 2.4 m inside the defending box, after rising past 3 m: the ball and every outfielder
            // (side, where, his orders' why) — who is there when it comes down, v DFL (benchmarks_tracking_cross_drop.py).
            if (std::getenv("GAME_CROSS_TRACE")) {
                static int cx_team = -1; static double cx_top = 0, cx_pz = 0;
                for (const auto& r : W.actionLog())
                    if (r.done == core::Done::Kick && r.act == core::Action::LoftedKick && r.restart == core::MatchEventType::FullTime &&
                        s.lastOrders()[r.slot].why == ai::Why::Cross) { cx_team = W.player(r.slot).team; cx_top = 0; cx_pz = 0; }
                if (cx_team >= 0 && (b.owner || W.restartTeam() != 0xFF || W.outStage() != 0)) cx_team = -1;
                if (cx_team >= 0) {
                    const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble(), bz = b.pos.z.toDouble(), hx = W.pitchHalfX().toDouble();
                    cx_top = std::max(cx_top, bz);
                    const double sgc = cx_team == 0 ? 1 : -1;   // team 0 attacks +x
                    if (cx_top > 3 && cx_pz > 2.4 && bz <= 2.4) {
                        if (bx * sgc >= hx - 16.5 && std::fabs(by) <= 20.16) {
                            std::fprintf(stderr, "CX m%d t%ld ball %.2f %.2f att %d hx %.2f", m, k, bx, by, cx_team, hx);
                            for (std::uint8_t j = 0; j < N; ++j)
                                if (!W.isKeeper(j))
                                    std::fprintf(stderr, " %d,%.2f,%.2f,%d", W.player(j).team, W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble(),
                                                 static_cast<int>(s.lastOrders()[j].why));
                            std::fprintf(stderr, "\n");
                        }
                        cx_team = -1;
                    }
                    cx_pz = bz;
                }
            }
            // 12/02 GAME_FLANK_TRACE (record only), on the DFL cut (benchmarks_tracking_flank.py): every 6th tick (5 Hz) in play
            // with the ball under 1 m up and slower than 8 m/s, the man on it = the side in possession's (its man owns it, else the
            // last to touch it) nearest within 1.5 m. An FO line for him anywhere (keepers too): how long he kept it and where it
            // went next. When he is an outfielder wide (13.84 m+ off the middle) 18-35 m off their line, an FL line: the ball and
            // every outfielder (side, where, role, his orders' why, slot) — who is there to play it to on the outside, v DFL.
            if (std::getenv("GAME_FLANK_TRACE") && k % 6 == 0 && W.restartTeam() == 0xFF && W.outStage() == 0 && b.pos.z.toDouble() < 1 &&
                std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()) < 8) {
                const int ft = b.owner ? W.player(*b.owner).team : W.lastTouchTeam();
                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble(), hx = W.pitchHalfX().toDouble(), dep = hx - bx * (ft == 0 ? 1 : -1);
                int car = -1; double cd = 1.5;
                for (std::uint8_t j = 0; j < N; ++j)
                    if (W.player(j).team == ft) {
                        const double e = std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by);
                        if (e <= cd) { cd = e; car = j; }
                    }
                if (ft >= 0 && ft <= 1 && car >= 0) {
                    std::fprintf(stderr, "FO m%d t%ld %d %d %.2f %.2f %.2f\n", m, k, ft, car, bx, by, hx);
                    if (!W.isKeeper(static_cast<std::uint8_t>(car)) && std::fabs(by) >= 13.84 && dep >= 18 && dep <= 35) {
                        std::fprintf(stderr, "FL m%d t%ld ball %.2f %.2f att %d hx %.2f own %d", m, k, bx, by, ft, hx, car);
                        for (std::uint8_t j = 0; j < N; ++j)
                            if (!W.isKeeper(j))
                                std::fprintf(stderr, " %d,%.2f,%.2f,%d,%d,%d", W.player(j).team, W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble(),
                                             role(j), static_cast<int>(s.lastOrders()[j].why), static_cast<int>(j));
                        std::fprintf(stderr, "\n");
                    }
                }
            }
            if (std::getenv("GAME_PLAY_TRACE") && k % 300 == 0)
                std::fprintf(stderr, "play m%d %lds ball %.1f,%.1f,%.1f v %.1f,%.1f owner %d last %d restart %d out %d lastTouch %d pass_to %d\n", m, k / 30, b.pos.x.toDouble(), b.pos.y.toDouble(), b.pos.z.toDouble(),
                             b.vel.x.toDouble(), b.vel.y.toDouble(), b.owner ? *b.owner : -1, b.last_kicker, W.restartTeam(), W.outStage(), W.lastTouchTeam(), b.pass_to);
            {   // §8.228 FUNNEL, as benchmarks_statsbomb_funnel.py: a side's spell (one of its men has the ball, in play) by the deepest
                // band its men had the ball in, and how it ended — a shot by the side, lost in play (last off a kick of
                // ours = pass, knocked off our man's feet = on the ball), or dead
                const bool dead = W.restartTeam() != 0xFF || W.outStage() != 0;
                auto fin2 = [&](int how) {
                    if (fn_team >= 0 && fn_deep >= 0) {
                        const bool sh = !bt_shotk[fn_team].empty() && bt_shotk[fn_team].back() >= fn_k0;
                        for (int q = 0; q <= fn_deep; ++q) ++S.fn_reach[q];
                        ++S.fn_end[fn_deep][sh ? 0 : how];
                    }
                    fn_team = -1; fn_deep = -1; fn_owned = false;
                };
                const int own_now = W.ball().owner ? int(*W.ball().owner) : -1;
                if (dead) { if (fn_team >= 0) fin2(3); }
                else if (const auto& fb = W.ball(); fb.owner) {
                    // as StatsBomb's possession: a spell changes hands only when one of theirs has the ball under
                    // control — a block or deflection that comes back to us is still our spell
                    const int ot = W.player(*fb.owner).team;
                    if (fn_team >= 0 && ot != fn_team) fin2(fn_owned ? 2 : 1);
                    if (fn_team < 0) { fn_team = ot; fn_k0 = k; fn_deep = -1; }
                    fn_owned = true; fn_holder = *fb.owner;
                    {
                        const double off = fn_team == 0 ? hx - fb.pos.x.toDouble() : fb.pos.x.toDouble() + hx;
                        const int b1 = off < 18 ? 3 : off < 35 ? 2 : off < 52 ? 1 : 0;
                        // ENTRY: into a deeper band on his own feet (owned by him last tick) = carried, else passed
                        if (fn_deep >= 0) for (int q = fn_deep + 1; q <= b1; ++q) ++S.fn_entry[q][fn_last == fn_holder ? 0 : 1];
                        fn_deep = std::max(fn_deep, b1);
                    }
                } else if (fn_owned) {   // off our man's feet: kicked by him (a pass / shot) or knocked loose
                    fn_owned = !(W.ball().last_kicker == fn_holder && W.ball().kicker_lockout > 0);   // the first free tick: his kick has its lockout
                }
                fn_last = dead ? -1 : own_now;
            }
            {   // in play, and each dead spell by the restart that ends it (benchmarks_tracking_dead.py)
                const bool dead = W.restartTeam() != 0xFF || W.outStage() != 0 || (b.owner && W.freeKickSpell(*b.owner));   // §8.359: the taker on a free kick — dead until kicked
                ++S.tick_n; if (!dead) ++S.tick_live;
                if (dead && dead_k0 < 0 && before && std::getenv("GAME_OUT_TRACE")) {   // §8.245: carried out — the man on it, and theirs nearest
                    const auto& op = W.player(*before); const auto& lo3 = s.lastOrders()[*before]; const double sg3 = op.team == 0 ? 1.0 : -1.0;
                    double nd = 99; int nq = -1; for (std::uint8_t q = 0; q < N; ++q) if (W.player(q).team != op.team) { const double e = std::hypot(W.player(q).pos.x.toDouble() - op.pos.x.toDouble(), W.player(q).pos.y.toDouble() - op.pos.y.toDouble()); if (e < nd) { nd = e; nq = q; } }
                    std::snprintf(out_note, sizeof out_note, "CARRIED role %d why %s act %d at %.1f,%.1f v %.1f,%.1f | ball %.1f,%.1f v %.1f,%.1f | theirs %.1f m %s | held %.1f s",
                                  W.isKeeper(*before) ? 6 : role(*before), ai::kWhyNames[static_cast<int>(lo3.why)], static_cast<int>(lo3.action), op.pos.x.toDouble() * sg3, op.pos.y.toDouble(),
                                  op.vel.x.toDouble() * sg3, op.vel.y.toDouble(), b.pos.x.toDouble() * sg3, b.pos.y.toDouble(), b.vel.x.toDouble() * sg3, b.vel.y.toDouble(),
                                  nd, nq >= 0 ? ai::kWhyNames[static_cast<int>(s.lastOrders()[nq].why)] : "-", (k - W.ownedAtTick()) / 30.0);
                }
                if (dead) { if (dead_k0 < 0) { dead_k0 = k; dead_why = before ? ai::kWhyCount : last_kick_why; } if (W.restartTeam() != 0xFF) dead_kind = static_cast<int>(W.restartKind()); }
                else if (dead_k0 >= 0) {
                    const int kd = std::min(14, std::max(0, dead_kind));
                    if (!dead_skip) { ++S.dead_n[kd]; S.dead_s[kd].push_back((k - dead_k0) / 30.0); } if ((kd == 2 || kd == 4) && dead_why < ai::kWhyCount && dk_why < 100 && dead_why != static_cast<int>(ai::Why::Clear) && dead_why != static_cast<int>(ai::Why::Shoot) && W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k)) && std::hypot(W.deflectedAt().x.toDouble() - dk_x, W.deflectedAt().y.toDouble() - dk_y) < 8) {   // §8.349: a pass their man got a body to within 8 m of the kick (StatsBomb's Block), then out
                        const double tlb = hx - dk_x * (dk_team == 0 ? 1.0 : -1.0); const int zb = tlb < 18 ? 0 : tlb < 35 ? 1 : tlb < 52 ? 2 : tlb < 70 ? 3 : 4, wb = std::fabs(dk_y) >= 20 ? 1 : 0;
                        ++S.bz_b[wb][zb]; ++(kd == 2 ? S.bz_t : S.bz_c)[wb][zb]; }
                    if (kd == 2) { ++S.out_by[2][dead_why]; if (std::getenv("GAME_OUT_TRACE")) std::fprintf(stderr, "out kind %d %s\n", kd, out_note); }   // §8.245 throw-ins
                    if (cl_band >= 0 && dead_why == static_cast<int>(ai::Why::Clear)) { if (kd == 4) ++S.cl_c[cl_band]; else if (kd == 2) ++S.cl_t[cl_band]; }   // §8.286
                    if (hc_band >= 0) { if (kd == 4) ++S.hc_c[hc_band]; else if (kd == 2) ++S.hc_t[hc_band]; }
                    cl_band = -1; hc_band = -1;
                    if (kd == 3 || kd == 4) { ++S.out_by[kd - 3][dead_why]; if (std::getenv("GAME_OUT_TRACE")) std::fprintf(stderr, "out kind %d %s\n", kd, out_note); } dead_k0 = -1; dead_kind = 0; dead_skip = false;
                }
            }
            if (dead_trace && k % 300 == 0 && W.restartTeam() != 0xFF)
                std::fprintf(stderr, "dead-trace m%d k%ld restart %d kind %d owner %d ball %.1f,%.1f\n", m, k, W.restartTeam(),
                             static_cast<int>(W.restartKind()), b.owner ? *b.owner : -1, b.pos.x.toDouble(), b.pos.y.toDouble());

            if (hp.on) {   // §8.174: the first touch after a high pass — a mate's = completed; an aerial duel near the aim within 5 s
                const long dk = static_cast<long>(k) - hp.k0;
                if (W.aerialDuels() > hp.duels0) { hp.duels0 = W.aerialDuels(); if (std::hypot(b.pos.x.toDouble() - hp.tx, b.pos.y.toDouble() - hp.ty) <= 6) hp.duel = true; }
                int toucher = -1;
                if (dk > 0 && b.owner && *b.owner != hp.kicker) toucher = *b.owner;
                else if (dk > 0 && b.last_kicker != hp.kicker && b.last_kicker < N) toucher = b.last_kicker;
                const bool dead = W.outStage() != 0 || W.restartTeam() != 0xFF;
                if (toucher >= 0 || dead || dk > 150) {
                    const bool ok = toucher >= 0 && W.player(static_cast<std::uint8_t>(toucher)).team == hp.team;
                    if (hp.gk >= 0 && ok) ++S.gp_ok[hp.gk];
                    if (hp.high) {
                        {   // §8.185 HIGH OUTCOME: completed / out / offside / lost in the air / on the ground / their keeper / no touch
                            int oc = 6;
                            if (ok) oc = 0;
                            else if (toucher >= 0) oc = W.isKeeper(static_cast<std::uint8_t>(toucher)) ? 5 : hp.pz >= 1.0 ? 3 : 4;
                            else if (dead) { const auto rk = W.restartKind(); oc = (rk == core::MatchEventType::ThrowIn || rk == core::MatchEventType::GoalKick || rk == core::MatchEventType::Corner || W.outStage() != 0) ? 1 : 2; }
                            ++S.hp_oc[hp.z][oc];
                        }
                        if (ok) { ++S.hp_ok[hp.z]; if (hp.duel) ++S.hp_duc[hp.z]; }
                        if (hp.duel) ++S.hp_du[hp.z];
                        if (ok) ++S.hl_hc[hp.oz][hp.lb];
                    } else if (ok) ++S.hl_gc[hp.oz][hp.lb];
                    hp.on = false;
                }
                hp.pz = b.pos.z.toDouble();
            }
            {   // §8.286 HEADED CLEARANCES by spot: a World header-clear (counted there) sets the band until the next kick / restart
                const int hcn = W.headersClear(0) + W.headersClear(1);
                if (k == 0) { hc_prev = hcn; hc_band = -1; }
                if (hcn != hc_prev && W.lastTouchTeam() <= 1) {
                    const int t = W.lastTouchTeam(); const double d = hx + b.pos.x.toDouble() * (t == 0 ? 1.0 : -1.0);
                    const int a = d < 6 ? 0 : d < 18 ? 1 : d < 35 ? 2 : 3;
                    hc_band = a * 2 + (std::fabs(b.pos.y.toDouble()) < 20.16 ? 0 : 1); ++S.hc_n[hc_band];
                }
                hc_prev = hcn;
            }
            {   // §8.288 the free kick's taker: the first man on the ball after one is given (it is live at his first touch)
                if (k == 0) { fk_wait = false; fk_slot = -1; }
                if (W.restartTeam() != 0xFF && (W.restartKind() == core::MatchEventType::FreeKick || W.restartKind() == core::MatchEventType::Offside)) fk_wait = true;
                else if (fk_wait && b.owner) { fk_wait = false; fk_slot = *b.owner; fk_k = k; ++S.fkb_all; }
                else if (fk_wait && W.restartTeam() != 0xFF) fk_wait = false;   // another restart came first
                if (fk_slot >= 0 && b.owner && *b.owner != fk_slot) { ++S.fkb_lost; fk_slot = -1; }   // never kicked: lost / dribbled into a tackle
            }
            {   // §8.287 HEADERS by spot: every World header (duel or lone) by the header's spot off his own goal line, and its kind
                const int hn = W.aerialDuels() + W.aerialLone(), hcn = W.headersClear(0) + W.headersClear(1), hgn = W.headersAtGoal(0) + W.headersAtGoal(1);
                if (k == 0) { hdr_prev = hn; hdr_cprev = hcn; hdr_gprev = hgn; hdr_nod = -1; dk_team = -1; }
                if (hdr_nod >= 0 && b.owner) { ++S.hdr_nod_end[hdr_nod]; S.hdr_nod_own[hdr_nod] += W.player(*b.owner).team == hdr_team; hdr_nod = -1; }
                if (hn != hdr_prev && W.lastTouchTeam() <= 1) {
                    const int t = W.lastTouchTeam(); const double d = hx + b.pos.x.toDouble() * (t == 0 ? 1.0 : -1.0);
                    const int a = d < 6 ? 0 : d < 18 ? 1 : d < 35 ? 2 : d < 52.5 ? 3 : 4, bd = a * 2 + (std::fabs(b.pos.y.toDouble()) < 20.16 ? 0 : 1);
                    const int kd = hcn != hdr_cprev ? 0 : hgn != hdr_gprev ? 1 : 2;
                    if (a <= 1 && bd % 2 == 0 && kd != 1) {   // §8.288 a box header: what delivered it (the other side's last kick within 10 s)
                        int dv = 5;
                        if (dk_team >= 0 && dk_team != t && k - dk_k <= 10 * core::kTickRate) {
                            const double sgk = dk_team == 0 ? 1.0 : -1.0, kof = hx - dk_x * sgk;   // the kick's spot, m off the line it attacks
                            // a restart kick carries 100 + its MatchEventType (the taker's spell began on it)
                            dv = dk_why == 100 + static_cast<int>(core::MatchEventType::Corner) ? 1 : (dk_why == 100 + static_cast<int>(core::MatchEventType::FreeKick) || dk_why == 100 + static_cast<int>(core::MatchEventType::Offside)) ? 2
                               : dk_why == 100 + static_cast<int>(core::MatchEventType::ThrowIn) ? 4 : dk_why >= 100 && dk_why != 100 + static_cast<int>(core::MatchEventType::GoalKick) ? 5
                               : (dk_why == static_cast<int>(ai::Why::Cross) || (kof < 30 && std::fabs(dk_y) >= 20.16)) ? 0
                               : std::hypot(b.pos.x.toDouble() - dk_x, b.pos.y.toDouble() - dk_y) >= 30 ? 3 : 5;
                        }
                        ++S.bxh[dv];
                    }
                    ++S.hdr_n[bd]; ++S.hdr_k[bd][kd]; hdr_nod = kd == 2 ? bd : -1; hdr_team = t;
                }
                hdr_prev = hn; hdr_cprev = hcn; hdr_gprev = hgn;
            }
            if (!b.owner) free_v = std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble());   // §8.236: the free ball's pace, the tick before a receipt
            if (before && !b.owner && b.last_kicker == *before) {   // a kick
                last_kick_why = static_cast<int>(s.lastOrders()[*before].why);
                last_kick_team = W.player(*before).team; last_kick_k = static_cast<long>(k);
                if (k >= 8) { for (int j = 0; j < 32 && j < N; ++j) { const auto& a1 = pos_ring[j][(k - 1) % 31]; const auto& a0 = pos_ring[j][(k - 7) % 31]; rk_vx[j] = (a1[0] - a0[0]) / 0.2; rk_vy[j] = (a1[1] - a0[1]) / 0.2; }
                    rk_px = W.player(*before).pos.x.toDouble(); rk_py = W.player(*before).pos.y.toDouble(); }   // §8.237
                kv0 = std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()); { const int kd = W.lastKickKind(*before); kkind = kd == 2 ? 3 : W.lastKickDie(*before) ? 2 : kd == 1 ? 1 : 0; }   // §8.236: 0 short / 1 ground to feet / 2 die-at / 3 lofted
                last_kick_own = hx + W.player(*before).pos.x.toDouble() * (last_kick_team == 0 ? 1.0 : -1.0);
                const bool fk_kick = fk_slot >= 0 && *before == fk_slot; fk_just = fk_kick; if (fk_kick) S.fkb_hold.push_back((k - fk_k) / 30.0); fk_slot = -1;
                {   // §8.289 AT THE KICK: who is in their box when a corner or a free kick into the box is struck
                    const double sgk = last_kick_team == 0 ? 1.0 : -1.0, d = hx - W.player(*before).pos.x.toDouble() * sgk;
                    const auto& tg = s.lastOrders()[*before].target; const bool tbox = hx - tg.x.toDouble() * sgk < 18 && std::fabs(tg.y.toDouble()) < 20.16;
                    const int sk = (own_set && own_rk == static_cast<int>(core::MatchEventType::Corner)) ? 0 : (fk_kick && tbox && d >= 18 && d < 35) ? 1 : (fk_kick && tbox && d >= 35 && d < 52.5) ? 2 : -1;
                    if (sk >= 0) {
                        ++S.atk_n[sk];
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (j == *before || W.isKeeper(j)) continue;
                            const double off = hx - W.player(j).pos.x.toDouble() * sgk, ay = std::fabs(W.player(j).pos.y.toDouble());
                            const bool att = W.player(j).team == last_kick_team;
                            if (off < 16.5 && ay < 20.16) S.atk_c[sk][att ? 0 : 1] += 1;
                            if (!att && off < 5.5 && ay < 9.16) S.atk_c[sk][2] += 1;
                            if (off < 25 && ay < 20.16) S.atk_c[sk][att ? 3 : 4] += 1;
                        }
                    }
                }
                if (fk_kick) {   // §8.288 FREE KICKS by spot
                    const double sgk = last_kick_team == 0 ? 1.0 : -1.0, d = hx - W.player(*before).pos.x.toDouble() * sgk;
                    const int fb = (d < 25 ? 0 : d < 35 ? 1 : d < 52.5 ? 2 : 3) * 2 + (std::fabs(W.player(*before).pos.y.toDouble()) >= 20.16 ? 1 : 0);
                    const auto& tg = s.lastOrders()[*before].target;
                    ++S.fkb_n[fb];
                    if (last_kick_why == static_cast<int>(ai::Why::Shoot)) ++S.fkb_shot[fb];
                    else if (hx - tg.x.toDouble() * sgk < 18 && std::fabs(tg.y.toDouble()) < 20.16) ++S.fkb_box[fb];
                }
                dk_team = last_kick_team; dk_why = fk_kick ? 100 + static_cast<int>(core::MatchEventType::FreeKick) : own_set ? 100 + own_rk : last_kick_why; dk_k = k; dk_x = W.player(*before).pos.x.toDouble(); dk_y = W.player(*before).pos.y.toDouble();   // §8.288
                cl_band = -1; hc_band = -1;
                if (last_kick_why == static_cast<int>(ai::Why::Clear)) {   // §8.286 CLEARANCES by spot
                    const double d = last_kick_own; const int a = d < 6 ? 0 : d < 18 ? 1 : d < 35 ? 2 : 3;
                    cl_band = a * 2 + (std::fabs(W.player(*before).pos.y.toDouble()) < 20.16 ? 0 : 1); ++S.cl_n[cl_band];
                }
                if (std::getenv("GAME_OUT_TRACE")) {
                    const auto& lo2 = s.lastOrders()[*before];
                    const auto& kp = W.player(*before);
                    const double sg2 = kp.team == 0 ? 1.0 : -1.0;
                    double rx = 0, ry = 0; if (lo2.other >= 0) { rx = W.player(lo2.other).pos.x.toDouble() * sg2; ry = W.player(lo2.other).pos.y.toDouble(); }
                    std::snprintf(out_note, sizeof out_note, "why %d act %d from %.1f,%.1f tgt %.1f,%.1f carry %d to %d at %.1f,%.1f v %.1f,%.1f,%.1f",
                                  static_cast<int>(lo2.why), static_cast<int>(lo2.action), kp.pos.x.toDouble() * sg2, kp.pos.y.toDouble(),
                                  lo2.target.x.toDouble() * sg2, lo2.target.y.toDouble(), static_cast<int>(lo2.carry_m), lo2.other, rx, ry,
                                  b.vel.x.toDouble() * sg2, b.vel.y.toDouble(), b.vel.z.toDouble());
                }
                // IN BEHIND: an open-play pass to a named man — where he stands against their line at the kick
                const auto& lo = s.lastOrders()[*before];
                if (!own_set && (lo.why == ai::Why::Pass || lo.why == ai::Why::InBehind || lo.why == ai::Why::IntoSpace)) {
                    hp = Hp{}; hp.on = true; hp.kicker = *before; hp.team = W.player(*before).team; hp.k0 = static_cast<long>(k); hp.duels0 = W.aerialDuels();
                    hp.high = lo.action == core::Action::LoftedKick;
                    hp.tx = lo.target.x.toDouble(); hp.ty = lo.target.y.toDouble();
                    const double sgk = hp.team == 0 ? 1.0 : -1.0, own_t = hx + hp.tx * sgk, own_k = hx + W.player(*before).pos.x.toDouble() * sgk;
                    const double len = std::hypot(hp.tx - W.player(*before).pos.x.toDouble(), hp.ty - W.player(*before).pos.y.toDouble());
                    hp.z = own_t < 35 ? 0 : own_t < 70 ? 1 : 2;
                    hp.oz = own_k < 35 ? 0 : own_k < 70 ? 1 : 2; hp.lb = len < 10 ? 0 : len < 20 ? 1 : len < 30 ? 2 : len < 40 ? 3 : len < 50 ? 4 : 5;
                    ++S.hl_n[hp.oz][hp.lb]; if (hp.high) ++S.hl_h[hp.oz][hp.lb];
                    {   // §8.176: forward within 60° of straight at their goal / lateral / back
                        const double fw = (hp.tx - W.player(*before).pos.x.toDouble()) * sgk;
                        const int hd = 2 * fw > len ? 0 : 2 * fw < -len ? 2 : 1;
                        ++S.hd_n[hp.oz][hd][hp.lb]; if (hp.high) ++S.hd_h[hp.oz][hd][hp.lb];
                    }
                    {   // §8.177: passes to our own keeper by the passer's 10 m off his own goal
                        const int gb = std::min(9, std::max(0, static_cast<int>(own_k / 10)));
                        ++S.gp_n[gb];
                        if (lo.other >= 0 && lo.other < N && W.isKeeper(static_cast<std::uint8_t>(lo.other))) {
                            ++S.gp_k[gb]; if (hp.high) ++S.gp_h[gb]; S.gp_len[gb].push_back(len); hp.gk = gb;
                        }
                    }
                    if (hp.high) { ++S.hp_n[hp.z]; S.hp_len[hp.z].push_back(len); }
                }
                if (!own_set && (lo.why == ai::Why::Pass || lo.why == ai::Why::Cross || lo.why == ai::Why::InBehind || lo.why == ai::Why::IntoSpace) && lo.other >= 0 && lo.other < N) {
                    const int tm0 = W.player(*before).team;
                    const double sg = tm0 == 0 ? 1.0 : -1.0;
                    std::vector<double> dx;
                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != tm0) dx.push_back(W.player(j).pos.x.toDouble() * sg);
                    std::sort(dx.rbegin(), dx.rend());
                    const double bx0 = b.pos.x.toDouble(), by0 = b.pos.y.toDouble();
                    if (lo.why == ai::Why::InBehind) ++S.led;
                    bh = Bh{}; bh.on = true; bh.team = tm0; bh.r = lo.other; bh.k0 = k; bh.bx = bx0; bh.by = by0;
                    bh.air = lo.action == core::Action::LoftedKick;
                    bh.led = lo.why == ai::Why::InBehind || lo.why == ai::Why::IntoSpace; bh.space = lo.why == ai::Why::IntoSpace; bh.tx = lo.target.x.toDouble(); bh.ty = lo.target.y.toDouble();
                    bh.line = std::max({dx.size() > 1 ? dx[1] : hx, 0.0, bx0 * sg});
                    const auto& rp = W.player(static_cast<std::uint8_t>(lo.other));
                    bh.rx = rp.pos.x.toDouble(); bh.ry = rp.pos.y.toDouble(); bh.gap = bh.line - bh.rx * sg;
                    bh.spd = std::hypot(rp.vel.x.toDouble(), rp.vel.y.toDouble()); bh.vx = rp.vel.x.toDouble() * sg;
                    if (bh.space) {   // §8.156: at the kick, him and their nearest to the spot
                        bh.rd0 = std::hypot(bh.tx - bh.rx, bh.ty - bh.ry); bh.od0 = 1e9;
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != tm0) bh.od0 = std::min(bh.od0, std::hypot(bh.tx - W.player(j).pos.x.toDouble(), bh.ty - W.player(j).pos.y.toDouble()));
                    }
                    const double ktl = hx - bx0 * sg;
                    bh.z = (ktl < 18 ? 0 : ktl < 35 ? 1 : ktl < 52 ? 2 : ktl < 70 ? 3 : 4) * 2 + (std::fabs(by0) < 20.16 ? 0 : 1);
                    for (std::uint8_t j = 0; j < N; ++j) {
                        const auto& q = W.player(j);
                        if (q.team != tm0 || j == *before || W.isKeeper(j)) continue;
                        if (std::fabs(bh.line - q.pos.x.toDouble() * sg) < 3 && q.vel.x.toDouble() * sg > 4) ++bh.runners;
                    }
                }
            }
            if (bh.on) {   // the ball's arrival: nearest him in the next 4 s (stop under 1.5 m), then who got it
                const double sg = bh.team == 0 ? 1.0 : -1.0;
                if (bh_trace && bh.led && (!bh.geo ? (k - bh.k0) % 6 == 0 : bh.space && k - bh.k0 <= 150)) {   // a ball into space: every tick after he is near it (§8.159)
                    const auto& rp = W.player(static_cast<std::uint8_t>(bh.r));
                    const auto* st = s.brain().stateOf(static_cast<std::uint8_t>(bh.r));
                    std::fprintf(stderr, "   +%.1fs ball %.1f,%.1f,%.1f v %.1f | him %.1f,%.1f v %.1f,%.1f %s why %s tgt %.1f,%.1f pass_to %d\n", (k - bh.k0) / 30.0,
                                 b.pos.x.toDouble(), b.pos.y.toDouble(), b.pos.z.toDouble(), std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()), rp.pos.x.toDouble(), rp.pos.y.toDouble(),
                                 rp.vel.x.toDouble(), rp.vel.y.toDouble(), st ? st->name() : "?", ai::kWhyNames[static_cast<int>(s.lastOrders()[bh.r].why)],
                                 s.lastOrders()[bh.r].target.x.toDouble(), s.lastOrders()[bh.r].target.y.toDouble(), b.pass_to);
                }
                if (!bh.geo) {
                    const auto& rp = W.player(static_cast<std::uint8_t>(bh.r));
                    const double dd = std::hypot(b.pos.x.toDouble() - rp.pos.x.toDouble(), b.pos.y.toDouble() - rp.pos.y.toDouble());
                    if (k > bh.k0 && dd < bh.best) { bh.best = dd; bh.mrx = rp.pos.x.toDouble(); bh.mry = rp.pos.y.toDouble(); bh.bk = k; }
                    if (dd < 1.5 || k - bh.k0 >= 120 || (b.owner && k > bh.k0) || W.outStage() != 0) {
                        bh.geo = true;
                        const double fwd = (bh.mrx - bh.bx) * sg;
                        ++S.bh_pass;
                        ++S.gap_h[std::max(0, std::min(9, static_cast<int>(std::floor(bh.gap / 2))))];
                        if (fwd > 5) { ++S.bh_fwd; S.bh_frun += bh.runners; }
                        bh.behind = bh.best < 1e8 && fwd > 0 && bh.mrx * sg > bh.line + 0.5;
                    }
                }
                if (bh.geo && (b.owner || W.outStage() != 0 || W.restartTeam() != 0xFF || k - bh.k0 > 300)) {
                    if (bh_trace && bh.led) {
                        const auto& rp = W.player(static_cast<std::uint8_t>(bh.r));
                        std::fprintf(stderr, "led m%d k%ld t%d %s from %.1f,%.1f line %.1f | him %.1f,%.1f gap %.1f v %.1f | spot %.1f,%.1f | met %.1f,%.1f d %.1f after %.1fs | now him %.1f,%.1f | got %d (team %d, him=%d) out %d\n",
                                     m, bh.k0, bh.team, bh.air ? "air" : "ground", bh.bx, bh.by, bh.line, bh.rx, bh.ry, bh.gap, bh.spd, bh.tx, bh.ty, bh.mrx, bh.mry, bh.best,
                                     (bh.bk - bh.k0) / 30.0, rp.pos.x.toDouble(), rp.pos.y.toDouble(), b.owner ? *b.owner : -1, b.owner ? W.player(*b.owner).team : -1,
                                     b.owner && *b.owner == bh.r, W.outStage());
                    }
                    if (bh.space) {   // §8.156
                        ++S.is_n; if (bh.best < 1e8) { ++S.is_bn; S.is_best += bh.best; S.is_t += (bh.bk - bh.k0) / 30.0; S.is_spot += std::hypot(bh.mrx - bh.tx, bh.mry - bh.ty); } S.is_rd0 += bh.rd0; S.is_od0 += bh.od0;
                        const int g = W.outStage() != 0 ? 3 : !b.owner ? 4 : *b.owner == bh.r ? 0 : W.player(*b.owner).team == bh.team ? 1 : 2;
                        ++S.is_got[g];
                    }
                    if (bh.behind) {
                        const bool ok = b.owner && W.player(*b.owner).team == bh.team;
                        ++S.bh_n; S.bh_ok += ok; S.bh_air += bh.air; ++S.bh_z[bh.z];
                        {   // §8.266 IN BEHIND BY HEIGHT v benchmarks_tracking_behind.py: completed; else theirs next (keeper /
                            // outfielder) or nobody (out, dead); met m off their line
                            const int ai2 = bh.air ? 0 : 1; ++S.bhh_n[ai2]; S.bhh_ok[ai2] += ok;
                            if (!ok) ++S.bhh_who[ai2][b.owner ? (W.isKeeper(*b.owner) ? 0 : 1) : 2];
                            if (bh.best < 1e8) S.bhh_tl[ai2].push_back(hx - bh.mrx * sg);
                        }
                        bt_rec.push_back(Bt{bh.team, bh.k0, bh.air, ok});
                        S.bh_gap.push_back(bh.gap); S.bh_spd.push_back(bh.spd); S.bh_vx.push_back(bh.vx);
                        S.bh_lead.push_back(std::hypot(bh.mrx - bh.rx, bh.mry - bh.ry)); S.bh_t.push_back((bh.bk - bh.k0) / 30.0);
                        S.bh_len.push_back(std::hypot(bh.mrx - bh.bx, bh.mry - bh.by)); S.bh_past.push_back(bh.mrx * sg - bh.line);
                        S.bh_mtl.push_back(hx - bh.mrx * sg);
                    }
                    bh.on = false;
                }
            }
            {   // §8.275 G5.169 WIDE PACE (benchmarks_tracking_widepace.py): a spell = in play with one side on the ball (a loose
                // ball keeps the last owner's side; dead ends it; won = the other side had it the frame before). Each FB / DM / WIDE
                // of that side: m off the touchline his side at the start, at 1/2/3/5/8 s, 1 s speed toward it; from 10 m+, reach 5 m.
                struct WpMan { int j, ri, sd; double side, d0, peak; bool far0, reached; double tt, pace; double dt[5], vt[5]; int nt; };
                static int wp_tm = -1; static long wp_k0 = 0; static int wp_won = 0, wp_z = 0; static std::vector<WpMan> wp_men;
                static const int kTs[5] = {1, 2, 3, 5, 8};
                if (k == 0) { wp_tm = -1; wp_men.clear(); S.wps_tm = -1; }
                if (k % 6 == 0) {
                    const bool live = W.outStage() == 0 && W.restartTeam() == 0xFF;
                    int now = -1;
                    if (live) now = b.owner ? W.player(*b.owner).team & 1 : wp_tm >= 0 ? wp_tm : (W.lastTouchTeam() <= 1 ? W.lastTouchTeam() : -1);
                    auto close = [&]() {
                        const double dur = (k - 6 - wp_k0) / 30.0;
                        S.wp_dur[wp_won].push_back(dur);
                        if (dur >= 1) for (const auto& w : wp_men) {
                            auto& C = S.wp[w.ri][wp_won][wp_z][w.sd];
                            C.d0.push_back(w.d0);
                            for (int q = 0; q < w.nt; ++q) { C.dt[q].push_back(w.dt[q]); C.vt[q].push_back(w.vt[q]); }
                            if (w.far0) { ++C.far0; if (w.reached) { ++C.reach; C.tt.push_back(w.tt); C.pace.push_back(w.pace); C.peak.push_back(w.peak); } }
                        }
                        wp_men.clear(); wp_tm = -1; S.wps_tm = -1;
                    };
                    if (wp_tm >= 0 && now != wp_tm) {
                        const int was = wp_tm; close();
                        if (now >= 0 && was >= 0) wp_won = 2;   // marker: won
                    } else if (wp_tm < 0 && now >= 0) wp_won = 0;
                    if (now >= 0 && wp_tm < 0) {
                        wp_won = wp_won == 2 ? 1 : 0;
                        wp_tm = now; wp_k0 = k; S.wps_tm = now; S.wps_k0 = k; S.wps_won = wp_won;
                        const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble(), gl = now == 0 ? hx - bx : bx + hx;
                        wp_z = gl < 35 ? 0 : gl < 70 ? 1 : 2;
                        for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                            if ((W.player(j).team & 1) != now || W.isKeeper(j)) continue;
                            const int r = role(j), ri = r == 1 ? 0 : r == 2 ? 1 : r == 4 ? 2 : -1;
                            if (ri < 0) continue;
                            const double py = W.player(j).pos.y.toDouble(), side = py >= 0 ? 1.0 : -1.0;
                            WpMan w{}; w.j = j; w.ri = ri; w.sd = (py >= 0) == (by >= 0) ? 0 : 1; w.side = side; w.d0 = hy - py * side;
                            w.far0 = w.d0 >= 10; w.nt = 0; wp_men.push_back(w);
                        }
                    } else if (now >= 0) {
                        const long dk = k - wp_k0;
                        for (auto& w : wp_men) {
                            const double py = W.player(static_cast<std::uint8_t>(w.j)).pos.y.toDouble(), d = hy - py * w.side;
                            const double p1 = ring5[w.j][((k / 6) + 23) % 24][1];   // 0.2 s back
                            if (!w.reached) w.peak = std::max(w.peak, (py - p1) * w.side / 0.2);
                            if (w.far0 && !w.reached && d < 5) { w.reached = true; w.tt = dk / 30.0; w.pace = (w.d0 - d) / w.tt; }
                            if (w.nt < 5 && dk == 30L * kTs[w.nt]) {
                                const double p5 = ring5[w.j][((k / 6) + 19) % 24][1];   // 1 s back
                                w.dt[w.nt] = d; w.vt[w.nt] = (py - p5) * w.side; ++w.nt;
                            }
                        }
                    }
                }
            }
            if (k % 6 == 0) {   // §8.285 G5.179 BALL STATE (benchmarks_tracking_ballstate.py): in play, 5 Hz
                static int bs_prev = -1, bs_run = 0;
                if (k == 0) { bs_prev = -1; bs_run = 0; }
                const bool live = W.outStage() == 0 && W.restartTeam() == 0xFF;
                int sx = -1;
                if (live) {
                    bool nr[2] = {false, false}; const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                    for (std::uint8_t j = 0; j < N; ++j) if (std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by) < 2) nr[W.player(j).team & 1] = true;
                    const double v = std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble());
                    sx = nr[0] && nr[1] ? 1 : nr[0] || nr[1] ? 0 : v >= 4 ? 2 : 3;
                    ++S.bs_st[sx];
                }
                if (sx == bs_prev && sx >= 0) ++bs_run;
                else { if (bs_prev >= 0) { ++S.bs_runs[bs_prev]; S.bs_len[bs_prev].push_back(bs_run); } bs_prev = sx; bs_run = 1; }
            }
            if (k % 6 == 0 && S.wps_tm >= 0) {   // §8.280 G5.174 FB DEPTH (benchmarks_tracking_fbdepth.py): every 0.2 s of a spell, each FB of the side on it
                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble(), gd = S.wps_tm == 0 ? 1.0 : -1.0;
                const double gl = hx - bx * gd; const int z = gl < 35 ? 0 : gl < 70 ? 1 : 2;
                const double ag = (static_cast<long>(k) - S.wps_k0) / 30.0; const int ab = ag < 3 ? 0 : ag < 8 ? 1 : 2;
                for (std::uint8_t j = 0; j < N; ++j) {
                    if ((W.player(j).team & 1) != S.wps_tm || W.isKeeper(j) || role(j) != 1) continue;
                    const double px = W.player(j).pos.x.toDouble(), py = W.player(j).pos.y.toDouble();
                    const int sd = (py >= 0) == (by >= 0) ? 0 : 1; const double a = (px - bx) * gd, o = hy - std::fabs(py);
                    S.fbd_a[sd][z][ab].push_back(a); S.fbd_o[sd][z][ab].push_back(o); if (o < 5) S.fbd_a5[sd][z][ab].push_back(a);
                }
            }
            if (k % 6 == 0) {   // §8.277 G5.171 TOUCH HOLD: each FB of the side on the ball whose spot is the touchline (branch 8, holding): how long he keeps it, why it ends, does he get there
                struct Th { bool on = false; long k0 = 0; int z = 0, sd = 0; bool got = false; double t5 = -1; };
                static Th th[32];
                if (k == 0) for (auto& t : th) t = Th{};
                const auto& ps = s.brain().possession();
                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    if (W.isKeeper(j) || role(j) != 1) continue;
                    const int tm = W.player(j).team & 1;
                    const bool spell = S.wps_tm == tm;
                    const auto& oj = s.lastOrders()[j];
                    const bool rolled = spell && oj.why == ai::Why::Hold && ps.spotBranch(j) == 8;
                    const double py = W.player(j).pos.y.toDouble(), d = hy - std::fabs(py);
                    const double gl = tm == 0 ? hx - bx : bx + hx; const int z = gl < 35 ? 0 : gl < 70 ? 1 : 2;
                    const int sd = (py >= 0) == (by >= 0) ? 0 : 1;
                    auto& t = th[j];
                    if (t.on && !rolled) {
                        const int why = !spell ? 0 : z != t.z ? 1 : sd != t.sd ? 2 : oj.why != ai::Why::Hold ? 3 : ps.spotBranch(j) != 8 ? 4 : 5;
                        const double dur = (static_cast<long>(k) - t.k0) / 30.0;
                        ++S.th_n; ++S.th_end[why]; S.th_dur.push_back(dur); S.th_d_end.push_back(d);
                        if (t.got) { ++S.th_got; S.th_dur_got.push_back(dur); S.th_t5.push_back(t.t5); }
                        t.on = false;
                    }
                    if (rolled && !t.on) { t.on = true; t.k0 = static_cast<long>(k); t.z = z; t.sd = sd; t.got = d < 5; t.t5 = t.got ? 0 : -1; }
                    if (rolled && t.on) {
                        if (!t.got && d < 5) { t.got = true; t.t5 = (static_cast<long>(k) - t.k0) / 30.0; }
                        S.th_gap.push_back(std::hypot(W.player(j).pos.x.toDouble() - oj.target.x.toDouble(), py - oj.target.y.toDouble()));
                        S.th_gx.push_back(std::fabs(W.player(j).pos.x.toDouble() - oj.target.x.toDouble())); S.th_gy.push_back(std::fabs(py - oj.target.y.toDouble()));
                        S.th_v.push_back(std::hypot(W.player(j).vel.x.toDouble(), W.player(j).vel.y.toDouble()));
                        {   // §8.281: 8 s+ — his target's and his own m ahead of the ball, and their offside line's m ahead of it, by ball band
                            const double ag = (static_cast<long>(k) - S.wps_k0) / 30.0, gd = tm == 0 ? 1.0 : -1.0;
                            if (ag >= 8) { S.th_ta[z].push_back((oj.target.x.toDouble() - bx) * gd); S.th_ma[z].push_back((W.player(j).pos.x.toDouble() - bx) * gd);
                                S.th_ln[z].push_back((ai::Possession::offsideLine(static_cast<std::uint8_t>(tm), W, rd_tos).toDouble() - bx * gd)); }
                        }
                        { const double ag = (static_cast<long>(k) - S.wps_k0) / 30.0; S.th_age[ag < 3 ? 0 : ag < 8 ? 1 : 2].push_back(d); }
                    }
                }
            }
            {   // §8.274 G5.168 WIDEST AT THE KICK: on each open-play pass kick, the kicker's side's widest outfielder each side, by the ball's band off the goal line attacked, and who he is
                static long wk_prev = 0;
                const long kn = W.chargeDiag().kicks;
                if (k == 0) wk_prev = kn;
                if (kn != wk_prev && b.last_kicker < N) {
                    const int kk = b.last_kicker, tm = W.player(kk).team;
                    const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                    const double gl = tm == 0 ? hx - bx : bx + hx;
                    const int z = gl < 35 ? 0 : gl < 70 ? 1 : 2;
                    ++S.wk_n[z];
                    for (std::uint8_t j = 0; j < N; ++j) {   // each FB / DM / WIDE of his side, not the kicker
                        if (W.player(j).team != tm || W.isKeeper(j) || j == kk) continue;
                        const int r = role(j), ri = r == 1 ? 0 : r == 2 ? 1 : r == 4 ? 2 : -1;
                        if (ri < 0) continue;
                        const double py = W.player(j).pos.y.toDouble();
                        S.wk_rw[ri][z][(py >= 0) == (by >= 0) ? 0 : 1].push_back(hy - std::fabs(py));
                        if (ri == 0) {   // the FB's order now, and (holding shape) his target's m off the touchline
                            const auto& oj = s.lastOrders()[j];
                            ++S.wk_fw[z][static_cast<int>(oj.why) & 31];
                            if (oj.why == ai::Why::Hold) S.wk_ft[z][(py >= 0) == (by >= 0) ? 0 : 1].push_back(hy - std::fabs(oj.target.y.toDouble()));
                        }
                    }
                    const bool ws_ok = S.wps_tm == (tm & 1);   // §8.276: the kick's spell age (0.2 s steps), when the spell is his side's
                    const double ws_a = (static_cast<long>(k) - S.wps_k0) / 30.0; const int ws_ab = ws_a < 3 ? 0 : ws_a < 8 ? 1 : 2;
                    if (ws_ok) { ++S.ws_zn[ws_ab][z]; ++S.ws_wn[ws_ab][S.wps_won ? 1 : 0]; S.ws_age.push_back(ws_a);
                        for (std::uint8_t j = 0; j < N; ++j) {   // each FB / DM / WIDE of his side, not the kicker
                            if (W.player(j).team != tm || W.isKeeper(j) || j == kk) continue;
                            const int r = role(j), ri = r == 1 ? 0 : r == 2 ? 1 : r == 4 ? 2 : -1;
                            if (ri < 0) continue;
                            const double py = W.player(j).pos.y.toDouble(); const int sd = (py >= 0) == (by >= 0) ? 0 : 1;
                            ++S.ws_rn[ri][z][sd][ws_ab]; if (hy - std::fabs(py) < 5) ++S.ws_r5[ri][z][sd][ws_ab]; } }
                    for (int sd = 0; sd < 2; ++sd) {
                        const double sg = ((by >= 0) == (sd == 0)) ? 1.0 : -1.0;
                        double wm = 1e9; int wp = -1;
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.player(j).team != tm || W.isKeeper(j)) continue;
                            const double t = hy - W.player(j).pos.y.toDouble() * sg;
                            if (t < wm) { wm = t; wp = j; }
                        }
                        const int bd = wm < 5 ? 0 : wm < 10 ? 1 : wm < 20 ? 2 : 3;
                        ++S.wk_b[sd][z][bd];
                        if (ws_ok && bd == 0) { ++S.ws_in[ws_ab][sd][z]; if (sd == 0) ++S.ws_win[ws_ab][S.wps_won ? 1 : 0]; }
                        if (bd == 0 && wp >= 0) ++S.wk_r[sd][z][wp == kk ? 7 : role(static_cast<std::uint8_t>(wp))];
                    }
                }
                wk_prev = kn;
            }
            {   // §8.269 GAME_BLOCK_TRACE: each body block inside 30 m of the goal it was struck at, then how it ended
                static int bb_prev = 0; static long bb_k = -1; static double bb_x = 0, bb_y = 0, bb_vx = 0, bb_vy = 0; static int bb_team = -1;
                static double pv_x = 0, pv_y = 0, bb_turn = 0, bb_in = 0;
                const int bbn = W.bodyBlocks(0) + W.bodyBlocks(1);
                if (k == 0) bb_prev = bbn;
                if (std::getenv("GAME_BLOCK_TRACE")) {
                    if (bbn != bb_prev && W.lastTouchTeam() <= 1) {
                        const int dt = W.lastTouchTeam(); const double gx = dt == 0 ? -hx : hx;
                        if (std::hypot(gx - b.pos.x.toDouble(), b.pos.y.toDouble()) < 30) {
                            bb_k = static_cast<long>(k); bb_x = b.pos.x.toDouble(); bb_y = b.pos.y.toDouble(); bb_vx = b.vel.x.toDouble(); bb_vy = b.vel.y.toDouble(); bb_team = dt;
                            bb_in = std::hypot(pv_x, pv_y); bb_turn = std::acos(std::max(-1.0, std::min(1.0, (pv_x * bb_vx + pv_y * bb_vy) / std::max(1e-6, bb_in * std::hypot(bb_vx, bb_vy))))) * 57.2958; }
                    }
                    if (bb_k >= 0 && static_cast<long>(k) > bb_k && (b.owner || W.outStage() != 0 || static_cast<long>(k) - bb_k > 150)) {
                        const double gx = bb_team == 0 ? -hx : hx;
                        std::fprintf(stderr, "BLOCK m%d in %.1f m/s turn %.0f° at %.1f m off goal (x%.1f y%.1f) out-vel %.1f m/s toward goal %.1f | after %.1fs: %s%s ball x%.1f y%.1f\n", m, bb_in, bb_turn,
                                     std::hypot(gx - bb_x, bb_y), bb_x, bb_y, std::hypot(bb_vx, bb_vy), (bb_team == 0 ? -bb_vx : bb_vx),
                                     (k - bb_k) / 30.0, b.owner ? (W.isKeeper(*b.owner) ? "keeper " : W.player(*b.owner).team == bb_team ? "defender " : "attacker ") : "",
                                     W.outStage() != 0 ? "OUT" : "", b.pos.x.toDouble(), b.pos.y.toDouble());
                        bb_k = -1;
                    }
                }
                {   // §8.270 BLOCKED SHOTS: how each blocked shot ended (every block of a shot, anywhere)
                    static long bs_k = -1; static double bs_x = 0, bs_y = 0; static int bs_team = -1, bs_kind = 0, bs_tb = 0, bs_gb = 0; static double bs_vx = 0, bs_vy = 0;
                    if (k == 0) bs_k = -1;
                    if (bs_k >= 0 && static_cast<long>(k) > bs_k && (b.owner || W.outStage() != 0 || static_cast<long>(k) - bs_k > 150 || bbn != bb_prev)) {
                        if (W.outStage() != 0) S.bs_end[bs_kind][std::fabs(b.pos.x.toDouble()) > hx && W.lastTouchTeam() == bs_team ? 0 : 1]++;
                        else if (b.owner) {
                            S.bs_end[bs_kind][W.isKeeper(*b.owner) ? 4 : W.player(*b.owner).team == bs_team ? 3 : 2]++;
                            S.bs_t[bs_kind].push_back((k - bs_k) / 30.0); S.bs_d[bs_kind].push_back(std::hypot(b.pos.x.toDouble() - bs_x, b.pos.y.toDouble() - bs_y));
                        }
                        if (bs_kind == 1 && bs_tb == 0 && std::getenv("GAME_WIDE_TRACE"))   // §8.272: a blocked pass within 5 m of the touchline
                            std::fprintf(stderr, "WIDE m%d at y%.1f out %.1f m/s, toward the line %.1f m/s | after %.2fs: %s ball y%.1f, %.1f m on\n", m, bs_y, std::hypot(bs_vx, bs_vy), bs_y > 0 ? bs_vy : -bs_vy,
                                         (k - bs_k) / 30.0, W.outStage() != 0 ? (std::fabs(b.pos.y.toDouble()) > hy ? "THROW-IN" : "out over goal line") : b.owner ? (W.player(*b.owner).team == bs_team ? "defender" : "attacker") : "loose",
                                         b.pos.y.toDouble(), std::hypot(b.pos.x.toDouble() - bs_x, b.pos.y.toDouble() - bs_y));
                        if (bs_kind == 1) {   // §8.272
                            const int tb = bs_tb, gb = bs_gb;
                            ++S.bp_where[0][tb]; ++S.bp_where[1][gb];
                            if (W.outStage() != 0) {
                                const int o = std::fabs(b.pos.y.toDouble()) > hy ? 1 : W.lastTouchTeam() == bs_team ? 0 : 2;
                                ++S.bp_out[0][tb][o]; ++S.bp_out[1][gb][o];
                            }
                        }
                        bs_k = -1;
                    }
                    if (bbn != bb_prev && W.lastTouchTeam() <= 1) {
                        bs_kind = W.lastBlockShot() ? 0 : 1; ++S.bs_n[bs_kind]; bs_vx = b.vel.x.toDouble(); bs_vy = b.vel.y.toDouble();
                        {   const double tl = hy - std::fabs(b.pos.y.toDouble());   // off the touchline; off the passer's attacking goal line (the blockers defend it)
                            const double gl = W.lastTouchTeam() == 0 ? b.pos.x.toDouble() + hx : hx - b.pos.x.toDouble();
                            bs_tb = tl < 5 ? 0 : tl < 10 ? 1 : tl < 20 ? 2 : 3; bs_gb = gl < 18 ? 0 : gl < 35 ? 1 : gl < 70 ? 2 : 3; }
                        bs_k = static_cast<long>(k); bs_x = b.pos.x.toDouble(); bs_y = b.pos.y.toDouble(); bs_team = W.lastTouchTeam(); }
                }
                bb_prev = bbn; pv_x = b.vel.x.toDouble(); pv_y = b.vel.y.toDouble();
            }
            if (before && !b.owner && b.last_kicker == *before && W.restartTeam() == 0xFF && W.outStage() == 0 && !W.isKeeper(*before) &&
                !(static_cast<int>(*before) == so_taker && !so_other && so_kind != 4)) {   // §8.292 SHOT CHOICE: an open-play release (not the set kick itself)
                const auto& p = W.player(*before);
                {   // §8.295 FOOT RELEASES — as benchmarks_statsbomb_360 (open-play foot releases, outfield)
                    const double own = hx + p.pos.x.toDouble() * (p.team == 0 ? 1.0 : -1.0), ay = std::fabs(p.pos.y.toDouble());
                    const int z = own < 16.5 && ay < 20.16 ? 0 : own < 35 ? 1 : own < 70 ? 2 : 3;
                    double dm = 99;
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (!W.isKeeper(j) && W.player(j).team != p.team)
                            dm = std::min(dm, std::hypot(W.player(j).pos.x.toDouble() - p.pos.x.toDouble(), W.player(j).pos.y.toDouble() - p.pos.y.toDouble()));
                    const int nb = dm < 1.2 ? 0 : dm < 3 ? 1 : dm < 6 ? 2 : 3;
                    ++S.fr_n[z][nb]; S.fr_c[z][nb] += s.lastOrders()[*before].why == ai::Why::Clear;
                }
                const double gx2 = p.team == 0 ? hx : -hx, ds = std::hypot(gx2 - p.pos.x.toDouble(), p.pos.y.toDouble());
                if (ds < 35) {
                    int g = 0;
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (!W.isKeeper(j) && W.player(j).team != p.team && std::hypot(gx2 - W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble()) < ds) ++g;
                    const int cb = ds < 12 ? 0 : ds < 18 ? 1 : ds < 25 ? 2 : 3, cg = g <= 1 ? 0 : g <= 3 ? 1 : g <= 5 ? 2 : 3;
                    ++S.sch_n[cb][cg]; S.sch_s[cb][cg] += s.lastOrders()[*before].why == ai::Why::Shoot;
                }
            }
            // ── a shot struck this tick, and how it ends ──────────────────
            if (before && !b.owner && b.last_kicker == *before && s.lastOrders()[*before].why == ai::Why::Shoot) {
                const auto& p = W.player(*before);
                const double gx = (p.team == 0 ? hx : -hx) - p.pos.x.toDouble(), gy = p.pos.y.toDouble();
                shot = Shot{true, p.team, distBand(std::hypot(gx, gy)), k};
                {   // §8.291 SHOT ORIGIN
                    const bool mine = so_team == static_cast<int>(p.team);
                    const bool taker = mine && !so_other && so_taker == static_cast<int>(*before);
                    shot.orig = !mine ? 4 : taker && so_kind == 5 ? 5 : taker && so_direct ? 0 : so_kind == 5 ? 4 : so_kind;
                    ++S.so_n[shot.orig][shot.band]; S.so_dt[shot.orig].push_back(mine ? (static_cast<long>(k) - so_k) / 30.0 : 0.0);
                    shot.pwq = (mine && so_kind == 4 && static_cast<long>(k) - so_k < 150) ? so_zone : -1;   // §8.307
                    if (shot.pwq >= 0) ++S.pwz_q[shot.pwq];
                }
                bt_shotk[p.team].push_back(static_cast<long>(k));
                {   // §8.186 SHOT CONTEXT: outfield opponents nearer their goal centre than him; s since his side's possession began
                    const double gx2 = p.team == 0 ? hx : -hx, ds = std::hypot(gx2 - p.pos.x.toDouble(), p.pos.y.toDouble());
                    int g = 0;
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (!W.isKeeper(j) && W.player(j).team != p.team &&
                            std::hypot(gx2 - W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble()) < ds) ++g;
                    const double t = rc_team == p.team ? (static_cast<long>(k) - rc_k) / 30.0 : 0.0;
                    shot.gsk = std::min(g, 4); shot.tb = t < 5 ? 0 : t < 10 ? 1 : t < 20 ? 2 : 3;
                    shot.gg = g <= 1 ? 0 : g <= 3 ? 1 : 2;
                    {   // §8.265 SHOTS PAST THE DEFENCE: what set it up (StatsBomb's key pass: the pass he shot from), and
                        // how many were goal-side of the ball 2 s and 4 s before (5 Hz frames; the ball where it was then)
                        shot.kp = (kp_to == static_cast<int>(*before) && static_cast<long>(k) - kp_k <= 300 && rc_team == p.team && kp_k >= rc_k) ? kp_kind : 4;
                        for (int back = 0; back < 2; ++back) {
                            const long want = static_cast<long>(k) - (back ? 120 : 60);
                            for (auto it = fl_f.rbegin(); it != fl_f.rend(); ++it) if (it->k <= want) {
                                if (it->k < want - 12) break;
                                const double db = std::hypot(gx2 - it->bx, it->by); int gb = 0;
                                for (std::uint8_t j = 0; j < N && j < 32; ++j)
                                    if (!W.isKeeper(j) && W.player(j).team != p.team && std::hypot(gx2 - it->x[j], it->y[j]) < db) ++gb;
                                (back ? S.spd_b4 : S.spd_b2)[shot.gg].push_back(gb);
                                break;
                            }
                        }
                    }
                    if (shot.kp == 4) {   // §8.312 NO-PASS: how he came to have it (benchmark: the same order on StatsBomb)
                        const int me3 = p.team & 1, th3 = me3 ^ 1; const long kk = static_cast<long>(k);
                        bool reb = false; for (long t : bt_shotk[p.team]) if (t < kk && kk - t <= 150) reb = true;
                        const int c5 = reb ? 0 : (kk - lr_k[th3] <= 90 && lr_why[th3] == static_cast<int>(ai::Why::Clear)) ? 1
                                     : (W.tickCount() - W.deflectedTick() <= 90) ? 2 : (so_kind == 4 && so_team == static_cast<int>(p.team) && kk - so_k < 150) ? 3 : 4;
                        ++S.np_k[shot.gg == 0 ? 0 : 1][c5];
                        if (c5 == 2) { const int dk = std::min<int>(W.deflectedKind(), 6), us = W.deflectedTeam() == p.team ? 1 : 0; ++S.np_dk[shot.gg == 0 ? 0 : 1][dk][us]; shot.dk = dk; shot.dus = us; }   // G5.264 OFF WHAT
                        if (c5 == 3 && shot.gg == 0) ++S.np_rz[so_zone][so_c6];   // §8.312 where won, off what
                    }
                    for (std::uint8_t j = 0; j < N; ++j)   // §8.223: his keeper's metres off his line at the strike
                        if (W.isKeeper(j) && W.player(j).team != p.team) S.fn_gk[shot.band][shot.gg].push_back(hx - std::fabs(W.player(j).pos.x.toDouble()));
                    if (std::getenv("GAME_SHOT_TRACE")) {   // §8.186: every opponent at the strike (x = metres off their goal line)
                        const double sg3 = p.team == 0 ? 1.0 : -1.0;
                        std::fprintf(stderr, "shot m%d k%ld t%.1fs tp %.1f won %.1f,%.1f rs %d prev %d from %.1f,%.1f d %.1f gs %d |", m, static_cast<long>(k), t, so_team == static_cast<int>(p.team) ? (static_cast<long>(k) - so_k) / 30.0 : -1.0, hx - rc_bx * sg3, rc_by, so_kind, rc_prev, hx - p.pos.x.toDouble() * sg3, p.pos.y.toDouble(), ds, g);
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.player(j).team == p.team) continue;
                            std::fprintf(stderr, " %s%d:%.1f,%.1f %s", W.isKeeper(j) ? "GK" : "", role(j), hx - W.player(j).pos.x.toDouble() * sg3, W.player(j).pos.y.toDouble(),
                                         ai::kWhyNames[static_cast<int>(s.lastOrders()[j].why)]);
                        }
                        std::fprintf(stderr, "\n");
                    }
                    ++S.sx_gs[shot.gsk]; ++S.sx_tb[shot.tb]; S.sx_tb_gs[shot.tb].push_back(g); S.sx_bd_gs[shot.band].push_back(g);
                }
                {   // §8.135: the cell it was aimed at — on target 4 across x 3 up, else -1
                    const auto& lo = s.lastOrders()[*before];
                    const double lat = std::fabs(lo.target.y.toDouble()), z = lo.aim_z.toDouble();
                    if (lat < 3.66 && z < 2.44) shot.cell = (lat < 1 ? 0 : lat < 2 ? 1 : lat < 3 ? 2 : 3) + 4 * (z < 0.5 ? 0 : z < 1.5 ? 1 : 2);
                    ++S.pc_n[shot.cell + 1];
                    // §8.138: outfield opponents in the lane (±1 m of the ball → goal-centre line, between)
                    {
                        const double gx2 = p.team == 0 ? hx : -hx, bx0 = b.pos.x.toDouble(), by0 = b.pos.y.toDouble();
                        const double L = std::hypot(gx2 - bx0, -by0), ux = (gx2 - bx0) / L, uy = -by0 / L;
                        int n1 = 0; double dmin = 99;
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.isKeeper(j) || W.player(j).team == p.team) continue;
                            const double px = W.player(j).pos.x.toDouble() - bx0, py = W.player(j).pos.y.toDouble() - by0;
                            const double along = px * ux + py * uy, perp = std::fabs(-px * uy + py * ux);
                            if (along > 0 && along < L) { if (perp < 1) ++n1; dmin = std::min(dmin, perp); }
                        }
                        shot.lane = std::min(n1, 3);
                        ++S.ln_n[shot.lane]; S.ln_near.push_back(dmin);
                        double bd = 99; bool gs = false;   // the nearest outfield opponent to the shooter
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.isKeeper(j) || W.player(j).team == p.team) continue;
                            const double dd = std::hypot(W.player(j).pos.x.toDouble() - p.pos.x.toDouble(), W.player(j).pos.y.toDouble() - p.pos.y.toDouble());
                            if (dd < bd) { bd = dd; gs = (W.player(j).pos.x.toDouble() - p.pos.x.toDouble()) * (p.team == 0 ? 1 : -1) > 0; }
                        }
                        S.sh_near.push_back(bd); S.sh_gs += gs;
                        const long since = static_cast<long>(W.tickCount() - W.ownedAtTick());
                        S.sh_held.push_back(since / 30.0);
                    }
                    // the save curve: his keeper's gap along the line to the aim
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (W.isKeeper(j) && W.player(j).team != p.team && shot.cell >= 0) {
                            const double g = std::fabs(lo.target.y.toDouble() - W.player(j).pos.y.toDouble());
                            shot.gap = g < 0.5 ? 0 : g < 1 ? 1 : g < 1.5 ? 2 : g < 2 ? 3 : g < 2.5 ? 4 : g < 3 ? 5 : 6;
                        }
                }
                ++S.shots[p.team]; ++S.shot_band[shot.band];
            } else if (shot.on && k > shot.tick) {
                const int def = shot.team ^ 1;
                if (b.owner) {
                    const auto o = *b.owner;
                    ++S.shot_out[W.isKeeper(o) && W.player(o).team == def ? 1 : W.player(o).team == def ? 2 : 4];
                    fin(W.isKeeper(o) && W.player(o).team == def ? 1 : W.player(o).team == def ? 2 : 3);
                    if (W.isKeeper(o) && W.player(o).team == def) {
                        ++S.pc_k[shot.cell + 1];
                        if (shot.gap >= 0) { ++S.sc_n[shot.band][shot.gap]; ++S.sc_s[shot.band][shot.gap]; }
                    }
                    shot.on = false;
                } else if (W.lastTouchTeam() == def) {
                    ++S.shot_out[2]; shot.on = false;   // a defender's touch (a keeper's parry counts here too)
                    fin(b.last_kicker < N && W.isKeeper(b.last_kicker) ? 1 : 2);
                    if (!(b.last_kicker < N && W.isKeeper(b.last_kicker))) ++S.ln_b[shot.lane];
                    if (b.last_kicker < N && W.isKeeper(b.last_kicker)) {
                        ++S.pc_p[shot.cell + 1];
                        if (shot.gap >= 0) { ++S.sc_n[shot.band][shot.gap]; ++S.sc_s[shot.band][shot.gap]; }
                    }
                } else if (W.outStage() != 0 || W.restartTeam() != 0xFF) {
                    ++S.shot_out[3]; shot.on = false; fin(3);
                } else if (k - shot.tick > 150) {
                    ++S.shot_out[4]; shot.on = false; fin(3);
                }
            }

            // ── concept acts by ownership (StatsBomb's cuts) ──────────────
            const int own = b.owner ? static_cast<int>(*b.owner) : -1;
            for (std::uint8_t j = 0; j < N && j < 32; ++j) { pos_ring[j][k % 31][0] = W.player(j).pos.x.toDouble(); pos_ring[j][k % 31][1] = W.player(j).pos.y.toDouble(); }
            if (k % 6 == 0) for (std::uint8_t j = 0; j < N && j < 32; ++j) { ring5[j][(k / 6) % 24][0] = W.player(j).pos.x.toDouble(); ring5[j][(k / 6) % 24][1] = W.player(j).pos.y.toDouble(); }   // §8.237: 5 Hz, 4.8 s
            if (k % 6 == 0 && k >= 6 && own >= 0 && W.restartTeam() == 0xFF && W.outStage() == 0)   // §8.237 OFF THE BALL (benchmarks_tracking_spellpace.py)
                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    if (j == own || W.player(j).team != W.player(static_cast<std::uint8_t>(own)).team || W.isKeeper(j)) continue;
                    const auto& a1 = pos_ring[j][k % 31]; const auto& a0 = pos_ring[j][(k - 6) % 31]; const double v = std::hypot(a1[0] - a0[0], a1[1] - a0[1]) / 0.2;
                    ++S.ob_h[v < 1 ? 0 : v < 2 ? 1 : v < 4 ? 2 : 3];
                    {   const auto& c1 = pos_ring[own][k % 31]; const auto& c0 = pos_ring[own][(k - 6) % 31]; const double cv = std::hypot(c1[0] - c0[0], c1[1] - c0[1]) / 0.2;   // §8.238 by the carrier's pace
                        ++S.obc[cv < 1 ? 0 : cv < 3 ? 1 : 2][v < 1 ? 0 : v < 2 ? 1 : v < 4 ? 2 : 3];
                        const double dc = std::hypot(a1[0] - c1[0], a1[1] - c1[1]);   // §8.242 by his distance to the man on the ball
                        ++S.obd[dc < 10 ? 0 : dc < 20 ? 1 : dc < 30 ? 2 : 3][v < 1 ? 0 : v < 2 ? 1 : v < 4 ? 2 : 3]; }
                    ++S.ob_w[static_cast<int>(s.lastOrders()[j].why) & 31][v < 1 ? 0 : v < 2 ? 1 : v < 4 ? 2 : 3];   // §8.238 by his order
                    {   const auto& oj = s.lastOrders()[j];   // §8.238 HOLD SHAPE: his spot's speed over 0.2 s and his gap to it
                        const double tx = oj.target.x.toDouble(), ty = oj.target.y.toDouble();
                        if (oj.why == ai::Why::Hold && hq_ok[j] && static_cast<long>(k) - hq_k[j] == 6) {
                            const double sv = std::hypot(tx - hq_tx[j], ty - hq_ty[j]) / 0.2, gp = std::hypot(tx - a1[0], ty - a1[1]);
                            const int sb = sv < 1 ? 0 : sv < 2 ? 1 : sv < 4 ? 2 : sv < 8 ? 3 : 4, gb = gp < 1 ? 0 : gp < 2 ? 1 : gp < 4 ? 2 : gp < 8 ? 3 : 4;
                            const int brn = s.brain().possession().onLine(W.player(j).team, j) ? 4 : (s.brain().possession().spotBranch(j) & 3); ++S.hq_br[brn];
                            if (sb == 4) ++S.hq_brj[brn != hq_b[j] ? 1 : 0][brn];
                            if (sb == 4) {   // a jump: what the ball did over the 0.2 s — 0 owner changed, 1 ball moved 1.6 m+, 2 crossed |y| 20.16 or a 18/35/52/70 band, 3 none of those
                                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble(), sgq = W.player(j).team == 0 ? 1.0 : -1.0;
                                auto band = [&](double x) { const double t = hx - x * sgq; return t < 18 ? 0 : t < 35 ? 1 : t < 52 ? 2 : t < 70 ? 3 : 4; };
                                const int why = hq_own != own ? 0 : std::hypot(bx - hq_bx, by - hq_by) >= 1.6 ? 1 : ((std::fabs(by) >= 20.16) != (std::fabs(hq_by) >= 20.16) || band(bx) != band(hq_bx)) ? 2 : 3;
                                ++S.hq_j[why]; ++S.hq_j[4];
                            }
                            if (gp >= 4) { const double sgd = W.player(j).team == 0 ? 1.0 : -1.0, fx = (tx - a1[0]) * sgd, fy = std::fabs(ty - a1[1]);   // gap 4 m+: spot ahead / behind / across, and was the man on it carried forward
                                ++S.hq_dir[fy > std::fabs(fx) ? 2 : fx > 0 ? 0 : 1]; ++S.hq_dir[3]; }
                            ++S.hq_sv[sb]; ++S.hq_gap[gb]; ++S.hq_n; S.hq_sv_m += sv; S.hq_gap_m += gp; S.hq_v_by_sv[sb] += v; ++S.hq_v_by_sv_n[sb];
                        }
                        hq_tx[j] = tx; hq_ty[j] = ty; hq_ok[j] = oj.why == ai::Why::Hold; hq_k[j] = static_cast<long>(k); hq_b[j] = s.brain().possession().onLine(W.player(j).team, j) ? 4 : (s.brain().possession().spotBranch(j) & 3);
                    }
                }
            if (k % 6 == 0) { hq_bx = b.pos.x.toDouble(); hq_by = b.pos.y.toDouble(); hq_own = own; }   // §8.238
            auto wsz = [](double tl, double y) { const bool w = std::fabs(y) >= 14; return tl < 18 ? (w ? 1 : 4) : tl < 35 ? (w ? 0 : 2) : (w ? 3 : 5); };
            int ep_defl = 0;   // §8.340: this pass was deflected by them — 1 within 8 m of the kick, 2 beyond
            int ep_who = 3;   // §8.335: who has the pass next — 0 the kicker himself, 1 their outfielder, 2 their keeper, 3 out of play, 4 a mate
            auto endPass = [&](double ex, double ey, bool ok = false) {
                if (rel.ws && !rel.set && !rel.shot && !rel.cross) {   // §8.155: pass to 18-35w / 35+ / 0-18w / 18-35c / 0-18c
                    const double sgw = rel.team == 0 ? 1.0 : -1.0; const int ez = wsz(hx - ex * sgw, ey);
                    const int cat = ez == 0 ? 0 : (ez == 3 || ez == 5) ? 1 : ez == 1 ? 2 : ez == 2 ? 4 : 6;
                    ++S.ws_as[cat]; if (ok) ++S.ws_ok[cat];
                    if (cat == 2 && rel.why == static_cast<int>(ai::Why::InBehind) && rel.rc_me >= 0) {   // §8.192 RACE
                        const int adv = rel.rc_me - rel.rc_def < -3 ? 0 : rel.rc_me - rel.rc_def < 0 ? 1 : rel.rc_me - rel.rc_def < 3 ? 2 : 3;
                        ++S.rce_n[adv]; if (ok) ++S.rce_ok[adv];
                        S.rce_me.push_back(rel.rc_me); S.rce_def.push_back(rel.rc_def); S.rce_gk.push_back(rel.rc_gk); S.rce_vt.push_back(rel.rc_vt);
                        if (rel.rc_role >= 0) ++S.rce_role[rel.rc_role];
                        if (!ok && b.owner && W.player(*b.owner).team != rel.team) ++S.rce_won_by[W.isKeeper(*b.owner) ? ai::kRoleCount : role(*b.owner)];
                    }
                    if (cat == 2 && rel.why >= 0 && rel.why < ai::kWhyCount) { ++S.dwl_n[rel.why]; if (ok) ++S.dwl_ok[rel.why]; else if (W.outStage() != 0 || W.restartTeam() != 0xFF) ++S.dwl_out[rel.why]; else if (b.owner && W.isKeeper(*b.owner)) ++S.dwl_gk[rel.why]; S.dwl_len[rel.why].push_back(std::hypot(ex - rel.x, ey - rel.y)); }
                }
                if (rel.p >= 0 && !rel.shot && rel.why != static_cast<int>(ai::Why::Clear)) {   // §8.248 PASS LENGTH by who: outfield open / keeper open / goal kick
                    const int kq = rel.set ? (rel.rk == 3 ? 2 : -1) : rel.gk ? 1 : 0;
                    if (kq >= 0) { const double L = std::hypot(ex - rel.x, ey - rel.y); ++S.plk_n[kq][L < 20 ? 0 : L < 40 ? 1 : L < 50 ? 2 : L < 70 ? 3 : 4]; if (kq == 0) ++S.pl10[std::min(5, static_cast<int>(L / 10))];
                        if (kq == 0 && L < 20) {   // §8.249
                            const double sg5 = rel.team == 0 ? 1.0 : -1.0, tl5 = hx - rel.x * sg5;
                            const int b5 = tl5 < 18 ? 0 : tl5 < 35 ? 1 : tl5 < 52 ? 2 : tl5 < 70 ? 3 : 4;
                            const double a5 = std::atan2(std::fabs(ey - rel.y), (ex - rel.x) * sg5) * 57.29578;
                            const int d5 = a5 <= 45 ? 0 : a5 >= 135 ? 2 : 1;
                            ++S.shp_n[b5][d5]; if (ok) ++S.shp_ok[b5][d5];
                        } }
                }
                if (rel.p >= 0 && W.outStage() != 0 && std::getenv("GAME_OUT_TRACE"))   // §8.246
                    std::fprintf(stderr, "FLIGHT why %s act %d to %d: closest %.1f m, ball %.1f m/s z %.1f, he %.1f m/s %s | from %.1f,%.1f out at %.1f,%.1f\n",
                                 rel.why >= 0 ? ai::kWhyNames[rel.why] : "?", rel.act, rel.to, rel.fl_min, rel.fl_v, rel.fl_z, rel.fl_rv,
                                 rel.fl_why >= 0 ? ai::kWhyNames[rel.fl_why] : "-", rel.x * (rel.team == 0 ? 1.0 : -1.0), rel.y, ex * (rel.team == 0 ? 1.0 : -1.0), ey);
                if (rel.p >= 0 && rel.why == static_cast<int>(ai::Why::Clear)) {   // §8.243 CLEARANCES: end, and the next touch in play by where struck
                    const bool out = W.outStage() != 0;
                    ++S.clr_out[ok ? 0 : out ? 2 : 1];
                    if (!out) { const double ay0 = std::fabs(rel.y); const int zy = ay0 < 12 ? 0 : ay0 < 24 ? 1 : 2;
                                S.clr_dx[zy].push_back((ex - rel.x) * (rel.team == 0 ? 1.0 : -1.0)); S.clr_ay[zy].push_back(std::fabs(ey)); }
                }
                if (rel.p >= 0 && !rel.kick && !rel.set && !rel.shot) { ++S.nk_n[ep_who]; rel = Rel{}; return; }   // §8.335: a touch that got away is not a pass (StatsBomb: a miscontrol / dispossession / carry)
                if (rel.p < 0 || rel.set || rel.shot || rel.why == static_cast<int>(ai::Why::Clear)) { rel = Rel{}; return; }   // §8.243: a clearance is not a pass (StatsBomb)
                const double sg = rel.team == 0 ? 1.0 : -1.0;
                {   // §8.351: passes by where struck (BLOCKED BY WHERE's denominators), and the crosses among them
                    const double tl6 = hx - rel.x * sg; const int z6 = tl6 < 18 ? 0 : tl6 < 35 ? 1 : tl6 < 52 ? 2 : tl6 < 70 ? 3 : 4, w6 = std::fabs(rel.y) >= 20 ? 1 : 0;
                    const bool blk6 = W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k)) && std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y) < 8;
                    ++S.bz_n[w6][z6]; if (rel.cross) { ++S.bz_nx[w6][z6]; S.bz_bx[w6][z6] += blk6; }
                }
                {   // §8.350 BLOCKED BY THE TOUCHLINE (benchmarks_statsbomb_blockzone.py)
                    const double tch = 34 - std::fabs(rel.y);
                    if (tch < 14) {
                        const int tb = tch < 5 ? 0 : 1; const double a = std::atan2((ey - rel.y) * (rel.y > 0 ? 1.0 : -1.0), (ex - rel.x) * sg) * 57.29578;
                        const int d = (a > 30 && a < 150) ? 4 : std::fabs(a) <= 30 ? 0 : (a >= -60 && a < -30) ? 1 : (a >= -120 && a < -60) ? 2 : 3;
                        const bool blk2 = W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k)) && std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y) < 8;
                        ++S.tl_n[tb][d]; S.tl_h[tb][d] += rel.act == static_cast<int>(core::Action::LoftedKick);
                        if (blk2) { ++S.tl_b[tb][d]; S.tl_o[tb][d] += W.outStage() != 0 || W.restartTeam() != 0xFF; const double dd = std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y); ++S.tl_d[tb][dd < 2 ? 0 : dd < 4 ? 1 : 2]; }
                    }
                }
                if (rel.to >= 0) { ++S.tq_n["receiving"]; if (ok) ++S.tq_ok["receiving"]; }
                if (rel.to >= 0 && rel.p >= 0 && rel.p < 32 && last_tq[rel.p]) {   // R3 check: per player, per pass technique, kept
                    const int per = static_cast<int>(N) / 2;
                    const auto& team = rel.p < per ? cfg.roster_home : cfg.roster_away;
                    const int k = rel.p < per ? rel.p : rel.p - per;
                    if (k < static_cast<int>(team.players.size())) {
                        const std::string key = team.name + "|" + team.players[static_cast<std::size_t>(k)].name + "|" + last_tq[rel.p];
                        ++S.pq_n[key]; if (ok) ++S.pq_ok[key];
                    }
                }   // R2: StatsBomb's ball receipt — every pass aimed at a mate, kept or not
                if (rel.to >= 0 && rel.to < 32) {   // R3 check: per RECEIVER — his receipts, kept
                    const int per = static_cast<int>(N) / 2;
                    const auto& team = rel.to < per ? cfg.roster_home : cfg.roster_away;
                    const int k = rel.to < per ? rel.to : rel.to - per;
                    if (k < static_cast<int>(team.players.size())) {
                        const std::string key = team.name + "|" + team.players[static_cast<std::size_t>(k)].name + "|receiving";
                        ++S.pq_n[key]; if (ok) ++S.pq_ok[key];
                    }
                }
                ++S.passes; ++S.side_pass[rel.team & 1]; if (rel.x * (rel.team == 0 ? 1.0 : -1.0) + hx < 63) ++S.ppda_pass[rel.team & 1]; if (ok) ++S.pass_ok;   // §8.339: completed counted on the same cut as tried (it took in clearances and no-kick releases that reached a mate), and not when their man got a body to it
                {   // §8.333 MIDFIELD LOSSES (benchmarks_statsbomb_midloss.py): open-play passes by the kick's m off the line attacked
                    const double tl = hx - rel.x * sg;
                    if (tl >= 18) {
                        const int b = tl < 35 ? 0 : tl < 52 ? 1 : tl < 70 ? 2 : 3;
                        const double dx = (ex - rel.x) * sg, dy = ey - rel.y, d = std::hypot(dx, dy);
                        const bool hi = mk.p == rel.p && mk.peak >= 1.5;
                        for (const int k : {0, hi ? 2 : 1, d < 10 ? 3 : d < 20 ? 4 : d < 30 ? 5 : 6, dx >= std::fabs(dy) ? 7 : -dx >= std::fabs(dy) ? 9 : 8}) { ++S.ml_n[b][k]; S.ml_bad[b][k] += !ok; }
                        if (!ok) ++S.ml_who[b][d < 10 ? 0 : 1][ep_who];
                        if (b == 3 && rel.p >= 0 && rel.p < 32) {   // §8.343 OWN-THIRD PASSES BY ROLE (benchmarks_statsbomb_fwdloss.py part 5)
                            const int r0 = role(static_cast<std::uint8_t>(rel.p));
                            const int r5 = W.isKeeper(static_cast<std::uint8_t>(rel.p)) ? 0 : r0 == 0 ? 1 : r0 == 1 ? 2 : r0 == 2 ? 3 : 4;
                            const int k4 = dx >= std::fabs(dy) ? (hi ? 1 : 0) : -dx >= std::fabs(dy) ? 3 : 2;
                            ++S.orl_n[r5][k4]; S.orl_bad[r5][k4] += !ok;
                            if (r5 == 2) { const int wd = std::fabs(rel.y) >= 20 ? 0 : 1; ++S.orl_fn[wd][k4]; S.orl_fbad[wd][k4] += !ok; }
                        }
                        if ((b == 1 || b == 2) && d >= 5) {   // §8.342 MIDFIELD PASSES BY ANGLE x LENGTH (benchmarks_statsbomb_fwdloss.py part 4)
                            const double a = std::atan2(std::fabs(dy), dx) * 57.29578;
                            const int ab = a < 30 ? 0 : a < 45 ? 1 : a < 60 ? 2 : a < 90 ? 3 : a < 120 ? 4 : 5, lb = d < 10 ? 0 : d < 20 ? 1 : d < 30 ? 2 : d < 40 ? 3 : 4;
                            ++S.ma_n[ab][lb]; S.ma_h[ab][lb] += hi; S.ma_bad[ab][lb] += !ok;
                        }
                        if (b == 1 || b == 2) ++S.mq_t[dx >= std::fabs(dy) ? 0 : -dx >= std::fabs(dy) ? 2 : 1][hi ? 1 : 0];
                        if ((b == 1 || b == 2) && !(dx >= std::fabs(dy)) && !(-dx >= std::fabs(dy))) {   // §8.340: the square ones — by his order, by length, by their nearest at the kick
                            const int wy = rel.why >= 0 && rel.why < 32 ? rel.why : 31;
                            if (hi) { ++S.mqh_w[wy][0]; S.mqh_w[wy][1] += !ok; const int l = d < 10 ? 0 : d < 20 ? 1 : d < 30 ? 2 : 3; ++S.mqh_l[l][0]; S.mqh_l[l][1] += !ok; }
                            else { const int u = rel.upd < 1 ? 0 : rel.upd < 2 ? 1 : rel.upd < 3 ? 2 : rel.upd < 5 ? 3 : 4; ++S.mqg_u[u][0]; S.mqg_u[u][1] += ep_defl == 1; ++S.mqg_w[wy][0]; S.mqg_w[wy][1] += ep_defl == 1; }
                        }
                        if (!ok && (b == 1 || b == 2)) ++S.mq_n[dx >= std::fabs(dy) ? 0 : -dx >= std::fabs(dy) ? 2 : 1][hi ? 5 : ep_defl == 1 ? 0 : ep_defl == 2 ? 1 : ep_who == 1 || ep_who == 2 ? 2 : ep_who == 3 ? 3 : 4];   // §8.340
                        if (dx >= std::fabs(dy)) { const int l4 = d < 10 ? 0 : d < 20 ? 1 : d < 30 ? 2 : 3; ++S.fw_n[b][hi ? 1 : 0][l4]; S.fw_bad[b][hi ? 1 : 0][l4] += !ok; }   // §8.336
                    }
                }
                if (hx + rel.x * sg < 35) {   // §8.316 OWN-THIRD PASS DIRECTION (benchmarks_statsbomb_ownthird_dir.py)
                    const double d = std::hypot(ex - rel.x, ey - rel.y), o0 = hx + rel.x * sg, tl = hx - ex * sg;
                    if (d >= 5) {
                        const int o = W.isKeeper(static_cast<std::uint8_t>(rel.p)) ? 4 : (o0 < 18 ? 0 : 2) + (std::fabs(rel.y) < 20.16 ? 0 : 1);
                        const int z = (tl >= 87 ? 0 : tl >= 70 ? 1 : tl >= 52 ? 2 : tl >= 35 ? 3 : 4) * 2 + (std::fabs(ey) < 20.16 ? 0 : 1);
                        const int lb = d < 10 ? 0 : std::min(5, static_cast<int>(d / 10));
                        const bool hi = mk.p == rel.p && mk.peak >= 1.5;
                        ++S.od_n[o]; ++S.od_z[o][z][0]; S.od_z[o][z][1] += hi; S.od_z[o][z][2] += !ok; ++S.od_l[o][lb][0]; S.od_l[o][lb][1] += hi; S.od_l[o][lb][2] += !ok;
                        if (o != 4 && hi && d >= 30) {   // §8.319 LONG PASS ACROSS (benchmarks_statsbomb_longball_across.py): the end's lane, signed to the kicker's side
                            const double ye = ey * (rel.y >= 0 ? 1.0 : -1.0), ay0 = std::fabs(rel.y);
                            const int lane = ye >= 20.16 ? 0 : ye >= 7 ? 1 : ye > -7 ? 2 : ye > -20.16 ? 3 : 4;
                            for (const int q : {ay0 < 10 ? 0 : ay0 < 20.16 ? 1 : 2, d < 40 ? 3 : d < 50 ? 4 : 5}) {
                                ++S.la_n[q]; ++S.la_c[q][lane][0]; S.la_c[q][lane][1] += !ok; S.la_ay[q].push_back(std::fabs(ey)); S.la_dx[q].push_back((ex - rel.x) * sg); }
                        }
                    }
                }
                {   // §8.264 PASSES UNDER PRESSURE: StatsBomb's flag by the passer's nearest opponent, from the 360 frames
                    // (benchmarks_statsbomb_360_pressure.py, 261k passes, 8 men's competitions), permille by bin
                    static const double kEdge[13] = {0.5, 1, 1.5, 2, 2.5, 3, 3.5, 4, 5, 6, 7, 8, 1e9};
                    static const int kP[13] = {620, 556, 471, 326, 196, 112, 67, 41, 24, 15, 11, 10, 3};
                    int b = 0; while (b < 12 && rel.upd >= kEdge[b]) ++b;
                    S.up_sum += kP[b] / 1000.0;
                }
                if (rel.mp_rb >= 0 && rel.mp_pb >= 0)   // §8.184 MARKED PICK
                    for (int g = 0; g <= (ok ? 1 : 0); ++g) { ++S.mp_n[g][rel.mp_rb]; ++S.mp_pk[g][rel.mp_rb][rel.mp_pb]; for (int q = 0; q < 5; ++q) S.mp_av[g][rel.mp_rb][q] += rel.mp_av[q]; }
                {   // §8.180 KICK FOOT: strong v weak by length
                    const double L = std::hypot(ex - rel.x, ey - rel.y);
                    const int lb = L < 15 ? 0 : L < 30 ? 1 : 2, wk = rel.weak ? 1 : 0;
                    ++S.kf_n[wk][lb]; if (ok) ++S.kf_ok[wk][lb];
                    if (lb == 0) { const int wb = rel.wait == 0 ? 0 : rel.wait <= 3 ? 1 : rel.wait <= 8 ? 2 : 3; ++S.kw_n[wb]; if (ok) ++S.kw_ok[wb]; }
                }
                if (std::fabs(ey - rel.y) >= 34) ++S.switches;
                if (ok && std::fabs(ey) >= 20.16 && rel.y != 0) {   // §8.278 WING (DFL benchmarks_tracking_switchwide.py): into a wide zone, far wing, its far wing held a mate
                    const int oc = std::fabs(rel.y) >= 20.16 ? 1 : 0, eb = [&] { const double dd = hx - ex * sg; return dd < 18 ? 0 : dd < 35 ? 1 : dd < 52 ? 2 : dd < 70 ? 3 : 4; }();
                    const bool far = (ey >= 0) != (rel.y >= 0), occ = (rel.sw_occ >> eb) & 1;
                    ++S.wng[oc][0]; S.wng[oc][1] += far; S.wng[oc][2] += occ; S.wng[oc][3] += far && occ;
                }
                if (ok && rel.sw_fb >= 0) {   // §8.278: completed, by the far widest band at the release; switched; met by that man
                    const double gl = hx - rel.x * sg; const int z = gl < 35 ? 0 : gl < 70 ? 1 : 2;
                    ++S.swf_n[rel.sw_fb]; ++S.swf_nz[z][rel.sw_fb];
                    if (std::fabs(ey - rel.y) >= 34) { ++S.swf_k[rel.sw_fb]; ++S.swf_kz[z][rel.sw_fb]; if (rel.to == rel.sw_wp) ++S.swf_w[rel.sw_fb]; }
                }
                const double stl = hx - rel.x * sg, etl = hx - ex * sg;
                // G5.175 (§8.281): a cross on the geometric cut both sides now use (StatsBomb's flag counts ground and low crosses
                // too; ours counted only the lofted Why::Cross): from within 30 m of their line, outside the box's width, into the box
                if (stl < 30 && std::fabs(rel.y) >= 20.16 && etl < 16.5 && std::fabs(ey) < 20.16) { ++S.crosses; if (ok) ++S.crosses_ok; }
                if (rel.cross) ++S.crosses_why;
                if (stl < 30 && std::fabs(rel.y) >= 14) {   // §8.281 INTO THE BOX FROM WIDE: releases by m off their line x |y|, the share ending in the box
                    const int a = stl < 6 ? 0 : stl < 18 ? 1 : 2, w = std::fabs(rel.y) >= 24 ? 0 : std::fabs(rel.y) >= 20.16 ? 1 : 2;
                    ++S.ib_n[a][w]; if (etl < 16.5 && std::fabs(ey) < 20.16) ++S.ib_k[a][w];
                }
                if (ok) {   // §8.191 ARRIVE (benchmarks_statsbomb_cross.py arrive: completed passes ending there)
                    const bool e_in = etl < 18 && std::fabs(ey) >= 14, s_in = stl < 18 && std::fabs(rel.y) >= 14;
                    if (e_in && !s_in) { ++S.ar_pass; if (std::fabs(rel.y) >= 14) ++S.ar_pass_wide; }
                    if (e_in && s_in) ++S.ar_within;
                }
                {   // §8.188 RELEASES BY ZONE (benchmarks_statsbomb_cross.py crosses)
                    const int zx = stl < 6 ? 0 : stl < 18 ? 1 : stl < 30 ? 2 : 3, ay = std::fabs(rel.y) >= 24 ? 0 : std::fabs(rel.y) >= 14 ? 1 : 2;
                    ++S.xz_n[zx][ay]; S.xz_c[zx][ay] += rel.cross;
                }
                auto zn = [](double d, double y) { int b = d < 18 ? 0 : d < 35 ? 1 : d < 52 ? 2 : d < 70 ? 3 : 4; return b * 2 + (std::fabs(y) < 20.16 ? 0 : 1); };
                { const int oz = zn(stl, rel.y), ez = zn(etl, ey); ++S.pz_n[oz]; ++S.pz_to[oz][ez]; }
                if (rel.pr >= 0) ++S.pro_n[stl >= 52.5 ? 1 : 0][rel.pr][rel.rr + 1];   // §8.243
                ++S.pwhy_n[rel.why >= 0 && rel.why < ai::kWhyCount ? rel.why : ai::kWhyCount];
                if (stl < 9 && etl > stl + 1 && etl < 16.5 && std::fabs(ey) < 20.16) ++S.cutbacks;
                if (ok && own >= 0 && !rel.set) {   // §8.265: the pass a shot may come from
                    kp_to = own; kp_k = static_cast<long>(k);
                    kp_kind = rel.why == static_cast<int>(ai::Why::InBehind) ? 0 : (stl < 9 && etl > stl + 1 && etl < 16.5 && std::fabs(ey) < 20.16) ? 2 : rel.cross ? 1 : 3;
                }
                rel = Rel{};
            };
            if (own != owner) {
                if (owner >= 0) {
                    if (hz_on && !own_set) {   // §8.227 HOLD BY ZONE: his spell from a mate's pass, to his release or its loss
                        const double sgh = owner_team == 0 ? 1.0 : -1.0, dd = std::hypot(own_px - hz_x0, own_py - hz_y0);
                        S.hz_t[hz_z][hz_pr].push_back((k - owner_got) / static_cast<double>(core::kTickRate)); S.hz_d[hz_z][hz_pr].push_back(dd);
                        if (dd >= 5) { S.hz_in[hz_z][hz_pr].push_back(std::fabs(hz_y0) - std::fabs(own_py)); S.hz_fw[hz_z][hz_pr].push_back((own_px - hz_x0) * sgh); }
                    }
                    hz_on = false;
                    const double sg = owner_team == 0 ? 1.0 : -1.0;
                    if (!own_set && (own_px - own_sx) * sg >= 10) ++S.carry10;
                    if (!own_set && own_live0 && !W.isKeeper(static_cast<std::uint8_t>(owner)) && k - owner_got >= 9) {   // §8.228 CARRY BY THIRD (benchmarks_statsbomb_carry.py); one-touch (under 0.3 s) has no Carry event
                        const double ln = std::hypot(own_px - own_sx, own_py - own_sy), fw = (own_px - own_sx) * sg, du = (k - owner_got) / static_cast<double>(core::kTickRate);
                        const double tl0 = hx - own_sx * sg; const int th = tl0 >= 70 ? 0 : tl0 >= 35 ? 1 : 2, pr = own_pr ? 1 : 0;
                        ++S.ct_n[pr][th]; S.ct_len[pr][th] += ln; S.ct_fw[pr][th] += fw; S.ct_s[pr][th] += du; if (fw >= 10) ++S.ct_n10[pr][th];
                        if (ln >= 1 && du > 0) { S.ct_mlen[pr][th] += ln; S.ct_ms[pr][th] += du; }
                        if (own_sn >= 3) {   // §8.232 per spell 1.6 s+: settled pace, by the pace he got it at
                            const double sv = own_ss / own_sn; const int eb = own_e < 2 ? 0 : own_e < 4 ? 1 : 2;
                            ++S.ps_h[std::min(14, static_cast<int>(sv * 2))]; ++S.pe_n[eb]; S.pe_v[eb] += sv;
                        }
                        if (du >= 0.6) {   // §8.232 SPELL PACE (benchmarks_tracking_spellpace.py)
                            for (int q = 0; q < 5 && q < own_nv; ++q) { S.sp_before[q] += own_v[(own_nv - 1 - q) % 5]; ++S.sp_before_n[q]; }
                            const int b = du < 1.2 ? 0 : du < 2 ? 1 : du < 3 ? 2 : du < 5 ? 3 : -1;
                            if (b >= 0) { ++S.sp_n[b]; S.sp_net[b] += ln; S.sp_path[b] += own_path; S.sp_dur[b] += du; }
                            if (own_got >= 0) { for (int q = 0; q < 5; ++q) S.rp_pre[own_got][q] += own_pre[q]; ++S.rp_n[own_got]; S.rp_f0[own_got] += own_f0; S.rp_slow[own_got] += own_f0 < 2; ++S.rp_hin[own_got][std::min(6, static_cast<int>(own_pre[0]))]; ++S.rp_hf0[own_got][std::min(6, static_cast<int>(own_f0))];
                                const int ib = own_pre[0] < 1 ? 0 : own_pre[0] < 4 ? 1 : 2; ++S.rp_why[own_got][ib][own_why & 31]; ++S.rp_bn[own_got][ib]; if (own_got == 1 && own_fl_ok) { ++S.tf_n[ib]; for (int q = 0; q < 5; ++q) { S.tf_v[ib][q] += own_fl[q]; S.tf_s[ib][q] += own_fl[q] < 1; } }
                                if (own_got == 1 && owner < 32) { const double vx = rl_vx[owner], vy = rl_vy[owner], dx = own_sx - rl_px, dy = own_sy - rl_py, dl = std::max(1e-6, std::hypot(dx, dy)), vv = std::hypot(vx, vy), aw = (vx * dx + vy * dy) / dl;
                                    for (int q : {ib, 3}) { ++S.rv_n[q]; S.rv_v[q] += vv; S.rv_away[q] += aw; S.rv_still[q] += vv < 1; } }
                                if (own_got == 1) { S.rp_len[ib] += own_plen; S.rp_ft[ib] += own_ft; ++S.rp_kk[ib][own_kk]; S.rp_v0[ib][own_kk] += own_v0; S.rp_va[ib][own_kk] += own_va; S.rp_kl[ib][own_kk] += own_plen; ++S.rp_lh[ib][std::min(7, static_cast<int>(own_plen / 5))]; if (own_ft > 3) ++S.rp_l3[ib]; } }
                        }
                        {   // §8.232 HOLD OVERRUN
                            const double ov = std::max(0.0, (k - std::max(own_hu, owner_got)) / static_cast<double>(core::kTickRate));
                            ++S.ov_spells; S.ov_sum += ov; S.ov_drawn += std::max(0L, own_hu - owner_got) / static_cast<double>(core::kTickRate); S.ov_act += du;
                            ++S.ov_n[ov <= 0.1 ? 0 : ov < 0.5 ? 1 : ov < 1 ? 2 : ov < 2 ? 3 : 4];
                        }
                        if (ln >= 2) {   // §8.229 CARRY LINE (benchmarks_statsbomb_carryline.py)
                            const double ddx = (own_px - own_sx) * sg, ddy = (own_py - own_sy) * sg, y0 = own_sy * sg;
                            const int zb = tl0 < 18 ? 0 : tl0 < 35 ? 1 : tl0 < 52 ? 2 : tl0 < 70 ? 3 : 4, z = zb * 2 + (std::fabs(own_sy) < 20.16 ? 0 : 1);
                            const double ang = std::atan2(std::fabs(ddy), ddx) * 180 / M_PI; const bool in = ddy * y0 < 0 || y0 == 0;
                            ++S.cl_h[z][pr][std::min(5, static_cast<int>(ang / 30)) + (in ? 0 : 6)]; S.cl_len[z][pr] += ln;
                            const double g = std::atan2(-y0, tl0), cc = std::atan2(ddy, ddx); double df = std::fmod(std::fabs(cc - g) * 180 / M_PI, 360.0); if (df > 180) df = 360 - df;
                            if (df < 15) ++S.cl_atg[z][pr];
                        }
                    }
                    if (facing[owner] > 0) {   // §8.231: faced, not past — lost / kept by who has it next
                        const int fz = facing_z[owner];
                        if (own < 0) { fo_pend_team = owner_team; fo_pend_z = fz; }
                        else if (W.player(static_cast<std::uint8_t>(own)).team != owner_team) ++S.fo_lost[fz]; else ++S.fo_kept[fz];
                        // §8.264: StatsBomb's take-on (a Dribble) is an attempt to beat the man — faced and then taken off
                        // him, or poked loose while carrying it; faced and then passing it away is no take-on. Before,
                        // every faced spell counted: 80 a team-match v 18.05.
                        // G5.262 (§8.368): knocked loose = a tackle / nick / steal / heavy touch within 3 ticks, whatever his order.
                        // The §8.264 test was his order Dribble — never true for a faced man (he carries under a pass order
                        // until the release), so a take-on knocked loose was never booked; hidden while 70% of won tackles were clean.
                        bool contest = false;
                        for (int c = 0; c < 4; ++c) if (static_cast<long>(k) - tf_k[c] <= 3) contest = true;
                        ++S.fc[own >= 0 ? (W.player(static_cast<std::uint8_t>(own)).team != owner_team ? 1 : 4) : contest ? 2 : 3];
                        if ((own >= 0 && W.player(static_cast<std::uint8_t>(own)).team != owner_team) || (own < 0 && contest)) {
                            ++S.takeon; ++S.tko_n[fz];
                            // §8.366 TAKE-ON ENDS: why it ended (tackle won / nick / touch-tight steal / heavy touch / other)
                            const long kk = static_cast<long>(k); int cz = 4;
                            for (int c = 0; c < 4; ++c) if (kk - tf_k[c] <= 3) { cz = c; break; }
                            if (own >= 0) ++S.toe_n[cz][1]; else { tf_pend = cz; tf_pend_team = owner_team; tf_px = 0; }
                        } else if (own < 0) {   // §8.366 faced, then loose and not booked a take-on: why, and who has it next
                            const long kk = static_cast<long>(k); int cz = 4;
                            for (int c = 0; c < 4; ++c) if (kk - tf_k[c] <= 3) { cz = c; break; }
                            if (cz < 4) { ++S.toe_why[std::min(63, static_cast<int>(s.lastOrders()[owner].why))]; tf_pend = cz; tf_pend_team = owner_team; tf_px = 1; }
                        }
                        facing[owner] = 0; }
                    if (own < 0) {
                        const auto why = s.lastOrders()[owner].why;
                        if (!own_set && why != ai::Why::KeeperPunt) {
                            const double d = std::hypot((owner_team == 0 ? hx : -hx) - own_px, own_py);
                            const int rb = d < 12 ? 0 : d < 18 ? 1 : d < 25 ? 2 : d < 35 ? 3 : 4;
                            ++S.rel_n[rb]; if (why == ai::Why::Shoot) ++S.rel_shot[rb];
                        }
                        rel = Rel{owner, owner_team, own_px, own_py, own_set || fk_just, why == ai::Why::Cross, why == ai::Why::Shoot}; fk_just = false;   // §8.288: a free kick is a set piece (live at his first touch, so own_set misses it)
                        rel.weak = W.lastKickWeak(); rel.wait = static_cast<int>(W.lastKickWait());   // §8.180
                        rel.why = static_cast<int>(why);   // §8.191
                        rel.kick = last_kick_k == static_cast<long>(k);   // §8.335
                        lr_k[owner_team & 1] = static_cast<long>(k); lr_why[owner_team & 1] = static_cast<int>(why);   // §8.312
                        {   // §8.264: the passer's nearest opponent outfielder at the release (PASSES UNDER PRESSURE)
                            double nd = 99;
                            for (std::uint8_t j = 0; j < N; ++j)
                                if (W.player(j).team != owner_team && !W.isKeeper(j))
                                    nd = std::min(nd, std::hypot(W.player(j).pos.x.toDouble() - own_px, W.player(j).pos.y.toDouble() - own_py));
                            rel.upd = nd;
                        }
                        {   // §8.278 SWITCH BY FAR WIDEST: the passer's side's widest outfielder on the far side at the release
                            const double sg2 = own_py >= 0 ? -1.0 : 1.0; double wm = 1e9;
                            for (std::uint8_t j = 0; j < N; ++j)
                                if (W.player(j).team == owner_team && !W.isKeeper(j)) { const double t = hy - W.player(j).pos.y.toDouble() * sg2; if (t < wm) { wm = t; rel.sw_wp = j; } }
                            rel.sw_fb = wm < 5 ? 0 : wm < 10 ? 1 : wm < 20 ? 2 : 3;
                            const double sgx = owner_team == 0 ? 1.0 : -1.0;   // §8.278 WING: which depth bands' far wing (|y| 20.16+, the other side) holds a mate
                            for (std::uint8_t j = 0; j < N; ++j) {
                                if (W.player(j).team != owner_team || W.isKeeper(j) || j == owner) continue;
                                const double py = W.player(j).pos.y.toDouble(), dd = hx - W.player(j).pos.x.toDouble() * sgx;
                                if (std::fabs(py) < 20.16 || (py >= 0) == (own_py >= 0)) continue;
                                rel.sw_occ |= 1 << (dd < 18 ? 0 : dd < 35 ? 1 : dd < 52 ? 2 : dd < 70 ? 3 : 4);
                            }
                        }
                        rel.rk = own_set ? own_rk : -1; rel.gk = W.isKeeper(owner);   // §8.248
                        { const std::uint8_t pt = s.lastOrders()[owner].pass_to; rel.to = pt < N && W.player(pt).team == owner_team ? pt : -1; rel.act = static_cast<int>(s.lastOrders()[owner].action); }   // §8.246
                        if (!own_set) { const double tl = (owner_team == 0 ? hx - own_px : hx + own_px); ++S.rwhy_n[tl >= 70 ? 0 : tl >= 35 ? 1 : 2][static_cast<int>(why)]; }   // §8.243
                        {   // §8.243 PASS ROLES
                            const std::uint8_t pt = s.lastOrders()[owner].pass_to;
                            rel.pr = W.isKeeper(owner) ? 6 : role(owner);
                            rel.rr = pt < N && W.player(pt).team == owner_team ? (W.isKeeper(pt) ? 6 : role(pt)) : -1;
                        }
                        if (why == ai::Why::InBehind || why == ai::Why::IntoSpace || why == ai::Why::Pass) {   // §8.192 RACE: the spot, and who is nearest it at the kick
                            const auto& lo = s.lastOrders()[owner];
                            rel.rc_tx = lo.target.x.toDouble(); rel.rc_ty = lo.target.y.toDouble();
                            const int pt = lo.pass_to < N ? lo.pass_to : -1;
                            if (pt >= 0) {
                                const auto& q = W.player(static_cast<std::uint8_t>(pt));
                                const double dx = rel.rc_tx - q.pos.x.toDouble(), dy = rel.rc_ty - q.pos.y.toDouble();
                                rel.rc_me = std::hypot(dx, dy);
                                rel.rc_vt = rel.rc_me > 0.1 ? (q.vel.x.toDouble() * dx + q.vel.y.toDouble() * dy) / rel.rc_me : 0;
                            }
                            double bd = 1e9; int bj = -1;
                            for (std::uint8_t j = 0; j < N; ++j) {
                                if (W.player(j).team == owner_team) continue;
                                const double d = std::hypot(rel.rc_tx - W.player(j).pos.x.toDouble(), rel.rc_ty - W.player(j).pos.y.toDouble());
                                if (W.isKeeper(j)) { rel.rc_gk = d; continue; }
                                if (d < bd) { bd = d; bj = j; }
                            }
                            rel.rc_def = bd; rel.rc_role = bj >= 0 ? role(bj) : -1;
                        }
                        {   // §8.175 PASS PICK: the man the pass is for v the other mates standing in his zone at the kick
                            const std::uint8_t pt = s.lastOrders()[owner].pass_to;
                            if (!own_set && why != ai::Why::Cross && why != ai::Why::Shoot && pt < N && W.player(pt).team == owner_team) {
                                const double sgp = owner_team == 0 ? 1.0 : -1.0;
                                auto zq = [&](double x, double y) { const double tl = hx - x * sgp; const int b = tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : tl < 70 ? 3 : 4; return b * 2 + (std::fabs(y) < 20.16 ? 0 : 1); };
                                const double px = W.player(owner).pos.x.toDouble(), py = W.player(owner).pos.y.toDouble(), od = hx + px * sgp;
                                const int ob = od < 35 ? 0 : od < 70 ? 1 : 2, oz = zq(px, py);
                                const int ez = zq(W.player(pt).pos.x.toDouble(), W.player(pt).pos.y.toDouble());
                                ++S.pk_n[ob];
                                int kz = 0, near = -1; double nd = 1e9, sum = 0; bool fl[2] = {false, false};
                                for (std::uint8_t j = 0; j < N; ++j) {
                                    if (j == owner || W.player(j).team != owner_team) continue;
                                    const double jx = W.player(j).pos.x.toDouble(), jy = W.player(j).pos.y.toDouble();
                                    if (zq(jx, jy) != ez) continue;
                                    const double d = std::hypot(jx - px, jy - py);
                                    ++kz; sum += d; if (d < nd) { nd = d; near = j; }
                                    fl[jy * py > 0 ? 1 : 0] = true;
                                }
                                if (kz >= 2) {   // §8.184 MARKED PICK: each mate in his zone by his nearest opponent's metres
                                    auto mbin = [](double m) { return m < 2 ? 0 : m < 3.5 ? 1 : m < 5 ? 2 : m < 8 ? 3 : 4; };
                                    auto nopp = [&](std::uint8_t q) { double b = 99; for (std::uint8_t o = 0; o < N; ++o) if (W.player(o).team != owner_team) b = std::min(b, std::hypot(W.player(o).pos.x.toDouble() - W.player(q).pos.x.toDouble(), W.player(o).pos.y.toDouble() - W.player(q).pos.y.toDouble())); return b; };
                                    const double ro = hx + W.player(pt).pos.x.toDouble() * sgp;
                                    rel.mp_rb = ro < 35 ? 0 : ro < 70 ? 1 : 2;
                                    for (std::uint8_t j = 0; j < N; ++j) {
                                        if (j == owner || W.player(j).team != owner_team) continue;
                                        if (zq(W.player(j).pos.x.toDouble(), W.player(j).pos.y.toDouble()) != ez) continue;
                                        const int bq = mbin(nopp(j)); ++rel.mp_av[bq]; if (j == pt) rel.mp_pb = bq;
                                    }
                                }
                                if (kz >= 2) {
                                    ++S.pk_k[ob]; S.pk_even[ob] += 1.0 / kz; if (near == pt) ++S.pk_near[ob];
                                    S.pk_drc[ob] += std::hypot(W.player(pt).pos.x.toDouble() - px, W.player(pt).pos.y.toDouble() - py); S.pk_dm[ob] += sum / kz;
                                    if (oz % 2 == 1 && ez % 2 == 1 && fl[0] && fl[1]) { ++S.pk_w2[ob]; if (W.player(pt).pos.y.toDouble() * py > 0) ++S.pk_same[ob]; }
                                }
                            }
                        }
                        mk.on = !own_set && why != ai::Why::Cross && why != ai::Why::Shoot; mk.p = owner; mk.team = owner_team; mk.peak = 0; mk.to = s.lastOrders()[owner].pass_to == 0xFF ? -1 : s.lastOrders()[owner].pass_to; mk.k0 = static_cast<long>(k); mk.raced = false; mk.nsafe = 0; mk.csafe = -1; mk.nmates = 0; mk.tf = -1;
                        if (mk.on && mk.to >= 0) {   // §8.200 CRUDE RACE (benchmarks_tracking_passrace.py): ball 11 m/s to where he stands, men 7 m/s after 0.3 s, reach 0.5 m
                            auto theirsFirst = [&](double px, double py, double tx, double ty) {
                                const double L = std::hypot(tx - px, ty - py); if (L < 2) return false;
                                const double ux = (tx - px) / L, uy = (ty - py) / L;
                                for (double sd = 2.0; sd <= L + 1e-9; sd += 0.5) {
                                    const double qx = px + ux * sd, qy = py + uy * sd, tb = sd / 11.0;
                                    const double tr = 0.3 + std::max(0.0, std::hypot(tx - qx, ty - qy) - 0.5) / 7.0;
                                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != owner_team) {
                                        const double to = 0.3 + std::max(0.0, std::hypot(W.player(j).pos.x.toDouble() - qx, W.player(j).pos.y.toDouble() - qy) - 0.5) / 7.0;
                                        if (to < tb && to < tr) return true;
                                    }
                                }
                                return false; };
                            const double px = W.player(owner).pos.x.toDouble(), py = W.player(owner).pos.y.toDouble();
                            const double tx = W.player(static_cast<std::uint8_t>(mk.to)).pos.x.toDouble(), ty = W.player(static_cast<std::uint8_t>(mk.to)).pos.y.toDouble(), L = std::hypot(tx - px, ty - py);
                            if (L >= 5) {
                                {   // how much their best man wins by (s), as passrace.py margin()
                                    const double ux = (tx - px) / L, uy = (ty - py) / L; mk.mg = -9;
                                    for (double sd = 2.0; sd <= L + 1e-9; sd += 0.5) {
                                        const double qx = px + ux * sd, qy = py + uy * sd, tb = sd / 11.0, tr = 0.3 + std::max(0.0, std::hypot(tx - qx, ty - qy) - 0.5) / 7.0;
                                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != owner_team)
                                            mk.mg = std::max(mk.mg, std::min(tb, tr) - (0.3 + std::max(0.0, std::hypot(W.player(j).pos.x.toDouble() - qx, W.player(j).pos.y.toDouble() - qy) - 0.5) / 7.0));
                                    }
                                }
                                mk.tf = theirsFirst(px, py, tx, ty) ? 1 : 0; mk.lb = L < 10 ? 0 : L < 20 ? 1 : L < 30 ? 2 : 3; mk.opt = 0;
                                for (std::uint8_t j = 0; j < N; ++j) {
                                    if (j == owner || static_cast<int>(j) == mk.to || W.player(j).team != owner_team || W.isKeeper(j)) continue;
                                    const double mx = W.player(j).pos.x.toDouble(), my = W.player(j).pos.y.toDouble();
                                    if (std::hypot(mx - px, my - py) < 5) continue;
                                    mk.opt += theirsFirst(px, py, mx, my) ? 0 : 1;
                                }
                            }
                        }
                        mk.o3 = false; mk.oraced = false; mk.okr = -1; mk.oak = -1;
                        if (mk.on && mk.to >= 0) {   // §8.334: every band (was our own third only; the §8.309 lines still read ob 0)
                            {   const double od = hx + W.player(owner).pos.x.toDouble() * (owner_team == 0 ? 1.0 : -1.0), tl2 = 2 * hx - od;
                                mk.ob = od < 35 ? 0 : tl2 >= 52 ? 1 : tl2 >= 35 ? 2 : tl2 >= 18 ? 3 : 4; }
                            mk.oz = hx + W.player(owner).pos.x.toDouble() * (owner_team == 0 ? 1.0 : -1.0) < 18 ? 0 : 1;   // §8.313   // §8.309: the decision's read, at the kick, on the man it is for
                            const math::Vec2 sp{W.player(owner).pos.x, W.player(owner).pos.y}, to{W.player(static_cast<std::uint8_t>(mk.to)).pos.x, W.player(static_cast<std::uint8_t>(mk.to)).pos.y};
                            const math::Fixed64 d = math::length(math::Vec2{to.x - sp.x, to.y - sp.y});
                            if (d >= math::Fixed64::fromInt(5)) { mk.o3 = true; mk.okr = rd.passSafe(W, owner, sp, to, W.passSpeed(d), math::Fixed64::one()) ? 1 : 0; 
                                mk.ons = 0;   // §8.311: when the read says theirs, how many mates 5 m+ off read safe to feet
                                if (mk.okr == 0) for (std::uint8_t j = 0; j < N; ++j) {
                                    if (j == owner || W.player(j).team != owner_team || W.isKeeper(j)) continue;
                                    const math::Vec2 tj{W.player(j).pos.x, W.player(j).pos.y};
                                    const math::Fixed64 dj = math::length(math::Vec2{tj.x - sp.x, tj.y - sp.y});
                                    if (dj >= math::Fixed64::fromInt(5) && rd.passSafe(W, owner, sp, tj, W.passSpeed(dj), math::Fixed64::one())) ++mk.ons;
                                }
                            }
                        }
                        if (cut_trace && mk.on && mk.to >= 0) {   // §8.199: the to-feet read for every mate, at the kick
                            const math::Vec2 sp{W.player(owner).pos.x, W.player(owner).pos.y};
                            for (std::uint8_t j = 0; j < N; ++j) {
                                if (j == owner || W.player(j).team != owner_team || W.isKeeper(j)) continue;
                                const math::Vec2 to{W.player(j).pos.x, W.player(j).pos.y};
                                const math::Fixed64 d = math::length(math::Vec2{to.x - sp.x, to.y - sp.y});
                                if (d < math::Fixed64::fromInt(5)) continue;
                                const bool ok = rd.passSafe(W, owner, sp, to, W.passSpeed(d), math::Fixed64::one());
                                ++mk.nmates; mk.nsafe += ok; if (j == mk.to) mk.csafe = ok;
                            }
                        }
                        if (mk.on) for (std::uint8_t j = 0; j < N && j < 32; ++j) { mk.x[j] = W.player(j).pos.x.toDouble(); mk.y[j] = W.player(j).pos.y.toDouble(); mk.why[j] = static_cast<int>(s.lastOrders()[j].why); mk.vx[j] = W.player(j).vel.x.toDouble(); mk.vy[j] = W.player(j).vel.y.toDouble(); }
                        if (ws_on && !own_set) {   // §8.155
                            const double sgw = owner_team == 0 ? 1.0 : -1.0;
                            ++S.ws_from[wsz(hx - own_px * sgw, own_py)];
                            if (why == ai::Why::Cross) ++S.ws_as[5]; else if (why == ai::Why::Shoot) ++S.ws_as[7]; else rel.ws = true;
                        }
                        ws_on = false;
                        if (!own_set && !rel.shot && from[owner] >= 0 && owner_got - from_t[owner] <= 1 && k - owner_got <= 150) {
                            ++S.ret_base;
                            if (s.lastOrders()[owner].other == from[owner]) ++S.ret;
                        }
                    }
                }
                bool hz_rec = false;   // §8.227
                if (own >= 0) {
                    const auto& q = W.player(static_cast<std::uint8_t>(own));
                    if (rel.p >= 0) {
                        const bool mate = rel.team == q.team && rel.p != own;
                        hz_rec = mate && !rel.set && !rel.shot;
                        if (mate && mk.on && mk.p == rel.p) {   // §8.173: completed — the receiver's and the passer's nearest opponent outfielder where they stood at the kick
                            auto near = [&](int i) { double m = 99; for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team != mk.team && !W.isKeeper(j)) m = std::min(m, std::hypot(mk.x[j] - mk.x[i], mk.y[j] - mk.y[i])); return m; };
                            const double r = near(own), own_d = hx + mk.x[own] * (mk.team == 0 ? 1.0 : -1.0);
                            const int hi = mk.peak >= 1.5 ? 1 : 0, z = own_d < 35 ? 0 : own_d < 70 ? 1 : 2;
                            ++S.mk_n[hi][z]; S.mk_r[hi][z].push_back(r); S.mk_pa[hi][z].push_back(near(mk.p)); S.mk_len[hi][z].push_back(std::hypot(mk.x[own] - mk.x[mk.p], mk.y[own] - mk.y[mk.p]));
                            for (std::uint8_t i = 0; i < N && i < 32; ++i) if (W.player(i).team == mk.team && !W.isKeeper(i) && i != mk.p) {   // every man he could have picked in that zone
                                const double o = hx + mk.x[i] * (mk.team == 0 ? 1.0 : -1.0);
                                if ((o < 35 ? 0 : o < 70 ? 1 : 2) == z) S.mk_al[hi][z].push_back(near(i));
                            }
                            S.mk_2[hi][z] += r < 2; S.mk_35[hi][z] += r < 3.5; S.mk_5[hi][z] += r >= 5;
                        }
                        if (!mate && mk.on && mk.p == rel.p && mk.to >= 0 && q.team != mk.team && !W.isKeeper(static_cast<std::uint8_t>(own)) && std::getenv("GAME_CUT_TRACE")) {
                            const double ax = mk.x[mk.p], ay = mk.y[mk.p], tx = mk.x[mk.to], ty = mk.y[mk.to], L = std::hypot(tx - ax, ty - ay);
                            const double ux = (tx - ax) / std::max(0.1, L), uy = (ty - ay) / std::max(0.1, L);
                            const double ix = mk.x[own] - ax, iy = mk.y[own] - ay, cx = q.pos.x.toDouble() - ax, cy = q.pos.y.toDouble() - ay;
                            double rd = 99; for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team != mk.team && !W.isKeeper(j)) rd = std::min(rd, std::hypot(mk.x[j] - tx, mk.y[j] - ty));
                            std::fprintf(stderr, "CUT_TRACE L=%.1f at_kick_along=%.2f at_kick_off=%.1f cut_along=%.2f flight=%.2f recv_marker=%.1f z=%.2f why_kick=%d why_cut=%d recv_why=%d recv_to_ball=%.1f recv_moved=%.1f recv_toward=%.1f cutter_moved=%.1f bv=%.1f cutter_v0=%.1f recv_v0=%.1f pred_cut=%ld pred_recv=%ld pred_first_ours=%ld actual=%ld\n", L, (ix * ux + iy * uy) / std::max(0.1, L), std::fabs(ix * uy - iy * ux), (cx * ux + cy * uy) / std::max(0.1, L), (static_cast<long>(k) - mk.k0) / 30.0, rd, mk.peak,
                                         mk.why[own], static_cast<int>(s.lastOrders()[own].why), static_cast<int>(s.lastOrders()[mk.to].why),
                                         std::hypot(W.player(static_cast<std::uint8_t>(mk.to)).pos.x.toDouble() - q.pos.x.toDouble(), W.player(static_cast<std::uint8_t>(mk.to)).pos.y.toDouble() - q.pos.y.toDouble()),
                                         std::hypot(W.player(static_cast<std::uint8_t>(mk.to)).pos.x.toDouble() - tx, W.player(static_cast<std::uint8_t>(mk.to)).pos.y.toDouble() - ty),
                                         -((W.player(static_cast<std::uint8_t>(mk.to)).pos.x.toDouble() - tx) * ux + (W.player(static_cast<std::uint8_t>(mk.to)).pos.y.toDouble() - ty) * uy),
                                         std::hypot(q.pos.x.toDouble() - mk.x[own], q.pos.y.toDouble() - mk.y[own]), std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()),
                                         std::hypot(mk.vx[own], mk.vy[own]), std::hypot(mk.vx[mk.to], mk.vy[mk.to]), mk.pt[own], mk.pt[mk.to], [&]{ long b = -1; for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == mk.team && j != mk.p && mk.pt[j] >= 0 && (b < 0 || mk.pt[j] < b)) b = mk.pt[j]; return b; }(), static_cast<long>(k) - mk.k0);
                        }
                        if (mk.on && mk.p == rel.p && mk.o3 && mk.oraced && mk.okr >= 0 && mk.peak < 1.5 && !rel.set && (mate || (q.team != mk.team && !W.isKeeper(static_cast<std::uint8_t>(own))))) {   // §8.334 PASS READ BY BAND
                            const int b5 = mk.ob; ++S.mr_n[b5][mk.okr][mk.oak][mate ? 0 : 1];
                            if (!mate && own < 32) {
                                const double cd = std::hypot(mk.x[own] - mk.x[mk.p], mk.y[own] - mk.y[mk.p]), cv = std::hypot(mk.vx[own], mk.vy[own]);
                                ++S.mr_cd[b5][cd < 3 ? 0 : cd < 5 ? 1 : cd < 8 ? 2 : cd < 12 ? 3 : 4]; ++S.mr_cv[b5][cv < 1 ? 0 : cv < 3 ? 1 : cv < 5 ? 2 : 3];
                                ++S.mr_end[b5][std::hypot(q.pos.x.toDouble() - rel.x, q.pos.y.toDouble() - rel.y) < 10 ? 0 : 1];
                                if (mk.to >= 0 && mk.to < 32) { const double tl3 = std::hypot(mk.x[mk.to] - mk.x[mk.p], mk.y[mk.to] - mk.y[mk.p]); ++S.mr_len[b5][tl3 < 10 ? 0 : tl3 < 20 ? 1 : 2]; }
                                // the cutter against the pass's line at the kick: m along it from the passer, m off it
                                if (mk.to >= 0 && mk.to < 32) { const double ux = mk.x[mk.to] - mk.x[mk.p], uy = mk.y[mk.to] - mk.y[mk.p], ul = std::max(1e-6, std::hypot(ux, uy));
                                    const double wx = mk.x[own] - mk.x[mk.p], wy = mk.y[own] - mk.y[mk.p]; S.mr_off[b5].push_back(std::fabs(wx * uy - wy * ux) / ul); S.mr_along[b5].push_back((wx * ux + wy * uy) / ul / ul); }
                            }
                        }
                        if (mk.on && mk.p == rel.p && mk.o3 && mk.ob == 0 && mk.oz == 0 && !rel.set && !W.isKeeper(static_cast<std::uint8_t>(mk.p)) && (mate || (q.team != mk.team && !W.isKeeper(static_cast<std::uint8_t>(own)))))   // §8.313 own 0-18, outfield: height x width
                            ++S.or_zw[mk.peak < 1.5 ? 0 : 1][std::fabs(mk.y[mk.p]) < 20.16 ? 0 : 1][mate ? 0 : 1];
                        if (mk.on && mk.p == rel.p && mk.o3 && mk.ob == 0 && mk.oraced && mk.okr >= 0 && mk.peak < 1.5 && !rel.set && (mate || (q.team != mk.team && !W.isKeeper(static_cast<std::uint8_t>(own))))) {   // §8.309 OWN-THIRD PASS READ
                            ++S.or_n[mk.okr][mk.oak][mate ? 0 : 1];
                            ++S.or_z[mk.oz][mate ? 0 : 1];
                            if (mk.oz == 0) ++S.or_zk[W.isKeeper(static_cast<std::uint8_t>(mk.p)) ? 0 : 1][mate ? 0 : 1];
                            if (mk.okr == 0) ++S.or_ns[std::min(2, mk.ons)][mate ? 0 : 1];
                            if (!mate && own < 32) {
                                const double cd = std::hypot(mk.x[own] - mk.x[mk.p], mk.y[own] - mk.y[mk.p]), cv = std::hypot(mk.vx[own], mk.vy[own]);
                                const int a = mk.oak;
                                ++S.or_cd[a][cd < 3 ? 0 : cd < 5 ? 1 : cd < 8 ? 2 : cd < 12 ? 3 : 4]; ++S.or_cv[a][cv < 1 ? 0 : cv < 3 ? 1 : cv < 5 ? 2 : 3];
                                if (a == 1) {   // the read said ours: their man faster than read, or ours slower (read ours first, didn't get there)
                                    const long act = static_cast<long>(k) - mk.k0, pc = mk.ot[own];
                                    long po = -1; for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == mk.team && static_cast<int>(j) != mk.p && mk.ot[j] >= 0 && (po < 0 || mk.ot[j] < po)) po = mk.ot[j];
                                    const int w4 = pc < 0 ? 0 : pc > act + 6 ? 1 : (po >= 0 && po < act) ? 2 : 3;
                                    ++S.or_why[w4];
                                    if (w4 == 0 && W.deflectedTick() <= mk.olt) ++S.or_nc[act < 45 ? 0 : act <= 90 ? 1 : 2][mk.to >= 0 && mk.ot[mk.to] >= 0 && mk.ot[mk.to] < act ? 1 : 0];   // clean: lost after (<1.5 / 1.5-3 / 3+ s, horizon 3 s), receiver read there first?
                                    if (w4 == 0) ++S.or_nv[W.deflectedTick() > mk.olt ? 1 : 0][mk.ov < 12 ? 0 : mk.ov < 16 ? 1 : mk.ov < 20 ? 2 : 3];   // never read reaching: touched on the way? pace as kicked
                                    const long e = pc < 0 ? -1 : pc - act; ++S.or_rw[0][e < 0 && pc < 0 ? 3 : e <= 3 ? 0 : e <= 15 ? 1 : 2];
                                    const long eo = po < 0 ? -1 : act - po; ++S.or_rw[1][po < 0 ? 3 : eo <= 3 ? 0 : eo <= 15 ? 1 : 2];
                                }
                            }
                        }
                        if (mk.on && mk.p == rel.p && mk.tf >= 0 && mk.peak < 1.5 && !rel.set) {
                            ++S.cr2_n[mk.lb][mk.tf]; if (mate) ++S.cr2_ok[mk.lb][mk.tf]; ++S.cr2_opt[mk.tf][std::min(4, mk.opt)];
                            if (mk.mg > 0) { const int mb = mk.mg < 0.2 ? 0 : mk.mg < 0.4 ? 1 : mk.mg < 0.7 ? 2 : 3; ++S.cr2_mn[mb]; if (mate) ++S.cr2_mok[mb]; }
                        }
                        if (cut_trace && mk.on && mk.p == rel.p && mk.to >= 0 && mk.peak < 1.5)
                            std::fprintf(stderr, "PASS_TRACE nsafe=%d nmates=%d csafe=%d why=%d mg=%.2f opt=%d len=%d out=%d\n", mk.nsafe, mk.nmates, mk.csafe, mk.why[mk.p], mk.mg, mk.opt, mk.lb, mate ? 1 : q.team != mk.team ? 0 : 2);
                        mk.on = false;
                        from[own] = (mate && !rel.set) ? rel.p : -1; from_t[own] = k;
                        last_plen = std::hypot(rel.x - q.pos.x.toDouble(), rel.y - q.pos.y.toDouble()); last_ft = (k - last_kick_k) / static_cast<double>(core::kTickRate);   // §8.234
                        last_v0 = kv0; last_va = free_v; last_kk = kkind;   // §8.236
                        for (int j = 0; j < 32; ++j) { rl_vx[j] = rk_vx[j]; rl_vy[j] = rk_vy[j]; } rl_px = rk_px; rl_py = rk_py; rl_k = last_kick_k;   // §8.237
                        if (mate && !rel.set && last_ft <= 3.0 && rel.p >= 0 && rel.p < 32 && own < 32) {   // §8.237 PICK BY PACE (benchmarks_tracking_spellpace.py)
                            auto bnd = [](double v) { return v < 1 ? 0 : v < 2 ? 1 : v < 4 ? 2 : 3; };
                            for (std::uint8_t j = 0; j < N && j < 32; ++j)
                                if (j != rel.p && W.player(j).team == q.team && !W.isKeeper(j)) ++S.pk_a[bnd(std::hypot(rk_vx[j], rk_vy[j]))];
                            ++S.pk_p[bnd(std::hypot(rk_vx[own], rk_vy[own]))];
                        }
                        ep_who = rel.p == own ? 0 : q.team != rel.team ? (W.isKeeper(static_cast<std::uint8_t>(own)) ? 2 : 1) : 4;
                        if (ep_who == 1 && !rel.set && !rel.shot && q.pos.x.toDouble() * (q.team == 0 ? 1.0 : -1.0) + hx > 42) ++S.ppda_act[q.team & 1];   // PPDA: an interception in their 60 %
                        if (ep_who == 0 && !rel.set && !rel.shot && rel.why != static_cast<int>(ai::Why::Clear)) {   // §8.335
                            ++S.sf_n; if (rel.why >= 0 && rel.why < 32) ++S.sf_why[rel.why]; ++S.sf_defl[W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k)) ? 1 : 0];
                            S.sf_s.push_back((static_cast<long>(k) - last_kick_k) / 30.0); S.sf_d.push_back(std::hypot(q.pos.x.toDouble() - rel.x, q.pos.y.toDouble() - rel.y));
                        }
                        // §8.339: a pass their man got a body to on the way is Incomplete to StatsBomb whoever has it next (PL 15/16: 11.83
                        // open-play passes a team-match carry an opponent's Block, every one Incomplete; 0.45 are "deflected" and complete)
                        const bool blk = rel.kick && !rel.set && !rel.shot && W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k));
                        if (blk && rel.why != static_cast<int>(ai::Why::Clear) && std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y) < 8) { const double tl5 = hx - rel.x * (rel.team == 0 ? 1.0 : -1.0); ++S.bz_b[std::fabs(rel.y) >= 20 ? 1 : 0][tl5 < 18 ? 0 : tl5 < 35 ? 1 : tl5 < 52 ? 2 : tl5 < 70 ? 3 : 4]; }
                        if (blk && rel.why != static_cast<int>(ai::Why::Clear)) { const double tlb = hx - rel.x * (rel.team == 0 ? 1.0 : -1.0); ++S.bk_n[tlb < 35 ? 0 : tlb < 70 ? 1 : 2][ep_who == 4 ? 0 : ep_who == 0 ? 1 : 2]; }
                        ep_defl = blk ? (std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y) < 8 ? 1 : 2) : 0;
                        // §8.340: a deflected pass ends where their man got to it (StatsBomb's end_location of a blocked pass), not where it was next owned
                        endPass(blk ? W.deflectedAt().x.toDouble() : q.pos.x.toDouble(), blk ? W.deflectedAt().y.toDouble() : q.pos.y.toDouble(), mate && !rel.set && !rel.shot && !blk);
                        ep_defl = 0;
                        ep_who = 3;
                    } else from[own] = -1;
                    if (owner_team >= 0 && q.team != owner_team) loss_tick[owner_team] = k;
                    if (ws_on && owner >= 0 && q.team != owner_team) {   // §8.155: taken off him
                        const double sgw = owner_team == 0 ? 1.0 : -1.0; ++S.ws_from[wsz(hx - own_px * sgw, own_py)]; ++S.ws_as[3];
                    }
                    {   const double sgw = q.team == 0 ? 1.0 : -1.0;
                        ws_on = W.restartTeam() == 0xFF && wsz(hx - q.pos.x.toDouble() * sgw, q.pos.y.toDouble()) == 0;
                        if (ws_on) ++S.ws_n; }
                    if (fo_pend_team >= 0) { if (q.team != fo_pend_team) ++S.fo_lost[fo_pend_z]; else ++S.fo_kept[fo_pend_z]; fo_pend_team = -1; }
                    if (tf_pend >= 0) { ++(tf_px ? S.toe_x : S.toe_n)[tf_pend][q.team == tf_pend_team ? 0 : 1]; tf_pend = -1; }
                    if (tk_pend >= 0) { ++S.tke[1][q.team == tk_pend ? 0 : 2]; if (tk_q >= 0) { ++S.tkq_got[tk_q][q.team == tk_pend ? 1 : 0]; S.tkq_d[tk_q] += std::hypot(b.pos.x.toDouble() - tk_x0, b.pos.y.toDouble() - tk_y0); } tk_pend = -1; tk_q = -1; }   // §8.367
                    own_lx = q.pos.x.toDouble(); own_ly = q.pos.y.toDouble(); own_path = 0; own_nv = 0; own_ss = 0; own_sn = 0; own_e = 0;
                    own_got = -1;   // §8.234: his 5 Hz pace over the second before the receipt (windows ending 0 / -0.2 .. -0.8 s)
                    if (k >= 30 && own < 32) { own_got = from[own] >= 0 && last_ft <= 3.0 ? 1 : 0; /* §8.236: the real cut, a mate's pass reaching him within 3 s, else won / loose (benchmarks_tracking_spellpace.py) */ own_why = static_cast<int>(s.lastOrders()[own].why); own_plen = last_plen; own_ft = last_ft; own_v0 = last_v0; own_va = last_va; own_kk = last_kk; own_fl_ok = false;
                        if (own_got == 1 && rl_k >= 12 && static_cast<long>(k) - rl_k < 132) { own_fl_ok = true;   /* §8.237 THROUGH THE FLIGHT: 0.2 s speed at 0 / 25 / 50 / 75 / 100% of it */
                            for (int q = 0; q < 5; ++q) { long m = rl_k + std::lround(q * 0.25 * (static_cast<long>(k) - rl_k)); m = (m / 6) * 6; if (m < 6) { own_fl_ok = false; break; }
                                const auto& a1 = ring5[own][(m / 6) % 24]; const auto& a0 = ring5[own][(m / 6 - 1) % 24]; own_fl[q] = std::hypot(a1[0] - a0[0], a1[1] - a0[1]) / 0.2; } }
                        for (int q = 0; q < 5; ++q) { const auto& a = pos_ring[own][(k - 6 * q) % 31]; const auto& z = pos_ring[own][(k - 6 * q - 6) % 31]; own_pre[q] = std::hypot(a[0] - z[0], a[1] - z[1]) / 0.2; } }
                    {   // mig 5132 calibration: close the last spell, open this one (their man receives)
                        const std::string nm[2] = {cfg.roster_home.name, cfg.roster_away.name};
                        if (ps_sit >= 0) {
                            auto& ch = pr_chances[nm[ps_def]]; auto& pp = pr_presses[nm[ps_def]];
                            if (ch.empty()) { ch.assign(72, 0); pp.assign(72 * 6, 0); }
                            ++ch[static_cast<std::size_t>(ps_sit)];
                            for (int o = 0; o < 6; ++o) if (ps_mask & (1u << o)) ++pp[static_cast<std::size_t>(ps_sit * 6 + o)];
                        }
                        ps_sit = -1;
                        if (owner_team != q.team) ps_turn_k[q.team & 1] = static_cast<long>(k);
                        if (W.restartTeam() == 0xFF && W.outStage() == 0 && !W.isKeeper(static_cast<std::uint8_t>(own))) {
                            const double csg = q.team == 0 ? 1.0 : -1.0, from_own = q.pos.x.toDouble() * csg + hx;
                            const int r = static_cast<int>(s.brain().roleOf(static_cast<core::SlotIndex>(own)));
                            const int z = from_own < 35 ? 0 : from_own < 70 ? 1 : 2, l = std::fabs(q.pos.y.toDouble()) > 20.16 ? 1 : 0;
                            const int mo = static_cast<long>(k) - ps_turn_k[q.team & 1] <= 150 ? 1 : 0;
                            ps_sit = ((r * 3 + z) * 2 + l) * 2 + mo; ps_def = 1 - (q.team & 1); ps_k0 = static_cast<long>(k); ps_mask = 0;
                        }
                    }
                    owner = own; owner_team = q.team; owner_got = k; own_sx = q.pos.x.toDouble(); own_sy = q.pos.y.toDouble(); own_pr = false; own_live0 = W.restartTeam() == 0xFF && W.outStage() == 0;
                    hz_on = hz_rec && W.restartTeam() == 0xFF && W.outStage() == 0 && !W.isKeeper(static_cast<std::uint8_t>(own));
                    if (hz_on) {   // §8.227: where, and pressed (theirs within 2.5 m, StatsBomb's under_pressure ~ 10% of receipts)
                        const double sgh = q.team == 0 ? 1.0 : -1.0; hz_x0 = q.pos.x.toDouble(); hz_y0 = q.pos.y.toDouble();
                        const double tl = hx - hz_x0 * sgh; hz_z = (tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : tl < 70 ? 3 : 4) * 2 + (std::fabs(hz_y0) < 20.16 ? 0 : 1); hz_pr = 0;
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != q.team && std::hypot(W.player(j).pos.x.toDouble() - hz_x0, W.player(j).pos.y.toDouble() - hz_y0) < 2.5) hz_pr = 1;
                    }
                    for (int j = 0; j < 32; ++j) { pressed_in[j] = -1; facing[j] = 0; }
                } else owner = -1;
            }
            if (rel.p >= 0 && W.outStage() != 0) {
                const bool blk = rel.kick && !rel.set && !rel.shot && W.deflectedTick() >= static_cast<std::uint64_t>(std::max(0L, last_kick_k));   // §8.340
                ep_defl = blk ? (std::hypot(W.deflectedAt().x.toDouble() - rel.x, W.deflectedAt().y.toDouble() - rel.y) < 8 ? 1 : 2) : 0;
                endPass(blk ? W.deflectedAt().x.toDouble() : b.pos.x.toDouble(), blk ? W.deflectedAt().y.toDouble() : b.pos.y.toDouble());
                ep_defl = 0;
            }
            if (own >= 0) {
                const auto& c = W.player(static_cast<std::uint8_t>(own));
                const double sg = c.team == 0 ? 1.0 : -1.0;
                own_px = c.pos.x.toDouble(); own_py = c.pos.y.toDouble(); own_set = W.restartTeam() != 0xFF; own_rk = own_set ? static_cast<int>(W.restartKind()) : -1;
                if (std::getenv("GAME_CARRY_TRACE") && !own_set && own_live0 && (k - owner_got) % 3 == 0 && k - owner_got < 90) {
                    const double tl0 = hx - own_sx * sg;
                    if (tl0 >= 35 && tl0 < 70 && !own_pr) {
                        const auto& oo = s.lastOrders()[own]; const auto& bb = W.ball();
                        double nd = 99, ndx = 0;
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != c.team) { const double e = std::hypot(W.player(j).pos.x.toDouble() - own_px, W.player(j).pos.y.toDouble() - own_py); if (e < nd) { nd = e; ndx = (W.player(j).pos.x.toDouble() - own_px) * sg; } }
                        std::fprintf(stderr, "near %.2f ahead %+.2f ", nd, ndx);
                        std::fprintf(stderr, "carry m%d slot %d t+%ld x %.1f fwd %.1f | wish %.2f,%.2f why %d act %d | v %.2f,%.2f | ball %+.2f,%+.2f owner %d\n", m, own, k - owner_got, own_px, (own_px - own_sx) * sg,
                                     oo.move.move.x.toDouble() * sg, oo.move.move.y.toDouble(), static_cast<int>(oo.why), static_cast<int>(oo.action), c.vel.x.toDouble() * sg, c.vel.y.toDouble(),
                                     (bb.pos.x.toDouble() - own_px) * sg, bb.pos.y.toDouble() - own_py, bb.owner ? int(*bb.owner) : -1);
                    }
                }
                if (!own_pr) for (std::uint8_t j = 0; j < N; ++j)   // §8.228: pressed during the carry (theirs within 2.5 m)
                    if (W.player(j).team != c.team && std::hypot(W.player(j).pos.x.toDouble() - own_px, W.player(j).pos.y.toDouble() - own_py) < 2.5) { own_pr = true; break; }
                own_hu = static_cast<long>(W.holdUntilTick());
                if ((k - owner_got) % 6 == 0 && k > owner_got) {   // §8.232: 5 Hz, as DFL
                    const double vv = std::hypot(c.pos.x.toDouble() - own_lx, c.pos.y.toDouble() - own_ly) / 0.2; own_path += vv * 0.2;
                    own_lx = c.pos.x.toDouble(); own_ly = c.pos.y.toDouble();
                    const int si = static_cast<int>((k - owner_got) / 6) - 1; if (!own_set && own_live0 && si >= 0 && si < 10) { S.sp_since[si] += vv; ++S.sp_since_n[si]; }
                    if (!own_set && own_live0 && si >= 5) { ++S.sp_vb[std::min(7, static_cast<int>(vv))]; own_ss += vv; ++own_sn; }
                    if (si == 0 || si == 1) own_e += vv / 2;
                    if (si == 0) own_f0 = vv;
                    own_v[own_nv % 5] = vv; ++own_nv;
                }
                if (!own_set && own_live0 && k > owner_got + 30) {   // §8.233 CARRY BY WHY
                    static double pmx = 0, pmy = 0; static long pk = -2;
                    const auto& oo = s.lastOrders()[own]; const double mx = oo.move.move.x.toDouble(), my = oo.move.move.y.toDouble();
                    const double vx = c.vel.x.toDouble(), vy = c.vel.y.toDouble(), vv = std::hypot(vx, vy), mm = std::hypot(mx, my);
                    const int wy = static_cast<int>(oo.why); ++S.cw_n[wy]; S.cw_v[wy] += vv;
                    if (vv > 0.1 && mm > 0.1) S.cw_cos[wy] += (vx * mx + vy * my) / (vv * mm);
                    if (pk == k - 1 && mm > 0.1 && std::hypot(pmx, pmy) > 0.1) { const double cs = (mx * pmx + my * pmy) / (mm * std::hypot(pmx, pmy)); S.cw_turn += std::acos(std::max(-1.0, std::min(1.0, cs))) * 57.2958; ++S.cw_fn; if (cs < 0.7) ++S.cw_flip; }
                    pmx = mx; pmy = my; pk = k;
                }
                if (!own_set && own_live0 && k > own_hu) { ++S.ov_ticks; ++S.ov_why[static_cast<int>(s.lastOrders()[own].why)]; }
                if (!own_set) for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    const auto& d = W.player(j);
                    if (d.team == c.team) continue;
                    const double dx = c.pos.x.toDouble() - d.pos.x.toDouble(), dy = c.pos.y.toDouble() - d.pos.y.toDouble(), dd = std::hypot(dx, dy);
                    // pressure: within 4.5 m and closing at 1 m/s+, once per man per spell
                    if (dd < 4.5 && dd > 0.01 && (d.vel.x.toDouble() * dx + d.vel.y.toDouble() * dy) / dd >= 1.0 && pressed_in[j] < 0) {
                        pressed_in[j] = static_cast<long>(k); if (ps_sit >= 0 && d.team == ps_def && static_cast<long>(k) - ps_k0 <= 90) ps_mask |= 1u << static_cast<int>(s.brain().roleOf(j)); ++S.press; ++S.side_press[d.team & 1]; if (c.pos.x.toDouble() * (d.team == 0 ? 1.0 : -1.0) > hx - 35) ++S.side_press_hi[d.team & 1]; ++S.press_why[static_cast<int>(s.lastOrders()[j].why)];
                        { const double ctl = hx - c.pos.x.toDouble() * sg; ++S.press_d[ctl < 18 ? 0 : ctl < 35 ? 1 : ctl < 52 ? 2 : ctl < 70 ? 3 : 4]; } if (k - loss_tick[d.team] <= 150) ++S.cpress;
                    }
                    // take-on: a man goal-side within 1.5 m in his 45° cone; done 1 m past him with it
                    const double ahead = -dx * sg;
                    if (!facing[own] && dd < 1.5 && ahead > 0 && std::fabs(dy) <= ahead) {
                        facing[own] = j + 1; const double ftl = hx - c.pos.x.toDouble() * sg; facing_z[own] = ftl < 18 ? 0 : ftl < 35 ? 1 : ftl < 52 ? 2 : ftl < 70 ? 3 : 4; ++S.fo_n[facing_z[own]]; }
                }
                if (facing[own] > 0) {
                    const auto& d = W.player(static_cast<std::uint8_t>(facing[own] - 1));
                    if ((c.pos.x.toDouble() - d.pos.x.toDouble()) * sg >= 1) { ++S.fc[0]; ++S.takeon; ++S.takeon_ok; ++S.tko_n[facing_z[own]]; ++S.tko_ok[facing_z[own]]; ++S.fo_past[facing_z[own]]; facing[own] = 0;
                        if (gt) std::fprintf(gt, "T %ld %d %d %.2f %.2f\n", k, static_cast<int>(own), static_cast<int>(c.team), c.pos.x.toDouble(), c.pos.y.toDouble()); }   // GAME_GOAL_TRACE: a take-on done
                }
            }

            if (k % 6 == 0) {
                for (std::uint8_t tm = 0; tm < 2; ++tm) ++S.ph[static_cast<int>(s.brain().phaseOf(tm))];
                ++S.ph_n;
                {   // PHASE AGREEMENT (12/03): ours / theirs as each man reads it, against his team's read
                    const auto ours = [](ai::Phase q) { return q == ai::Phase::InPossession || q == ai::Phase::AttackingTransition || q == ai::Phase::OurSetPiece; };
                    if (k == 0 || S.pa_min_at < 0 || k < S.pa_min_at) { S.pa_min_at = k; S.pa_since[0] = S.pa_since[1] = -1; S.pa_min_any[0] = S.pa_min_any[1] = false; }
                    if (k - S.pa_min_at >= 60L * core::kTickRate) {   // a team-minute closes
                        for (int tm = 0; tm < 2; ++tm) { ++S.pa_min_n; if (S.pa_min_any[tm]) ++S.pa_min_split; S.pa_min_any[tm] = false; }
                        S.pa_min_at = k;
                    }
                    for (std::uint8_t tm = 0; tm < 2; ++tm) {
                        const bool team_ours = ours(s.brain().phaseOf(tm));
                        bool all = true;
                        for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                            if (W.player(p2).team != tm || W.isKeeper(p2)) continue;
                            const bool agree = ours(s.brain().phaseOfPlayer(p2)) == team_ours;
                            ++S.pa_n; if (agree) ++S.pa_agree; else all = false;
                        }
                        ++S.pa_team_n;
                        if (all) {
                            ++S.pa_team_all;
                            if (S.pa_since[tm] >= 0) { S.pa_split_s.push_back((k - S.pa_since[tm]) / static_cast<double>(core::kTickRate)); S.pa_since[tm] = -1; }
                        } else {
                            S.pa_min_any[tm] = true;
                            if (S.pa_since[tm] < 0) S.pa_since[tm] = k;
                        }
                    }
                }
            }
            {   // §8.172: a high ball (rose past 4 m since last under 0.5 m) coming down through 2.4 m, in play (benchmarks_tracking_aerial.py)
                const double bz = b.pos.z.toDouble();
                const bool live = W.outStage() == 0 && W.restartTeam() == 0xFF;
                if (mk.on) { if (W.deflectedTick() < static_cast<std::uint64_t>(std::max(0L, last_kick_k))) mk.peak = std::max(mk.peak, bz);   // §8.340: its height as kicked — not the pop off their man
                             if (!live) mk.on = false; }
                const long kk = static_cast<long>(k);
                for (std::size_t i = 0; i < hb_p.size();) {
                    const bool lost = W.lastTouchTeam() == (hb_p[i].po ^ 1);
                    if (lost || kk - hb_p[i].k >= 90) { if (lost) ++S.hb_lost[hb_p[i].z]; hb_p.erase(hb_p.begin() + static_cast<long>(i)); } else ++i;
                }
                if (!live) lb_live0 = -1; else if (lb_live0 < 0) lb_live0 = kk;   // §8.317: in play since
                for (std::size_t i = 0; i < lb_p.size();) {
                    const bool lost = W.lastTouchTeam() == (lb_p[i].team ^ 1);
                    if (lost || kk - lb_p[i].k >= 90) { if (lost) { ++S.lb_lost[lb_p[i].band]; ++S.lb_lost[3]; } lb_p.erase(lb_p.begin() + static_cast<long>(i)); } else ++i;
                }
                if (!live || bz < 0.5) hb_rose = false;
                if (live && bz < 0.5) { hl_k = kk; for (std::uint8_t j = 0; j < N && j < 32; ++j) { hl_x[j] = W.player(j).pos.x.toDouble(); hl_y[j] = W.player(j).pos.y.toDouble(); } }   // §8.185 the launch
                if (!live) { hl_k = -1; hl_f.clear(); }   // a dead ball: no launch (a throw-in is never launched from the ground)
                {   // §8.185 LOFT FLIGHT v benchmarks_tracking_loft.py: off the ground, past 4 m, to its landing or a touch
                    const double bx3 = b.pos.x.toDouble(), by3 = b.pos.y.toDouble();
                    auto close = [&](bool touched) {
                        if (lf.pk >= 1.8) {   // §8.259 CHIP HEIGHT v benchmarks_tracking_chip.py: every flight past 1.8 m
                            const double c = std::hypot(lf.lx - lf.x0, lf.ly - lf.y0);
                            const int ci = c < 5 ? -1 : c < 10 ? 0 : c < 20 ? 1 : c < 30 ? 2 : c < 40 ? 3 : c < 50 ? 4 : c < 70 ? 5 : -1;
                            if (ci >= 0) { ++S.ch_n[ci]; ++S.ch_p[ci][lf.pk < 2.5 ? 0 : lf.pk < 4 ? 1 : lf.pk < 6 ? 2 : 3]; S.ch_pk[ci].push_back(lf.pk);
                                           if (!touched) { const double tl = (kk - lf.k0) / 30.0; S.ch_ld[ci].push_back(tl); if (tl > 0.3) S.ch_hr[ci].push_back(lf.pk / (9.81 * tl * tl / 8)); } }
                        }
                        if (lf.pk >= 4.0) {
                            const double c = std::hypot(lf.lx - lf.x0, lf.ly - lf.y0);
                            int bi = c < 10 ? -1 : c < 20 ? 0 : c < 30 ? 1 : c < 40 ? 2 : c < 50 ? 3 : c < 70 ? 4 : -1;
                            if (bi >= 0) { ++S.lfw_n[bi][lf.what];   // §8.256 by what launched it
                                ++S.lf_n[bi]; S.lf_ang[bi].push_back(lf.ang); S.lf_pk[bi].push_back(lf.pk); S.lf_v[bi].push_back(lf.v);
                                if (lf.down >= 0) S.lf_dn[bi].push_back(lf.down); if (!touched) S.lf_ld[bi].push_back((kk - lf.k0) / 30.0); }
                        }
                        lf.on = false;
                    };
                    if (!live) lf.on = false;
                    else if (!lf.on) {
                        if (lf.lz < 0.5 && bz >= 0.5 && !b.owner && W.restartTeam() == 0xFF) {
                            lf.on = true; lf.k0 = kk - 1; lf.x0 = lf.lx; lf.y0 = lf.ly; lf.pk = bz; lf.down = -1; lf.kicker = b.last_kicker;
                            {   // §8.256: what launched it — the last kick (within 0.2 s) by its why, else a header / deflection / touch
                                const bool kicked = static_cast<long>(kk) - last_kick_k <= 6;
                                const int wy = last_kick_why;
                                lf.what = !kicked ? 5 : wy == static_cast<int>(ai::Why::Clear) ? 1 : (wy == static_cast<int>(ai::Why::KeeperPunt) || (b.last_kicker < N && W.isKeeper(b.last_kicker))) ? 2
                                        : wy == static_cast<int>(ai::Why::Cross) ? 3 : wy == static_cast<int>(ai::Why::Pass) || wy == static_cast<int>(ai::Why::InBehind) || wy == static_cast<int>(ai::Why::IntoSpace) ? 0 : 4;
                            }
                            const double vx = b.vel.x.toDouble(), vy = b.vel.y.toDouble(), vz = b.vel.z.toDouble(), vh = std::hypot(vx, vy);
                            lf.ang = std::atan2(vz, std::max(0.1, vh)) * 57.29578; lf.v = std::hypot(vh, vz);
                        }
                    } else if (b.owner || b.last_kicker != lf.kicker) close(true);
                    else {
                        lf.pk = std::max(lf.pk, bz);
                        if (lf.down < 0 && b.vel.z.raw < 0 && bz <= 2.4) {
                            lf.down = (kk - lf.k0) / 30.0;
                            // §8.317 LONG BALL FROM THE BACK (benchmarks_tracking_longball.py): high, launched within 35 m of the kicker's
                            // goal with the ball in play 2 s+, not by a keeper, 30 m+ from the launch to here
                            const double carry = std::hypot(bx3 - lf.x0, by3 - lf.y0);
                            if (lf.pk >= 4.0 && carry >= 30 && lf.kicker < N && !W.isKeeper(lf.kicker) && lb_live0 >= 0 && lf.k0 - lb_live0 >= 60 && hl_k >= 0) {
                                const int tm = W.player(lf.kicker).team; const double sg = tm == 0 ? 1.0 : -1.0;
                                if (hx + lf.x0 * sg < 35) {
                                    int pa = -1, pd = -1; double da = 99, dd = 99, c[4] = {};
                                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                        if (W.isKeeper(j)) continue;
                                        const bool ours = W.player(j).team == tm;
                                        const double d = std::hypot(W.player(j).pos.x.toDouble() - bx3, W.player(j).pos.y.toDouble() - by3), d0 = std::hypot(hl_x[j] - bx3, hl_y[j] - by3);
                                        if (ours) { if (d < da) { da = d; pa = j; } } else if (d < dd) { dd = d; pd = j; }
                                        if (d0 < 10) ++c[ours ? 0 : 1]; if (d < 10) ++c[ours ? 2 : 3];
                                    }
                                    const int band = carry < 40 ? 0 : carry < 50 ? 1 : 2;
                                    int m0 = -1; double m0d = 1e9;   // the kicker's-side man nearest the drop at the launch (3 m+ off the ball then)
                                    for (std::uint8_t j = 0; j < N && j < 32; ++j) if (!W.isKeeper(j) && W.player(j).team == tm && std::hypot(hl_x[j] - lf.x0, hl_y[j] - lf.y0) >= 3) {
                                        const double d0 = std::hypot(hl_x[j] - bx3, hl_y[j] - by3); if (d0 < m0d) { m0d = d0; m0 = j; } }
                                    for (int bi : {band, 3}) {
                                        ++S.lb_n[bi]; S.lb_a[bi].push_back(da); S.lb_d[bi].push_back(dd); S.lb_o2[bi] += dd < 2; S.lb_both[bi] += da < 2 && dd < 2; S.lb_none[bi] += da >= 3 && dd >= 3;
                                        if (pa >= 0) S.lb_la[bi].push_back(std::hypot(hl_x[pa] - bx3, hl_y[pa] - by3)); if (pd >= 0) S.lb_ld[bi].push_back(std::hypot(hl_x[pd] - bx3, hl_y[pd] - by3));
                                        for (int q = 0; q < 4; ++q) S.lb_c[bi][q] += c[q];
                                        if (m0 >= 0) { S.lb_od[bi].push_back(m0d); S.lb_ox[bi].push_back((bx3 - hl_x[m0]) * sg); S.lb_oy[bi].push_back(std::fabs(by3 - hl_y[m0])); }
                                        S.lb_own[bi].push_back(hx + bx3 * sg); S.lb_ay[bi].push_back(std::fabs(by3)); S.lb_fl[bi].push_back(lf.down);
                                    }
                                    lb_p.push_back(LbP{kk, tm, band});
                                }
                            }
                        }
                        if (bz < 0.5) { lf.lx = bx3; lf.ly = by3; close(false); }
                    }
                    if (lf.on) { lf.lx = bx3; lf.ly = by3; }
                    lf.lz = bz; if (!lf.on) { lf.lx = bx3; lf.ly = by3; }
                }
                if (live && bz < 0.5) hl_f.clear();
                else if (live && hl_k >= 0 && (kk - hl_k) % 6 == 0 && hl_f.size() < 40) {
                    HlF f{}; f.k = kk;
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                        const auto& pj = W.player(j); f.x[j] = static_cast<float>(pj.pos.x.toDouble()); f.y[j] = static_cast<float>(pj.pos.y.toDouble());
                        f.tx[j] = static_cast<float>(s.lastOrders()[j].target.x.toDouble()); f.ty[j] = static_cast<float>(s.lastOrders()[j].target.y.toDouble());
                        f.v[j] = static_cast<float>(std::hypot(pj.vel.x.toDouble(), pj.vel.y.toDouble()));
                        const int w = static_cast<int>(s.lastOrders()[j].why); f.why[j] = static_cast<std::uint8_t>(w < ai::kWhyCount ? w : ai::kWhyCount);
                        { const auto& bk = s.brain().block(); const std::uint8_t tj = W.player(j).team; f.bj[j] = bk.contester(tj) == j ? 1 : bk.chaser(tj) == j ? 2 : bk.presser(tj) == j ? (bk.pressFlight(tj) ? 3 : 4) : 0; }
                    }
                    for (int t2 = 0; t2 < 2; ++t2) { const auto at = s.brain().block().contestAt(static_cast<std::uint8_t>(t2)); f.cax[t2] = static_cast<float>(at.x.toDouble()); f.cay[t2] = static_cast<float>(at.y.toDouble()); }
                    hl_f.push_back(f);
                }
                if (live && bz > 4.0) hb_rose = true;
                if (live && hb_rose && hb_pz > 2.4 && bz <= 2.4 && W.lastTouchTeam() <= 1) {
                    hb_rose = false;
                    const int po = W.lastTouchTeam();
                    const double bx2 = b.pos.x.toDouble(), by2 = b.pos.y.toDouble();
                    double na = 99, nd = 99;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.isKeeper(j)) continue;
                        const double dd = std::hypot(W.player(j).pos.x.toDouble() - bx2, W.player(j).pos.y.toDouble() - by2);
                        if (W.player(j).team == po) na = std::min(na, dd); else nd = std::min(nd, dd);
                    }
                    const double own = hx + bx2 * (po == 0 ? 1.0 : -1.0);   // m off the kicker's own goal
                    const int z = own < 35 ? 0 : own < 70 ? 1 : 2;
                    ++S.hb_n[z]; S.hb_a[z].push_back(na); S.hb_d[z].push_back(nd);
                    {   // what it was: the kicker's order if his side's last kick was within 4 s, else a header / deflection
                        const bool kicked = last_kick_team == po && static_cast<long>(k) - last_kick_k < 120;
                        ++S.hb_why[z][kicked ? last_kick_why : ai::kWhyCount];
                        if (kicked) S.hb_from[z].push_back(last_kick_own);
                    }
                    {   // the other side's chaser then: his metres off the ball and his target's; and his metres off it at the kick
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != po && !W.isKeeper(j) && s.lastOrders()[j].why == ai::Why::Chase) {
                            ++S.hb_c[z];
                            S.hb_cd[z].push_back(std::hypot(W.player(j).pos.x.toDouble() - bx2, W.player(j).pos.y.toDouble() - by2));
                            S.hb_ct[z].push_back(std::hypot(s.lastOrders()[j].target.x.toDouble() - bx2, s.lastOrders()[j].target.y.toDouble() - by2));
                            S.hb_cv[z].push_back(std::hypot(W.player(j).vel.x.toDouble(), W.player(j).vel.y.toDouble()));
                            break;
                        }
                    }
                    {   // §8.174: the other side's nearest outfielder at the drop — his job and metres off it; and the man of the
                        // kicker's side nearest the ball: is he marked, and how far is his marker
                        int jn = -1, ja = -1; double dn = 1e9, da = 1e9;
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.isKeeper(j)) continue;
                            const double dd = std::hypot(W.player(j).pos.x.toDouble() - bx2, W.player(j).pos.y.toDouble() - by2);
                            if (W.player(j).team != po && dd < dn) { dn = dd; jn = j; }
                            if (W.player(j).team == po && dd < da) { da = dd; ja = j; }
                        }
                        if (jn >= 0 && ja >= 0 && hl_k >= 0 && jn < 32 && ja < 32) {   // §8.185 AT THE LAUNCH
                            const double d0 = std::hypot(hl_x[jn] - bx2, hl_y[jn] - by2), t0 = (kk - hl_k) / 30.0;
                            S.hl_d[z].push_back(d0); S.hl_a[z].push_back(std::hypot(hl_x[ja] - bx2, hl_y[ja] - by2));
                            S.hl_da[z].push_back(std::hypot(hl_x[jn] - hl_x[ja], hl_y[jn] - hl_y[ja])); S.hl_t[z].push_back(t0);
                            S.hl_v[z].push_back((d0 - dn) / std::max(0.2, t0));
                            for (const auto& f : hl_f) {   // §8.185 the defender through the flight, 0.5 s bins since the launch
                                const int bi = std::min(7, static_cast<int>((f.k - hl_k) / 15));
                                ++S.hf_n[z][bi]; ++S.hf_w[z][bi][f.why[jn]]; ++S.hf_bj[z][bi][f.bj[jn] < 5 ? f.bj[jn] : 0];
                                S.hf_d[z][bi].push_back(std::hypot(f.x[jn] - bx2, f.y[jn] - by2)); S.hf_t[z][bi].push_back(std::hypot(f.tx[jn] - bx2, f.ty[jn] - by2)); S.hf_v[z][bi].push_back(f.v[jn]);
                                if (f.why[jn] == static_cast<int>(ai::Why::Chase)) { S.hf_cd[z][bi].push_back(std::hypot(f.x[jn] - bx2, f.y[jn] - by2)); S.hf_cv[z][bi].push_back(f.v[jn]); }
                            }
                            if (!hl_f.empty()) {
                                ++S.hf_all[z]; double c0 = -1;
                                for (const auto& f : hl_f) if (f.why[jn] == static_cast<int>(ai::Why::Chase)) { c0 = (f.k - hl_k) / 30.0; break; }
                                if (c0 < 0) ++S.hf_never[z]; else S.hf_c0[z].push_back(c0);
                                // §8.258 WHO CONTESTS, 0.5 s after the launch: the nearest at the drop / another man / nobody;
                                // for another: his m off the drop then and at the drop, the nearest's then, the contest spot off the drop
                                const auto& f1 = hl_f[std::min<size_t>(hl_f.size() - 1, 2)];
                                const int td = 1 - po; int cj = -1;
                                for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == td && f1.bj[j] == 1) cj = j;
                                ++S.wc_n[z];
                                if (cj == jn) ++S.wc_me[z];
                                else if (cj < 0) { ++S.wc_none[z]; ++S.wc_nbj[z][f1.bj[jn] < 5 ? f1.bj[jn] : 0];
                                    for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == td && f1.bj[j] == 2 && W.isKeeper(j)) ++S.wc_kc[z];
                                    if (W.lastTouchTeam() == td) ++S.wc_ta[z]; }
                                else {
                                    ++S.wc_ow[z][f1.why[cj]]; { const int w = static_cast<int>(s.lastOrders()[cj].why); ++S.wc_owd[z][w < ai::kWhyCount ? w : ai::kWhyCount]; }
                                    S.wc_od1[z].push_back(std::hypot(f1.x[cj] - bx2, f1.y[cj] - by2));
                                    S.wc_odn[z].push_back(std::hypot(W.player(static_cast<std::uint8_t>(cj)).pos.x.toDouble() - bx2, W.player(static_cast<std::uint8_t>(cj)).pos.y.toDouble() - by2));
                                    S.wc_nd1[z].push_back(std::hypot(f1.x[jn] - bx2, f1.y[jn] - by2));
                                    S.wc_ca[z].push_back(std::hypot(f1.cax[td] - bx2, f1.cay[td] - by2));
                                    S.wc_cn[z].push_back(std::hypot(f1.cax[td] - f1.x[jn], f1.cay[td] - f1.y[jn]));
                                    S.wc_cc[z].push_back(std::hypot(f1.cax[td] - f1.x[cj], f1.cay[td] - f1.y[cj]));
                                }
                            }
                        }
                        if (jn >= 0) { const int w = static_cast<int>(s.lastOrders()[jn].why); if (w < ai::kWhyCount) { ++S.hn_why[z][w]; S.hn_d[z][w].push_back(dn); } }
                        if (ja >= 0) {
                            ++S.hm_n[z];
                            for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != po && s.lastOrders()[j].why == ai::Why::Mark && s.lastOrders()[j].other == ja) {
                                ++S.hm_on[z]; S.hm_d[z].push_back(std::hypot(W.player(j).pos.x.toDouble() - W.player(ja).pos.x.toDouble(), W.player(j).pos.y.toDouble() - W.player(ja).pos.y.toDouble()));
                            }
                        }
                    }
                    if (na < 2 && nd < 2) ++S.hb_both[z];
                    if (nd < 2) ++S.hb_o2[z];
                    if (na >= 3 && nd >= 3) ++S.hb_none[z];
                    hb_p.push_back(HbP{kk, po, z});
                }
                hb_pz = bz;
            }
            for (int t = 0; t < 2; ++t) {   // §8.306: 1 header clear, 2 header pass, 3 body block, 10+why a kick by its order
                if (W.headersClear(t) != lt_hc[t]) { lt_hc[t] = W.headersClear(t); lt_kind[t] = 1; }
                if (W.headersPass(t) != lt_hp[t]) { lt_hp[t] = W.headersPass(t); lt_kind[t] = 2; }
                if (W.bodyBlocks(t) != lt_bb[t]) { lt_bb[t] = W.bodyBlocks(t); lt_kind[t] = 3; }
            }
            if (before && !b.owner && b.last_kicker == *before) lt_kind[W.player(*before).team & 1] = 10 + static_cast<int>(s.lastOrders()[*before].why);
            if (W.lastTouchTeam() <= 1 && W.lastTouchTeam() != rc_team && rc_team >= 0) rc_prev = lt_kind[rc_team & 1];
            if (W.lastTouchTeam() <= 1 && W.lastTouchTeam() != rc_team) { rc_team = W.lastTouchTeam(); rc_k = static_cast<long>(k); rc_bx = W.ball().pos.x.toDouble(); rc_by = W.ball().pos.y.toDouble(); }
            if (W.outStage() != 0 || W.restartTeam() != 0xFF) dead_last = static_cast<long>(k);   // §8.162
            // ── 5 Hz, in play, the last team on the ball (as DFL flags it) ──
            // §8.359: a free kick's taker standing on it is not play yet — DFL (and the Laws) have the ball in play when it is kicked
            if (k % 6 != 0 || W.outStage() != 0 || W.restartTeam() != 0xFF || W.lastTouchTeam() > 1 || (b.owner && W.freeKickSpell(*b.owner))) continue;
            const int a = W.lastTouchTeam(), dteam = a ^ 1;
            {   // §8.217 THE PASS IN FLIGHT: keep the frame; read at the match's end (benchmarks_tracking_flight.py)
                FlF f; f.k = static_cast<long>(k); f.bx = static_cast<float>(b.pos.x.toDouble()); f.by = static_cast<float>(b.pos.y.toDouble()); f.bz = static_cast<float>(b.pos.z.toDouble()); f.a = a;
                for (std::uint8_t j = 0; j < N && j < 32; ++j) { f.x[j] = static_cast<float>(W.player(j).pos.x.toDouble()); f.y[j] = static_cast<float>(W.player(j).pos.y.toDouble());
                    f.tx[j] = static_cast<float>(s.lastOrders()[j].target.x.toDouble()); f.why[j] = static_cast<unsigned char>(s.lastOrders()[j].why);
                    f.rd[j] = static_cast<unsigned char>(s.brain().phaseOfPlayer(j)); }   // §8.327; rd 12/04 his own phase read (TURN DIAG)
                fl_f.push_back(f);
            }
            {   // §8.204 POSSESSION WIDTH (benchmarks_tracking_posswidth.py): the side on it, each role's pair across / deep
                const double sgw = a == 0 ? 1.0 : -1.0; const int bw = std::clamp(static_cast<int>((hx - b.pos.x.toDouble() * sgw) / 10.0), 0, 9);
                int pr[6][2], pn[6] = {};
                for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == a && !W.isKeeper(j)) { const int r = role(j); if (pn[r] < 2) pr[r][pn[r]] = j; ++pn[r]; }
                for (int r = 0; r < 6; ++r) if (pn[r] == 2) { const auto& P = W.player(static_cast<std::uint8_t>(pr[r][0])); const auto& Q = W.player(static_cast<std::uint8_t>(pr[r][1]));
                    S.pw_y[r][bw] += std::fabs(P.pos.y.toDouble() - Q.pos.y.toDouble()); S.pw_x[r][bw] += std::fabs(P.pos.x.toDouble() - Q.pos.x.toDouble()); ++S.pw_n[r][bw]; }
            }
            {   // §8.204 PRESS SHAPE (benchmarks_tracking_pressshape.py): their carrier within 2 m, ball 52 m+ off the line they attack
                const double sga = a == 0 ? 1.0 : -1.0, bx0 = b.pos.x.toDouble(), by0 = b.pos.y.toDouble();
                if (hx - bx0 * sga >= 52) {
                    int ci = -1; double cdm = 2.0;
                    for (std::uint8_t j = 0; j < N; ++j) { const auto& P = W.player(j); if (P.team != a || W.isKeeper(j)) continue;
                        const double dd = std::hypot(P.pos.x.toDouble() - bx0, P.pos.y.toDouble() - by0); if (dd < cdm) { cdm = dd; ci = j; } }
                    if (ci >= 0) {
                        S.ps_bl.push_back(hx - bx0 * sga);
                        const double cx = W.player(static_cast<std::uint8_t>(ci)).pos.x.toDouble(), cy = W.player(static_cast<std::uint8_t>(ci)).pos.y.toDouble();
                        int dj[32]; int nd = 0; int dst[32];
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == dteam && !W.isKeeper(j)) { dst[nd] = 2; dj[nd++] = j; }
                        auto px = [&](int j) { return W.player(static_cast<std::uint8_t>(j)).pos.x.toDouble(); };
                        auto py = [&](int j) { return W.player(static_cast<std::uint8_t>(j)).pos.y.toDouble(); };
                        for (std::uint8_t j = 0; j < N; ++j) {
                            const auto& P = W.player(j); if (P.team != a || W.isKeeper(j) || j == ci) continue;
                            const double ax = P.pos.x.toDouble(), ay = P.pos.y.toDouble(); const int ra = role(j);
                            double dmin = 1e9; int q = -1;
                            for (int u = 0; u < nd; ++u) { const double dd = std::hypot(px(dj[u]) - ax, py(dj[u]) - ay); if (dd < dmin) { dmin = dd; q = u; } }
                            if (q < 0) continue;
                            S.ps_nd[ra].push_back(dmin);
                            S.ps_cd[ra].push_back(std::hypot(ax - cx, ay - cy));
                            if (dmin < 3.0) { ++S.ps_a[ra][0]; ++S.ps_by[ra][role(static_cast<std::uint8_t>(dj[q]))]; dst[q] = 0; continue; }
                            const double lx = ax - cx, ly = ay - cy, ln = lx * lx + ly * ly; double bt0 = 9; int bq = -1;
                            for (int u = 0; u < nd && ln > 0; ++u) { const double t = ((px(dj[u]) - cx) * lx + (py(dj[u]) - cy) * ly) / ln;
                                if (t < 0.15 || t > 0.85) continue;
                                if (std::hypot(px(dj[u]) - cx - t * lx, py(dj[u]) - cy - t * ly) < 1.5 && t < bt0) { bt0 = t; bq = u; } }
                            if (bq >= 0) { ++S.ps_a[ra][1]; ++S.ps_by[ra][role(static_cast<std::uint8_t>(dj[bq]))]; dst[bq] = std::min(dst[bq], 1); }
                            else ++S.ps_a[ra][2];
                        }
                        const double sgd = dteam == 0 ? 1.0 : -1.0;   // our own line at -sgd * hx
                        {   // §8.216 FORWARDS ON THEIR CBS (benchmarks_tracking_fwdcb.py): by the carrier's role
                            const int cr = role(static_cast<std::uint8_t>(ci));
                            int cb[32]; int ncb = 0;
                            for (std::uint8_t j = 0; j < N; ++j) { const auto& P = W.player(j); if (P.team == a && !W.isKeeper(j) && j != ci && role(j) == 0) cb[ncb++] = j; }
                            if (ncb) {
                                for (int u = 0; u < nd; ++u) { const int rd = role(static_cast<std::uint8_t>(dj[u])); if (rd < 3) continue;
                                    double m = 1e9; for (int c = 0; c < ncb; ++c) m = std::min(m, std::hypot(px(dj[u]) - px(cb[c]), py(dj[u]) - py(cb[c])));
                                    const int k3 = rd == 5 ? 0 : rd == 3 ? 1 : 2;
                                    if (k3 == 0) ++S.fc_why[cr][static_cast<int>(s.lastOrders()[dj[u]].why)];   // what our ST is doing
                                    S.fc_d[cr][k3][0].push_back(m); S.fc_d[cr][k3][1].push_back(std::hypot(px(dj[u]) - bx0, py(dj[u]) - by0)); S.fc_d[cr][k3][2].push_back(hx + px(dj[u]) * sgd); }
                                for (int c = 0; c < ncb; ++c) { double m = 1e9; for (int u = 0; u < nd; ++u) m = std::min(m, std::hypot(px(dj[u]) - px(cb[c]), py(dj[u]) - py(cb[c])));
                                    S.fc_cb[cr].push_back(m); if (m < 3.0) ++S.fc_cb3[cr]; S.fc_bl[cr].push_back(hx + bx0 * sgd); }
                            }
                        }
                        for (int u = 0; u < nd; ++u) {
                            if (dst[u]) for (std::uint8_t j = 0; j < N; ++j) { const auto& P = W.player(j);
                                if (P.team == a && !W.isKeeper(j) && j != ci && std::hypot(P.pos.x.toDouble() - px(dj[u]), P.pos.y.toDouble() - py(dj[u])) < 3.0) { dst[u] = 0; break; } }
                            const int rd = role(static_cast<std::uint8_t>(dj[u]));
                            ++S.ps_d[rd][dst[u]]; S.ps_db[rd].push_back(std::hypot(px(dj[u]) - bx0, py(dj[u]) - by0)); S.ps_dl[rd].push_back(hx + px(dj[u]) * sgd);
                        }
                    }
                }
            }
            {   // §8.203 WHERE THE BALL LIVES (benchmarks_tracking_balltime.py): last touch's side, ball m off the line it attacks
                const long kk = static_cast<long>(k);
                const double sgb = a == 0 ? 1.0 : -1.0, tlb = hx - b.pos.x.toDouble() * sgb;
                const int band = tlb < 18 ? 0 : tlb < 35 ? 1 : tlb < 52 ? 2 : tlb < 70 ? 3 : 4;
                const bool cont = bt_prev == kk - 6; bt_prev = kk;
                ++S.bt_t[band];
                if (bt_side >= 0 && cont && bt_side == a && bt_band == band) ++bt_n;
                else {
                    if (bt_side >= 0) { const int e = !cont ? 3 : bt_side != a ? 2 : band < bt_band ? 0 : 1; ++S.bt_e[bt_band][e]; S.bt_len[bt_band].push_back(bt_n / 5.0); }
                    bt_side = a; bt_band = band; bt_n = 1;
                }
            }
            {   // §8.202 ON THE BALL (benchmarks_tracking_shut.py): runs of the same man nearest within 1.5 m, 2+ frames; options = mates 5 m+ the crude race calls ours
                const long kk = static_cast<long>(k);
                auto optsOf = [&](int pid) {
                    const int tm = W.player(static_cast<std::uint8_t>(pid)).team; const double px = W.player(static_cast<std::uint8_t>(pid)).pos.x.toDouble(), py = W.player(static_cast<std::uint8_t>(pid)).pos.y.toDouble();
                    int n = 0;
                    for (std::uint8_t q = 0; q < N; ++q) {
                        if (static_cast<int>(q) == pid || W.player(q).team != tm || W.isKeeper(q)) continue;
                        const double tx = W.player(q).pos.x.toDouble(), ty = W.player(q).pos.y.toDouble(), L = std::hypot(tx - px, ty - py);
                        if (L < 5) continue;
                        const double ux = (tx - px) / L, uy = (ty - py) / L; bool tf = false;
                        for (double sd = 2.0; sd <= L + 1e-9 && !tf; sd += 0.5) {
                            const double qx = px + ux * sd, qy = py + uy * sd, tb = sd / 11.0, tr = 0.3 + std::max(0.0, std::hypot(tx - qx, ty - qy) - 0.5) / 7.0;
                            for (std::uint8_t j = 0; j < N && !tf; ++j) if (W.player(j).team != tm) {
                                const double to = 0.3 + std::max(0.0, std::hypot(W.player(j).pos.x.toDouble() - qx, W.player(j).pos.y.toDouble() - qy) - 0.5) / 7.0;
                                tf = to < tb && to < tr;
                            }
                        }
                        n += tf ? 0 : 1;
                    }
                    return n; };
                auto record = [&](const ShSp& r, int e) {
                    const int bq = std::min(3, r.o0); ++S.ob_n[bq]; ++S.ob_e[bq][e]; ++S.ob_z[r.z]; ++S.ob_zo[r.z][bq]; ++S.ob_ze[r.z][e];
                    S.ob_d[bq].push_back((r.k1 - r.k0) / 30.0); S.ob_c[bq].push_back(std::hypot(r.x1 - r.x0, r.y1 - r.y0)); S.ob_o1[bq].push_back(r.o1); };
                const bool cont = sh_prev == kk - 6; sh_prev = kk;
                if (!cont) {   // dead ball or gap: what was open goes dead
                    if (sh_pend.pid >= 0) record(sh_pend, 2);
                    if (sh_run.pid >= 0 && sh_run.n >= 2 && !W.isKeeper(static_cast<std::uint8_t>(sh_run.pid))) record(sh_run, 2);
                    sh_pend = ShSp{}; sh_run = ShSp{};
                }
                int best = -1; double bd = 1.5;
                if (b.pos.z.toDouble() <= 1.5)
                    for (std::uint8_t j = 0; j < N; ++j) { const double d = std::hypot(W.player(j).pos.x.toDouble() - b.pos.x.toDouble(), W.player(j).pos.y.toDouble() - b.pos.y.toDouble()); if (d <= bd) { bd = d; best = j; } }
                if (best >= 0 && best == sh_run.pid) {
                    ++sh_run.n; sh_run.k1 = kk; sh_run.x1 = b.pos.x.toDouble(); sh_run.y1 = b.pos.y.toDouble(); sh_run.o1 = optsOf(best);
                    if (sh_run.n == 2 && !W.isKeeper(static_cast<std::uint8_t>(best))) {   // §8.205 the run is real: commit its RACE OPTIONS
                        ++S.rx_sp[ro_z];
                        for (const auto& m : ro_stage) { if (m.r < 0 || m.r > 5) continue; const int ix[2] = {m.r, m.b};
                            for (int kd = 0; kd < 2; ++kd) { ++S.rx_n[ro_z][kd][ix[kd]]; S.rx_f[ro_z][kd][ix[kd]] += m.fr; if (!m.fr) S.rx_m[ro_z][kd][ix[kd]].push_back(m.m); }
                            S.rx_nd[ro_z][m.fr].push_back(m.nd); }
                    }
                    if (sh_run.n == 2 && sh_pend.pid >= 0) {   // a new man's run is real: it ends the pending one
                        if (sh_pend.pid != best) record(sh_pend, W.player(static_cast<std::uint8_t>(best)).team == sh_pend.team ? 0 : 1);
                        sh_pend = ShSp{};
                    }
                } else {
                    if (sh_run.pid >= 0 && sh_run.n >= 2 && !W.isKeeper(static_cast<std::uint8_t>(sh_run.pid))) { if (sh_pend.pid >= 0) record(sh_pend, 2); sh_pend = sh_run; }
                    sh_run = ShSp{};
                    if (best >= 0) { sh_run.pid = best; sh_run.team = W.player(static_cast<std::uint8_t>(best)).team; sh_run.n = 1; sh_run.k0 = sh_run.k1 = kk;
                        sh_run.x0 = sh_run.x1 = b.pos.x.toDouble(); sh_run.y0 = sh_run.y1 = b.pos.y.toDouble(); sh_run.o0 = sh_run.o1 = optsOf(best);
                        { const double tlz = hx - b.pos.x.toDouble() * (sh_run.team == 0 ? 1.0 : -1.0); sh_run.z = tlz < 18 ? 0 : tlz < 35 ? 1 : tlz < 52 ? 2 : tlz < 70 ? 3 : 4; }
                        {   // §8.205 RACE OPTIONS (benchmarks_tracking_raceopts.py): every mate 5 m+, the crude race's margin, staged until the run is 2 frames
                            ro_stage.clear(); ro_z = sh_run.z <= 1 ? 0 : sh_run.z == 2 ? 1 : 2;
                            const int tm = sh_run.team; const double px = W.player(static_cast<std::uint8_t>(best)).pos.x.toDouble(), py = W.player(static_cast<std::uint8_t>(best)).pos.y.toDouble();
                            for (std::uint8_t q = 0; q < N; ++q) {
                                if (static_cast<int>(q) == best || W.player(q).team != tm || W.isKeeper(q)) continue;
                                const double tx = W.player(q).pos.x.toDouble(), ty = W.player(q).pos.y.toDouble(), L = std::hypot(tx - px, ty - py);
                                if (L < 5) continue;
                                const double ux = (tx - px) / L, uy = (ty - py) / L; double mg = -9, nd = 1e9;
                                for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != tm) nd = std::min(nd, std::hypot(W.player(j).pos.x.toDouble() - tx, W.player(j).pos.y.toDouble() - ty));
                                for (double sd = 2.0; sd <= L + 1e-9; sd += 0.5) {
                                    const double qx = px + ux * sd, qy = py + uy * sd, tb = sd / 11.0, tr = 0.3 + std::max(0.0, std::hypot(tx - qx, ty - qy) - 0.5) / 7.0;
                                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != tm)
                                        mg = std::max(mg, std::min(tb, tr) - (0.3 + std::max(0.0, std::hypot(W.player(j).pos.x.toDouble() - qx, W.player(j).pos.y.toDouble() - qy) - 0.5) / 7.0));
                                }
                                ro_stage.push_back(RoM{role(q), L < 10 ? 0 : L < 20 ? 1 : L < 30 ? 2 : 3, mg <= 0, mg, nd});
                            }
                        } }
                }
            }
            {   // §8.198 CONTROL SPELLS (benchmarks_tracking_rewin.py): nearest within 1.5 m, ball under 1.5 m, two 5 Hz frames running
                const long kk = static_cast<long>(k);
                if (ct_prev != kk - 6) { ct_side = -1; ct_cand = -1; ct_won = -1; }
                ct_prev = kk;
                int best = -1; double bd = 1.5;
                if (b.pos.z.toDouble() <= 1.5)
                    for (std::uint8_t j = 0; j < N; ++j) { const double d = std::hypot(W.player(j).pos.x.toDouble() - b.pos.x.toDouble(), W.player(j).pos.y.toDouble() - b.pos.y.toDouble()); if (d <= bd) { bd = d; best = j; } }
                if (best >= 0 && best == ct_cand) {
                    const int tm = W.player(static_cast<std::uint8_t>(best)).team;
                    if (ct_side < 0) { ct_side = tm; ct_since = ct_ck; }
                    else if (tm != ct_side) {
                        const double age = (ct_ck - ct_since) / 30.0;
                        ++S.ct_loss[age < 3 ? 0 : age < 6 ? 1 : 2];
                        if (std::getenv("GAME_CTRL_TRACE")) std::fprintf(stderr, "CTRL_TRACE lt=%d new=%d age=%.1f d=%.2f bv=%.1f why=%d owner=%d carrierd=%.2f z=%.2f\n", W.lastTouchTeam(), tm, age, bd, std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()), static_cast<int>(s.lastOrders()[best].why), static_cast<int>(W.lastTouchTeam() == tm), [&]{ double m = 99; for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != tm) m = std::min(m, std::hypot(W.player(j).pos.x.toDouble() - b.pos.x.toDouble(), W.player(j).pos.y.toDouble() - b.pos.y.toDouble())); return m; }(), b.pos.z.toDouble());
                        if (ct_won >= 0 && (ct_ck - ct_won) / 30.0 < 3) ++S.ct_back;
                        ct_won = age >= 1 ? ct_ck : -1; if (age >= 1) ++S.ct_win;
                        ct_side = tm; ct_since = ct_ck;
                    }
                }
                if (best < 0) ct_cand = -1; else if (best != ct_cand) { ct_cand = best; ct_ck = kk; }
            }
            {   // §8.186 GOAL-SIDE (benchmarks_tracking_goalside.py): ball under 7 m/s within 30 m of their goal centre
                const double gx = dteam == 0 ? -hx : hx, bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                const double db = std::hypot(gx - bx, by);
                if (db < 30 && std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()) < 7) {
                    const int bb = db < 12 ? 0 : db < 18 ? 1 : db < 25 ? 2 : 3;
                    int g = 0, dl = 0, bxn = 0; double deep = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.player(j).team != dteam || W.isKeeper(j)) continue;
                        const double px = W.player(j).pos.x.toDouble(), py = W.player(j).pos.y.toDouble();
                        if (std::hypot(gx - px, py) < db) ++g;
                        if (std::fabs(gx - px) < std::fabs(gx - bx)) { ++dl; S.gsd_ay[bb].push_back(std::fabs(py - by)); }
                        if (std::fabs(gx - px) < 16.5 && std::fabs(py) < 20.16) ++bxn;
                        deep = std::min(deep, std::fabs(gx - px));
                    }
                    {   // §8.292: the same counts by where each is told to go (his order's target), and what the men outside the box are doing
                        int tb = 0, tg = 0;
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.player(j).team != dteam || W.isKeeper(j)) continue;
                            const auto& lo = s.lastOrders()[j];
                            const double tx = lo.target.x.toDouble(), ty = lo.target.y.toDouble();
                            if (std::fabs(gx - tx) < 16.5 && std::fabs(ty) < 20.16) ++tb;
                            if (std::hypot(gx - tx, ty) < db) ++tg;
                            const double px = W.player(j).pos.x.toDouble(), py = W.player(j).pos.y.toDouble();
                            if (!(std::fabs(gx - px) < 16.5 && std::fabs(py) < 20.16)) { ++S.gsd_on[bb]; ++S.gsd_ow[bb][std::min(static_cast<int>(lo.why), ai::kWhyCount)]; }
                        }
                        S.gsd_tbox[bb].push_back(tb); S.gsd_tg[bb].push_back(tg);
                        const double bxl = std::fabs(gx - bx), bay = std::fabs(by);
                        if (bxl < 35) {
                            const int cx = bxl < 16.5 ? 0 : bxl < 25 ? 1 : 2, cy = bay < 9.16 ? 0 : bay < 20.16 ? 1 : 2;
                            ++S.gc_n[cx][cy]; S.gc_g[cx][cy] += g; S.gc_box[cx][cy] += bxn; S.gc_dl[cx][cy] += dl; S.gc_tg[cx][cy] += tg; S.gc_tbox[cx][cy] += tb;
                        }
                    }
                    if (std::getenv("GAME_GS_TRACE") && (bb == 0 || std::getenv("GAME_GS_TRACE")[0] == 'a')) {   // §8.186: who is where (=all: every band)
                        const double sg3 = dteam == 0 ? -1.0 : 1.0;   // + toward their (dteam's) goal line
                        std::fprintf(stderr, "gs m%d k%ld ball %.1f,%.1f v %.1f owner %d since %.1fs g %d |", m, static_cast<long>(k), hx - bx * sg3, by,
                                     std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble()), b.owner ? static_cast<int>(*b.owner) : -1, (static_cast<long>(k) - rc_k) / 30.0, g);
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.player(j).team != dteam) continue;
                            const auto& lo = s.lastOrders()[j];
                            const double tx = lo.target.x.toDouble() - W.player(j).pos.x.toDouble(), ty = lo.target.y.toDouble() - W.player(j).pos.y.toDouble(), tl = std::max(1e-6, std::hypot(tx, ty));
                            const double vx = W.player(j).vel.x.toDouble(), vy = W.player(j).vel.y.toDouble();
                            std::fprintf(stderr, " %s%d:%.1f,%.1f>%.1f,%.1f@%.1f/%.1f/%.1f %s", W.isKeeper(j) ? "GK" : "", role(j), hx - W.player(j).pos.x.toDouble() * sg3, W.player(j).pos.y.toDouble(),
                                         hx - lo.target.x.toDouble() * sg3, lo.target.y.toDouble(), std::hypot(vx, vy), (vx * tx + vy * ty) / tl,
                                         std::hypot(lo.move.move.x.toDouble(), lo.move.move.y.toDouble()) * W.player(j).max_speed.toDouble(), ai::kWhyNames[static_cast<int>(lo.why)]);
                        }
                        std::fprintf(stderr, "\n");
                    }
                    ++S.gsd_n[bb]; S.gsd_g[bb].push_back(g); S.gsd_deep[bb].push_back(std::fabs(gx - bx) - deep); S.gsd_dl[bb].push_back(dl); S.gsd_box[bb].push_back(bxn); S.gsd_by[bb].push_back(std::fabs(by));
                    ++S.gsd_k[bb][g == 0 ? 0 : g <= 2 ? 1 : g <= 4 ? 2 : 3];
                }
            }
            {   // §8.173 MARKING, EVERY FRAME (benchmarks_tracking_markers.py): each attacker's nearest defender; each CB/FB/DM's nearest attacker
                const int st = (static_cast<long>(k) - rc_k) >= 180 ? 1 : 0;
                const double ds = dteam == 0 ? 1.0 : -1.0, gx = -ds * hx, bx3 = b.pos.x.toDouble(), by3 = b.pos.y.toDouble();
                for (std::uint8_t j = 0; j < N; ++j) {
                    if (W.isKeeper(j)) continue;
                    const auto& p = W.player(j); const double px = p.pos.x.toDouble(), py = p.pos.y.toDouble();
                    double dd = 99, qx = 0, qy = 0;
                    for (std::uint8_t i = 0; i < N; ++i) if (!W.isKeeper(i) && W.player(i).team != p.team) {
                        const double e = std::hypot(W.player(i).pos.x.toDouble() - px, W.player(i).pos.y.toDouble() - py);
                        if (e < dd) { dd = e; qx = W.player(i).pos.x.toDouble(); qy = W.player(i).pos.y.toDouble(); }
                    }
                    if (p.team == a) {
                        const double o = hx + px * ds; const int z = o < 18 ? 0 : o < 35 ? 1 : o < 52 ? 2 : 3, nb = std::hypot(bx3 - px, by3 - py) < 20 ? 0 : 1;
                        auto add = [&](int s2) { ++S.mf_n[s2][z][nb]; S.mf_d[s2][z][nb].push_back(dd); S.mf_2[s2][z][nb] += dd < 2; S.mf_gs[s2][z][nb] += std::hypot(qx - gx, qy) < std::hypot(px - gx, py); };
                        add(0); if (st) add(1);
                        ++S.mf_all[z];
                        for (std::uint8_t i = 0; i < N; ++i) if (W.player(i).team != p.team && s.lastOrders()[i].why == ai::Why::Mark && s.lastOrders()[i].other == j) {
                            const double mx = W.player(i).pos.x.toDouble(), my = W.player(i).pos.y.toDouble();
                            ++S.mf_mk[z]; S.mf_md[z].push_back(std::hypot(mx - px, my - py)); S.mf_mgs[z] += std::hypot(mx - gx, my) < std::hypot(px - gx, py); break;
                        }
                    } else {
                        const int r = role(j); if (r > 2) continue;
                        const int bb = std::min(4, std::max(0, static_cast<int>((hx + bx3 * ds) / 18)));
                        ++S.mf_cn[r][bb]; S.mf_cb[r][bb].push_back(dd); S.mf_c3[r][bb] += dd < 3;
                    }
                }
            }
            if (b.owner && W.player(*b.owner).team == a) {   // §8.189 SLIDE BY ROLE (benchmarks_tracking_slide.py): ball 25-60 m off their line
                const double tl2 = hx - b.pos.x.toDouble() * (a == 0 ? 1.0 : -1.0), by2 = b.pos.y.toDouble();
                if (tl2 >= 25 && tl2 < 60)
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                        if (W.isKeeper(j) || W.player(j).team != a || j == *b.owner) continue;
                        const double y = W.player(j).pos.y.toDouble();
                        sl_b[j] += by2; sl_y[j] += y; sl_bb[j] += by2 * by2; sl_by[j] += by2 * y; ++sl_c[j];
                        if (std::fabs(by2) >= 14) S.sl_w[role(j)][(y > 0) == (by2 > 0) ? 0 : 1].push_back(std::fabs(y));
                    }
            }
            {   // §8.191 ARRIVE: a carrier who goes into their crossing zone with it at his feet
                const int ow = b.owner ? static_cast<int>(*b.owner) : -1;
                bool in = false;
                if (ow >= 0) {
                    const double sgo = W.player(ow).team == 0 ? 1.0 : -1.0, px = W.player(ow).pos.x.toDouble(), py = W.player(ow).pos.y.toDouble();
                    in = hx - px * sgo < 18 && std::fabs(py) >= 14;
                    if (ow == ar_own && in && !ar_in) ++S.ar_carry;
                }
                ar_own = ow; ar_in = in;
            }
            {   // §8.188 INWARD (benchmarks_tracking_inward.py): the attack's ball within 35 m of the goal line it attacks
                const double bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
                if (iw_k == static_cast<long>(k) - 6 && iw_a == a) {
                    const double gx = a == 0 ? hx : -hx, v = std::hypot(bx - iw_x, by - iw_y) / 0.2;
                    if (std::fabs(gx - iw_x) >= 35 && std::fabs(gx - bx) < 35 && v <= 40)
                        ++S.iw_e[v >= 7 ? 1 : 0][std::fabs(by) < 9 ? 0 : std::fabs(by) < 20 ? 1 : 2];
                    if (std::fabs(gx - iw_x) < 35 && v <= 40) {
                        const int yb = std::fabs(iw_y) < 9 ? 0 : std::fabs(iw_y) < 20 ? 1 : 2, kk = v >= 7 ? 1 : 0;
                        S.iw_n[kk][yb] += 1; S.iw_dy[kk][yb] += std::fabs(by) - std::fabs(iw_y); S.iw_dx[kk][yb] += std::fabs(gx - iw_x) - std::fabs(gx - bx);
                    }
                }
                iw_k = static_cast<long>(k); iw_a = a; iw_x = bx; iw_y = by;
            }
            {   // §8.187 HOLD SPOT
                const int fs = b.owner ? (W.player(*b.owner).team == a ? 0 : -1) : 1;
                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    const auto& lo = s.lastOrders()[j];
                    const bool on = fs >= 0 && !W.isKeeper(j) && W.player(j).team == dteam && lo.why == ai::Why::Hold;
                    const double tx = lo.target.x.toDouble(), ty = lo.target.y.toDouble();
                    const double px = W.player(j).pos.x.toDouble(), py = W.player(j).pos.y.toDouble();
                    if (on && hs_k[j] == static_cast<long>(k) - 6) {
                        const double sp = std::hypot(tx - hs_tx[j], ty - hs_ty[j]) / 0.2, mv = std::hypot(px - hs_px[j], py - hs_py[j]) / 0.2;
                        const double lag0 = std::hypot(hs_tx[j] - hs_px[j], hs_ty[j] - hs_py[j]);
                        const double mid = std::hypot(tx - hs_px[j], ty - hs_py[j]), lag1 = std::hypot(tx - px, ty - py);
                        auto bin = [](double v) { return v < 2 ? 0 : v < 5 ? 1 : v < 10 ? 2 : 3; };
                        ++S.hs_n[fs]; ++S.hs_sp[fs][bin(sp)]; ++S.hs_mv[fs][bin(mv)];
                        S.hs_rl[fs][role(j)].push_back(lag1);
                        S.hs_lag[fs] += lag1; S.hs_add[fs] += mid - lag0; S.hs_close[fs] += mid - lag1;
                        if (sp >= 10) S.hs_jump_add[fs] += mid - lag0;
                    }
                    if (on) { hs_k[j] = static_cast<long>(k); hs_tx[j] = tx; hs_ty[j] = ty; hs_px[j] = px; hs_py[j] = py; } else hs_k[j] = -1;
                }
            }
            {   // RECOVERY: the side without it, each outfielder, by seconds since it lost it
                const double since = (static_cast<long>(k) - rc_k) / 30.0;
                const int kb = since < 2 ? 0 : since < 4 ? 1 : since < 6 ? 2 : since < 10 ? 3 : 4;
                const double ds = dteam == 0 ? 1.0 : -1.0;
                for (std::uint8_t j = 0; j < N; ++j) {
                    if (W.isKeeper(j) || W.player(j).team != dteam) continue;
                    const auto& q = W.player(j);
                    const double v = std::hypot(q.vel.x.toDouble(), q.vel.y.toDouble()), back = -q.vel.x.toDouble() * ds;
                    ++S.rc_n[kb]; ++S.rc_s[kb][v < 2 ? 0 : v < 5 ? 1 : 2];
                    if (v >= 5 && back >= 0.7 * v) ++S.rc_fb[kb];
                    if (v >= 5) {
                        ++S.rc_fast[static_cast<int>(s.lastOrders()[j].why)][back >= 0.7 * v ? 0 : back <= -0.7 * v ? 1 : 2];
                        ++S.rc_fast_role[role(j)];
                        if (s.lastOrders()[j].why == ai::Why::Hold && hx + b.pos.x.toDouble() * ds < 40)
                            ++S.rc_hold_near[back >= 0.7 * v ? 0 : back <= -0.7 * v ? 1 : 2];
                    }
                    S.rc_v[kb] += v; S.rc_back[kb] += back;
                    const int z = hx + b.pos.x.toDouble() * ds < 40 ? 0 : 1;
                    ++S.rc_zn[z]; ++S.rc_zk[z][kb];
                    if (v >= 5 && back >= 0.7 * v) ++S.rc_zkb[z][kb];
                    if (z == 0 && s.lastOrders()[j].why == ai::Why::Hold) {
                        const auto& t = s.lastOrders()[j].target;
                        const double g = std::hypot(t.x.toDouble() - q.pos.x.toDouble(), t.y.toDouble() - q.pos.y.toDouble());
                        const int gb = g < 3 ? 0 : g < 8 ? 1 : g < 15 ? 2 : 3;
                        ++S.rc_gap[gb]; if (v >= 5 && back >= 0.7 * v) ++S.rc_gapb[gb];
                    }
                    if (v >= 5) ++S.rc_z[z][back >= 0.7 * v ? 0 : back <= -0.7 * v ? 1 : 2];
                }
            }
            const double sg = a == 0 ? 1.0 : -1.0, bx = b.pos.x.toDouble(), by = b.pos.y.toDouble();
            const double tl = hx - bx * sg;   // ball metres off THEIR line
            const int ri = static_cast<int>((k / 6) % 16), rj = static_cast<int>(((k / 6) + 1) % 16);   // rj = 15 frames back
            const bool then_ok = rk[rj] == k - 90;
            {   // §8.171: the defending side's most advanced outfielder, m off its own line, by the ball's band
                double top = -1e9; const double ds = dteam == 0 ? 1.0 : -1.0;
                for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == dteam && !W.isKeeper(j)) top = std::max(top, hx + W.player(j).pos.x.toDouble() * ds);
                S.bk_top[std::min(9, std::max(0, static_cast<int>(tl / 10)))].push_back(top);
            }
            {   // §8.172: the side in possession's own line (second-last, keeper in), m off its goal (benchmarks_tracking_turnline.py)
                double l1 = 1e9, l2 = 1e9;
                for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == a) {
                    const double d = hx + W.player(j).pos.x.toDouble() * sg; if (d < l1) { l2 = l1; l1 = d; } else if (d < l2) l2 = d; }
                const double bb = hx + bx * sg;   // ball m off its own goal
                if (tp_k >= 0 && (tn_k != static_cast<long>(k) - 6 || a != tp_w || static_cast<long>(k) - tp_k >= 60)) {   // resolve: kept 2 s+ (or dead after 2 s+)
                    const long kept_to = (tn_k == static_cast<long>(k) - 6 && a == tp_w) ? static_cast<long>(k) : tn_k;
                    if (kept_to - tp_k >= 60) { ++S.lk_k[tp_ab][tp_kind]; ++S.tn_nk[tp_z]; S.tn_gk[tp_z].emplace_back(tp_b5, tp_L); S.tn_dk[tp_z].push_back(tp_du); }
                    tp_k = -1;
                }
                {   // a spell won in play: resolve the old one when it ends, open the new one on a win
                    const long kk = static_cast<long>(k);
                    const bool cont = ws_k >= 0 && ws_last == kk - 6;
                    if (ws_k >= 0 && (!cont || a != ws_a)) {
                        const double du = (ws_last - ws_k) / 30.0; const bool lost = cont && a != ws_a;
                        if (du >= 2) {
                            ++S.wsp_n[ws_z]; const double Ts[3] = {3, 6, 10};
                            for (int t = 0; t < 3; ++t) if (lost && du < Ts[t]) ++S.wsp_l[ws_z][t];
                            if (ws_f3 < 1e8) S.wsp_f[ws_z][0].push_back(ws_f3);
                            if (ws_f6 < 1e8) S.wsp_f[ws_z][1].push_back(ws_f6);
                        }
                        ws_k = -1;
                    }
                    if (ws_k < 0 && tn_k == kk - 6 && tn_a == (a ^ 1)) { ws_k = kk; ws_a = a; ws_b = bb; ws_z = bb < 35 ? 0 : bb < 52 ? 1 : bb < 70 ? 2 : 3; ws_f3 = ws_f6 = 1e9; }
                    if (ws_k >= 0 && a == ws_a) { ws_last = kk; if (kk - ws_k == 90) ws_f3 = bb - ws_b; if (kk - ws_k == 180) ws_f6 = bb - ws_b; }
                }
                {   // §8.198 REWIN (benchmarks_tracking_rewin.py): the win and the next 3 s
                    const long kk = static_cast<long>(k);
                    auto nearOf = [&](int tm) { double m = 99; for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == tm && !W.isKeeper(j)) m = std::min(m, std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by)); return m; };
                    auto dbin = [](double d) { return d < 2 ? 0 : d < 4 ? 1 : d < 7 ? 2 : d < 12 ? 3 : 4; };
                    if (rw_k >= 0) {
                        const bool cont = rw_last == kk - 6;
                        if (cont && a == rw_a) {
                            rw_last = kk;
                            if (kk - rw_k == 30) { const double d1 = nearOf(a ^ 1); rw_b1 = dbin(d1); S.rw_d1[rw_b].push_back(d1); }
                            if (kk - rw_k >= 90) { if (rw_b1 >= 0) ++S.rw_n1[rw_b1]; rw_k = -1; }   // kept 3 s+
                        } else {
                            const bool back = cont && a != rw_a;
                            if (back) { ++S.rw_back[rw_b]; ++S.rw_kb[rw_kd]; } else ++S.rw_dead[rw_b];
                            if (rw_b1 >= 0) { ++S.rw_n1[rw_b1]; if (back) ++S.rw_b1[rw_b1]; }
                            rw_k = -1;
                        }
                    }
                    if (rw_k < 0 && tn_k == kk - 6 && tn_a == (a ^ 1) && tn_du >= 1) {
                        const double dL = nearOf(a ^ 1), dW = nearOf(a);
                        const double spd = pb_k == kk - 12 ? 5 * std::hypot(bx - pb_x[1], by - pb_y[1]) : 0.0;
                        rw_kd = spd >= 8 ? (b.pos.z.toDouble() >= 1.5 ? 1 : 0) : 2;
                        rw_k = rw_last = kk; rw_a = a; rw_b = dbin(dL); rw_b1 = -1;
                        {   // §8.252 THE CAUSE, as benchmarks_tracking_rewin.py: the loser's last act in the 3 s before
                            const int L = a ^ 1; const long tk = rc_tkl_k[a], kq = last_kick_team == L ? last_kick_k : -1000;
                            int cz = 0;   // none
                            if (tk >= kk - 90 && tk >= kq) cz = 1;   // tackled
                            else if (kq >= kk - 90) {
                                const int wy = last_kick_why;
                                if (wy == static_cast<int>(ai::Why::Shoot)) cz = 2;
                                else if (wy == static_cast<int>(ai::Why::Clear)) cz = 3;   // other ball action
                                else cz = rc_own_k[L] > kq + 3 ? 4 : 5;   // pass completed (his man had it, then lost it) / failed
                            }
                            ++S.rcz_n[cz];
                        }
                        ++S.rw_n[rw_b]; ++S.rw_kn[rw_kd]; S.rw_dL.push_back(dL); S.rw_dW.push_back(dW); S.rw_kdL[rw_kd].push_back(dL); S.rw_kdW[rw_kd].push_back(dW);
                    }
                }
                if (tn_k == static_cast<long>(k) - 6 && tn_a == (a ^ 1)) {   // it lost it, unbroken in play: the frame before
                    const int z = tn_bb < 35 ? 0 : tn_bb < 52 ? 1 : tn_bb < 70 ? 2 : 3;
                    ++S.tn_n[z]; S.tn_L[z].push_back(tn_L); S.tn_b[z].push_back(tn_bb); S.tn_d[z].push_back(tn_du);
                    if (tn_fw < 1e8) S.tn_f[z].push_back(tn_fw);
                    S.tn_g[z].emplace_back(std::min(24, std::max(0, static_cast<int>(tn_bb / 5))), tn_L);
                    {   // the ball at the change: kicked (8+ m/s over the last 0.2 s) on the ground / in the air (1.5 m+, then or now) / at feet
                        const double spd = pb_k == static_cast<long>(k) - 12 ? 5 * std::hypot(pb_x[1] - pb_x[0], pb_y[1] - pb_y[0]) : 0.0;
                        tp_kind = spd >= 8 ? (std::max(pb_z, b.pos.z.toDouble()) >= 1.5 ? 1 : 0) : 2;
                        tp_ab = tn_du < 3 ? 0 : tn_du < 6 ? 1 : 2;
                        ++S.lk_n[tp_ab][tp_kind];
                    }
                    tp_k = static_cast<long>(k); tp_w = a; tp_z = z; tp_b5 = std::min(24, std::max(0, static_cast<int>(tn_bb / 5))); tp_L = tn_L; tp_du = tn_du;
                }
                pb_x[0] = pb_x[1]; pb_y[0] = pb_y[1]; pb_x[1] = bx; pb_y[1] = by; pb_z = b.pos.z.toDouble(); pb_k = static_cast<long>(k) - 6;
                if (l2 < 1e8) {
                    const int b5 = std::min(24, std::max(0, static_cast<int>(bb / 5)));
                    S.tn_as[b5] += l2; ++S.tn_an[b5]; ++S.tn_z[bb < 35 ? 0 : bb < 52 ? 1 : bb < 70 ? 2 : 3];
                    tn_k = static_cast<long>(k); tn_a = a; tn_bb = bb; tn_L = l2; tn_du = (static_cast<long>(k) - rc_k) / 30.0;
                    tn_fw = (then_ok && rat[rj] == a && static_cast<long>(k) - rc_k >= 90) ? bb - (hx + rbx[rj] * sg) : 1e9;
                }
            }
            {   // shapes
                const int bd = std::min(9, std::max(0, static_cast<int>(tl / 10)));   // ball metres off the defenders' own line
                const int bp = std::min(9, std::max(0, static_cast<int>(tl / 10)));
                double dm = 0, pm = 0, back = -1e9, front = 1e9; int dn = 0, pn = 0;
                // §8.142: the ball's speed at the defenders' line over the last second (5 ring entries back)
                const int r1 = static_cast<int>(((k / 6) + 11) % 16);
                const bool lag_ok = bd < 10 && rk[r1] == static_cast<long>(k) - 30 && (static_cast<long>(k) - rc_k) >= 180;
                const double vcome = lag_ok ? (hx - rbx[r1] * sg) - tl : 0.0;
                const int lvb = vcome < -2 ? 0 : vcome < 2 ? 1 : vcome < 5 ? 2 : 3;
                if (lag_ok) ++S.dl_n[bd][lvb];
                const bool plag_ok = bd < 5 && rk[r1] == static_cast<long>(k) - 30 && (static_cast<long>(k) - rc_k) >= 30;
                const double pv = plag_ok ? (hx - rbx[r1] * sg) - tl : 0.0;
                const int pvb = pv < -2 ? 0 : pv < 2 ? 1 : pv < 5 ? 2 : 3;
                double cbs_y[4] = {}, fbs_y[4] = {}, wds_y[4] = {}, dms_y[4] = {}; int cbs_n = 0, fbs_n = 0, wds_n = 0, dms_n = 0;
                for (std::uint8_t j = 0; j < N; ++j) {
                    if (W.isKeeper(j)) continue;
                    const auto& q = W.player(j);
                    const int r = role(j);
                    if (q.team == dteam) {
                        const double v = hx + q.pos.x.toDouble() * (dteam == 0 ? 1.0 : -1.0);   // off his own line
                        S.ds_s[bd][r] += v; ++S.ds_n[bd][r]; dm += v; ++dn;
                        { const int ph = (static_cast<long>(k) - rc_k) >= 180 ? 0 : 1; S.dp_s[ph][bd][r] += v; ++S.dp_n[ph][bd][r]; }
                        if (lag_ok) { S.dl_s[bd][lvb][r] += v; ++S.dl_k[bd][lvb][r]; }
                        if (r == 0) { cbs_y[cbs_n < 4 ? cbs_n : 3] = q.pos.y.toDouble(); ++cbs_n; }
                        if (r == 1) { fbs_y[fbs_n < 4 ? fbs_n : 3] = q.pos.y.toDouble(); ++fbs_n; }
                        if (r == 4) { wds_y[wds_n < 4 ? wds_n : 3] = q.pos.y.toDouble(); ++wds_n; }
                        if (r == 2) { dms_y[dms_n < 4 ? dms_n : 3] = q.pos.y.toDouble(); ++dms_n; }
                        if (std::getenv("GAME_HOLD_TRACE") && s.lastOrders()[j].why == ai::Why::Hold &&
                            (std::getenv("GAME_HOLD_TRACE")[0] == 'a' || r == 1 || r == 4)) {
                            const auto* st = s.brain().stateOf(j);
                            const double ds = dteam == 0 ? 1.0 : -1.0;
                            const auto& lo = s.lastOrders()[j];
                            std::fprintf(stderr, "hold k %ld slot %d r %d band %d %s own %s | at %.1f tgt %.1f dy %.1f | vx %.2f vy %.2f | mv %.2f,%.2f face %.2f,%.2f\n", k, j, r, bd,
                                         st ? st->name() : "?", b.owner ? "carried" : "free", hx + q.pos.x.toDouble() * ds, hx + lo.target.x.toDouble() * ds,
                                         lo.target.y.toDouble() - q.pos.y.toDouble(), -q.vel.x.toDouble() * ds, q.vel.y.toDouble(),
                                         -lo.move.move.x.toDouble() * ds, lo.move.move.y.toDouble(), q.face.x.toDouble() * ds, q.face.y.toDouble());
                        }
                        if (s.lastOrders()[j].why == ai::Why::Hold) {
                            ++S.dt_n[bd][r]; S.dt_s[bd][r] += hx + s.lastOrders()[j].target.x.toDouble() * (dteam == 0 ? 1.0 : -1.0);
                            S.dt_v[bd][r] += -q.vel.x.toDouble() * (dteam == 0 ? 1.0 : -1.0);
                            S.dt_a[bd][r] += v;
                        }
                    } else {
                        const double v = hx - q.pos.x.toDouble() * sg;   // off THEIR line
                        S.ps_s[bp][r] += v; ++S.ps_n[bp][r]; pm += v; ++pn;
                        if (plag_ok) { S.pl_s[bd][pvb][r] += v; ++S.pl_k[bd][pvb][r]; }
                        if (plag_ok && pvb == 1) {
                            const auto& lo = s.lastOrders()[j];
                            const int wk = lo.why == ai::Why::Hold ? 0 : lo.why == ai::Why::AttackBox ? 1 : 2;
                            ++S.sh_n[bd][r][wk]; S.sh_at[bd][r][wk] += v; S.sh_tg[bd][r][wk] += hx - lo.target.x.toDouble() * sg;
                        }
                        back = std::max(back, v); front = std::min(front, v);
                    }
                }
                if (dn) { ++S.ds_f[bd]; S.ds_mid[bd] += dm / dn; }
                {   // §8.144: our most advanced outfielder v their offside line (second-last, keeper in, or the ball)
                    double l1 = 1e9, l2 = 1e9, f1 = 1e9, f2 = 1e9, fy = 0; int fj = -1;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        const double ptl = hx - W.player(j).pos.x.toDouble() * sg;
                        if (W.player(j).team == dteam) { if (ptl < l1) { l2 = l1; l1 = ptl; } else if (ptl < l2) l2 = ptl; }
                        else if (!W.isKeeper(j)) { if (ptl < f1) { f2 = f1; f1 = ptl; fj = j; fy = W.player(j).pos.y.toDouble(); } else if (ptl < f2) f2 = ptl; }
                    }
                    if (fj >= 0 && f2 < 1e8 && l2 < 1e8) {
                        const double line = std::min(l2, tl), sh = f1 - line;
                        {   // §8.145: every man of ours by gap, and runs (0-12 m short or past, 4+ m/s at goal, 0.6 s+)
                            const int zq = tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : 3;
                            ++S.gb_f[zq];
                            auto closeRun = [&](int j) {
                                if (S.rn_k[j] >= 3) {
                                    ++S.rn_n[S.rn_z[j]]; ++S.rn_r[role(static_cast<std::uint8_t>(j))];
                                    S.rn_g0.push_back(S.rn_s0[j]); S.rn_min.push_back(S.rn_sm[j]); S.rn_len.push_back(0.2 * S.rn_k[j]);
                                    if (S.rn_sm[j] < 0) ++S.rn_past;
                                    ++S.rn_nb[S.rn_b[j]]; S.rn_minb[S.rn_b[j]].push_back(S.rn_sm[j]);
                                    if (S.rn_b[j] == 0) ++S.rn_whn[S.rn_wh[j]];
                                    S.rn_wm[S.rn_wh[j]].push_back(S.rn_sm[j]); S.rn_wt[S.rn_wh[j]].push_back(S.rn_tg[j]);
                                    S.rn_mv.push_back(S.rn_vs[j] / S.rn_k[j]); S.rn_pk.push_back(S.rn_vx[j]);
                                    if (std::getenv("GAME_RUN_TRACE") && !S.rn_tr[j].empty()) std::fprintf(stderr, "run m%d slot %d role %d why %d |%s\n", m, j, role(static_cast<std::uint8_t>(j)), S.rn_wh[j], S.rn_tr[j].c_str());
                                }
                                S.rn_k[j] = 0; S.rn_tr[j].clear();
                            };
                            {   // §8.146: each man's spell (one live possession; frames with the ball 18-52 m out, gap under 70)
                                auto flush = [&](int j) {
                                    if (S.sp_k[j] >= 25) {
                                        const double m = S.sp_s[j] / S.sp_k[j]; const int r = role(static_cast<std::uint8_t>(j));
                                        S.sp_mean[r].push_back(m); S.sp_w[r] += S.sp_ss[j] - S.sp_k[j] * m * m; S.sp_wn[r] += S.sp_k[j];
                                    }
                                    S.sp_s[j] = S.sp_ss[j] = 0; S.sp_k[j] = 0;
                                };
                                if (a != S.sp_att || S.sp_last_k != static_cast<long>(k) - 6) {
                                    for (int j = 0; j < 32; ++j) flush(j);
                                    S.sp_att = a; ++S.sp_id;
                                }
                                S.sp_last_k = static_cast<long>(k);
                                if (tl >= 18 && tl < 52)
                                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                        if (W.player(j).team == dteam || W.isKeeper(j)) continue;
                                        const double gp = hx - W.player(j).pos.x.toDouble() * sg - line;
                                        if (gp > 70) continue;
                                        S.sp_s[j] += gp; S.sp_ss[j] += gp * gp; ++S.sp_k[j];
                                    }
                            }
                            for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                if (W.player(j).team == dteam || W.isKeeper(j)) continue;
                                const double gp = hx - W.player(j).pos.x.toDouble() * sg - line;
                                const double vg = W.player(j).vel.x.toDouble() * sg;
                                const int gq = static_cast<int>(std::floor((gp + 4) / 2));
                                if (gq >= 0 && gq < 11) { ++S.gb_k[zq][gq]; S.gb_v[zq][gq] += vg; }
                                const bool onrun = s.lastOrders()[j].why == ai::Why::RunLine;
                                if (onrun) ++S.run_why;
                                if (onrun && !S.run_was[j]) ++S.run_st[role(j)];
                                S.run_was[j] = onrun;
                                if (!onrun && gp >= 0 && gp < 12) {
                                    ++S.run_c[0];
                                    if (b.owner) ++S.run_c[1];
                                    if (b.vel.x.toDouble() * sg < 2) { ++S.run_c[2]; ++S.run_el[role(j)]; }
                                }
                                S.rq[zq][role(j)].push_back(static_cast<float>(gp));
                                const bool cont = S.rn_k[j] > 0 && S.rn_last[j] == static_cast<long>(k) - 6;
                                if (S.rn_k[j] > 0 && !cont) closeRun(j);
                                if (gp < 12 && vg >= 4) {
                                    if (S.rn_k[j] == 0) {
                                        S.rn_s0[j] = gp; S.rn_sm[j] = gp; S.rn_z[j] = zq;
                                        const int rb1 = static_cast<int>(((k / 6) + 11) % 16);   // the ball 1 s ago
                                        S.rn_b[j] = (rk[rb1] == static_cast<long>(k) - 30 && (hx - rbx[rb1] * sg) - tl >= 2) ? 1 : 0;
                                        const auto& PO = s.brain().possession();
                                        const std::uint8_t tm_ = W.player(j).team;
                                        S.rn_wh[j] = PO.front(tm_, 0) == j ? ai::kWhyCount : PO.front(tm_, 1) == j ? ai::kWhyCount + 1
                                                   : static_cast<int>(s.lastOrders()[j].why);
                                    }
                                    if (S.rn_k[j] == 0) { S.rn_vs[j] = 0; S.rn_vx[j] = 0; }
                                    S.rn_vs[j] += vg; if (vg > S.rn_vx[j]) S.rn_vx[j] = vg;   // §8.194
                                    ++S.rn_k[j]; if (gp < S.rn_sm[j]) S.rn_sm[j] = gp; S.rn_last[j] = static_cast<long>(k);
                                    S.rn_tg[j] = hx - s.lastOrders()[j].target.x.toDouble() * sg - line;   // §8.193: his target's gap, last frame of the run
                                    if (std::getenv("GAME_RUN_TRACE")) {   // gap, target gap, line (m off their goal), his speed at goal, his order
                                        char buf[96]; std::snprintf(buf, sizeof buf, " %.1f/%.1f/%.1f/%.1f/%d", gp, S.rn_tg[j], line, vg, static_cast<int>(s.lastOrders()[j].why));
                                        S.rn_tr[j] += buf;
                                    }
                                } else if (S.rn_k[j] > 0) closeRun(j);
                            }
                        }
                        {   // §8.146: their line moves over 1 s (benchmarks_tracking_linegap.py): our men 0-15 m short 1 s ago, dA v dL
                            const int rb1 = static_cast<int>(((k / 6) + 11) % 16);
                            if (rk[rb1] == static_cast<long>(k) - 30 && rat[rb1] == a && tl >= 18 && tl < 52) {
                                double m1 = 1e9, m2 = 1e9;
                                for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == dteam) {
                                    const double ptl = hx - rpx[rb1][j] * sg;
                                    if (ptl < m1) { m2 = m1; m1 = ptl; } else if (ptl < m2) m2 = ptl;
                                }
                                const double L0 = std::min(m2, hx - rbx[rb1] * sg), dL = line - L0;
                                const int bm = (hx - rbx[rb1] * sg) - tl >= 2 ? 1 : 0;
                                const int kq = dL < -2 ? 0 : dL < -0.5 ? 1 : dL <= 0.5 ? 2 : dL <= 2 ? 3 : 4;
                                ++S.lg_n[bm][kq]; S.lg_f[bm][kq].push_back(static_cast<float>(sh));
                                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                    if (W.player(j).team == dteam || W.isKeeper(j)) continue;
                                    const double A1 = hx - W.player(j).pos.x.toDouble() * sg, A0 = hx - rpx[rb1][j] * sg;
                                    if (A0 - L0 > 15) continue;
                                    const double dA = A1 - A0;
                                    for (int rr : {role(j), ai::kRoleCount}) {
                                        ++S.lg_m[bm][kq][rr]; S.lg_dA[bm][kq][rr] += dA; S.lg_dg[bm][kq][rr] += (A1 - line) - (A0 - L0);
                                        S.lg_xy[bm][rr] += dA * dL; S.lg_xx[bm][rr] += dL * dL; S.lg_sx[bm][rr] += dL; S.lg_sy[bm][rr] += dA; ++S.lg_s1[bm][rr];
                                        S.lg_g[bm][kq][rr].push_back(static_cast<float>(A1 - line));
                                    }
                                }
                            }
                        }
                        for (std::uint8_t j = 0; j < N; ++j)
                            if (W.player(j).team != dteam && !W.isKeeper(j) && role(j) == 5)
                                S.st_short[bd].push_back(hx - W.player(j).pos.x.toDouble() * sg - line);
                        ++S.fm_n[bd]; S.fm_gap[bd] += sh; S.fm_gap2[bd] += f2 - f1; S.fm_dy[bd] += std::fabs(fy - by);
                        if (sh >= 0 && sh < 1) ++S.fm_w1[bd];
                        if (sh >= 0 && sh < 2) ++S.fm_w2[bd];
                        if (sh >= 4) ++S.fm_w4[bd];
                        if (sh >= 4 && bd >= 2 && bd <= 4) {   // §8.151
                            const auto& PO = s.brain().possession();
                            const std::uint8_t fu = static_cast<std::uint8_t>(fj), tm_ = W.player(fu).team;
                            const ai::Why wy = s.lastOrders()[fu].why;
                            int cat = 8;
                            if (b.owner && *b.owner == fu) cat = 0;
                            else if (b.pass_to == fu) cat = 1;
                            else if (PO.front(tm_, 0) == fu) cat = 2;
                            else if (PO.front(tm_, 1) == fu) cat = 3;
                            else if (wy == ai::Why::AttackBox) cat = 4;
                            else if (wy == ai::Why::RunLine) cat = 5;
                            else if (PO.front(tm_, 0) == 0xFF) cat = 6;
                            else if (wy == ai::Why::Hold) cat = 7;
                            ++S.ft_c[cat]; S.ft_g[cat] += sh;
                            if (cat == 2) {
                                S.ft_tg += hx - s.lastOrders()[fu].target.x.toDouble() * sg - line;
                                S.ft_v += W.player(fu).vel.x.toDouble() * sg;
                                S.ft_cmd += s.lastOrders()[fu].move.move.x.toDouble() * W.player(fu).max_speed.toDouble() * sg;
                                S.ft_lv += ai::Possession::offsideLineVelX(tm_, W, s.brain().teamOfSlot()).toDouble() * sg;
                                S.ft_age.push_back(static_cast<float>((W.tickCount() - PO.frontSince(tm_, 0)) * core::kTickDt.toDouble()));
                            }
                        }
                        if (sh < 0) ++S.fm_past[bd];
                        ++S.fm_r[bd][role(static_cast<std::uint8_t>(fj))];
                    }
                }
                if (plag_ok && pn) {   // §8.143: their offside line (second-last, keeper in) and our front man
                    double l1 = 1e9, l2 = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team == dteam) {
                        const double ptl = hx - W.player(j).pos.x.toDouble() * sg;
                        if (ptl < l1) { l2 = l1; l1 = ptl; } else if (ptl < l2) l2 = ptl;
                    }
                    ++S.pl_n[bd][pvb]; S.pl_line[bd][pvb] += l2; S.pl_front[bd][pvb] += front;
                }
                if ((static_cast<long>(k) - rc_k) >= 180) {   // §8.138: settled widths by band
                    if (cbs_n == 2) { ++S.wg_n[0][bd]; S.wg[0][bd] += std::fabs(cbs_y[0] - cbs_y[1]); }
                    if (fbs_n == 2) { ++S.wg_n[1][bd]; S.wg[1][bd] += std::fabs(fbs_y[0] - fbs_y[1]); }
                    if (wds_n == 2) { ++S.wg_n[2][bd]; S.wg[2][bd] += std::fabs(wds_y[0] - wds_y[1]); }
                    if (dms_n == 2) { ++S.wg_n[3][bd]; S.wg[3][bd] += std::fabs(dms_y[0] - dms_y[1]); }
                }
                // §8.138: the lane in open play — settled (6 s+), ball 10-35 m off the defenders' line, |y| < 12
                const double bdl = hx + bx * (dteam == 0 ? 1.0 : -1.0);
                if ((static_cast<long>(k) - rc_k) >= 180 && bdl >= 10 && bdl < 35 && std::fabs(by) < 12) {
                    const double gxw = dteam == 0 ? -hx : hx, L = std::hypot(gxw - bx, -by), ux = (gxw - bx) / L, uy = -by / L;
                    int n1 = 0;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.isKeeper(j) || W.player(j).team != dteam) continue;
                        const double px = W.player(j).pos.x.toDouble() - bx, py = W.player(j).pos.y.toDouble() - by;
                        const double al = px * ux + py * uy, pe = std::fabs(-px * uy + py * ux);
                        if (al > 0 && al < L && pe < 1) ++n1;
                    }
                    ++S.lo_f; S.lo_1 += n1 >= 1; ++S.lo_k[std::min(n1, 3)];
                    if (cbs_n == 2) { ++S.cb_n; S.cb_gap += std::fabs(cbs_y[0] - cbs_y[1]); S.cb_mid += std::fabs((cbs_y[0] + cbs_y[1]) / 2 - by); }
                }
                if (pn) {
                    ++S.ps_f[bp]; S.ps_mid[bp] += pm / pn; S.ps_back[bp] += back; S.ps_front[bp] += front;
                    const double xb = 2 * hx - tl, xm = 2 * hx - pm / pn;   // both from OUR goal
                    S.fit_n += 1; S.fit_b += xb; S.fit_m += xm; S.fit_bb += xb * xb; S.fit_bm += xb * xm;
                    if (tl >= 25 && tl < 75)
                        for (std::uint8_t j = 0; j < N; ++j) {
                            if (W.isKeeper(j) || W.player(j).team != a) continue;
                            S.gap_s[role(j)] += (pm / pn) - (hx - W.player(j).pos.x.toDouble() * sg); ++S.gap_n[role(j)];
                        }
                }
            }
            if (b.owner && k % 6 == 0) {   // §8.160: mates by zone, by the ball's zone (benchmarks_tracking_zonemates.py)
                auto zm = [&](double t, double y) { const int bb = t < 18 ? 0 : t < 35 ? 1 : t < 52 ? 2 : t < 70 ? 3 : 4;
                                                    return std::fabs(y) < 20.16 ? bb * 3 : bb * 3 + ((y > 0) == (by > 0) ? 1 : 2); };
                const int bz = zm(tl, by);
                int cnt[15] = {};
                for (std::uint8_t j = 0; j < N; ++j) {
                    if (W.isKeeper(j) || W.player(j).team != a || j == *b.owner) continue;
                    const int zj = zm(hx - W.player(j).pos.x.toDouble() * sg, W.player(j).pos.y.toDouble());
                    ++cnt[zj]; ++S.zm_r[bz][zj][role(j)]; S.zm_tl[bz][zj][role(j)] += hx - W.player(j).pos.x.toDouble() * sg; S.zm_ay[bz][zj][role(j)] += std::fabs(W.player(j).pos.y.toDouble());
                }
                ++S.zm_c[bz][role(*b.owner)];
                ++S.zm_f[bz];
                for (int z = 0; z < 15; ++z) { S.zm_n[bz][z] += cnt[z]; S.zm_0[bz][z] += cnt[z] == 0; }
            }
            if (tl < 52) {   // in the box, by the ball's zone (benchmarks_tracking_box.py)
                const int bz = (tl < 18 ? 0 : tl < 35 ? 1 : 2) * 2 + (std::fabs(by) < 20.16 ? 0 : 1);
                ++S.bx_f[bz];
                const double since = (static_cast<long>(k) - dead_last) / 30.0; const int sb = since < 3 ? 0 : since < 6 ? 1 : 2;   // §8.162
                ++S.bx_sf[bz][sb];
                int dpi = 0;   // §8.162: their line (second-last, keeper in, or the ball) inside 16 m
                {   double d1 = 1e9, d2 = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != a) { const double ptl = hx - W.player(j).pos.x.toDouble() * sg; if (ptl < d1) { d2 = d1; d1 = ptl; } else if (ptl < d2) d2 = ptl; }
                    dpi = std::min(d2, tl) < 16 ? 1 : 0; }
                ++S.bx_lf[bz][dpi];
                if (bz == 2 || bz == 3) {   // §8.163: ours by metres short of their line (benchmarks_tracking_linegaps.py)
                    double d1 = 1e9, d2 = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != a) { const double ptl = hx - W.player(j).pos.x.toDouble() * sg; if (ptl < d1) { d2 = d1; d1 = ptl; } else if (ptl < d2) d2 = ptl; }
                    const double L = std::min(d2, tl);
                    ++S.bx_gf[bz - 2][dpi];
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.isKeeper(j) || W.player(j).team != a) continue;
                        const double gp = hx - W.player(j).pos.x.toDouble() * sg - L;
                        ++S.bx_g[bz - 2][dpi][gp < 0 ? 0 : gp < 2 ? 1 : gp < 5 ? 2 : gp < 10 ? 3 : 4];
                    }
                }
                for (std::uint8_t j = 0; j < N; ++j) {
                    if (W.isKeeper(j) || W.player(j).team != a) continue;
                    const double ptl = hx - W.player(j).pos.x.toDouble() * sg;
                    if (ptl < 18 && std::fabs(W.player(j).pos.y.toDouble()) < 20.16) {
                        ++S.bx_in[bz]; ++S.bx_si[bz][sb]; ++S.bx_li[bz][dpi]; ++S.bx_lst[bz][dpi]; S.bx_lsd[bz][dpi] += ptl;
                        const int r2 = static_cast<int>(((k / 6) + 6) % 16);   // §8.162: 10 frames (2 s) back
                        if (rk[r2] == static_cast<long>(k) - 60 && j < 32) {
                            ++S.bx_i2[bz];
                            const bool was = hx - rpx[r2][j] * sg < 18 && std::fabs(rpy[r2][j]) < 20.16;
                            if (was) ++S.bx_was[bz];
                            S.bx_mv[bz] += std::hypot(W.player(j).pos.x.toDouble() - rpx[r2][j], W.player(j).pos.y.toDouble() - rpy[r2][j]);
                        }
                    }
                    else if (ptl < 18) ++S.bx_ch[bz];   // §8.157: in their wide channels (0-18 m, |y| 20.16+)
                    if (s.lastOrders()[j].why == ai::Why::AttackBox) { ++S.bx_run[bz]; S.bx_run_tl[bz] += hx - s.lastOrders()[j].target.x.toDouble() * sg; }
                }
                {   // §8.141: their offside line (second-last, keeper in) and our most advanced outfielder, off their line
                    double d1 = 1e9, d2 = 1e9, lead = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        const double ptl = hx - W.player(j).pos.x.toDouble() * sg;
                        if (W.player(j).team != a) { if (ptl < d1) { d2 = d1; d1 = ptl; } else if (ptl < d2) d2 = ptl; }
                        else if (!W.isKeeper(j) && ptl < lead) lead = ptl;
                    }
                    S.bx_ln[bz] += d2; S.bx_lead[bz] += lead;
                    ++S.lq_h[bz][std::max(0, std::min(60, static_cast<int>(std::min(d2, tl))))];
                    double o1 = 1e9, o2 = 1e9, cbs = 0; int o1j = -1, ncb = 0;   // cover: their deepest outfielder v their CBs' mean
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.player(j).team == a || W.isKeeper(j)) continue;
                        const double ptl = hx - W.player(j).pos.x.toDouble() * sg;
                        if (ptl < o1) { o2 = o1; o1 = ptl; o1j = j; } else if (ptl < o2) o2 = ptl;
                        if (role(j) == 0) { cbs += ptl; ++ncb; }
                    }
                    if (o1j >= 0 && ncb) { S.bx_deep[bz] += o1; S.bx_cbm[bz] += cbs / ncb; S.bx_gap2[bz] += o2 - o1; ++S.bx_drole[bz][role(static_cast<std::uint8_t>(o1j))]; }
                    if (std::getenv("GAME_LINE_TRACE") && bz < 4 && k % 15 == 0) {   // the defending side, off its own line
                        std::fprintf(stderr, "line bz %d ball %.1f %s:", bz, tl, b.owner ? "owned" : "loose");
                        for (std::uint8_t j = 0; j < N; ++j) if (W.player(j).team != a)
                            std::fprintf(stderr, " %s%d %.1f/%.1f", W.isKeeper(j) ? "K" : ai::kWhyNames[static_cast<int>(s.lastOrders()[j].why)], role(j),
                                         hx - W.player(j).pos.x.toDouble() * sg, hx - s.lastOrders()[j].target.x.toDouble() * sg);
                        std::fprintf(stderr, "\n");
                    }
                }
            }
            {   // ENTRIES inside 30 m (re-armed past 40)
                if (k < en_pk[0] - 6 || k < en_pk[1] - 6) { en_arm[0] = en_arm[1] = false; en_pk[0] = en_pk[1] = -100; }
                if (tl >= 40) en_arm[a] = true;
                const bool cross = en_arm[a] && en_pk[a] == k - 6 && en_prev[a] >= 30 && tl < 30;
                en_prev[a] = tl; en_pk[a] = k;
                if (cross) {
                    en_arm[a] = false;
                    const double spd = std::hypot(b.vel.x.toDouble(), b.vel.y.toDouble());
                    ++S.en; ++S.en_spd[spd < 7 ? 0 : spd < 12 ? 1 : 2];
                    int gs = 0; double deep = 1e9;
                    for (std::uint8_t j = 0; j < N; ++j) {
                        if (W.isKeeper(j) || W.player(j).team == a) continue;
                        const double p = hx - W.player(j).pos.x.toDouble() * sg;
                        if (p < tl) ++gs;
                        deep = std::min(deep, p);
                    }
                    S.en_gs += gs; S.en_deep += deep;
                    if (then_ok) {
                        const double b0 = hx - rbx[rj] * sg;
                        std::vector<double> th;
                        for (std::uint8_t j = 0; j < N && j < 32; ++j)
                            if (!W.isKeeper(j) && W.player(j).team != a) th.push_back(hx - rpx[rj][j] * sg);
                        std::sort(th.begin(), th.end());
                        int g0 = 0; for (double v : th) if (v < b0) ++g0;
                        if (th.size() >= 2) { ++S.en3; S.en3_gs += g0; S.en3_deep += th[0]; S.en3_line += th[1]; S.en3_b += b0; }
                    }
                }
            }
            {   // THE CARRY THROUGH THE BLOCK, by positions as DFL has them
                int cr = -1; double crd = 2.0;
                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    if (W.player(j).team != a) continue;
                    const double dd = std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by);
                    if (dd < crd) { crd = dd; cr = j; }
                }
                {   // the DFL cut (benchmarks_tracking_pressure.py): spells by proximity, 5 Hz
                    if (cr < 0) { if (tk.car >= 0 && k - tk.last > 30) { if (tk.faced) ++S.tk_takeon; tk.car = -1; } }
                    else {
                        if (tk.car != cr || k - tk.last > 60) {
                            if (tk.car >= 0 && tk.faced) ++S.tk_takeon;
                            tk.car = cr; tk.faced = false; tk.pressed = 0; for (bool& h : tk.has) h = false; ++S.tk_spells;
                        }
                        tk.last = k; ++S.tk_frames;
                        const auto& q = W.player(static_cast<std::uint8_t>(cr));
                        const int z = tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : tl < 70 ? 3 : 4;
                        for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                            if (W.player(j).team == a || W.isKeeper(j)) continue;
                            const double dx = W.player(j).pos.x.toDouble() - q.pos.x.toDouble(), dy = W.player(j).pos.y.toDouble() - q.pos.y.toDouble();
                            const double dd = std::hypot(dx, dy);
                            if (tk.has[j] && dd < 4.5 && (tk.prev[j] - dd) / 0.2 >= 1.0 && !((tk.pressed >> j) & 1u)) { tk.pressed |= 1u << j; ++S.tk_press; ++S.tk_press_z[z]; }
                            tk.prev[j] = dd; tk.has[j] = true;
                            const double ahead = dx * sg;
                            if (!tk.faced && dd < 1.5 && ahead > 0 && std::fabs(dy) <= ahead) tk.faced = true;
                        }
                    }
                }
                if (cy.on && (cy.att != a || k - cy.last > 18 || (cr >= 0 && cr != cy.pid))) cy.on = false;
                bool skip = false;
                if (cy.on && cr < 0) {
                    const auto& q = W.player(static_cast<std::uint8_t>(cy.pid));
                    if (std::hypot(q.pos.x.toDouble() - bx, q.pos.y.toDouble() - by) > 4 || cy.miss >= 2) cy.on = false;
                    else { ++cy.miss; cy.last = k; }
                    skip = true;
                }
                if (cr >= 0) {   // the nearest defender to the man on the ball (DFL: benchmarks_tracking_press.py)
                    double nd2 = 1e9; bool ngs = false; int nj = -1;
                    const auto& cp = W.player(static_cast<std::uint8_t>(cr));
                    for (std::uint8_t j = 0; j < N; ++j)
                        if (!W.isKeeper(j) && W.player(j).team != a) {
                            const double dd = std::hypot(W.player(j).pos.x.toDouble() - cp.pos.x.toDouble(), W.player(j).pos.y.toDouble() - cp.pos.y.toDouble());
                            // goal-side: nearer the defenders' goal line than the carrier (§8.139)
                            if (dd < nd2) { nd2 = dd; nj = j; ngs = (W.player(j).pos.x.toDouble() - cp.pos.x.toDouble()) * sg > 0; }
                        }
                    const int nb = tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : tl < 70 ? 3 : 4;
                    if (nd2 < 1e8) { S.near_band[nb].push_back(nd2); ++S.near_n[nb]; S.near_gs[nb] += ngs; }
                    if (nj >= 0 && nb <= 1 && !ngs && std::getenv("GAME_PRESS_TRACE") && s.lastOrders()[nj].why == ai::Why::Press) {
                        const auto& q = W.player(static_cast<std::uint8_t>(nj));
                        const auto& lo = s.lastOrders()[nj];
                        std::fprintf(stderr, "press k %ld tl %.1f | car %.1f,%.1f v %.1f,%.1f | def %.1f,%.1f v %.1f,%.1f tgt %.1f,%.1f mv %.2f,%.2f rec %d | d %.1f\n", k, tl,
                                     cp.pos.x.toDouble() * sg, cp.pos.y.toDouble(), cp.vel.x.toDouble() * sg, cp.vel.y.toDouble(),
                                     q.pos.x.toDouble() * sg, q.pos.y.toDouble(), q.vel.x.toDouble() * sg, q.vel.y.toDouble(),
                                     lo.target.x.toDouble() * sg, lo.target.y.toDouble(), lo.move.move.x.toDouble() * sg, lo.move.move.y.toDouble(),
                                     q.recovery_ticks, nd2);
                    }
                    if (nj >= 0 && nb <= 1) {   // §8.139: who the nearest is, ball within 35 m of their goal
                        ++S.near_why[ngs ? 1 : 0][static_cast<int>(s.lastOrders()[nj].why)];
                        const double cvx = cp.vel.x.toDouble() * sg;   // the carrier's speed toward their goal
                        S.near_cv[ngs ? 1 : 0] += cvx; ++S.near_cvn[ngs ? 1 : 0];
                        const double held = (static_cast<long>(k) - static_cast<long>(W.ownedAtTick())) / 30.0;
                        S.near_held[ngs ? 1 : 0] += held;
                    }
                }
                if (!skip && cr >= 0) {
                    double dist[32]; int nd = 0, w5 = 0, bj = -1; double best = 1e9;
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                        if (W.isKeeper(j) || W.player(j).team == a) { dist[j] = 1e9; continue; }
                        dist[j] = std::hypot(W.player(j).pos.x.toDouble() - bx, W.player(j).pos.y.toDouble() - by); ++nd;
                        if (dist[j] < best) { best = dist[j]; bj = j; }
                        if (dist[j] < 5) ++w5;
                    }
                    if (!cy.on) {
                        if (tl >= 35 && nd >= 9) {
                            cy = Carry{}; cy.on = true; cy.pid = cr; cy.att = a; cy.k0 = k; cy.last = k; cy.btl0 = tl; cy.near0 = best; cy.close = best;
                            for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                if (dist[j] > 1e8) continue;
                                const double p = hx - W.player(j).pos.x.toDouble() * sg;
                                cy.gs[j] = p < tl; cy.r[j] = role(j); cy.rd[j] = tl - p;
                            }
                        }
                    } else {
                        cy.miss = 0; cy.last = k;
                        if (!cy.done) {
                            ++cy.fr; cy.close = std::min(cy.close, best); cy.w5 += w5;
                            if (best < 2) { ++cy.eng; if (cy.first < 0) cy.first = bj; }
                            if (tl < 30) {
                                cy.done = true;
                                int gs0 = 0, pass = 0, gs1 = 0;
                                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                                    if (dist[j] > 1e8) continue;
                                    const bool now = hx - W.player(j).pos.x.toDouble() * sg < tl;
                                    gs0 += cy.gs[j]; gs1 += now; pass += cy.gs[j] && !now;
                                    ++S.cy_rn[cy.r[j]]; S.cy_rgs[cy.r[j]] += cy.gs[j]; S.cy_rd[cy.r[j]] += cy.rd[j];
                                }
                                ++S.cy; S.cy_du += (k - cy.k0) / 30.0; S.cy_m += cy.btl0 - tl;
                                S.cy_gs0 += gs0; S.cy_pass += pass; S.cy_gs1 += gs1; S.cy_near0 += cy.near0; S.cy_close += cy.close;
                                S.cy_eng += static_cast<double>(cy.eng) / std::max(1, cy.fr); S.cy_w5 += cy.w5 / std::max(1, cy.fr);
                                if (cy.first < 0) ++S.cy_first[7][0];
                                else ++S.cy_first[role(static_cast<std::uint8_t>(cy.first))][cy.gs[cy.first] ? 0 : 1];
                            }
                        }
                    }
                }
            }
            {   // §8.164: the front man (benchmarks_tracking_frontjob.py): ours nearest their goal, not on the ball (nearest within 2 m), 1 m hysteresis
                const auto& PO = s.brain().possession();
                const bool cont = fj_pk == static_cast<long>(k) - 6 && fj_pa == a;
                if (!cont) { if (fj_hold >= 0) S.fj_end.push_back((fj_pk - fj_since) / 30.0); fj_hold = -1; fe_hold = -1; }
                fj_pk = static_cast<long>(k); fj_pa = a;
                double d1 = 1e9, d2 = 1e9; int onb = -1; double bd = 4.0;
                for (std::uint8_t j = 0; j < N; ++j) {
                    const auto& q = W.player(j);
                    if (q.team != a) { const double ptl = hx - q.pos.x.toDouble() * sg; if (ptl < d1) { d2 = d1; d1 = ptl; } else if (ptl < d2) d2 = ptl; }
                    else { const double dd = std::pow(q.pos.x.toDouble() - bx, 2) + std::pow(q.pos.y.toDouble() - by, 2); if (dd < bd) { bd = dd; onb = j; } }
                }
                const double L = std::min(d2, tl);
                auto A = [&](int j) { return hx - W.player(static_cast<std::uint8_t>(j)).pos.x.toDouble() * sg; };
                const int r1 = static_cast<int>(((k / 6) + 11) % 16), r2 = static_cast<int>(((k / 6) + 6) % 16);
                const bool ok1 = rk[r1] == static_cast<long>(k) - 30, ok2 = rk[r2] == static_cast<long>(k) - 60;
                int best = -1;
                for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == a && !W.isKeeper(j) && j != onb && (best < 0 || A(j) < A(best))) best = j;
                {   // §8.171: the front two v their line by seconds since the spell began (benchmarks_tracking_frontjob.py)
                    double a1 = 1e9, a2 = 1e9;
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) if (W.player(j).team == a && !W.isKeeper(j) && j != onb) {
                        const double g = A(j) - L; if (g < a1) { a2 = a1; a1 = g; } else if (g < a2) a2 = g; }
                    if (a2 < 1e8) {
                        const double since = (static_cast<long>(k) - rc_k) / 30.0;
                        const int sb = since < 3 ? 0 : since < 6 ? 1 : since < 10 ? 2 : since < 20 ? 3 : 4;
                        S.fs_1[sb].push_back(a1); S.fs_2[sb].push_back(a2 - a1);
                        if (since < 1) { const int zb = tl < 35 ? 0 : tl < 52 ? 1 : tl < 70 ? 2 : 3; S.ft_L[zb].push_back(L); S.ft_A[zb].push_back(L + a1); }
                    }
                }
                if (best >= 0) {
                    ++S.fj_t;
                    const bool held = fj_hold >= 0 && fj_hold != onb;
                    if (!held || A(best) + 1.0 < A(fj_hold)) {
                        if (fj_hold >= 0 && best != fj_hold) {
                            int why = 0;
                            if (fj_hold == onb) why = 0;
                            else {
                                const double dold = ok1 ? A(fj_hold) - (hx - rpx[r1][fj_hold] * sg) : 0, dnew = ok1 ? (hx - rpx[r1][best] * sg) - A(best) : 0;
                                why = dold >= 1 ? 2 : dnew >= 1 ? 3 : 4;
                                S.fj_old.push_back(A(fj_hold) - L);
                            }
                            ++S.fj_why[why]; S.fj_ten.push_back((static_cast<long>(k) - fj_since) / 30.0);
                            S.fj_new.push_back(A(best) - L);
                            if (ok2) S.fj_mv.push_back((hx - rpx[r2][best] * sg) - A(best));
                        }
                        if (best != fj_hold) { fj_hold = best; fj_since = static_cast<long>(k); }
                    }
                }
                const int f0 = PO.front(static_cast<std::uint8_t>(a), 0);   // the engine's front job
                if (f0 != 0xFF && f0 != fe_hold) {
                    if (fe_hold >= 0) {
                        const auto o = static_cast<std::uint8_t>(fe_hold);
                        int why = b.owner && *b.owner == o ? 0 : b.pass_to == o ? 1 : PO.runner(o) ? 2 : PO.running(o) ? 3 : fe_was[f0] ? 4 : 5;
                        ++S.fe_why[why]; S.fe_ten.push_back((static_cast<long>(k) - fe_since) / 30.0);
                        S.fe_new.push_back(A(f0) - L);
                        if (ok2) S.fe_mv.push_back((hx - rpx[r2][f0] * sg) - A(f0));
                    }
                    fe_hold = f0; fe_since = static_cast<long>(k);
                }
                for (std::uint8_t j = 0; j < N && j < 32; ++j) fe_was[j] = (b.owner && *b.owner == j) || b.pass_to == j || PO.runner(j) || PO.running(j);
            }
            rk[ri] = k; rbx[ri] = bx; rat[ri] = a;
            for (std::uint8_t j = 0; j < N && j < 32; ++j) { rpx[ri][j] = W.player(j).pos.x.toDouble(); rpy[ri][j] = W.player(j).pos.y.toDouble(); }
        }
        for (std::uint8_t j = 0; j < N && j < 32; ++j) if (!W.isKeeper(j) && ts_best[j] > 0) S.top_speed.push_back(ts_best[j]);   // mig 5096
        {   const auto& pd = s.brain().possession().passDiag();   // §8.284
            for (int b = 0; b < 6; ++b) { s_last_pdiag.pre[b] += pd.pre[b]; s_last_pdiag.post[b] += pd.post[b]; s_last_pdiag.n[b] += pd.n[b]; s_last_pdiag.cut[b] += pd.cut[b]; s_last_pdiag.chosen[b] += pd.chosen[b]; }
            s_last_pdiag.other += pd.other; s_last_pdiag.dec += pd.dec;
            for (int z = 0; z < 10; ++z) { s_last_pdiag.zpre[z] += pd.zpre[z]; s_last_pdiag.zpost[z] += pd.zpost[z]; s_last_pdiag.zreal[z] += pd.zreal[z]; s_last_pdiag.zhas[z] += pd.zhas[z]; s_last_pdiag.zch[z] += pd.zch[z]; s_last_pdiag.od_dec[z] += pd.od_dec[z]; for (int e2 = 0; e2 < 10; ++e2) { s_last_pdiag.od_has[z][e2] += pd.od_has[z][e2]; s_last_pdiag.od_ch[z][e2] += pd.od_ch[z][e2]; s_last_pdiag.od_tab[z][e2] += pd.od_tab[z][e2]; s_last_pdiag.od_tk[z][e2] += pd.od_tk[z][e2]; s_last_pdiag.od_s1[z][e2] += pd.od_s1[z][e2]; s_last_pdiag.od_s2[z][e2] += pd.od_s2[z][e2]; s_last_pdiag.od_s3[z][e2] += pd.od_s3[z][e2]; s_last_pdiag.od_s4[z][e2] += pd.od_s4[z][e2]; } s_last_pdiag.sp_try[z] += pd.sp_try[z]; s_last_pdiag.sp_far[z] += pd.sp_far[z]; s_last_pdiag.sp_late[z] += pd.sp_late[z]; s_last_pdiag.sp_theirs[z] += pd.sp_theirs[z]; s_last_pdiag.sp_add[z] += pd.sp_add[z]; } }
        {   // §8.330 BAND TIME (benchmarks_tracking_bandtime.py): each in-play 5 Hz frame on a man (one of the side in possession
            // within 2 m of the ball) or travelling, by the ball's band off the line that side attacks; stints = the same man, contiguous
            const FlF* pv = nullptr; int st_man = -1, st_z = 0, st_n = 0;
            double la_bx = 0, la_by = 0; int gapn = 0;   // §8.337
            int la_man = -1;   // §8.346: the man of the stint just ended
            int ec_t = -1, ec_a = 0, ec_s = 0, ec_d = 0, ec_g = -1;   // ec_g §8.363: the nearest's angle (front / side / behind), -1 = not inside 1.5 m   // §8.348: the last frame's engage-cue cell (side on it, touchline / second / distance), -1 = no man on it
            bool la_out = false; int la_wd = 0;   // §8.347: an outfield man's; wide (|y| >= 20)
            bool la_w3 = false;   // §8.347: its last frame had the ball in that side's wide last third, an outfield man's
            int la_t = -1, la_z = 0; double la_tl = 0, zmax = 0;   // §8.332: the stint just ended (side, band at its end, ball m off the line attacked)
            int st_hb = 4;   // §8.359: what came before this stint
            int ls_t = -1, ls_z = 0; long ls_k = 0;   // §8.361: the last loss (side that lost it, band, tick)
            auto close = [&]() { if (st_man >= 0) { ++S.bt_k[st_z]; S.bt_ks[st_z] += st_n; S.bt_k3[st_z] += st_n >= 15; ++S.hwb_n[st_z][st_hb]; S.hwb_s[st_z][st_hb] += st_n; } st_man = -1; };
            for (const auto& f : fl_f) {
                const bool cont = pv && f.k == pv->k + 6;
                if (!cont) { ls_t = -1; close(); if (la_t >= 0) { ++S.nx_n[la_z]; ++S.nx_dead[la_z]; if (la_w3) { ++S.w3_n; ++S.w3_e[6]; } if (la_out) ++S.zo_n[la_z][la_wd]; la_t = -1; } }
                const int t = f.a; const double ax = t == 0 ? hx : -hx, tl = std::fabs(ax - f.bx);
                const int z = tl < 18 ? 0 : tl < 35 ? 1 : tl < 52 ? 2 : tl < 70 ? 3 : 4;
                int man = -1; double mdd = 2.0;
                for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                    if (W.player(p2).team != t) continue;
                    const double d = std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by);
                    if (d < mdd) { mdd = d; man = p2; }
                }
                const double bs = cont ? std::hypot(f.bx - pv->bx, f.by - pv->by) * 5 : -1;
                {   // §8.348 THE ENGAGE CUE (benchmarks_tracking_fbline.py) [concept: engage-or-contain]
                    if (cont && ec_t >= 0 && ec_g >= 0) { ++S.ea_n[ec_a][ec_s][ec_g]; S.ea_o[ec_a][ec_s][ec_g] += man >= 0 && t != ec_t; }   // §8.363
                    if (cont && ec_t >= 0) { ++S.ec_n[ec_a][ec_s][ec_d]; S.ec_o[ec_a][ec_s][ec_d] += man >= 0 && t != ec_t;
                        if (man >= 0 && t != ec_t) {   // §8.349 OFF HIS FEET, 2 S ON
                            const std::size_t fi2 = static_cast<std::size_t>(&f - fl_f.data()); const int w2 = std::fabs(f.by) >= 20;
                            const bool live2 = fi2 + 10 < fl_f.size() && fl_f[fi2 + 10].k == f.k + 60;
                            ++S.of2[w2][!live2 ? 2 : fl_f[fi2 + 10].a == t ? 0 : 1];
                            int ns = 1; for (std::size_t j = fi2 + 1; j < fl_f.size() && fl_f[j].k == fl_f[j - 1].k + 6 && fl_f[j].a == t && std::hypot(fl_f[j].x[man] - fl_f[j].bx, fl_f[j].y[man] - fl_f[j].by) <= 2; ++j) ++ns;
                            S.of2_s[w2].push_back(ns / 5.0); S.of2_short[w2] += ns <= 2;
                        } }
                    ec_t = -1;
                    if (man >= 0 && !W.isKeeper(static_cast<std::uint8_t>(man))) {
                        double d1 = 1e9, d2 = 1e9; int q1 = -1;
                        for (std::uint8_t q2 = 0; q2 < N && q2 < 32; ++q2) if (W.player(q2).team != t && !W.isKeeper(q2)) { const double dd = std::hypot(f.x[q2] - f.bx, f.y[q2] - f.by); if (dd < d1) { d2 = d1; d1 = dd; q1 = q2; } else if (dd < d2) d2 = dd; }
                        ec_g = -1;
                        if (q1 >= 0 && d1 < 1.5) {   // §8.363: in front = within 45 deg of his way to the goal he attacks (benchmarks_tracking_fbline.py)
                            const double dx = f.x[q1] - f.bx, dy = f.y[q1] - f.by, cs = dx * (ax > 0 ? 1.0 : -1.0) / std::max(1e-9, std::hypot(dx, dy));
                            ec_g = cs >= 0.7071 ? 0 : cs <= -0.7071 ? 2 : 1;
                        }
                        const double tch = 34 - std::fabs(f.by);
                        if (d1 < 1e8) { ec_t = t; ec_a = tch < 5 ? 0 : tch < 14 ? 1 : 2; ec_d = d1 < 1.5 ? 0 : d1 < 3 ? 1 : d1 < 5 ? 2 : 3; ec_s = d2 < 5; }
                    }
                }
                if (man >= 0) {
                    ++S.bt_on[z]; if (bs >= 0) { S.bt_bo[z].push_back(bs); S.bt_ms[z].push_back(std::hypot(f.x[man] - pv->x[man], f.y[man] - pv->y[man]) * 5); }
                    if (st_man == man && cont) ++st_n;
                    else {
                        close(); st_man = man; st_z = z; st_n = 1;
                        st_hb = la_t < 0 ? 4 : la_t != t ? 3 : la_man == man ? 0 : gapn == 0 ? 1 : 2;   // §8.359 (benchmarks_tracking_bandtime.py)
                        if (!W.isKeeper(static_cast<std::uint8_t>(man))) {   // §8.352 A MATE THERE (benchmarks_tracking_fbline.py)
                            bool seen[3][2] = {}; ++S.mt_n[z];
                            for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                                if (W.player(p2).team != t || p2 == man || W.isKeeper(p2)) continue;
                                const double tl2 = std::fabs(ax - f.x[p2]); S.mt_18[z] += tl2 < 18; S.mt_35[z] += tl2 < 35;
                                if (tl2 < 52) seen[tl2 < 18 ? 0 : tl2 < 35 ? 1 : 2][std::fabs(f.y[p2]) >= 20.16 ? 1 : 0] = true;
                            }
                            for (int a2 = 0; a2 < 3; ++a2) for (int w2 = 0; w2 < 2; ++w2) S.mt_z[z][a2][w2] += seen[a2][w2];
                        }
                        if (la_t >= 0 && la_out) { ++S.zo_n[la_z][la_wd]; S.zo_o[la_z][la_wd] += la_t != t && gapn == 0; }
                        if (la_t >= 0 && la_w3) {   // §8.347 STINTS ENDING IN THEIR WIDE LAST THIRD (benchmarks_tracking_fbline.py)
                            const int e = la_t != t ? (gapn == 0 ? 4 : gapn <= 5 ? 5 : 3) : la_man == man ? 2 : gapn >= 1 ? 0 : 1;
                            ++S.w3_n; ++S.w3_e[e];
                            if (e == 4) { const int rr = W.isKeeper(static_cast<std::uint8_t>(man)) ? 6 : role(static_cast<std::uint8_t>(man)); if (rr >= 0 && rr < 7) ++S.w3_r[rr]; }
                        }
                        if (z == 4 && std::fabs(f.by) >= 20 && !W.isKeeper(static_cast<std::uint8_t>(man)) && role(static_cast<std::uint8_t>(man)) == 1) {   // §8.344 FB ON THE LINE (benchmarks_tracking_fbline.py)
                            const double sgf = t == 0 ? 1.0 : -1.0, side = f.by > 0 ? 1.0 : -1.0;
                            auto nopp = [&](double x, double y) { double m = 99; for (std::uint8_t q2 = 0; q2 < N && q2 < 32; ++q2) if (W.player(q2).team != t && !W.isKeeper(q2)) m = std::min(m, std::hypot(f.x[q2] - x, f.y[q2] - y)); return m; };
                            ++S.fbl_n; S.fbl_opp.push_back(nopp(f.bx, f.by));
                            {   // §8.345 THE PRESS ON HIM (benchmarks_tracking_fbline.py)
                                int oid = -1; double od0 = 99;
                                for (std::uint8_t q2 = 0; q2 < N && q2 < 32; ++q2) if (W.player(q2).team != t && !W.isKeeper(q2)) { const double dd = std::hypot(f.x[q2] - f.bx, f.y[q2] - f.by); if (dd < od0) { od0 = dd; oid = q2; } }
                                if (oid >= 0) {
                                    ++S.fbp_n; ++S.fbp_d[od0 < 3 ? 0 : od0 < 5 ? 1 : od0 < 8 ? 2 : od0 < 12 ? 3 : 4]; const int orr = role(static_cast<std::uint8_t>(oid)); if (orr >= 0 && orr < 6) ++S.fbp_r[orr];
                                    const std::size_t fi = static_cast<std::size_t>(&f - fl_f.data());
                                    if (fi + 5 < fl_f.size() && fl_f[fi + 5].k == f.k + 30 && fl_f[fi + 5].a == t && std::hypot(fl_f[fi + 5].x[man] - fl_f[fi + 5].bx, fl_f[fi + 5].y[man] - fl_f[fi + 5].by) <= 2) {
                                        const auto& g = fl_f[fi + 5]; const double d1 = std::hypot(g.x[oid] - g.x[man], g.y[oid] - g.y[man]), d0m = std::hypot(f.x[oid] - f.x[man], f.y[oid] - f.y[man]);
                                        ++S.fbp_still; S.fbp_d1.push_back(d1); S.fbp_cl.push_back(d0m - d1); S.fbp_in3 += d1 < 3;
                                    }
                                    int ns = 1; for (std::size_t j = fi + 1; j < fl_f.size() && fl_f[j].k == fl_f[j - 1].k + 6 && fl_f[j].a == t && std::hypot(fl_f[j].x[man] - fl_f[j].bx, fl_f[j].y[man] - fl_f[j].by) <= 2; ++j) ++ns;
                                    S.fbp_len.push_back(ns / 5.0);
                                    { const int hb = la_t < 0 ? 3 : la_t != t ? 2 : (la_man != man && gapn >= 1) ? 0 : la_man != man ? 1 : 4;   // §8.346 HOW HIS STINT BEGAN
                                      ++S.fhb_n[hb]; S.fhb_3[hb] += od0 < 3; S.fhb_d[hb].push_back(od0);
                                      if (hb == 2) { const int w = gapn == 0 ? 0 : gapn <= 5 ? 1 : 2; ++S.fwn_n[w]; S.fwn_3[w] += od0 < 3; S.fwn_s[w] += oid == la_man; } }
                                    if (la_t == t && la_man >= 0 && la_man != man && gapn >= 1 && fi >= static_cast<std::size_t>(gapn) + 1) {   // §8.346 THE PRESSER'S START (benchmarks_tracking_fbline.py)
                                        const std::size_t ki = fi - static_cast<std::size_t>(gapn) - 1; const auto& g = fl_f[ki]; const double fl = (gapn + 1) / 5.0;
                                        const double dk = std::hypot(g.x[oid] - g.x[man], g.y[oid] - g.y[man]), d0 = std::hypot(f.x[oid] - f.x[man], f.y[oid] - f.y[man]);
                                        double path = 0; for (std::size_t j = ki; j < fi; ++j) path += std::hypot(fl_f[j + 1].x[oid] - fl_f[j].x[oid], fl_f[j + 1].y[oid] - fl_f[j].y[oid]);
                                        ++S.fps_n; S.fps_fl.push_back(fl); S.fps_len.push_back(std::hypot(f.bx - g.bx, f.by - g.by)); S.fps_dk.push_back(dk); ++S.fps_b[dk < 5 ? 0 : dk < 10 ? 1 : dk < 15 ? 2 : 3];
                                        S.fps_onp += std::hypot(g.x[oid] - g.x[la_man], g.y[oid] - g.y[la_man]) < 5;
                                        S.fps_vk.push_back(5 * std::hypot(fl_f[ki + 1].x[oid] - g.x[oid], fl_f[ki + 1].y[oid] - g.y[oid])); S.fps_vr.push_back(5 * std::hypot(f.x[oid] - fl_f[fi - 1].x[oid], f.y[oid] - fl_f[fi - 1].y[oid]));
                                        S.fps_pace.push_back(path / fl); S.fps_cl.push_back(dk - d0); S.fps_cls.push_back((dk - d0) / fl); S.fps_d0.push_back(d0);
                                        if (path >= 1) S.fps_str.push_back((dk - d0) / path);
                                        { auto offl = [&](const FlF& h) { const double gx = sgf * hx - h.x[man], gy = -h.y[man], ox = h.x[oid] - h.x[man], oy = h.y[oid] - h.y[man];
                                              return std::acos(std::clamp((gx * ox + gy * oy) / std::max(1e-9, std::hypot(gx, gy) * std::hypot(ox, oy)), -1.0, 1.0)) * 180.0 / 3.14159265358979; };
                                          S.fps_ak.push_back(offl(g)); S.fps_a0.push_back(offl(f)); }
                                        { const int w = fl_f[fi - 1].why[oid], wb = w == static_cast<int>(ai::Why::Press) ? 0 : w == static_cast<int>(ai::Why::Hold) ? 1 : w == static_cast<int>(ai::Why::Mark) ? 2 : w == static_cast<int>(ai::Why::Chase) ? 3 : 4;
                                          ++S.fps_w[wb]; S.fps_wc[wb] += dk - d0; S.fps_wp[wb] += path / fl; }   // his job in the last frame of the flight
                                    }
                                }
                            }
                            int nl = 0, ni = 0, best = -1; double bah = 1e9, bin = 1e9;
                            for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                                if (W.player(p2).team != t || p2 == man || W.isKeeper(p2)) continue;
                                const double ah = (f.x[p2] - f.bx) * sgf; if (ah < 3) continue;
                                if (f.y[p2] * side >= 20) { ++nl; if (ah < bah) { bah = ah; best = p2; } }
                                else { const double dd = std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by); if (dd <= 30) { ++ni; bin = std::min(bin, dd); } }
                            }
                            ++S.fbl_line[std::min(2, nl)]; S.fbl_ins += ni; if (ni) S.fbl_insd.push_back(bin);
                            if (best >= 0) { S.fbl_ah.push_back(bah); const int rr = role(static_cast<std::uint8_t>(best)); if (rr >= 0 && rr < 6) ++S.fbl_role[rr];
                                             const double od = nopp(f.x[best], f.y[best]); S.fbl_lo.push_back(od); S.fbl_lo3 += od < 3; }
                        }
                        if (la_t >= 0) { ++S.nx_n[la_z];
                            if (la_t != t) { ++S.nx_lost[la_z];
                                if (ls_t == t && f.k - ls_k <= 150) { ++S.wbk_5[ls_z]; S.wbk_3[ls_z] += f.k - ls_k <= 90; }   // §8.361: t lost it, has it back
                                ++S.wbk_l[la_z]; ls_t = la_t; ls_z = la_z; ls_k = f.k; } else { ++S.nx_to[la_z][z]; S.nx_air[la_z][z] += zmax >= 2.0; S.nx_d[la_z].push_back(la_tl - tl);
                                if (gapn >= 1) { const double d2 = std::hypot(f.bx - la_bx, f.by - la_by), tt = (gapn + 1) / 5.0;   // §8.337 PASS PACE
                                    if (d2 >= 5) { const int lb = d2 < 10 ? 0 : d2 < 20 ? 1 : d2 < 30 ? 2 : 3, hh = zmax < 1.0 ? 0 : 1; S.pc_v[hh][lb].push_back(d2 / tt); S.pc_t[hh][lb].push_back(tt); } } } }
                    }
                    la_out = !W.isKeeper(static_cast<std::uint8_t>(man)); la_wd = std::fabs(f.by) >= 20; la_w3 = tl < 35 && std::fabs(f.by) >= 20 && !W.isKeeper(static_cast<std::uint8_t>(man)); la_t = t; la_man = man; la_z = z; la_tl = tl; zmax = 0; la_bx = f.bx; la_by = f.by; gapn = 0;
                } else { ++S.bt_tr[z]; close(); if (bs >= 0) S.bt_bt[z].push_back(bs); zmax = std::max(zmax, static_cast<double>(f.bz)); ++gapn; }
                pv = &f;
            }
            close();
        }
        {   // §8.329 THE CHANNEL AHEAD (benchmarks_tracking_channel.py): the side in possession has the ball 35-52 m off the line it
            // attacks; the ball-side wide zone 18-35 m off that line and its spot (26.5 m, across +27) — who is in it, who is nearer
            for (const auto& f : fl_f) {
                const int t = f.a; const double ax = t == 0 ? hx : -hx, tl = std::fabs(ax - f.bx);
                if (tl < 35 || tl >= 52) continue;
                const int w = std::fabs(f.by) >= 20.16 ? 1 : 0; const double ys = f.by >= 0 ? 1.0 : -1.0;
                ++S.cha_n[w]; int cnt[2] = {0, 0}; double nd[2] = {99, 99}; int nr = -1; double nrm = 0;
                for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                    if (W.isKeeper(p2)) continue;
                    const bool us = W.player(p2).team == t; const double ptl = std::fabs(ax - f.x[p2]), ye = f.y[p2] * ys;
                    if (ptl >= 18 && ptl < 35 && ye >= 20.16) ++cnt[us ? 0 : 1];
                    const double d = std::hypot(ptl - 26.5, ye - 27);
                    if (d < nd[us ? 0 : 1]) { nd[us ? 0 : 1] = d; if (!us) { nr = role(p2); nrm = ptl; } }
                }
                S.cha_a[w] += cnt[0]; S.cha_d[w] += cnt[1]; S.cha_a0[w] += cnt[0] == 0; S.cha_d0[w] += cnt[1] == 0;
                S.cha_na[w].push_back(nd[0]); S.cha_nd[w].push_back(nd[1]);
                S.cha_on[w] += nd[0] < nd[1]; S.cha_o3[w] += nd[0] + 3 <= nd[1]; S.cha_t3[w] += nd[1] + 3 <= nd[0];
                if (nr >= 0 && nr <= 5) { ++S.cha_r[w][nr]; S.cha_rm[w][nr].push_back(nrm); }
            }
        }
        {   // §8.321 DEEP WIDE BALL (benchmarks_tracking_deepwide.py): the side in possession has the ball within 35 m of its own
            // line and 20.16 m+ off the centre line; who is up the line, and the striker / wide man nearest that touchline
            int dwa = 0; long dwk = -100; int dwt = -1;   // §8.326: frames this deep wide spell has run
            for (const auto& f : fl_f) {
                const int t = f.a; const double gx = t == 0 ? -hx : hx, bm = std::fabs(gx - f.bx);
                {   const bool dwf = bm < 35 && std::fabs(f.by) >= 20.16;
                    dwa = dwf && dwt == t && f.k == dwk + 6 ? dwa + 1 : 0;
                    if (dwf) { dwk = f.k; dwt = t; } else dwt = -1; }
                if (bm >= 35) continue;
                if (std::fabs(f.by) < 20.16) {   // §8.324
                    ++S.dc_n; double nd = 99, dm = 0;
                    for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                        if (W.isKeeper(p2) || W.player(p2).team == t) continue;
                        const double pm = std::fabs(gx - f.x[p2]);
                        nd = std::min(nd, static_cast<double>(std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by))); dm = std::max(dm, pm); S.dc_dn0 += pm - bm < 10;
                        { const int rr = role(p2); if (rr >= 0 && rr <= 5) { S.dc_ro[rr].push_back(pm - bm); S.dc_rm[rr].push_back(2 * hx - pm); } }
                    }
                    S.dc_near.push_back(nd); S.dc_deep.push_back(2 * hx - dm);
                    continue;
                }
                const double ys = f.by >= 0 ? 1.0 : -1.0;
                ++S.dw_n; int tg[2] = {0, 0}; bool has[2] = {false, false}; double by_[2] = {}, bm_[2] = {}, bo_[2] = {};
                double nearD = 99, deepM = 0;   // §8.323
                std::vector<double> prr[6]; std::vector<double> ally;   // §8.328
                for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                    if (W.isKeeper(p2)) continue;
                    const bool us = W.player(p2).team == t; const double ugx = us ? gx : -gx;
                    const double ye = f.y[p2] * ys, pm = std::fabs(gx - f.x[p2]), on = pm - bm; (void)ugx;
                    if (on >= 25 && ye >= 7) ++tg[us ? 0 : 1];
                    if (!us) { const int rr = role(p2); if (rr >= 0 && rr <= 5) { prr[rr].push_back(ye); ally.push_back(ye); } }
                    if (!us) { const int rr = role(p2); if (rr >= 0 && rr <= 5) { const int ab = dwa < 10 ? 0 : dwa < 25 ? 1 : 2; S.dg_gap[ab][rr].push_back(std::fabs(-gx - f.tx[p2]) - std::fabs(-gx - f.x[p2])); ++S.dg_why[ab][rr][1]; S.dg_why[ab][rr][0] += f.why[p2] == static_cast<unsigned char>(ai::Why::Hold); } }
                    if (!us) { const int rr = role(p2); if (rr >= 0 && rr <= 5) { S.da_ro[dwa < 10 ? 0 : dwa < 25 ? 1 : 2][rr].push_back(on); S.dw_rm[rr].push_back(2 * hx - pm); ++S.dr_n[rr]; S.dr_k[rr] += on < 10; S.dr_d[rr].push_back(std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by)); S.dr_o[rr].push_back(on); S.dr_y[rr].push_back(ye); } }
                    if (!us) { ++S.dw_dn[on < 10 ? 0 : on < 25 ? 1 : on < 40 ? 2 : 3]; if (on < 10) ++S.da_d[dwa < 10 ? 0 : dwa < 25 ? 1 : 2]; nearD = std::min(nearD, static_cast<double>(std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by))); deepM = std::max(deepM, pm); continue; }
                    const int r = role(p2); if (r != 4 && r != 5) continue;
                    const int q = r == 5 ? 0 : 1;
                    if (!has[q] || ye > by_[q]) { has[q] = true; by_[q] = ye; bm_[q] = pm; bo_[q] = on; }
                }
                S.dw_t[0] += tg[0]; S.dw_t[1] += tg[1]; S.dw_none += tg[0] == 0;
                for (int rr = 0; rr < 6; ++rr) {
                    if (prr[rr].size() == 2) { S.dx_n[rr].push_back(std::max(prr[rr][0], prr[rr][1])); S.dx_f[rr].push_back(std::min(prr[rr][0], prr[rr][1])); ++S.dx_p[rr]; }
                    else if (prr[rr].size() == 1) S.dx_1[rr].push_back(prr[rr][0]);
                }
                if (ally.size() >= 8) { std::sort(ally.begin(), ally.end()); double sm = 0; for (double q2 : ally) sm += q2; S.dx_w.push_back(ally.back() - ally.front()); S.dx_c.push_back(sm / ally.size()); }
                S.dw_near.push_back(nearD); S.dw_deep.push_back(2 * hx - deepM); S.dw_gap.push_back(deepM - bm);
                S.dg_bm[dwa < 10 ? 0 : dwa < 25 ? 1 : 2].push_back(bm);
                { const int ab = dwa < 10 ? 0 : dwa < 25 ? 1 : 2; ++S.da_n[ab]; S.da_near[ab].push_back(nearD); S.da_deep[ab].push_back(2 * hx - deepM); }
                for (int q = 0; q < 2; ++q) if (has[q]) {
                    const double ye = by_[q]; ++S.dw_r[q]; ++S.dw_l[q][ye >= 20.16 ? 0 : ye >= 7 ? 1 : ye > -7 ? 2 : ye > -20.16 ? 3 : 4];
                    S.dw_y[q].push_back(ye); S.dw_m[q].push_back(bm_[q]); S.dw_o[q].push_back(bo_[q]);
                }
            }
        }
        {   // §8.314 LOSS THEN GOAL-SIDE (benchmarks_tracking_lossgoalside.py): a loss within 35 m of the loser's line; its
            // outfielders goal-side of the ball at 0 / 1 / 2 / 3 / 5 s while the other side keeps it (5 Hz, contiguous)
            const int F = static_cast<int>(fl_f.size()); static const int at[5] = {0, 5, 10, 15, 25};
            int held = 0;
            for (int i = 1; i < F; ++i) {
                const auto& f = fl_f[i];
                if (f.a == fl_f[i - 1].a) { ++held; continue; }
                const int age = held; held = 0;   // frames the loser had had it (as the benchmark)
                if (f.k != fl_f[i - 1].k + 6) continue;
                const int lo = f.a ^ 1; const double gx = lo == 0 ? -hx : hx, m = std::fabs(gx - f.bx);
                if (m >= 35) continue;
                const int z = (m < 18 ? 0 : 1) + (age * 0.2 >= 3 ? 2 : 0); ++S.lgs_n[z];
                if (z >= 2) {   // §8.315 LOSS ROLES (benchmarks_tracking_lossroles.py): a build-up loss, each outfielder by role
                    const double db0 = std::hypot(gx - f.bx, f.by); ++S.lr_cnt; S.lr_bm.push_back(m); S.lr_by.push_back(std::fabs(f.by));
                    for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                        if (W.player(p2).team != lo || W.isKeeper(p2)) continue;
                        const int r = role(p2); if (r < 0 || r > 5) continue;
                        const double pm = std::fabs(gx - f.x[p2]);
                        ++S.lr_n[r]; S.lr_g[r] += std::hypot(gx - f.x[p2], f.y[p2]) < db0;
                        S.lr_m[r].push_back(pm); S.lr_y[r].push_back(std::fabs(f.y[p2])); S.lr_b[r].push_back(m - pm);
                    }
                }
                for (int j = 0; j < 5; ++j) {
                    const int q = i + at[j]; if (q >= F) break;
                    bool held = true; for (int r = i; r <= q; ++r) if (fl_f[r].a != f.a || fl_f[r].k != f.k + 6L * (r - i)) { held = false; break; }
                    if (!held) break;
                    const auto& g = fl_f[q]; const double db = std::hypot(gx - g.bx, g.by); int gs = 0;
                    for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) if (W.player(p2).team == lo && !W.isKeeper(p2) && std::hypot(gx - g.x[p2], g.y[p2]) < db) ++gs;
                    ++S.lgs_k[z][j]; S.lgs_g[z][j] += gs; S.lgs_le1[z][j] += gs <= 1;
                }
            }
        }
        {   // 12/04 MARK OVERLAP (benchmarks_tracking_markdup.py): attackers within 35 m of the defending line, 15 m+ from the
            // ball — 2+ defending outfielders within 3 m (doubled), none within 5 m (free)
            for (const auto& f : fl_f) {
                const int att = f.a, dfn = att ^ 1; const double gx = dfn == 0 ? -hx : hx;
                {   // offside position (Law 11): in their half, nearer their line than the ball and their second-last (keeper in)
                    double d1 = 1e9, d2 = 1e9;
                    for (std::uint8_t q = 0; q < N && q < 32; ++q) {
                        if (W.player(q).team != dfn) continue;
                        const double o = std::fabs(gx - f.x[q]);
                        if (o < d1) { d2 = d1; d1 = o; } else if (o < d2) d2 = o;
                    }
                    const double bo = std::fabs(gx - f.bx); const int u = bo < 35 ? 0 : bo < 70 ? 1 : 2;
                    {   // THE LINE (benchmarks_tracking_lineflat.py): CB/FB m above their line's mean, by ball band
                        double o[16]; int r[16]; bool bs[16]; int nl = 0; double m = 0;
                        for (std::uint8_t q = 0; q < N && q < 32 && nl < 16; ++q) {
                            if (W.player(q).team != dfn || W.isKeeper(q)) continue;
                            const int rr = role(q); if (rr > 1) continue;
                            o[nl] = std::fabs(gx - f.x[q]); r[nl] = rr; bs[nl] = (f.y[q] >= 0) == (f.by >= 0); m += o[nl]; ++nl;
                        }
                        if (nl >= 3) {
                            m /= nl; const int b5 = bo < 18 ? 0 : bo < 35 ? 1 : bo < 52 ? 2 : bo < 70 ? 3 : 4;
                            double lo = 1e9, hi = -1e9;
                            for (int i = 0; i < nl; ++i) { S.tl_v[r[i] == 0 ? 0 : bs[i] ? 1 : 2][b5].push_back(o[i] - m); lo = std::min(lo, o[i]); hi = std::max(hi, o[i]); }
                            if (bo >= 35) {   // who pulls the line apart: each man's job, where he is, where he was told
                                int i = 0;
                                for (std::uint8_t q = 0; q < N && q < 32 && i < nl; ++q) {
                                    if (W.player(q).team != dfn || W.isKeeper(q) || role(q) > 1) continue;
                                    const int k = r[i] == 0 ? 0 : bs[i] ? 1 : 2;
                                    const int w = f.why[q] == 0 ? 0 : f.why[q] == 21 ? 1 : f.why[q] == 9 ? 2 : f.why[q] == 10 ? 3 : 4;
                                    ++S.ln3_n[k][w]; S.tl_a[k][w].push_back(o[i] - m); S.tl_t[k][w].push_back(std::fabs(gx - f.tx[q]) - m);
                                    ++i;
                                }
                            }
                            S.tl_v[3][b5].push_back(hi - lo);
                        }
                    }
                    {   double ol[16]; int no = 0;
                        for (std::uint8_t q = 0; q < N && q < 32 && no < 16; ++q) if (W.player(q).team == dfn && !W.isKeeper(q)) ol[no++] = std::fabs(gx - f.x[q]);
                        if (no >= 4) { std::sort(ol, ol + no); S.ln_d[u].push_back(ol[0]); S.ln_g[u].push_back(ol[2] - ol[0]);
                            if (u < 2 && ol[2] - ol[0] > 5) {   // who is the deep man, and what is he doing (his 'why')
                                for (std::uint8_t q = 0; q < N && q < 32; ++q)
                                    if (W.player(q).team == dfn && !W.isKeeper(q) && std::fabs(gx - f.x[q]) == ol[0]) {
                                        const int r = std::min(7, role(q)); ++S.ln_rn[u][r];
                                        if (r == 0 && (f.why[q] == 0 || f.why[q] == 21)) {   // the deep CB holding / marking: m behind his target (+ = deeper than told), and the 3rd man's
                                            const double sgn = gx < 0 ? 1.0 : -1.0;   // + toward their attack = up the pitch for the defenders
                                            S.ln_lag[u][f.why[q] == 21].push_back(sgn * (f.tx[q] - f.x[q]));
                                        } ++S.ln_rw[u][r][f.why[q] == 0 ? 0 : f.why[q] == 21 ? 1 : f.why[q] == 9 ? 2 : f.why[q] == 10 ? 3 : 4]; break; }
                            }
                        }
                    }
                    for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                        if (W.player(j).team != att || W.isKeeper(j)) continue;
                        const double o = std::fabs(gx - f.x[j]);
                        if (o >= hx) continue;
                        ++S.os_n[u]; S.os_k[u] += o < d2 && o < bo;
                    }
                }
                for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                    if (W.player(j).team != att || W.isKeeper(j)) continue;
                    const double off = std::fabs(gx - f.x[j]);
                    if (off >= 35 || std::hypot(f.x[j] - f.bx, f.y[j] - f.by) < 15) continue;
                    const int z = off < 18 ? 0 : 1; int n3 = 0; bool n5 = false;
                    for (std::uint8_t q = 0; q < N && q < 32; ++q) {
                        if (W.player(q).team != dfn || W.isKeeper(q)) continue;
                        const double d = std::hypot(f.x[q] - f.x[j], f.y[q] - f.y[j]);
                        n3 += d <= 3; n5 = n5 || d <= 5;
                    }
                    ++S.md_n[z]; S.md_dbl[z] += n3 >= 2; S.md_free[z] += !n5;
                    if (z == 0) {
                        int k = 0;
                        for (std::uint8_t q = 0; q < N && q < 32; ++q)
                            if (W.player(q).team == dfn && !W.isKeeper(q) && std::fabs(gx - f.x[q]) < 18 && std::fabs(f.y[q]) < 25) ++k;
                        k = std::min(k, 11);
                        ++S.md_dn[k]; S.md_dd[k] += n3 >= 2;
                        const int w = std::fabs(f.by) < 10 ? 0 : std::fabs(f.by) < 20 ? 1 : 2;
                        ++S.md_bn[w]; S.md_bd[w] += n3 >= 2;
                        const double bo = std::fabs(gx - f.bx); const int u = bo < 18 ? 0 : bo < 35 ? 1 : 2;
                        ++S.md_xn[u]; S.md_xk[u] += k; S.md_x2[u] += k <= 2;
                    }
                }
            }
        }
        static const bool turn_diag = std::getenv("GAME_TURN_DIAG") != nullptr;
        {   // §8.371 TURN REACTION (benchmarks_tracking_turnreact.py): a loss (the possession side changes between two
            // contiguous 5 Hz samples); each outfielder of the loser not already going home (<= 0.5 m/s toward his own
            // goal line) — the first sample, up to 5 s, at 2 m/s+ toward it while the other side keeps it; by m off the ball
            const int F = static_cast<int>(fl_f.size());
            for (int i = 2; i + 1 < F; ++i) {
                const auto& f = fl_f[i];
                if (f.a == fl_f[i - 1].a || f.k != fl_f[i - 1].k + 6 || fl_f[i + 1].k != f.k + 6) continue;
                const int lo = f.a ^ 1; const double home = lo == 0 ? -1.0 : 1.0;   // his own goal toward -x (team 0) / +x
                ++S.tr_loss;
                for (std::uint8_t p2 = 0; p2 < N && p2 < 32; ++p2) {
                    if (W.player(p2).team != lo || W.isKeeper(p2)) continue;
                    auto vh = [&](int j) { return home * (fl_f[j + 1].x[p2] - fl_f[j - 1].x[p2]) / 0.4; };
                    const double d = std::hypot(f.x[p2] - f.bx, f.y[p2] - f.by);
                    const int b = d < 10 ? 0 : d < 20 ? 1 : d < 35 ? 2 : 3;
                    if (vh(i) > 0.5) { ++S.tr_skip[b]; continue; }
                    double got = -1; bool back = false;
                    for (int j = 1; j <= 25; ++j) {
                        const int q = i + j;
                        if (q + 1 >= F || fl_f[q].a != f.a || fl_f[q].k != f.k + 6L * j || fl_f[q + 1].k != fl_f[q].k + 6) { back = true; break; }
                        if (vh(q) >= 2.0) { got = j * 0.2; break; }
                    }
                    if (got >= 0) S.tr_t[b].push_back(got);
                    else if (!back) ++S.tr_none[b];
                    if (got >= 0 || !back) {   // 12/04 by role, ahead of the ball (0) or goal-side of it (1)
                        const int ri = role(p2), ab = home * (f.x[p2] - f.bx) < 0 ? 0 : 1;
                        if (ri >= 0 && ri < 6) { ++S.trr_n[ri][ab]; S.trr_none[ri][ab] += got < 0; S.trr_w1[ri][ab] += got >= 0 && got <= 1.0; }
                    }
                    if (turn_diag && (got >= 0 || !back)) {   // 12/04 TURN DIAG (record only): when his read turned, his job then, his target's gap
                        int fl = -1;                           // home, his speed home 0.6 s after his read turned
                        for (int j = 0; j <= 25 && i + j + 1 < F && fl_f[i + j].a == f.a; ++j) { const int r = fl_f[i + j].rd[p2]; if (r == 2 || r == 3 || r == 5) { fl = j; break; } }
                        double gap = -99, v6 = -99; int why = -1;
                        if (fl >= 0) { const auto& g = fl_f[i + fl]; gap = home * (g.tx[p2] - g.x[p2]); why = g.why[p2];
                            const int q6 = i + fl + 3; if (q6 + 1 < F && fl_f[q6].a == f.a) v6 = vh(q6); }
                        double pk = 0, disp = -99; int j5 = 1;   // peak speed home, m home over 5 s (the loss held 5 s)
                        for (; j5 <= 25; ++j5) { const int q = i + j5; if (q + 1 >= F || fl_f[q].a != f.a || fl_f[q].k != f.k + 6L * j5 || fl_f[q + 1].k != fl_f[q].k + 6) break; pk = std::max(pk, vh(q)); }
                        if (j5 > 25) disp = home * (fl_f[i + 25].x[p2] - f.x[p2]);
                        std::fprintf(stderr, "TURN_DIAG role=%d beh=%.1f b=%d d=%.1f flip=%.1f got=%.1f why=%d gap=%.1f v6=%.2f pk=%.2f disp=%.1f\n", role(p2), home * (f.x[p2] - f.bx), b, d, fl < 0 ? -1.0 : fl * 0.2, got, why, gap, v6, pk, disp);
                    }
                }
            }
        }
        {   // §8.225 ARRIVE (benchmarks_tracking_arrive.py): the ball inside 12 m of a goal centre, 16 m+ out within the 2 s
            // before; the defending side at -1 / 0 / +0.5 / +1 / +2 s (5 Hz frames, contiguous only)
            const int F = static_cast<int>(fl_f.size());
            long last_far[2] = {-1000000, -1000000};
            for (int i = 0; i < F; ++i) {
                const auto& f = fl_f[i]; const int dt = f.a ^ 1; const double gx = dt == 0 ? -hx : hx;
                const double db = std::hypot(gx - f.bx, f.by);
                if (db >= 16) { last_far[dt] = f.k; continue; }
                if (db >= 12 || f.k - last_far[dt] > 60) continue;
                last_far[dt] = -1000000;
                static const int kOff[5] = {-30, 0, 18, 30, 60};   // ticks (30 Hz): -1 / 0 / +0.6 / +1 / +2 s on the 5 Hz grid
                for (int t = 0; t < 5; ++t) {
                    const long kt = f.k + kOff[t]; int q = i + kOff[t] / 6;
                    Stats::ArR r;
                    if (q >= 1 && q < F && fl_f[q].k == kt && fl_f[q - 1].k == kt - 6) {
                        const auto& g = fl_f[q]; const auto& g1 = fl_f[q - 1];
                        const double dbb = std::hypot(gx - g.bx, g.by);
                        std::vector<double> dep, drop; int gs = 0, dl = 0, fast = 0;
                        for (std::uint8_t j = 0; j < N && j < 32; ++j) {
                            if (W.player(j).team != dt || W.isKeeper(j)) continue;
                            if (std::hypot(gx - g.x[j], g.y[j]) < dbb) ++gs;
                            if (std::fabs(gx - g.x[j]) < std::fabs(gx - g.bx)) ++dl;
                            dep.push_back(std::fabs(gx - g.x[j]));
                            const double dr = (std::fabs(gx - g1.x[j]) - std::fabs(gx - g.x[j])) / 0.2;
                            drop.push_back(dr); fast += dr > 4;
                        }
                        std::sort(dep.begin(), dep.end()); std::sort(drop.begin(), drop.end());
                        r = Stats::ArR{static_cast<double>(gs), static_cast<double>(dl), dep.size() > 1 ? (dep[0] + dep[1]) / 2 : 0, dbb, drop.empty() ? 0 : drop[drop.size() / 2], static_cast<double>(fast), true, std::fabs(gx - g.bx), std::fabs(g.by)};
                    }
                    S.ar[t].push_back(r);
                }
            }
        }
        {   // §8.217 THE PASS IN FLIGHT (benchmarks_tracking_flight.py): receipts = a spell after a mate's spell 0.4-3 s before, ball live between
            const int F = static_cast<int>(fl_f.size());
            std::vector<int> nb(F, -1);
            for (int i = 0; i < F; ++i) { const auto& f = fl_f[i]; if (f.bz > 1.5) continue; double bd = 1.5;
                for (std::uint8_t j = 0; j < N && j < 32; ++j) { const double d = std::hypot(f.x[j] - f.bx, f.y[j] - f.by); if (d <= bd) { bd = d; nb[i] = j; } } }
            auto nextTo = [&](int i) { return i + 1 < F && fl_f[i + 1].k == fl_f[i].k + 6; };
            struct Sp { int i0, i1, pid; }; std::vector<Sp> sp;
            for (int i = 0; i < F; ) { if (nb[i] < 0) { ++i; continue; } int j = i; while (nextTo(j) && nb[j + 1] == nb[i]) ++j; if (j > i) sp.push_back(Sp{i, j, nb[i]}); i = j + 1; }
            auto teamOf = [&](int j) { return static_cast<int>(W.player(static_cast<std::uint8_t>(j)).team); };
            auto kp = [&](int j) { return W.isKeeper(static_cast<std::uint8_t>(j)); };
            auto optsAt = [&](const FlF& f, int pid, int tm, int& n, std::vector<double>& nds, int z = -1) {
                n = 0; const double px = f.x[pid], py = f.y[pid];
                for (int q = 0; q < N && q < 32; ++q) {
                    if (q == pid || teamOf(q) != tm || kp(q)) continue;
                    const double tx = f.x[q], ty = f.y[q], L = std::hypot(tx - px, ty - py);
                    if (L < 5) continue;
                    double nd = 1e9; for (int o = 0; o < N && o < 32; ++o) if (teamOf(o) != tm) nd = std::min(nd, std::hypot(f.x[o] - tx, f.y[o] - ty));
                    nds.push_back(nd);
                    int no = -1; { double bd2 = 1e9; for (int o = 0; o < N && o < 32; ++o) if (teamOf(o) != tm) { const double d = std::hypot(f.x[o] - tx, f.y[o] - ty); if (d < bd2) { bd2 = d; no = o; } } }
                    const double ux = (tx - px) / L, uy = (ty - py) / L; bool tf = false;
                    for (double sd = 2.0; sd <= L + 1e-9 && !tf; sd += 0.5) {
                        const double qx = px + ux * sd, qy = py + uy * sd, tb = sd / 11.0, tr = 0.3 + std::max(0.0, std::hypot(tx - qx, ty - qy) - 0.5) / 7.0;
                        for (int o = 0; o < N && o < 32 && !tf; ++o) if (teamOf(o) != tm) { const double to = 0.3 + std::max(0.0, std::hypot(f.x[o] - qx, f.y[o] - qy) - 0.5) / 7.0; tf = to < tb && to < tr; }
                    }
                    n += tf ? 0 : 1;
                    if (z >= 0 && no >= 0 && L >= 10 && L < 30) {   // the nearest opponent's metres toward the ball (u) and toward the goal the receiver attacks (g)
                        const double u = -((f.x[no] - tx) * ux + (f.y[no] - ty) * uy), g = (f.x[no] - tx) * (tm == 0 ? 1.0 : -1.0);
                        { const double ndm = std::hypot(f.x[no] - tx, f.y[no] - ty); const int nb = ndm < 2 ? 0 : ndm < 4 ? 1 : ndm < 6 ? 2 : ndm < 9 ? 3 : 4; ++S.nb_n[z][nb]; S.nb_f[z][nb] += !tf; }
                        S.fl_u[z].push_back(u); S.fl_g[z].push_back(g); ++S.fl_sn[z]; S.fl_bs[z] += u > 0; S.fl_gs[z] += g > 0; S.fl_bf[z][u > 0] += !tf; ++S.fl_bn[z][u > 0];
                    }
                } };
            for (const Sp& c : sp) { if (kp(c.pid)) continue; const int tm = teamOf(c.pid);   // §8.217 THE SLIDE: each mate role's m toward the ball's side, by |ball y|
                for (int t = c.i0; t <= c.i1; ++t) { const FlF& f = fl_f[t]; const double sg = f.by >= 0 ? 1.0 : -1.0; const int yb = std::min(3, static_cast<int>(std::fabs(f.by) / 8.0));
                    for (int q = 0; q < N && q < 32; ++q) { if (teamOf(q) != tm || kp(q)) continue; const int r = role(static_cast<std::uint8_t>(q)); if (r < 0 || r > 5) continue; ++S.sl_n2[yb][r]; S.sl_s2[yb][r] += f.y[q] * sg; } } }
            for (const Sp& c : sp) { if (kp(c.pid)) continue; const int tm = teamOf(c.pid);   // §8.221 ROLE WIDTH: by the ball's |y| (4 m bins), each role's pair / lone man, the carrier out
                int sides[32] = {}; int srole[32]; for (int q = 0; q < 32; ++q) srole[q] = -1;
                for (int t = c.i0; t <= c.i1; ++t) { const FlF& f = fl_f[t]; const double sg = f.by >= 0 ? 1.0 : -1.0; const int b = std::min(7, static_cast<int>(std::fabs(f.by) / 4.0));
                    int men[6][4]; int nm[6] = {}; bool hasc[6] = {};
                    for (int q = 0; q < N && q < 32; ++q) { if (teamOf(q) != tm || kp(q)) continue; const int r = role(static_cast<std::uint8_t>(q)); if (r < 0 || r > 5) continue; if (q == c.pid) hasc[r] = true; else if (nm[r] < 4) men[r][nm[r]++] = q; }
                    for (int r = 0; r < 6; ++r) { if (hasc[r]) continue;
                        if (nm[r] == 2) { const double a = f.y[men[r][0]] * sg, d = f.y[men[r][1]] * sg; S.rw_pc[b][r].push_back((a + d) / 2); S.rw_pg[b][r].push_back(std::fabs(a - d)); }
                        else if (nm[r] == 1) { const int q = men[r][0]; const double s2 = f.y[q] * sg; S.rw_ly[b][r].push_back(std::fabs(f.y[q])); ++S.rw_ln[b][r]; S.rw_lb[b][r] += s2 > 0; (s2 > 0 ? S.rw_lnr : S.rw_lfr)[b][r].push_back(s2);
                            if (std::fabs(f.by) < 8) { sides[q] |= f.y[q] >= 0 ? 1 : 2; srole[q] = r; S.rw_lcy[r].push_back(std::fabs(f.y[q])); } } } }
                for (int q = 0; q < 32; ++q) if (srole[q] >= 0) { ++S.rw_lsp[srole[q]]; S.rw_lsk[srole[q]] += sides[q] != 3; } }
            for (const Sp& c : sp) { if (kp(c.pid)) continue; const int tm = teamOf(c.pid); const double g = tm == 0 ? 1.0 : -1.0;   // §8.226 WING MATES: the ball wide, his mates in its zone
                const int cr = role(static_cast<std::uint8_t>(c.pid));
                for (int t = c.i0; t <= c.i1; ++t) { const FlF& f = fl_f[t]; if (std::fabs(f.by) < 20.16) continue;
                    const double tl = hx - f.bx * g; if (tl >= 52) continue; const int b = tl < 18 ? 0 : tl < 35 ? 1 : 2; const double sg = f.by > 0 ? 1.0 : -1.0;
                    ++S.wm_f[b]; if (cr >= 0 && cr < 6) ++S.wm_car[b][cr]; int k = 0;
                    for (int q = 0; q < N && q < 32; ++q) { if (q == c.pid || teamOf(q) != tm || kp(q) || f.y[q] * sg < 20.16) continue;
                        const double t2 = hx - f.x[q] * g; if ((t2 < 18 ? 0 : t2 < 35 ? 1 : t2 < 52 ? 2 : 3) != b) continue;
                        ++k; const double ah = (f.x[q] - f.bx) * g, in = (f.by - f.y[q]) * sg; S.wm_ah[b].push_back(ah); S.wm_in[b].push_back(in);
                        const int r = role(static_cast<std::uint8_t>(q)); if (r >= 0 && r < 6) { ++S.wm_r[b][r]; S.wm_rah[b][r].push_back(ah); S.wm_rin[b][r].push_back(in); } }
                    ++S.wm_k[b][std::min(k, 3)]; } }
            for (const Sp& c : sp) { if (kp(c.pid)) continue; const int tm = teamOf(c.pid);   // §8.219 SPACING: each outfielder's nearest outfield mate; close pairs 1 s on
                for (int t = c.i0; t <= c.i1; ++t) { const FlF& f = fl_f[t];
                    const double tlz = hx - f.bx * (tm == 0 ? 1.0 : -1.0); const int z = tlz < 35 ? 0 : tlz < 52 ? 1 : 2;
                    S.ay_b[z].push_back(std::fabs(f.by));
                    int out[16]; int no = 0; for (int q = 0; q < N && q < 32 && no < 16; ++q) if (teamOf(q) == tm && !kp(q)) out[no++] = q;
                    for (int a1 = 0; a1 < no; ++a1) { double nd = 99; for (int b1 = 0; b1 < no; ++b1) if (b1 != a1) nd = std::min(nd, static_cast<double>(std::hypot(f.x[out[a1]] - f.x[out[b1]], f.y[out[a1]] - f.y[out[b1]])));
                        S.spc[z].push_back(nd); const int r = role(static_cast<std::uint8_t>(out[a1])); if (r >= 0 && r < 6) { S.spc_r[z][r].push_back(nd); S.ay_r[z][r].push_back(std::fabs(f.y[out[a1]])); S.ay_yb[std::min(3, static_cast<int>(std::fabs(f.by) / 8.0))][r].push_back(std::fabs(f.y[out[a1]])); } }
                    if ((t - c.i0) % 5 == 0 && t + 5 < F && fl_f[t + 5].k == f.k + 30) { const FlF& f2 = fl_f[t + 5];
                        for (int a1 = 0; a1 < no; ++a1) for (int b1 = a1 + 1; b1 < no; ++b1) { const int qa = out[a1], qb = out[b1]; if (qa == c.pid || qb == c.pid) continue;
                            const double d0 = std::hypot(f.x[qa] - f.x[qb], f.y[qa] - f.y[qb]); if (d0 >= 8) continue;
                            S.spc_p[z][d0 < 4 ? 0 : 1].push_back(std::hypot(f2.x[qa] - f2.x[qb], f2.y[qa] - f2.y[qb]) - d0); } } } }
            for (std::size_t u = 0; u < sp.size(); ++u) {   // §8.220 INWARD: the ball's |y| change on a carry (spell first → last) and a pass (to the next mate's spell)
                const Sp& c = sp[u]; if (kp(c.pid)) continue; const int tm = teamOf(c.pid);
                auto zb = [&](const FlF& f) { const double tlz = hx - f.bx * (tm == 0 ? 1.0 : -1.0); return tlz < 35 ? 0 : tlz < 52 ? 1 : 2; };
                { const FlF& f = fl_f[c.i0]; const double y0 = std::fabs(f.by); S.in_c[zb(f)][std::min(2, static_cast<int>(y0 / 10))].push_back(std::fabs(fl_f[c.i1].by) - y0); }
                if (u + 1 < sp.size()) { const Sp& n = sp[u + 1]; const int fl = n.i0 - c.i1;
                    if (!kp(n.pid) && n.pid != c.pid && teamOf(n.pid) == tm && fl >= 2 && fl <= 15 && fl_f[n.i0].k - fl_f[c.i1].k == 6L * fl) {
                        const FlF& f = fl_f[c.i1]; const double y0 = std::fabs(f.by); S.in_p[zb(f)][std::min(2, static_cast<int>(y0 / 10))].push_back(std::fabs(fl_f[n.i0].by) - y0); } }
            }
            static const int off[5] = {-4, -2, 0, 2, 4};
            for (std::size_t u = 1; u < sp.size(); ++u) {
                const Sp& c = sp[u]; const Sp& p = sp[u - 1];
                if (kp(c.pid) || p.pid == c.pid || teamOf(p.pid) != teamOf(c.pid)) continue;
                const int fl = c.i0 - p.i1; if (fl < 2 || fl > 15) continue;
                const int a0 = std::min(p.i1, c.i0 + off[0]), a1 = c.i0 + off[4];
                if (a0 < 0 || a1 >= F || fl_f[a1].k - fl_f[a0].k != 6L * (a1 - a0)) continue;
                const int tm = teamOf(c.pid); const FlF& f0 = fl_f[c.i0];
                const double tlz = hx - f0.bx * (tm == 0 ? 1.0 : -1.0); const int z = tlz < 35 ? 0 : tlz < 52 ? 1 : 2;
                ++S.fl_n[z]; S.fl_fl[z].push_back(fl / 5.0);
                for (int oi = 0; oi < 5; ++oi) { int n; std::vector<double> nds; optsAt(fl_f[c.i0 + off[oi]], c.pid, tm, n, nds, off[oi] == 0 ? z : -1);
                    if (off[oi] == 0) { const int wy = std::min(2, static_cast<int>(std::fabs(fl_f[c.i0].y[c.pid]) / 10.0)); ++S.fl_wy[z][wy]; S.fl_wy3[z][wy] += n >= 3; S.fl_wys[z][wy] += n; }
                    ++S.fl_o[z][oi]; S.fl_os[z][oi] += n; S.fl_o3[z][oi] += n >= 3; S.fl_nd[z][oi].insert(S.fl_nd[z][oi].end(), nds.begin(), nds.end()); }
                for (int q = 0; q < N && q < 32; ++q) { if (q == c.pid) continue; const double dd = std::hypot(f0.x[q] - f0.x[c.pid], f0.y[q] - f0.y[c.pid]);   // local numbers round the receiver
                    if (dd < 10) ++S.fl_ln[z][teamOf(q) == tm][0]; if (dd < 20) ++S.fl_ln[z][teamOf(q) == tm][1]; }
                { const int r = role(static_cast<std::uint8_t>(c.pid)); if (r >= 0 && r < 6) { ++S.fl_rr[z][r]; S.fl_ryr[z][r].push_back(std::fabs(f0.y[c.pid])); } S.fl_ry[z].push_back(std::fabs(f0.y[c.pid])); }
                for (int q = 0; q < N && q < 32; ++q) { if (teamOf(q) != tm || q == c.pid || kp(q)) continue; const int r = role(static_cast<std::uint8_t>(q)); if (r < 0 || r > 5) continue;
                    S.fl_rd[z][r].push_back(std::hypot(f0.x[q] - f0.x[c.pid], f0.y[q] - f0.y[c.pid])); S.fl_rl[z][r].push_back((f0.x[q] - f0.x[c.pid]) * (tm == 0 ? 1.0 : -1.0)); }
                const FlF& fa = fl_f[p.i1]; const FlF& fb = f0; const double T = fl / 5.0;
                {   // §8.218 THE PICK: at the passer's last frame, the one picked v his other free options
                    const int pp = p.pid; const double pxx = fa.x[pp], pyy = fa.y[pp], asg = tm == 0 ? 1.0 : -1.0;
                    bool hg = false; double got[5] = {}; std::vector<std::array<double, 4>> oth;
                    for (int q = 0; q < N && q < 32; ++q) {
                        if (teamOf(q) != tm || q == pp || kp(q)) continue;
                        const double x = fa.x[q], y = fa.y[q], L = std::hypot(x - pxx, y - pyy);
                        if (L < 5) continue;
                        const double ux = (x - pxx) / L, uy = (y - pyy) / L; bool tf = false;
                        for (double sd = 2.0; sd <= L + 1e-9 && !tf; sd += 0.5) {
                            const double qx = pxx + ux * sd, qy = pyy + uy * sd, tb = sd / 11.0, tr = 0.3 + std::max(0.0, std::hypot(x - qx, y - qy) - 0.5) / 7.0;
                            for (int o = 0; o < N && o < 32 && !tf; ++o) if (teamOf(o) != tm) { const double to = 0.3 + std::max(0.0, std::hypot(fa.x[o] - qx, fa.y[o] - qy) - 0.5) / 7.0; tf = to < tb && to < tr; }
                        }
                        int nm = 0; for (int q2 = 0; q2 < N && q2 < 32; ++q2) if (teamOf(q2) == tm && q2 != q && q2 != pp && !kp(q2) && std::hypot(fa.x[q2] - x, fa.y[q2] - y) < 10) ++nm;
                        const std::array<double, 4> at{std::fabs(y), static_cast<double>(nm), L, (x - pxx) * asg};
                        if (q == c.pid) { hg = true; for (int i = 0; i < 4; ++i) got[i] = at[i]; got[4] = !tf; }
                        else if (!tf) oth.push_back(at);
                    }
                    if (hg) { ++S.pi_n[z]; S.pi_f[z] += got[4] > 0;
                        if (got[4] > 0 && !oth.empty()) { ++S.pi_m[z]; S.pi_o[z] += static_cast<long>(oth.size());
                            double mnL = 1e9, mxY = -1, mnM = 1e9, mxF = -1e9;
                            for (const auto& o : oth) { for (int i = 0; i < 4; ++i) S.pi_x[z][i].push_back(o[i]); mnL = std::min(mnL, o[2]); mxY = std::max(mxY, o[0]); mnM = std::min(mnM, o[1]); mxF = std::max(mxF, o[3]); }
                            for (int i = 0; i < 4; ++i) S.pi_g[z][i].push_back(got[i]);
                            S.pi_near[z] += got[2] <= mnL; S.pi_wide[z] += got[0] >= mxY; S.pi_lone[z] += got[1] <= mnM; S.pi_fwd[z] += got[3] >= mxF; } }
                }
                for (int q = 0; q < N && q < 32; ++q) { if (kp(q)) continue; const double v = std::hypot(fb.x[q] - fa.x[q], fb.y[q] - fa.y[q]) / T; (teamOf(q) != tm ? S.fl_vd[z] : S.fl_va[z]).push_back(v); }
                for (int q = 0; q < N && q < 32; ++q) { if (teamOf(q) != tm || q == c.pid || kp(q)) continue;
                    double na = 1e9, nb2 = 1e9; for (int o = 0; o < N && o < 32; ++o) if (teamOf(o) != tm) { na = std::min(na, static_cast<double>(std::hypot(fa.x[o] - fa.x[q], fa.y[o] - fa.y[q]))); nb2 = std::min(nb2, static_cast<double>(std::hypot(fb.x[o] - fb.x[q], fb.y[o] - fb.y[q]))); }
                    S.fl_cl[z].push_back(na - nb2); }
            }
        }
        for (std::uint8_t j = 0; j < N && j < 32; ++j) {   // §8.189: within-man slope, pooled by role
            if (sl_c[j] < 50) continue;
            const double n = static_cast<double>(sl_c[j]);
            S.sl_xy[role(j)] += sl_by[j] - sl_b[j] * sl_y[j] / n; S.sl_xx[role(j)] += sl_bb[j] - sl_b[j] * sl_b[j] / n; S.sl_n[role(j)] += sl_c[j];
        }
        for (const auto& r : bt_rec) {   // §8.186: a shot / goal by the passer's side within 10 s of the kick
            bool sh = false, gl = false;
            for (long t : bt_shotk[r.team]) if (t > r.k0 && t <= r.k0 + 300) sh = true;
            for (long t : bt_goalk[r.team]) if (sh && t > r.k0 && t <= r.k0 + 330) gl = true;
            ++S.bt_n[r.high][r.ok]; S.bt_shot[r.high][r.ok] += sh; S.bt_goal[r.high][r.ok] += gl;
        }
        for (std::uint8_t j = 0; j < N; ++j) if (!W.isKeeper(j)) ++S.ro_n[role(j)];
        S.ro_sides += 2;
        { const auto& D = W.carryDiag(); auto& A = S.cd; A.n += D.n; A.chase += D.chase; A.wfull += D.wfull; A.contact += D.contact; A.wish += D.wish.toDouble(); A.after += D.after.toDouble(); A.desire += D.desire.toDouble(); A.gait += D.gait.toDouble(); A.top += D.top.toDouble(); A.vw += D.vw.toDouble(); A.v1 += D.v1.toDouble(); A.ang += D.ang.toDouble(); for (int q = 0; q < 8; ++q) { A.vb[q] += D.vb[q]; A.vwb[q] += D.vwb[q]; } }   // §8.233
        S.bblk += W.bodyBlocks(0) + W.bodyBlocks(1);   // §8.269
        { const auto& C = W.chargeDiag(); S.ch_k += C.kicks; S.ch_kept += C.kept; S.ch_loose += C.loose; for (int q = 0; q < 4; ++q) { S.ch_tl[q] += C.tl[q]; S.ch_gl[q] += C.gl[q]; S.ch_rtl[q] += C.rtl[q]; S.ch_wide[0][q] += C.widest[0][q]; S.ch_wide[1][q] += C.widest[1][q]; S.ch_r0f[q] += C.rtl0_from[q]; }
          for (int a = 0; a < 4; ++a) for (int q = 0; q < 5; ++q) { S.chb_k[a][q] += C.by_kicks[a][q]; S.chb_kept[a][q] += C.by_kept[a][q]; S.chb_loose[a][q] += C.by_loose[a][q]; } }   // §8.271
        S.aer_d += W.aerialDuels(); S.aer_l += W.aerialLone(); S.aer_c += W.headersClear(0) + W.headersClear(1); S.aer_g += W.headersAtGoal(0) + W.headersAtGoal(1);   // §8.172
        S.woodwork += W.woodworkShots(); S.frame += W.woodworkHits();   // Law 1/10 (mig 5382)
        for (std::uint8_t t = 0; t < 2; ++t) { S.yel += W.yellowCards(t); S.yel2 += W.secondYellows(t); S.red += W.redCards(t); }
        S.abandoned += W.abandonedMatches();   // Law 12.4 / Law 3 (mig 5384)
        const int hg = mg[0], ag = mg[1];
        if (hg > ag) ++S.w; else if (hg == ag) ++S.d; else ++S.l;
    }

    // ── the report ──────────────────────────────────────────────────────
    const double nm = matches, tm = 2.0 * matches;
    if (!fixtures.empty()) {
        std::printf("FIXTURES (rotating, %d): ", matches);
        for (std::size_t i = 0; i < fixtures.size(); ++i) std::printf("%s%s", i ? "; " : "", fixtures[i].c_str());
        std::printf("\nhome sides over %d matches: W%ld D%ld L%ld | goals %.2f - %.2f\n", matches, S.w, S.d, S.l, S.goals[0] / nm, S.goals[1] / nm);
        std::printf("home shots %.1f/match\naway shots %.1f/match\n", S.shots[0] / nm, S.shots[1] / nm);
    } else {
        std::printf("%s vs %s over %d matches: W%ld D%ld L%ld | goals %.2f - %.2f\n", names.team_home.c_str(), names.team_away.c_str(),
                    matches, S.w, S.d, S.l, S.goals[0] / nm, S.goals[1] / nm);
        std::printf("%s shots %.1f/match\n%s shots %.1f/match\n", names.team_home.c_str(), S.shots[0] / nm, names.team_away.c_str(), S.shots[1] / nm);
    }
    {
        const double sh = std::max(1L, S.shots[0] + S.shots[1]);
        std::printf("SHOTS a team-match %.1f, goals %.2f, %.1f%% scored; by distance:", (S.shots[0] + S.shots[1]) / tm, (S.goals[0] + S.goals[1]) / tm,
                    100.0 * (S.goals[0] + S.goals[1]) / sh);
        std::printf(" WOODWORK shots a team-match %.2f, %.1f%% of shots (real StatsBomb PL 15/16 \"Post\" 0.22, 1.7%%; every contact %.2f);", S.woodwork / tm, 100.0 * S.woodwork / sh, S.frame / tm);
        for (int i = 0; i < 4; ++i) std::printf(" %s %.0f%% (scored %.1f%%);", kDistName[i], 100.0 * S.shot_band[i] / sh, 100.0 * S.band_goal[i] / std::max(1L, S.shot_band[i]));
        {   // §8.135: by where it was aimed (StatsBomb PL 15/16 goal % of on-target shots in brackets)
            static const double kReal[12] = {23.6, 22.5, 46.8, 44.4, 15.5, 22.8, 41.2, 41.7, 16.7, 28.2, 47.0, 51.8};
            std::printf("\n   BY AIMED CELL (from centre 0-1/1-2/2-3/3-3.66 m x height 0-0.5/0.5-1.5/1.5-2.44): n, goal %% (real of on target) / held %% / parried %%; aimed off target %ld\n", S.pc_n[0]);
            for (int h = 0; h < 3; ++h) {
                std::printf("     ");
                for (int l = 0; l < 4; ++l) {
                    const int c = 1 + l + 4 * h; const long n = S.pc_n[c];
                    std::printf(" %4ld %4.1f (%4.1f) /%4.1f /%4.1f |", n, n ? 100.0 * S.pc_g[c] / n : 0.0, kReal[c - 1], n ? 100.0 * S.pc_k[c] / n : 0.0, n ? 100.0 * S.pc_p[c] / n : 0.0);
                }
                std::printf("\n");
            }
        }
        {
            static const int kRealSave[4][7] = {{88, 73, 50, 41, 24, 19, 7}, {97, 94, 88, 66, 48, 30, 5}, {100, 95, 97, 90, 78, 71, 23}, {100, 100, 100, 93, 78, 100, 30}};
            std::printf("   SAVE CURVE (aimed on target, saved or scored): save %% by the keeper's gap along the line 0-0.5 … 3+ m, n; real StatsBomb in brackets\n");
            for (int bnd = 0; bnd < 4; ++bnd) {
                std::printf("     %s", kDistName[bnd]);
                for (int g = 0; g < 7; ++g)
                    std::printf("  %3.0f(%3d) n%-3ld", S.sc_n[bnd][g] ? 100.0 * S.sc_s[bnd][g] / S.sc_n[bnd][g] : -1.0, kRealSave[bnd][g], S.sc_n[bnd][g]);
                std::printf("\n");
            }
        }
        {   // §8.138: bodies in the lane (StatsBomb PL 15/16 freeze frames in brackets)
            static const double kShare[4] = {28.6, 50.7, 17.0, 3.8}, kBlk[4] = {7.6, 34.4, 44.9, 51.8};
            long t = 0; for (long x : S.ln_n) t += x;
            std::printf("\n   LANE ±1 m at the strike (outfield opponents between ball and goal centre): share / blocked by an outfielder —");
            for (int i = 0; i < 4; ++i) std::printf(" %d%s %.1f%% (%.1f) / %.1f%% (%.1f);", i, i == 3 ? "+" : "", t ? 100.0 * S.ln_n[i] / t : 0.0, kShare[i],
                                                    S.ln_n[i] ? 100.0 * S.ln_b[i] / S.ln_n[i] : 0.0, kBlk[i]);
            if (!S.ln_near.empty()) {
                std::vector<double> v = S.ln_near; std::sort(v.begin(), v.end());
                std::printf("\n   nearest outfield opponent to the lane p25 / median / p75 %.2f / %.2f / %.2f m (real 0.23 / 0.56 / 1.12)", v[v.size() / 4], v[v.size() / 2], v[v.size() * 3 / 4]);
                std::vector<double> w = S.sh_near; std::sort(w.begin(), w.end());
                std::vector<double> h = S.sh_held; std::sort(h.begin(), h.end());
                std::printf("\n   nearest outfield opponent to the SHOOTER p25 / median / p75 %.2f / %.2f / %.2f m (real 1.19 / 1.95 / 3.06), goal-side %.0f%% (70.2; benchmarks_statsbomb_shotnear.py); on the ball before the shot median %.2f s (p75 %.2f)",
                            w[w.size() / 4], w[w.size() / 2], w[w.size() * 3 / 4], 100.0 * S.sh_gs / w.size(), h[h.size() / 2], h[h.size() * 3 / 4]);
                {   // §8.186 SHOT CONTEXT — benchmarks_statsbomb_shotcontext.py
                    static const double rgs[5] = {4.8, 9.1, 10.6, 13.2, 62.3}, rgg[5] = {39.4, 21.5, 14.9, 9.3, 4.5};
                    static const double rtb[4] = {19.6, 16.0, 26.7, 37.7}, rtg[4] = {8.7, 9.0, 10.4, 9.3}; static const int rtm[4] = {5, 4, 4, 5};
                    static const char* tl[4] = {"0-5", "5-10", "10-20", "20+"};
                    long ns = 0; for (long v : S.sx_gs) ns += v; ns = std::max(1L, ns);
                    std::printf("\n   SHOT CONTEXT (real StatsBomb PL 15/16 in brackets): GOAL-SIDE outfield opponents 0/1/2/3/4+, share %% [goal %%]:");
                    for (int g = 0; g < 5; ++g) std::printf(" %d%s %.1f (%.1f) [%.1f (%.1f)];", g, g == 4 ? "+" : "", 100.0 * S.sx_gs[g] / ns, rgs[g], 100.0 * S.sx_gs_g[g] / std::max(1L, S.sx_gs[g]), rgg[g]);
                    std::printf("\n     since the possession began, s: share %% [goal %%] {goal-side median}:");
                    for (int t = 0; t < 4; ++t) {
                        auto v = S.sx_tb_gs[t]; std::sort(v.begin(), v.end());
                        std::printf(" %s %.1f (%.1f) [%.1f (%.1f)] {%d (%d)};", tl[t], 100.0 * S.sx_tb[t] / ns, rtb[t], 100.0 * S.sx_tb_g[t] / std::max(1L, S.sx_tb[t]), rtg[t], v.empty() ? 0 : v[v.size() / 2], rtm[t]);
                    }
                    static const char* bl[4] = {"<12", "12-18", "18-25", "25+"}; static const int rb[4][3] = {{1, 2, 4}, {3, 4, 5}, {5, 6, 7}, {5, 7, 8}};
                    std::printf("\n     goal-side by the shot's distance p25 / median / p75:");
                    for (int d = 0; d < 4; ++d) {
                        auto v = S.sx_bd_gs[d]; std::sort(v.begin(), v.end());
                        if (v.empty()) continue;
                        std::printf(" %s %d / %d / %d (%d / %d / %d);", bl[d], v[v.size() / 4], v[v.size() / 2], v[v.size() * 3 / 4], rb[d][0], rb[d][1], rb[d][2]);
                    }
                    {   // §8.307 POSSESSIONS WON — benchmarks_statsbomb_quickshots.py (real StatsBomb PL 15/16 in brackets)
                        static const double rp[3] = {0.41, 1.47, 40.45}, rq[3] = {0.05, 0.12, 0.10}, rg[3] = {0.004, 0.005, 0.017};
                        static const char* zl[3] = {"0-18", "18-35", "35+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   POSSESSIONS WON in open play (the other side had a man on it; m off the goal attacked) a team-match | shots within 5 s | goals (real StatsBomb PL 15/16):");
                        for (int z = 0; z < 3; ++z) std::printf(" %s %.2f (%.2f) | %.2f (%.2f) | %.3f (%.3f);", zl[z], S.pwz_n[z] / tmo, rp[z], S.pwz_q[z] / tmo, rq[z], S.pwz_g[z] / tmo, rg[z]);
                        static const char* kl[6] = {"pass", "clearance", "block", "header pass", "ball forward", "other"};
                        for (int z = 0; z < 2; ++z) { std::printf("\n     won %s by the losing side's last touch, a team-match:", zl[z]); for (int c6 = 0; c6 < 6; ++c6) std::printf(" %s %.2f;", kl[c6], S.pwz_k[z][c6] / tmo); }
                    }
                    {   // §8.309 OWN-THIRD PASS READ: ground passes from our own third to a man 5 m+ off, the decision's race read at the kick and on the ball as kicked
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   OWN-THIRD PASS READ (ground, from our third, to a man 5 m+; read at the kick / on the ball as kicked: kept | lost a team-match):");
                        for (int a = 1; a >= 0; --a) for (int b = 1; b >= 0; --b)
                            std::printf(" %s/%s %.2f | %.2f (%.1f%% lost);", a ? "ours" : "theirs", b ? "ours" : "theirs", S.or_n[a][b][0] / tmo, S.or_n[a][b][1] / tmo, 100.0 * S.or_n[a][b][1] / std::max(1L, S.or_n[a][b][0] + S.or_n[a][b][1]));
                        static const char* cl[5] = {"0-3", "3-5", "5-8", "8-12", "12+"}; static const char* vl[4] = {"<1", "1-3", "3-5", "5+"};
                        for (int a = 1; a >= 0; --a) {
                            std::printf("\n     lost, as kicked read %s — the cutter's metres off the passer at the kick:", a ? "OURS" : "theirs");
                            for (int c = 0; c < 5; ++c) std::printf(" %s %.2f;", cl[c], S.or_cd[a][c] / tmo);
                            std::printf(" his pace m/s:"); for (int c = 0; c < 4; ++c) std::printf(" %s %.2f;", vl[c], S.or_cv[a][c] / tmo);
                        }
                        static const char* wl[4] = {"read he couldn't reach it", "read him 0.2 s+ later", "read our man first (ours didn't get there)", "other"};
                        std::printf("\n     by the passer's m off his line (real StatsBomb: 0-18 11.85 a team-match, lost 0.39; 18-35 36.98, lost 1.34): 0-18 %.2f, lost %.2f; 18-35 %.2f, lost %.2f;", (S.or_z[0][0] + S.or_z[0][1]) / tmo, S.or_z[0][1] / tmo, (S.or_z[1][0] + S.or_z[1][1]) / tmo, S.or_z[1][1] / tmo);
                        std::printf("\n     0-18 by the passer (real: keeper 6.12, lost 0.04; outfield 5.72, lost 0.35): keeper %.2f, lost %.2f; outfield %.2f, lost %.2f;", (S.or_zk[0][0] + S.or_zk[0][1]) / tmo, S.or_zk[0][1] / tmo, (S.or_zk[1][0] + S.or_zk[1][1]) / tmo, S.or_zk[1][1] / tmo);
                        std::printf("\n     0-18 outfield by height x width (real ground+low inside 3.52 / wide 3.25; high inside 1.93 / wide 2.57): ground inside %.2f (lost %.2f), wide %.2f (lost %.2f); high inside %.2f (lost %.2f), wide %.2f (lost %.2f);", (S.or_zw[0][0][0] + S.or_zw[0][0][1]) / tmo, S.or_zw[0][0][1] / tmo, (S.or_zw[0][1][0] + S.or_zw[0][1][1]) / tmo, S.or_zw[0][1][1] / tmo, (S.or_zw[1][0][0] + S.or_zw[1][0][1]) / tmo, S.or_zw[1][0][1] / tmo, (S.or_zw[1][1][0] + S.or_zw[1][1][1]) / tmo, S.or_zw[1][1][1] / tmo);
                        std::printf("\n     read theirs at the decision — mates safe to feet 0 / 1 / 2+: kept | lost a team-match:"); for (int c = 0; c < 3; ++c) std::printf(" %.2f | %.2f;", S.or_ns[c][0] / tmo, S.or_ns[c][1] / tmo);
                        std::printf("\n     lost, read OURS — why:"); for (int c = 0; c < 4; ++c) std::printf(" %s %.2f;", wl[c], S.or_why[c] / tmo);
                        static const char* el[4] = {"<=0.1 s", "0.1-0.5 s", "0.5 s+", "never"};
                        std::printf("\n     lost, cutter read never reaching — pace as kicked (<12 / 12-16 / 16-20 / 20+ m/s), clean | touched on the way:"); for (int c = 0; c < 4; ++c) std::printf(" %ld | %ld;", S.or_nv[0][c], S.or_nv[1][c]);
                        std::printf("\n     the clean ones, lost after <1.5 / 1.5-3 / 3+ s (read horizon 3 s), receiver not | read there first:"); for (int c = 0; c < 3; ++c) std::printf(" %ld | %ld;", S.or_nc[c][0], S.or_nc[c][1]);
                        std::printf("\n     cutter read late by:"); for (int c = 0; c < 4; ++c) std::printf(" %s %ld;", el[c], S.or_rw[0][c]);
                        std::printf(" our first read early by:"); for (int c = 0; c < 4; ++c) std::printf(" %s %ld;", el[c], S.or_rw[1][c]);
                    }
                    {   // §8.316 OWN-THIRD PASS DIRECTION — real: benchmarks_statsbomb_ownthird_dir.py (StatsBomb PL 15/16)
                        static const double R[5][49] = {
                            {7.66, 23.5, 4, 4, 8.7, 18, 33, 26.5, 14, 15, 13.2, 27, 25, 11.6, 77, 53, 8.7, 75, 55, 3.8, 95, 81, 2.6, 95, 83, 0.7, 98, 90, 0.8, 98, 87, 16.6, 5, 7, 38.4, 9, 11, 19.4, 33, 33, 13.2, 78, 55, 7.3, 92, 70, 5.1, 97, 82},
                            {6.83, 17.2, 1, 1, 15.6, 9, 26, 7.8, 19, 18, 22.0, 30, 38, 8.2, 87, 57, 17.1, 77, 60, 4.9, 96, 79, 5.5, 96, 77, 1.0, 98, 87, 0.8, 95, 98, 17.4, 7, 19, 30.4, 12, 20, 19.9, 40, 36, 14.5, 83, 60, 11.3, 94, 69, 6.5, 97, 85},
                            {38.01, 11.5, 2, 1, 0.8, 11, 9, 30.4, 4, 4, 9.4, 7, 6, 23.6, 14, 15, 13.6, 13, 10, 4.2, 74, 61, 2.9, 64, 46, 2.2, 94, 82, 1.6, 94, 66, 15.2, 6, 7, 42.8, 6, 7, 27.3, 11, 10, 8.1, 43, 31, 3.6, 82, 58, 2.9, 94, 74},
                            {19.30, 11.3, 2, 0, 3.4, 3, 3, 18.4, 4, 3, 15.4, 7, 12, 10.8, 23, 19, 21.9, 23, 26, 4.8, 82, 63, 7.8, 72, 58, 3.0, 96, 85, 3.3, 94, 78, 20.3, 6, 11, 37.5, 9, 12, 20.3, 23, 20, 11.7, 54, 38, 5.9, 88, 69, 4.3, 94, 76},
                            {18.05, 6.4, 1, 1, 2.7, 11, 9, 22.6, 3, 1, 10.5, 18, 8, 7.5, 77, 49, 8.0, 75, 38, 19.2, 99, 68, 8.7, 98, 58, 10.4, 99, 76, 3.9, 99, 70, 2.6, 2, 3, 19.4, 1, 1, 16.9, 7, 3, 9.1, 49, 26, 15.4, 93, 55, 36.6, 99, 69}};
                        static const char* on[5] = {"outfield 0-18 inside", "outfield 0-18 wide", "outfield 18-35 inside", "outfield 18-35 wide", "keeper"};
                        static const char* zn[10] = {"87+ c", "87+ w", "70-87 c", "70-87 w", "52-70 c", "52-70 w", "35-52 c", "35-52 w", "0-35 c", "0-35 w"};
                        static const char* ln[6] = {"5-10", "10-20", "20-30", "30-40", "40-50", "50+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.316 OWN-THIRD PASS DIRECTION (open play, 5 m+, by the passer's spot; StatsBomb PL 15/16 in brackets): share %% | high %% | not completed %%");
                        for (int o = 0; o < 5; ++o) {
                            const double n = std::max(1L, S.od_n[o]);
                            std::printf("\n     %s: %.2f a team-match (%.2f) — by end zone, m off THEIR line:", on[o], S.od_n[o] / tmo, R[o][0]);
                            for (int z = 0; z < 10; ++z) { const double k = std::max(1L, S.od_z[o][z][0]);
                                std::printf("\n       %-8s %5.1f (%4.1f) | %3.0f (%3.0f) | %3.0f (%3.0f)", zn[z], 100.0 * S.od_z[o][z][0] / n, R[o][1 + 3 * z], 100.0 * S.od_z[o][z][1] / k, R[o][2 + 3 * z], 100.0 * S.od_z[o][z][2] / k, R[o][3 + 3 * z]); }
                            std::printf("\n       by length m:");
                            for (int b = 0; b < 6; ++b) { const double k = std::max(1L, S.od_l[o][b][0]);
                                std::printf("\n       %-8s %5.1f (%4.1f) | %3.0f (%3.0f) | %3.0f (%3.0f)", ln[b], 100.0 * S.od_l[o][b][0] / n, R[o][31 + 3 * b], 100.0 * S.od_l[o][b][1] / k, R[o][32 + 3 * b], 100.0 * S.od_l[o][b][2] / k, R[o][33 + 3 * b]); }
                        }
                    }
                    {   // §8.330 BAND TIME — real: benchmarks_tracking_bandtime.py (DFL, 7 matches)
                        static const double R[5][9] = {{62.99, 67.90, 48.12, 60.29, 0.80, 5.45, 4.67, 10.47, 3.75}, {122.87, 85.10, 59.08, 89.79, 1.26, 11.30, 4.54, 10.27, 3.58}, {161.83, 132.47, 54.99, 139.36, 1.18, 9.69, 4.39, 11.05, 3.22},
                                                       {221.41, 173.96, 56.00, 172.14, 1.29, 10.83, 3.80, 11.75, 2.80}, {323.79, 228.07, 58.67, 228.14, 1.52, 12.52, 2.90, 10.81, 2.07}};
                        static const char* zn5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.330 BAND TIME (5 Hz in play; band = the ball's m off the line the side in possession attacks; real DFL in brackets): s on a man | s travelling | on a man %% || stints a team-match | mean s | 3 s+ %% || ball m/s med on a man / travelling | the man's own m/s med");
                        for (int z = 0; z < 5; ++z) {
                            const double on = S.bt_on[z] / 5.0 / tmo, tr = S.bt_tr[z] / 5.0 / tmo, k = std::max(1L, S.bt_k[z]);
                            std::printf("\n     %-6s %6.1f (%6.1f) | %6.1f (%6.1f) | %4.1f (%4.1f) || %6.1f (%6.1f) | %.2f (%.2f) | %4.1f (%4.1f) || %.1f (%.1f) / %.1f (%.1f) | %.1f (%.1f)", zn5[z], on, R[z][0], tr, R[z][1], 100.0 * on / std::max(1e-9, on + tr), R[z][2],
                                        S.bt_k[z] / tmo, R[z][3], S.bt_ks[z] / 5.0 / k, R[z][4], 100.0 * S.bt_k3[z] / k, R[z][5], med(S.bt_bo[z]), R[z][6], med(S.bt_bt[z]), R[z][7], med(S.bt_ms[z]), R[z][8]);
                        }
                    }
                    {   // §8.336 FORWARD PASSES — real: benchmarks_statsbomb_midloss.py (StatsBomb PL 15/16)
                        static const double R[4][16] = {
                            {6.97, 2.38, 7.94, 1.55, 2.04, 0.74, 0.24, 0.16, 0.54, 0.36, 0.93, 0.59, 0.85, 0.55, 0.35, 0.28},
                            {8.02, 2.12, 12.65, 2.11, 3.42, 0.98, 1.47, 0.80, 0.77, 0.42, 1.66, 0.99, 1.64, 1.05, 2.75, 1.76},
                            {7.23, 1.72, 12.81, 1.62, 4.07, 0.86, 1.41, 0.69, 0.80, 0.41, 1.89, 1.08, 2.19, 1.39, 7.01, 4.82},
                            {6.58, 2.00, 11.64, 1.29, 4.37, 0.85, 1.66, 0.66, 0.68, 0.39, 1.58, 0.79, 2.67, 1.51, 18.80, 12.90}};
                        static const char* bn4[4] = {"18-35", "35-52", "52-70", "70+"}; static const char* l4n[4] = {"<10", "10-20", "20-30", "30+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.336 FORWARD PASSES (open play, within 45 deg of their goal, by the kick's m off the line attacked; StatsBomb PL 15/16 in brackets): tried / not completed a team-match");
                        for (int b = 0; b < 4; ++b) {
                            std::printf("\n     %-6s", bn4[b]);
                            for (int h = 0; h < 2; ++h) for (int l = 0; l < 4; ++l)
                                std::printf(" %s %s %.2f (%.2f) / %.2f (%.2f);", h ? "high" : "ground", l4n[l], S.fw_n[b][h][l] / tmo, R[b][8 * h + 2 * l], S.fw_bad[b][h][l] / tmo, R[b][8 * h + 2 * l + 1]);
                        }
                    }
                    {   // §8.335 a pass its kicker has next himself
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.335 PASSES THE KICKER HAS NEXT HIMSELF: %.2f a team-match | deflected off someone %.2f, untouched %.2f | s after med %.2f, m from the kick med %.1f | by his order:", S.sf_n / tmo, S.sf_defl[1] / tmo, S.sf_defl[0] / tmo, med(S.sf_s), med(S.sf_d));
                        for (int w = 0; w < static_cast<int>(ai::kWhyCount) && w < 32; ++w) if (S.sf_why[w]) std::printf(" %s %.2f;", ai::kWhyNames[w], S.sf_why[w] / tmo);
                        std::printf("\n   §8.335 RELEASES THAT WERE NO KICK (not passes): next the man himself %.2f / their outfielder %.2f / their keeper %.2f / out %.2f / a mate %.2f a team-match", S.nk_n[0] / tmo, S.nk_n[1] / tmo, S.nk_n[2] / tmo, S.nk_n[3] / tmo, S.nk_n[4] / tmo);
                    }
                    {   // §8.334 PASS READ BY BAND (ground passes to a man 5 m+ off; the race read at the kick / on the ball as kicked)
                        static const char* bn5[5] = {"own third", "52-70", "35-52", "18-35", "0-18"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.334 PASS READ BY BAND (ground, to a man 5 m+; the kicker's band off the line attacked; a team-match kept | lost by the read at the kick / as kicked): ours/ours; ours/theirs; theirs/ours; theirs/theirs || the lost: the cutter's m off the passer at the kick 0-3 / 3-5 / 5-8 / 8-12 / 12+ | his pace <1 / 1-3 / 3-5 / 5+ m/s | cut within 10 m of the kick / beyond | the pass was for a man <10 / 10-20 / 20+ m off | the cutter at the kick: share of the way along the pass's line med, m off it med");
                        for (int b = 0; b < 5; ++b) {
                            std::printf("\n     %-9s", bn5[b]);
                            for (int a1 = 1; a1 >= 0; --a1) for (int a2 = 1; a2 >= 0; --a2) std::printf(" %.2f | %.2f;", S.mr_n[b][a1][a2][0] / tmo, S.mr_n[b][a1][a2][1] / tmo);
                            std::printf(" ||"); for (int q = 0; q < 5; ++q) std::printf(" %.2f", S.mr_cd[b][q] / tmo);
                            std::printf(" |"); for (int q = 0; q < 4; ++q) std::printf(" %.2f", S.mr_cv[b][q] / tmo);
                            std::printf(" | %.2f / %.2f | %.2f %.2f %.2f | %.2f, %.1f", S.mr_end[b][0] / tmo, S.mr_end[b][1] / tmo, S.mr_len[b][0] / tmo, S.mr_len[b][1] / tmo, S.mr_len[b][2] / tmo, med(S.mr_along[b]), med(S.mr_off[b]));
                        }
                    }
                    {   // §8.333 MIDFIELD LOSSES — real: benchmarks_statsbomb_midloss.py (StatsBomb PL 15/16)
                        static const double R[4][23] = {
                            {70.1, 14.67, 61.4, 9.53, 8.8, 5.14, 25.8, 5.55, 30.4, 4.18, 9.5, 2.96, 4.4, 1.98, 19.9, 6.60, 38.1, 7.44, 12.1, 0.62, 3.61, 3.80, 2.07},
                            {103.7, 15.82, 91.2, 9.83, 12.5, 5.99, 30.3, 4.88, 46.6, 4.70, 16.8, 2.73, 10.0, 3.51, 32.4, 10.23, 53.6, 4.83, 17.8, 0.76, 3.19, 3.64, 1.52},
                            {108.6, 16.73, 91.7, 7.61, 16.9, 9.12, 25.0, 3.79, 46.8, 3.82, 20.9, 2.78, 15.9, 6.34, 37.4, 12.59, 54.7, 3.65, 16.5, 0.49, 2.34, 2.33, 1.07},
                            {94.2, 23.22, 67.4, 6.58, 26.8, 16.64, 16.7, 3.38, 32.2, 2.82, 20.3, 2.87, 25.1, 14.16, 48.0, 20.39, 37.4, 2.62, 8.8, 0.21, 1.57, 1.13, 0.71}};
                        static const char* bn4[4] = {"18-35", "35-52", "52-70", "70+"};
                        static const char* kn[10] = {"all", "ground", "high", "<10", "10-20", "20-30", "30+", "fwd", "square", "back"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.333 MIDFIELD LOSSES (open-play passes by the kick's m off the line attacked; StatsBomb PL 15/16 in brackets): tried / not completed a team-match");
                        for (int b = 0; b < 4; ++b) {
                            std::printf("\n     %-6s", bn4[b]);
                            for (int k = 0; k < 10; ++k) std::printf(" %s %.1f (%.1f) / %.2f (%.2f);", kn[k], S.ml_n[b][k] / tmo, R[b][2 * k], S.ml_bad[b][k] / tmo, R[b][2 * k + 1]);
                            std::printf("\n        §8.335 not completed, who has it next (the kicker himself / their outfielder / their keeper / out of play / a mate, off their touch or after a set-piece or shot flag): ending under 10 m %.2f / %.2f / %.2f / %.2f / %.2f; beyond %.2f / %.2f / %.2f / %.2f / %.2f",
                                        S.ml_who[b][0][0] / tmo, S.ml_who[b][0][1] / tmo, S.ml_who[b][0][2] / tmo, S.ml_who[b][0][3] / tmo, S.ml_who[b][0][4] / tmo, S.ml_who[b][1][0] / tmo, S.ml_who[b][1][1] / tmo, S.ml_who[b][1][2] / tmo, S.ml_who[b][1][3] / tmo, S.ml_who[b][1][4] / tmo);
                        }
                    }
                    {   // §8.332 NEXT STINT — real: benchmarks_tracking_bandtime.py (DFL, 7 matches)
                        static const double R[5][14] = {{69.1, 41.7, 5.8, 0.1, 0.1, 0.0, 35.6, 26.8, 100.0, 100.0, 0.0, 37.2, 15.1, 0.0}, {94.3, 16.3, 36.3, 7.2, 0.2, 0.2, 38.6, 16.7, 10.5, 33.3, 100.0, 32.1, 7.7, 3.1},
                                                        {137.1, 0.9, 16.8, 41.4, 10.8, 0.7, 72.2, 37.6, 18.5, 15.0, 28.6, 23.6, 5.8, 1.9}, {170.7, 0.3, 2.8, 19.1, 44.2, 11.3, 71.4, 86.4, 41.2, 15.7, 9.3, 18.3, 4.1, 2.6},
                                                        {218.5, 0.0, 0.5, 3.8, 16.2, 57.0, 100.0, 100.0, 95.7, 45.9, 14.7, 14.3, 8.1, 3.8}};
                        static const char* zn5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.332 NEXT STINT (from a stint ending in a band, the next stint; real DFL in brackets): the same side's in 0-18 / 18-35 / 35-52 / 52-70 / 70+ %% [in the air %%] | the other side's %% | play stopped %% || stints a team-match | the ball's m on, same side med");
                        for (int z = 0; z < 5; ++z) {
                            const double n = std::max(1L, S.nx_n[z]);
                            std::printf("\n     %-6s", zn5[z]);
                            for (int q = 0; q < 5; ++q) std::printf(" %4.1f (%4.1f) [%2.0f (%2.0f)] ", 100.0 * S.nx_to[z][q] / n, R[z][1 + q], 100.0 * S.nx_air[z][q] / std::max(1L, S.nx_to[z][q]), R[z][6 + q]);
                            std::printf("| %4.1f (%4.1f) | %4.1f (%4.1f) || %6.1f (%6.1f) | %+.1f (%+.1f)", 100.0 * S.nx_lost[z] / n, R[z][11], 100.0 * S.nx_dead[z] / n, R[z][12], S.nx_n[z] / tmo, R[z][0], med(S.nx_d[z]), R[z][13]);
                        }
                    }
                    {   // §8.359 HOW A STINT BEGAN — real: benchmarks_tracking_bandtime.py (DFL, 7 matches)
                        static const double R[5][10] = {{3.36, 1.54, 7.71, 0.41, 35.00, 0.91, 6.14, 0.83, 8.07, 0.37}, {3.64, 1.76, 4.21, 1.04, 59.21, 1.40, 16.93, 0.93, 5.79, 0.61},
                                                        {4.36, 1.63, 6.43, 0.73, 93.64, 1.34, 27.29, 0.84, 7.64, 0.47}, {6.57, 1.48, 6.14, 1.02, 113.29, 1.53, 34.36, 0.74, 11.79, 0.57},
                                                        {10.71, 1.31, 14.79, 1.00, 119.36, 1.81, 66.14, 1.29, 17.14, 0.92}};
                        static const char* zn5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.359 HOW A STINT BEGAN (stints a team-match, mean s; real DFL in brackets): the same man again | off a mate, no frame between | a mate's ball that travelled | theirs before | play stopped before");
                        for (int z = 0; z < 5; ++z) {
                            std::printf("\n     %-6s", zn5[z]);
                            for (int q = 0; q < 5; ++q) std::printf("%s %5.1f, %.2f (%5.1f, %.2f)", q ? " |" : "", S.hwb_n[z][q] / tmo, S.hwb_s[z][q] / 5.0 / std::max(1L, S.hwb_n[z][q]), R[z][2 * q], R[z][2 * q + 1]);
                        }
                    }
                    {   // §8.363 THE TACKLER'S ANGLE — real: benchmarks_tracking_fbline.py (DFL, 7 matches)
                        static const double R[36] = {0.421, 4.1, 0.437, 6.4, 0.470, 2.6, 0.727, 2.4, 0.514, 3.6, 0.522, 1.9, 0.529, 4.9, 0.432, 6.9, 0.419, 2.9, 0.677, 4.1, 0.646, 5.2, 0.578, 2.1, 0.671, 8.1, 0.465, 9.7, 0.387, 3.9, 0.789, 7.0, 0.693, 10.3, 0.749, 5.1};
                        static const char* tn3[3] = {"0-5 m off the touchline", "5-14 m", "14 m+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.363 THE TACKLER'S ANGLE (nearest opponent inside 1.5 m in front / to the side / behind the carrier; taken off his feet per s (s a team-match); alone | a second within 5 m; real DFL in brackets)");
                        for (int a = 0; a < 3; ++a) { std::printf("\n     %-24s", tn3[a]);
                            for (int s2 = 0; s2 < 2; ++s2) { for (int g = 0; g < 3; ++g) { const int ri = ((a * 2 + s2) * 3 + g) * 2;
                                std::printf(" %.2f (%.1f) [%.2f (%.1f)]", 5.0 * S.ea_o[a][s2][g] / std::max(1L, S.ea_n[a][s2][g]), S.ea_n[a][s2][g] / 5.0 / tmo, R[ri], R[ri + 1]); }
                                if (!s2) std::printf(" |"); } }
                    }
                    {   // §8.361 WON BACK — real: benchmarks_tracking_bandtime.py (DFL, 7 matches)
                        static const double R[5][3] = {{25.71, 25.00, 37.78}, {30.29, 30.94, 44.10}, {32.43, 34.21, 48.81}, {31.21, 28.84, 42.79}, {31.29, 34.25, 46.58}};
                        static const char* zn5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.361 WON BACK (a side loses it: its stint ends, the other side's begins; by the band it lost it in; real DFL in brackets): losses a team-match | its own again within 3 s / 5 s %%");
                        for (int z = 0; z < 5; ++z) { const double n = std::max(1L, S.wbk_l[z]);
                            std::printf("\n     %-6s %5.1f (%5.1f) | %4.1f / %4.1f (%4.1f / %4.1f)", zn5[z], S.wbk_l[z] / tmo, R[z][0], 100.0 * S.wbk_3[z] / n, 100.0 * S.wbk_5[z] / n, R[z][1], R[z][2]); }
                    }
                    {   // §8.340 — real: benchmarks_statsbomb_fwdloss.py part 3
                        static const double R[3][6] = {{1.95, 3.64, 4.52, 0.71, 0.08, 11.93}, {0.91, 1.59, 2.35, 0.58, 0.05, 3.01}, {0.35, 0.24, 0.42, 0.06, 0.02, 0.17}};
                        static const char* dn[3] = {"forward", "square", "back"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.340 MIDFIELD PASSES NOT COMPLETED, HOW (kick 35-70 m off the line attacked; a team-match; StatsBomb PL 15/16 in brackets): ground blocked within 8 m of the kick | ground, their touch beyond | ground, theirs clean | ground, out | ground, other | high");
                        for (int d = 0; d < 3; ++d) { std::printf("\n     %s:", dn[d]); for (int k = 0; k < 6; ++k) std::printf(" %.2f (%.2f)%s", S.mq_n[d][k] / tmo, R[d][k], k < 5 ? " |" : "");
                            static const double RT[3][2] = {{51.1, 18.7}, {98.7, 9.5}, {33.1, 1.1}}; std::printf(" || tried ground %.1f (%.1f), high %.1f (%.1f)", S.mq_t[d][0] / tmo, RT[d][0], S.mq_t[d][1] / tmo, RT[d][1]); }
                    }
                    {   // §8.340: the square ones
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n     square high by his order, tried / lost:"); for (int y = 0; y < 32 && y < ai::kWhyCount; ++y) if (S.mqh_w[y][0]) std::printf(" %s %.2f / %.2f;", ai::kWhyNames[y], S.mqh_w[y][0] / tmo, S.mqh_w[y][1] / tmo);
                        std::printf(" | by length <10 / 10-20 / 20-30 / 30+ m:"); for (int l = 0; l < 4; ++l) std::printf(" %.2f / %.2f;", S.mqh_l[l][0] / tmo, S.mqh_l[l][1] / tmo);
                        std::printf("\n     square ground by their nearest at the kick 0-1 / 1-2 / 2-3 / 3-5 / 5+ m, tried / blocked within 8 m:"); for (int u = 0; u < 5; ++u) std::printf(" %.1f / %.2f;", S.mqg_u[u][0] / tmo, S.mqg_u[u][1] / tmo);
                        std::printf(" | by his order:"); for (int y = 0; y < 32 && y < ai::kWhyCount; ++y) if (S.mqg_w[y][0]) std::printf(" %s %.1f / %.2f;", ai::kWhyNames[y], S.mqg_w[y][0] / tmo, S.mqg_w[y][1] / tmo);
                    }
                    {   // §8.342 — real: benchmarks_statsbomb_fwdloss.py part 4 {a team-match, high %}
                        static const double R[6][5][2] = {{{9.1, 10}, {20.1, 14}, {7.7, 38}, {5.0, 69}, {4.4, 84}}, {{4.2, 8}, {8.9, 9}, {3.6, 25}, {1.6, 69}, {1.8, 91}}, {{4.0, 7}, {9.6, 7}, {3.9, 12}, {1.5, 51}, {1.6, 92}},
                                                          {{7.2, 5}, {18.0, 4}, {9.0, 5}, {2.9, 27}, {1.8, 81}}, {{7.5, 3}, {15.1, 2}, {7.7, 4}, {2.4, 14}, {0.6, 55}}, {{13.5, 3}, {21.7, 3}, {5.8, 4}, {2.1, 8}, {0.4, 22}}};
                        static const char* an[6] = {"0-30", "30-45", "45-60", "60-90", "90-120", "120+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.342 MIDFIELD PASSES BY ANGLE x LENGTH (kick 35-70 m off the line attacked, 5 m+; angle off straight at their goal; StatsBomb PL 15/16 in brackets): a team-match, high %% [not completed %%] by length 5-10 | 10-20 | 20-30 | 30-40 | 40+ m");
                        for (int a = 0; a < 6; ++a) { std::printf("\n     %-6s", an[a]); for (int l = 0; l < 5; ++l) std::printf(" %5.1f (%4.1f) %3.0f%% (%2.0f) [%2.0f] |", S.ma_n[a][l] / tmo, R[a][l][0], 100.0 * S.ma_h[a][l] / std::max(1L, S.ma_n[a][l]), R[a][l][1], 100.0 * S.ma_bad[a][l] / std::max(1L, S.ma_n[a][l])); }
                    }
                    {   // §8.343 — real: benchmarks_statsbomb_fwdloss.py part 5
                        static const double R[7][8] = {{3.23, 0.11, 9.72, 6.36, 5.17, 0.21, 0.00, 0.00}, {8.89, 1.21, 5.72, 3.70, 15.32, 0.68, 2.92, 0.03}, {5.27, 1.61, 4.56, 3.06, 4.87, 0.52, 1.77, 0.02}, {4.48, 1.01, 2.17, 1.42, 8.10, 0.69, 2.36, 0.06}, {2.36, 0.84, 1.56, 1.07, 3.98, 0.51, 1.72, 0.10},
                                                       {3.48, 1.22, 3.22, 2.19, 3.01, 0.27, 1.00, 0.01}, {1.79, 0.40, 1.34, 0.86, 1.87, 0.25, 0.77, 0.01}};
                        static const char* rn[7] = {"GK", "CB", "FB", "DM/CM", "other", "FB wide", "FB inside"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.343 OWN-THIRD PASSES BY ROLE (kick 70 m+ off the line attacked; StatsBomb PL 15/16 in brackets): tried / not completed a team-match — forward ground | forward high | square | back");
                        for (int r = 0; r < 7; ++r) { std::printf("\n     %-9s", rn[r]);
                            for (int k = 0; k < 4; ++k) { const long n = r < 5 ? S.orl_n[r][k] : S.orl_fn[r - 5][k], bd = r < 5 ? S.orl_bad[r][k] : S.orl_fbad[r - 5][k];
                                std::printf(" %5.2f / %4.2f (%5.2f / %4.2f) |", n / tmo, bd / tmo, R[r][2 * k], R[r][2 * k + 1]); } }
                    }
                    {   // §8.344 — real: benchmarks_tracking_fbline.py (DFL, 7 matches)
                        static const double R[18] = {20.0, 5.2, 20.4, 39.6, 40.0, 14.1, 6.0, 24.7, 6.7, 1.8, 27.8, 6.3, 53.4, 4.0, 4.1, 35.9, 1.64, 19.4};
                        static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                        const double tmo = std::max(1.0, 2.0 * matches), n = std::max(1L, S.fbl_n), nl = std::max(1L, S.fbl_line[1] + S.fbl_line[2]);
                        auto qt = [](std::vector<double> v, double fq) { if (v.empty()) return -1.0; std::sort(v.begin(), v.end()); return v[static_cast<std::size_t>(fq * v.size())]; };
                        std::printf("\n   §8.344 FB ON THE LINE (a full-back's stints begun within 35 m of his own line and 14 m of a touchline; real DFL in brackets): %.1f a team-match (%.1f) | his nearest opponent med %.1f m (%.1f)", S.fbl_n / tmo, R[0], qt(S.fbl_opp, .5), R[1]);
                        std::printf("\n     mates down the line none / one / two+: %.0f / %.0f / %.0f%% (%.0f / %.0f / %.0f) | the nearest %.1f m ahead [%.1f-%.1f] (%.1f [%.1f-%.1f]),", 100 * S.fbl_line[0] / n, 100 * S.fbl_line[1] / n, 100 * S.fbl_line[2] / n, R[2], R[3], R[4], qt(S.fbl_ah, .5), qt(S.fbl_ah, .25), qt(S.fbl_ah, .75), R[5], R[6], R[7]);
                        for (int r = 0; r < 6; ++r) std::printf(" %s %.0f%% (%.0f)", rn[r], 100 * S.fbl_role[r] / nl, R[8 + r]);
                        std::printf(" | his nearest opponent med %.1f m (%.1f), inside 3 m %.0f%% (%.0f)", qt(S.fbl_lo, .5), R[14], 100 * S.fbl_lo3 / nl, R[15]);
                        std::printf("\n     mates ahead inside (3 m+ ahead, within 30 m, not on the line): %.2f (%.2f) | the nearest %.1f m (%.1f)", S.fbl_ins / n, R[16], qt(S.fbl_insd, .5), R[17]);
                        static const double P[19] = {33.6, 14.6, 19.3, 21.4, 11.1, 0.7, 7.5, 7.1, 6.8, 56.4, 21.4, 48.2, 5.3, 3.3, 0.7, 4.7, 24.4, 1.0, 1.8};
                        const double pn = std::max(1L, S.fbp_n), s1 = std::max(1L, S.fbp_still);
                        std::printf("\n     §8.345 THE PRESS ON HIM: his nearest opponent at the first frame 0-3 / 3-5 / 5-8 / 8-12 / 12+ m: %.0f / %.0f / %.0f / %.0f / %.0f%% (%.0f / %.0f / %.0f / %.0f / %.0f) | who:", 100 * S.fbp_d[0] / pn, 100 * S.fbp_d[1] / pn, 100 * S.fbp_d[2] / pn, 100 * S.fbp_d[3] / pn, 100 * S.fbp_d[4] / pn, P[0], P[1], P[2], P[3], P[4]);
                        for (int r = 0; r < 6; ++r) std::printf(" %s %.0f%% (%.0f)", rn[r], 100 * S.fbp_r[r] / pn, P[5 + r]);
                        std::printf(" | still his 1 s on %.0f%% (%.0f): that man then %.1f m off (%.1f), closed %.1f m [%.1f-%.1f] (%.1f [%.1f-%.1f]), inside 3 m %.0f%% (%.0f) | stint s med %.1f (%.1f), p75 %.1f (%.1f)",
                                    100 * S.fbp_still / pn, P[11], qt(S.fbp_d1, .5), P[12], qt(S.fbp_cl, .5), qt(S.fbp_cl, .25), qt(S.fbp_cl, .75), P[13], P[14], P[15], 100 * S.fbp_in3 / s1, P[16], qt(S.fbp_len, .5), P[17], qt(S.fbp_len, .75), P[18]);
                        static const double T[25] = {9.4, 15.5, 1.2, 12.8, 8.6, 15.6, 9.8, 21.2, 40.2, 28.8, 21.2, 3.7, 2.8, 4.5, 4.5, 3.3, 5.2, 3.3, 1.3, 6.4, 3.1, 8.6, 5.1, 3.7, 6.0};
                        const double pm = std::max(1L, S.fps_n);
                        std::printf("\n     §8.346 THE PRESSER'S START (stints a mate's pass began): %.1f a team-match (%.1f); the pass %.1f m (%.1f), %.1f s in flight (%.1f) | the presser at the kick: %.1f m off the full-back [%.1f-%.1f] (%.1f [%.1f-%.1f]), 0-5 / 5-10 / 10-15 / 15+ m %.0f / %.0f / %.0f / %.0f%% (%.0f / %.0f / %.0f / %.0f), within 5 m of the passer %.0f%% (%.0f), moving %.1f m/s [%.1f-%.1f] (%.1f [%.1f-%.1f])",
                                    S.fps_n / tmo, T[0], qt(S.fps_len, .5), T[1], qt(S.fps_fl, .5), T[2], qt(S.fps_dk, .5), qt(S.fps_dk, .25), qt(S.fps_dk, .75), T[3], T[4], T[5], 100 * S.fps_b[0] / pm, 100 * S.fps_b[1] / pm, 100 * S.fps_b[2] / pm, 100 * S.fps_b[3] / pm, T[6], T[7], T[8], T[9], 100 * S.fps_onp / pm, T[10], qt(S.fps_vk, .5), qt(S.fps_vk, .25), qt(S.fps_vk, .75), T[11], T[12], T[13]);
                        std::printf(" | in the flight: pace %.1f m/s [%.1f-%.1f] (%.1f [%.1f-%.1f]), closed %.1f m [%.1f-%.1f] (%.1f [%.1f-%.1f]) = %.1f m/s (%.1f) | at the touch %.1f m off (%.1f), moving %.1f m/s [%.1f-%.1f] (%.1f [%.1f-%.1f])",
                                    qt(S.fps_pace, .5), qt(S.fps_pace, .25), qt(S.fps_pace, .75), T[14], T[15], T[16], qt(S.fps_cl, .5), qt(S.fps_cl, .25), qt(S.fps_cl, .75), T[17], T[18], T[19], qt(S.fps_cls, .5), T[20], qt(S.fps_d0, .5), T[21], qt(S.fps_vr, .5), qt(S.fps_vr, .25), qt(S.fps_vr, .75), T[22], T[23], T[24]);
                        std::printf(" | closed / run %.2f [%.2f-%.2f] (0.66 [0.30-0.85]) | off the full-back's line to the presser's goal, deg: at the kick %.0f [%.0f-%.0f] (40 [20-77]), at the touch %.0f [%.0f-%.0f] (34 [15-71])",
                                    qt(S.fps_str, .5), qt(S.fps_str, .25), qt(S.fps_str, .75), qt(S.fps_ak, .5), qt(S.fps_ak, .25), qt(S.fps_ak, .75), qt(S.fps_a0, .5), qt(S.fps_a0, .25), qt(S.fps_a0, .75));
                        {   static const double B[15] = {9.4, 8.3, 7.9, 0.6, 75.0, 2.3, 6.2, 75.9, 2.1, 2.7, 13.2, 6.9, 1.1, 40.0, 3.5};
                            static const char* hn[5] = {"a mate's pass", "off a mate's feet", "theirs before", "play restarted", "his own again"};
                            std::printf("\n       HOW HIS STINT BEGAN (a team-match, his nearest opponent inside 3 m %%, med m):");
                            for (int h = 0; h < 5; ++h) std::printf(" %s %.1f, %.0f%%, %.1f m (%.1f, %.0f%%, %.1f) |", hn[h], S.fhb_n[h] / tmo, 100.0 * S.fhb_3[h] / std::max(1L, S.fhb_n[h]), qt(S.fhb_d[h], .5), B[3 * h], B[3 * h + 1], B[3 * h + 2]); }
                        {   static const double Wn[9] = {3.1, 97.7, 97.7, 1.1, 56.2, 56.2, 1.9, 51.9, 25.9};
                            static const char* wn[3] = {"off their man's feet", "within 1 s of their touch", "later"};
                            std::printf("\n       WON FROM THEM (a team-match, nearest opponent inside 3 m %%, that opponent the man who had it %%):");
                            for (int w = 0; w < 3; ++w) std::printf(" %s %.1f, %.0f%%, %.0f%% (%.1f, %.0f%%, %.0f%%) |", wn[w], S.fwn_n[w] / tmo, 100.0 * S.fwn_3[w] / std::max(1L, S.fwn_n[w]), 100.0 * S.fwn_s[w] / std::max(1L, S.fwn_n[w]), Wn[3 * w], Wn[3 * w + 1], Wn[3 * w + 2]); }
                        {   static const double V[14] = {72.6, 36.5, 2.9, 3.6, 5.0, 11.4, 5.4, 7.9, 26.4, 27.7, 20.1, 5.7, 16.4, 3.8};
                            static const char* en[7] = {"a pass to a mate", "a mate off his feet", "his own again", "theirs later", "theirs off his feet", "theirs within 1 s", "play stopped"};
                            std::printf("\n     §8.347 STINTS ENDING IN THEIR WIDE LAST THIRD: %.1f a team-match (%.1f) | next:", S.w3_n / tmo, V[0]);
                            for (int e = 0; e < 7; ++e) std::printf(" %s %.1f (%.1f) |", en[e], S.w3_e[e] / tmo, V[1 + e]);
                            std::printf(" off his feet by:");
                            static const double Z[20] = {25.1, 3.4, 47.6, 8.0, 71.2, 5.9, 76.4, 7.6, 68.9, 6.5, 44.1, 9.9, 46.7, 7.9, 65.9, 8.2, 92.9, 5.3, 102.4, 5.1};
                            auto zline = [&]() { std::printf("\n       OFF HIS FEET BY WHERE (stints ending there a team-match, of them theirs straight off his feet; m off the line attacked 0-18 / 18-35 / 35-52 / 52-70 / 70+):");
                                for (int w = 1; w >= 0; --w) { std::printf(" %s", w ? "wide" : "| middle"); for (int z = 0; z < 5; ++z) { const int i = (w ? 0 : 10) + 2 * z; std::printf(" %.1f, %.1f (%.1f, %.1f) /", S.zo_n[z][w] / tmo, S.zo_o[z][w] / tmo, Z[i], Z[i + 1]); } } }; for (int r = 0; r < 6; ++r) std::printf(" %s %.0f%% (%.0f)", rn[r], 100.0 * S.w3_r[r] / std::max(1L, S.w3_e[4]), V[8 + r]); zline(); }
                        {   static const double E[48] = {0.439, 13.0, 0.064, 27.9, 0.000, 31.1, 0.000, 48.5, 0.580, 7.9, 0.087, 10.7, 0.020, 3.5, 0.000, 0.0, 0.462, 14.7, 0.048, 37.1, 0.005, 47.2, 0.000, 96.2, 0.645, 11.4, 0.109, 19.6, 0.000, 8.4, 0.000, 0.0, 0.528, 21.6, 0.065, 49.6, 0.003, 68.2, 0.001, 182.8, 0.736, 22.3, 0.147, 32.5, 0.020, 14.3, 0.000, 0.0};
                            static const char* tn[3] = {"0-5 m off the touchline", "5-14 m", "14 m+"};
                            std::printf("\n     §8.348 THE ENGAGE CUE: taken off his feet per second on the ball, s on it a team-match (real DFL in brackets) — nearest opponent 0-1.5 / 1.5-3 / 3-5 / 5+ m; alone | a second within 5 m");
                            for (int a2 = 0; a2 < 3; ++a2) { std::printf("\n       %s:", tn[a2]);
                                for (int s2 = 0; s2 < 2; ++s2) { for (int d = 0; d < 4; ++d) { const int i = a2 * 16 + s2 * 8 + d * 2; std::printf(" %.2f, %.0f (%.2f, %.0f) /", 5.0 * S.ec_o[a2][s2][d] / std::max(1L, S.ec_n[a2][s2][d]), S.ec_n[a2][s2][d] / 5.0 / tmo, E[i], E[i + 1]); } std::printf(" |"); } } }
                        {   static const double O[10] = {16.1, 6.6, 8.4, 0.4, 66.5, 24.6, 8.3, 3.8, 0.4, 69.8};
                            std::printf("\n     §8.349 OFF HIS FEET, 2 S ON (a team-match: kept / back with the side that had it / play stopped; the taker's stint s med, 0.4 s or less %%; real DFL in brackets):");
                            for (int w = 1; w >= 0; --w) { const double* o = O + (w ? 0 : 5); std::printf(" %s %.1f / %.1f / %.1f (%.1f / %.1f / %.1f); %.1f s, %.0f%% (%.1f, %.0f) |", w ? "wide" : "middle", S.of2[w][0] / tmo, S.of2[w][1] / tmo, S.of2[w][2] / tmo, o[0], o[1], o[2],
                                qt(S.of2_s[w], .5), 100.0 * S.of2_short[w] / std::max<std::size_t>(1, S.of2_s[w].size()), o[3], o[4]); } }
                        {   static const double Bz[30] = {2.21, 0.63, 0.71, 1.28, 0.51, 0.07, 1.19, 0.51, 0.01, 1.05, 0.51, 0.00, 1.35, 0.76, 0.01, 1.36, 0.13, 0.57, 1.10, 0.11, 0.04, 0.88, 0.11, 0.01, 0.67, 0.09, 0.00, 0.73, 0.13, 0.01};
                            std::printf("\n     §8.349 BLOCKED BY WHERE (open-play passes their man got a body to within 8 m of the kick, a team-match: blocked / then a throw-in / then a corner, by the kick's m off the line attacked 0-18 / 18-35 / 35-52 / 52-70 / 70+; StatsBomb PL 15/16 in brackets):");
                            for (int w = 1; w >= 0; --w) { std::printf(" %s", w ? "wide" : "| middle"); long tb = 0, tt = 0, tc = 0; double rb = 0, rt = 0, rc = 0;
                                for (int z = 0; z < 5; ++z) { const double* r3 = Bz + (w ? 0 : 15) + 3 * z; std::printf(" %.2f / %.2f / %.2f (%.2f / %.2f / %.2f) |", S.bz_b[w][z] / tmo, S.bz_t[w][z] / tmo, S.bz_c[w][z] / tmo, r3[0], r3[1], r3[2]);
                                    tb += S.bz_b[w][z]; tt += S.bz_t[w][z]; tc += S.bz_c[w][z]; rb += r3[0]; rt += r3[1]; rc += r3[2]; }
                                std::printf(" all %.2f / %.2f / %.2f (%.2f / %.2f / %.2f)", tb / tmo, tt / tmo, tc / tmo, rb, rt, rc); }
                            static const double Pn[2][5] = {{19.1, 36.4, 49.2, 45.8, 31.1}, {11.8, 36.9, 60.9, 71.7, 70.9}};
                            std::printf("\n       passes struck there a team-match (real):"); for (int w = 1; w >= 0; --w) { std::printf(" %s", w ? "wide" : "| middle"); for (int z = 0; z < 5; ++z) std::printf(" %.1f (%.1f)", S.bz_n[w][z] / tmo, Pn[w ? 0 : 1][z]); }
                            std::printf(" || crosses from the wide last 18 m / 18-35 m: %.2f / %.2f a team-match, blocked %.2f / %.2f (StatsBomb flag: 5.63 / 2.74, blocked 0.03 / 0.01 — a blocked cross loses the flag)", S.bz_nx[1][0] / tmo, S.bz_nx[1][1] / tmo, S.bz_bx[1][0] / tmo, S.bz_bx[1][1] / tmo); }
                        {   static const char* dn[5] = {"down the line", "forward inside", "square inside", "back", "toward the touchline"};
                            static const double Tn[2][5][4] = {{{18.0, 35, 1.47, 65}, {7.1, 32, 0.50, 54}, {15.1, 19, 0.82, 56}, {17.9, 3, 0.30, 62}, {1.0, 9, 0.05, 72}}, {{33.7, 34, 1.33, 44}, {12.7, 34, 0.54, 39}, {31.7, 21, 1.46, 54}, {25.0, 4, 0.28, 44}, {19.5, 6, 0.35, 35}}};
                            static const double Td[2][3] = {{21, 53, 26}, {18, 47, 36}};
                            for (int tb = 0; tb < 2; ++tb) { std::printf("\n     §8.350 BLOCKED BY THE TOUCHLINE, kick %s: passes a team-match / high %% / blocked / of the blocked out %% (StatsBomb PL 15/16 in brackets) —", tb ? "5-14 m" : "0-5 m off the touchline");
                                long nb = 0; for (int d = 0; d < 5; ++d) { nb += S.tl_b[tb][d]; std::printf(" %s %.1f / %.0f / %.2f / %.0f (%.1f / %.0f / %.2f / %.0f) |", dn[d], S.tl_n[tb][d] / tmo, 100.0 * S.tl_h[tb][d] / std::max(1L, S.tl_n[tb][d]), S.tl_b[tb][d] / tmo, 100.0 * S.tl_o[tb][d] / std::max(1L, S.tl_b[tb][d]), Tn[tb][d][0], Tn[tb][d][1], Tn[tb][d][2], Tn[tb][d][3]); }
                                std::printf(" the blocker 0-2 / 2-4 / 4+ m off the passer %.0f / %.0f / %.0f%% (%.0f / %.0f / %.0f)", 100.0 * S.tl_d[tb][0] / std::max(1L, nb), 100.0 * S.tl_d[tb][1] / std::max(1L, nb), 100.0 * S.tl_d[tb][2] / std::max(1L, nb), Td[tb][0], Td[tb][1], Td[tb][2]); } }
                        {   static const double Mt[40] = {91.4, 51.8, 98.5, 45.1, 81.6, 24.1, 3.61, 6.58, 39.1, 16.5, 93.7, 59.7, 96.4, 56.2, 1.15, 4.37, 7.3, 2.0, 65.6, 43.1, 94.0, 69.8, 0.15, 2.24, 0.9, 0.5, 29.7, 14.1, 86.2, 61.0, 0.02, 0.76, 0.1, 0.0, 3.6, 0.7, 49.8, 27.0, 0.00, 0.06};
                            static const char* b5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                            std::printf("\n     §8.352 A MATE THERE (stints' first frames, by the ball's band: %% with an outfield mate in 0-18 c / 0-18 w / 18-35 c / 18-35 w / 35-52 c / 35-52 w | mates within 18 m, within 35 m of the line attacked; real DFL in brackets):");
                            for (int z = 0; z < 5; ++z) { const double nn = std::max(1L, S.mt_n[z]); const double* m = Mt + 8 * z; std::printf("\n       ball %-6s", b5[z]);
                                for (int a2 = 0; a2 < 3; ++a2) for (int w2 = 0; w2 < 2; ++w2) std::printf(" %.0f (%.0f) /", 100 * S.mt_z[z][a2][w2] / nn, m[a2 * 2 + w2]);
                                std::printf(" | %.2f (%.2f), %.2f (%.2f)", S.mt_18[z] / nn, m[6], S.mt_35[z] / nn, m[7]); } }
                        std::printf("\n       his job as it arrives (share, mean m closed, mean pace):"); { static const char* wn[5] = {"press", "hold shape", "mark", "chase", "other"};
                            for (int w = 0; w < 5; ++w) std::printf(" %s %.0f%% %.1f m %.1f m/s |", wn[w], 100 * S.fps_w[w] / pm, S.fps_wc[w] / std::max(1L, S.fps_w[w]), S.fps_wp[w] / std::max(1L, S.fps_w[w])); }
                    }
                    {   // §8.339
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   §8.339 PASSES THEIR MAN GOT A BODY TO (deflected after the kick, then owned; StatsBomb PL 15/16: 11.83 a team-match with an opponent's Block, all Incomplete), a team-match by the kick's m off the line attacked 0-35 / 35-70 / 70+: next a mate (was counted completed) %.2f / %.2f / %.2f | the kicker %.2f / %.2f / %.2f | theirs %.2f / %.2f / %.2f",
                                    S.bk_n[0][0] / tmo, S.bk_n[1][0] / tmo, S.bk_n[2][0] / tmo, S.bk_n[0][1] / tmo, S.bk_n[1][1] / tmo, S.bk_n[2][1] / tmo, S.bk_n[0][2] / tmo, S.bk_n[1][2] / tmo, S.bk_n[2][2] / tmo);
                    }
                    {   // §8.337 PASS PACE — real: benchmarks_tracking_bandtime.py (DFL, 7 matches)
                        static const double R[2][20] = {{9.3, 7.4, 11.1, 77.8, 0.8, 11.6, 9.9, 13.5, 121.2, 1.2, 13.4, 11.6, 15.3, 46.1, 1.8, 13.2, 11.6, 14.8, 7.2, 2.6}, {9.4, 7.0, 12.4, 42.4, 0.8, 11.6, 8.7, 14.6, 42.4, 1.2, 14.9, 12.4, 18.1, 22.8, 1.6, 16.4, 14.3, 18.1, 26.5, 2.4}};
                        static const char* ln4[4] = {"5-10", "10-20", "20-30", "30+"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto qt = [](std::vector<double> v, double fq) { if (v.empty()) return -1.0; std::sort(v.begin(), v.end()); return v[static_cast<std::size_t>(fq * v.size())]; };
                        std::printf("\n   §8.337 PASS PACE (a ball that travelled between two mates' touches, 5 Hz: m between them / s; real DFL in brackets): med m/s [p25-p75] | a team-match | flight s med");
                        for (int hh = 0; hh < 2; ++hh) {
                            std::printf("\n     %s:", hh ? "off the ground" : "ground (under 1 m)");
                            for (int lb = 0; lb < 4; ++lb) std::printf(" %s m %.1f (%.1f) [%.1f-%.1f (%.1f-%.1f)] | %.1f (%.1f) | %.1f (%.1f);", ln4[lb], qt(S.pc_v[hh][lb], .5), R[hh][5 * lb], qt(S.pc_v[hh][lb], .25), qt(S.pc_v[hh][lb], .75), R[hh][5 * lb + 1], R[hh][5 * lb + 2],
                                                               S.pc_v[hh][lb].size() / tmo, R[hh][5 * lb + 3], qt(S.pc_t[hh][lb], .5), R[hh][5 * lb + 4]);
                        }
                    }
                    {   // §8.329 THE CHANNEL AHEAD — real: benchmarks_tracking_channel.py (DFL, 7 matches)
                        static const double R[2][10] = {{147.86, 0.42, 65.00, 0.38, 69.17, 12.38, 11.50, 35.66, 15.11, 33.41}, {146.44, 0.59, 55.40, 0.87, 41.17, 9.89, 7.47, 17.78, 3.51, 40.33}};
                        static const double RR[2][6][2] = {{{24, 35.7}, {48, 31.4}, {8, 32.5}, {1, 30.0}, {18, 29.8}, {1, 26.9}}, {{38, 32.8}, {37, 30.9}, {11, 30.3}, {1, 30.2}, {12, 30.7}, {1, 31.6}}};
                        static const char* wn[2] = {"ball in the middle", "ball wide"}; static const char* rn6[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.329 THE CHANNEL AHEAD (in possession, the ball 35-52 m off the line attacked; the channel = 18-35 m off it, across 20.16+ on the ball's side; the spot = 26.5 m, +27; real DFL in brackets)");
                        for (int w = 0; w < 2; ++w) {
                            const double n = std::max(1L, S.cha_n[w]);
                            std::printf("\n     %s: %.1f s a team-match (%.1f) | in the channel: ours %.2f (%.2f), none %.1f%% (%.1f); theirs %.2f (%.2f), none %.1f%% (%.1f) | the spot: our nearest med %.1f m (%.1f), their nearest %.1f (%.1f); ours nearer %.1f%% (%.1f), ours by 3 m+ %.1f%% (%.1f), theirs by 3 m+ %.1f%% (%.1f)",
                                        wn[w], S.cha_n[w] / 5.0 / tmo, R[w][0], S.cha_a[w] / n, R[w][1], 100.0 * S.cha_a0[w] / n, R[w][2], S.cha_d[w] / n, R[w][3], 100.0 * S.cha_d0[w] / n, R[w][4], med(S.cha_na[w]), R[w][5], med(S.cha_nd[w]), R[w][6],
                                        100.0 * S.cha_on[w] / n, R[w][7], 100.0 * S.cha_o3[w] / n, R[w][8], 100.0 * S.cha_t3[w] / n, R[w][9]);
                            std::printf("\n        their nearest man to the spot, by role: share %% [m off the line attacked med] —");
                            for (int r = 0; r < 6; ++r) std::printf(" %s %.0f (%.0f) [%.1f (%.1f)];", rn6[r], 100.0 * S.cha_r[w][r] / n, RR[w][r][0], med(S.cha_rm[w][r]), RR[w][r][1]);
                        }
                    }
                    {   // §8.321 DEEP WIDE BALL — real: benchmarks_tracking_deepwide.py (DFL, 7 matches)
                        static const double R[2][8] = {{26.1, 39.3, 30.3, 3.9, 0.3, 11.7, 54.1, 30.5}, {70.6, 23.0, 4.6, 1.7, 0.2, 25.3, 44.0, 20.5}};
                        static const char* rn[2] = {"ST", "WIDE"};
                        const double n = std::max(1L, S.dw_n), tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.321 DEEP WIDE BALL (in possession, the ball within 35 m of our line and 20.16 m+ off the centre line; real DFL in brackets): %.1f s a team-match (149.4)", S.dw_n / 5.0 / tmo);
                        std::printf("\n     targets up the line (25 m+ on from the ball, on its side, across 7+): ours mean %.2f (1.16), none %.1f%% (35.7) | theirs mean %.2f (1.80)", S.dw_t[0] / n, 100.0 * S.dw_none / n, S.dw_t[1] / n);
                        std::printf("\n     §8.323 the other side's block: outfielders by m on from the ball (toward their own goal) <10 / 10-25 / 25-40 / 40+: %.2f / %.2f / %.2f / %.2f (3.61 / 2.89 / 2.67 / 0.78) | its nearest man to the ball med %.1f m (5.3) | its last man: m off its own goal line med %.1f (47.2), m on from the ball med %.1f (34.8)",
                                    S.dw_dn[0] / n, S.dw_dn[1] / n, S.dw_dn[2] / n, S.dw_dn[3] / n, med(S.dw_near), med(S.dw_deep), med(S.dw_gap));
                        {   auto qt = [](std::vector<double> v, double fq) { if (v.empty()) return -1.0; std::sort(v.begin(), v.end()); return v[static_cast<std::size_t>(fq * v.size())]; };
                            std::printf("\n     §8.324 deep ball, centre v wide — the other side's nearest man to the ball p25/med/p75: centre %.1f/%.1f/%.1f (4.9/8.9/13.5) | wide %.1f/%.1f/%.1f (2.9/5.3/8.8) || its men under 10 m on from the ball: centre %.2f (2.23) | wide %.2f (3.61) || its last man m off its own line med: centre %.1f (45.2) | wide %.1f (47.2) || s a team-match centre %.1f (402.3)",
                                        qt(S.dc_near, .25), qt(S.dc_near, .5), qt(S.dc_near, .75), qt(S.dw_near, .25), qt(S.dw_near, .5), qt(S.dw_near, .75), S.dc_dn0 / std::max(1.0, static_cast<double>(S.dc_n)), S.dw_dn[0] / n, med(S.dc_deep), med(S.dw_deep), S.dc_n / 5.0 / tmo); }
                        {   // §8.326 — real: benchmarks_tracking_deepwide.py BY THE SPELL'S AGE / DEEP BALL IN THE MIDDLE
                            static const double RA[3][10] = {{69.0, 3.57, 5.8, 47.0, 32.9, 26.2, 18.5, 6.5, 9.2, 1.5}, {26.2, 3.63, 4.5, 47.3, 33.6, 26.5, 18.4, 5.1, 8.4, 0.5}, {4.8, 4.08, 4.0, 49.4, 31.4, 23.4, 16.0, -1.1, 7.8, -2.4}};
                            static const char* an[3] = {"0-2", "2-5", "5+"};
                            std::printf("\n     §8.326 by the spell's age (s the ball has been deep and wide): share of frames %% | the other side's men under 10 m on | nearest man med | last man m off its line med | m on from the ball med by role CB FB DM/CM AM WIDE ST");
                            for (int ab = 0; ab < 3; ++ab) {
                                const double k = std::max(1L, S.da_n[ab]);
                                std::printf("\n       %-4s %4.1f (%4.1f) | %.2f (%.2f) | %4.1f (%4.1f) | %4.1f (%4.1f) |", an[ab], 100.0 * S.da_n[ab] / n, RA[ab][0], S.da_d[ab] / k, RA[ab][1], med(S.da_near[ab]), RA[ab][2], med(S.da_deep[ab]), RA[ab][3]);
                                for (int r = 0; r < 6; ++r) std::printf(" %5.1f (%5.1f)", med(S.da_ro[ab][r]), RA[ab][4 + r]);
                            }
                            std::printf("\n     §8.328 the other side across (the ball's touchline = +34): a role's pair, the ball-side man / the far man med (pairs a frame); a lone man med —");
                            for (int r = 0; r < 6; ++r) std::printf(" %s %+.1f / %+.1f (%.2f), lone %+.1f;", r == 0 ? "CB" : r == 1 ? "FB" : r == 2 ? "DM/CM" : r == 3 ? "AM" : r == 4 ? "WIDE" : "ST", med(S.dx_n[r]), med(S.dx_f[r]), S.dx_p[r] / n, med(S.dx_1[r]));
                            std::printf(" || the outfield's width med %.1f, its mean across med %+.1f", med(S.dx_w), med(S.dx_c));
                            std::printf("\n     §8.327 ours by the spell's age: the ball's m off the attackers' line med | by role CB FB DM/CM AM WIDE ST: his order's spot further up than he is, m med [holding shape %%]");
                            for (int ab = 0; ab < 3; ++ab) {
                                std::printf("\n       %-4s %4.1f |", an[ab], med(S.dg_bm[ab]));
                                for (int r = 0; r < 6; ++r) std::printf(" %+5.1f [%2.0f]", med(S.dg_gap[ab][r]), 100.0 * S.dg_why[ab][r][0] / std::max(1L, S.dg_why[ab][r][1]));
                            }
                            std::printf("\n     §8.326 the deep ball in the middle, the other side by role CB FB DM/CM AM WIDE ST: m on from the ball med");
                            for (int r = 0; r < 6; ++r) std::printf(" %5.1f", med(S.dc_ro[r]));
                            std::printf(" | m off its own line med"); for (int r = 0; r < 6; ++r) std::printf(" %5.1f", med(S.dc_rm[r]));
                            std::printf(" || by a touchline, m off its own line med"); for (int r = 0; r < 6; ++r) std::printf(" %5.1f", med(S.dw_rm[r]));
                        }
                        {   // §8.325 — real: benchmarks_tracking_deepwide.py THE OTHER SIDE BY ROLE
                            static const double RR[6][5] = {{2.22, 5.9, 38.7, 33.0, 9.6}, {1.61, 15.3, 36.0, 26.2, 12.3}, {2.05, 26.0, 25.5, 18.3, 13.4}, {0.70, 65.2, 18.6, 5.9, 12.4}, {1.96, 53.1, 23.7, 9.0, 11.2}, {1.42, 85.1, 18.8, 1.1, 10.2}};
                            static const char* rn6[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                            std::printf("\n     §8.325 the other side by role (deep wide ball): men a frame | of them under 10 m on from the ball %% | m from the ball med | m on from the ball med | across (ball's side +) med");
                            for (int r = 0; r < 6; ++r)
                                std::printf("\n       %-6s %.2f (%.2f) | %5.1f (%5.1f) | %5.1f (%5.1f) | %5.1f (%5.1f) | %+5.1f (%+5.1f)", rn6[r], S.dr_n[r] / n, RR[r][0], 100.0 * S.dr_k[r] / std::max(1L, S.dr_n[r]), RR[r][1], med(S.dr_d[r]), RR[r][2], med(S.dr_o[r]), RR[r][3], med(S.dr_y[r]), RR[r][4]);
                        }
                        for (int q = 0; q < 2; ++q) {
                            const double k = std::max(1L, S.dw_r[q]);
                            std::printf("\n     the %s nearest the ball's touchline: his wing %.1f (%.1f) | his channel %.1f (%.1f) | centre %.1f (%.1f) | far channel %.1f (%.1f) | far wing %.1f (%.1f) | across med %+.1f (%+.1f) | m off his line med %.1f (%.1f) | m on from the ball med %.1f (%.1f)  (frames with one %.0f%%)",
                                        rn[q], 100.0 * S.dw_l[q][0] / k, R[q][0], 100.0 * S.dw_l[q][1] / k, R[q][1], 100.0 * S.dw_l[q][2] / k, R[q][2], 100.0 * S.dw_l[q][3] / k, R[q][3], 100.0 * S.dw_l[q][4] / k, R[q][4],
                                        med(S.dw_y[q]), R[q][5], med(S.dw_m[q]), R[q][6], med(S.dw_o[q]), R[q][7], 100.0 * S.dw_r[q] / n);
                        }
                    }
                    {   // §8.319 LONG PASS ACROSS — real: benchmarks_statsbomb_longball_across.py (StatsBomb PL 15/16)
                        static const double R[6][13] = {
                            {1.93, 18.8, 37.4, 27.7, 64, 21.1, 71, 18.1, 73, 14.0, 75, 19.1, 45},
                            {3.27, 18.5, 38.9, 34.5, 72, 29.0, 73, 16.9, 72, 9.7, 55, 10.0, 35},
                            {4.98, 21.0, 39.8, 50.8, 72, 32.6, 72, 10.8, 67, 3.4, 49, 2.4, 30},
                            {4.16, 20.2, 32.7, 46.8, 64, 29.1, 62, 14.9, 60, 6.0, 46, 3.2, 19},
                            {3.38, 19.6, 42.0, 39.9, 75, 30.2, 74, 13.8, 72, 7.9, 61, 8.1, 26},
                            {2.64, 19.9, 53.9, 34.0, 79, 28.3, 87, 13.4, 88, 9.0, 76, 15.3, 54}};
                        static const char* on[6] = {"kicker centre", "kicker half", "kicker wide", "30-40 m", "40-50 m", "50+ m"};
                        static const char* ln[5] = {"his wing", "his channel", "centre", "far channel", "far wing"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        auto med = [](std::vector<double> v) { if (v.empty()) return -1.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n   §8.319 LONG PASS ACROSS (open play, outfield, own third, high, 30 m+; StatsBomb PL 15/16 in brackets): a team-match | end |y| med | on up the pitch med | by the end's lane on the kicker's side of the pitch: share %% [not completed %%]");
                        for (int o = 0; o < 6; ++o) {
                            const double n = std::max(1L, S.la_n[o]);
                            std::printf("\n     %-14s %5.2f (%4.2f) | %4.1f (%4.1f) | %4.1f (%4.1f) |", on[o], S.la_n[o] / tmo, R[o][0], med(S.la_ay[o]), R[o][1], med(S.la_dx[o]), R[o][2]);
                            for (int l = 0; l < 5; ++l)
                                std::printf("  %s %4.1f (%4.1f) [%2.0f (%2.0f)]", ln[l], 100.0 * S.la_c[o][l][0] / n, R[o][3 + 2 * l], 100.0 * S.la_c[o][l][1] / std::max(1L, S.la_c[o][l][0]), R[o][4 + 2 * l]);
                        }
                    }
                    {   // §8.295 FOOT RELEASES — StatsBomb 360 (300 matches) in brackets
                        static const double rn[4][4] = {{1.89, 5.91, 5.45, 3.21}, {6.61, 23.87, 24.07, 22.37}, {18.45, 65.71, 75.11, 59.67}, {13.11, 43.80, 35.15, 8.26}};
                        static const double rc[4][4] = {{46.4, 37.4, 31.2, 12.7}, {5.5, 3.6, 1.7, 0.3}, {0.7, 0.4, 0.1, 0.0}, {0.1, 0.0, 0.0, 0.0}};
                        static const char* zl[4] = {"own box", "own3", "mid", "fin3"};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   FOOT RELEASES (open play, outfield; a team-match [clear %%] by nearest opponent <1.2 / 1.2-3 / 3-6 / 6+ m; real StatsBomb 360 in brackets)");
                        for (int z = 0; z < 4; ++z) {
                            std::printf("\n     %-8s", zl[z]);
                            for (int n = 0; n < 4; ++n)
                                std::printf(" %.2f (%.2f) [%.1f (%.1f)];", S.fr_n[z][n] / tmo, rn[z][n], 100.0 * S.fr_c[z][n] / std::max(1L, S.fr_n[z][n]), rc[z][n]);
                        }
                    }
                    {   // §8.292 SHOT CHOICE — benchmarks_statsbomb_360_shotchoice.py (real StatsBomb 360 in brackets)
                        static const double rsp[4][4] = {{88.5, 79.3, 71.1, 63.5}, {66.8, 44.0, 34.4, 30.6}, {24.1, 15.3, 16.6, 19.1}, {4.3, 1.2, 1.9, 2.0}};
                        static const long rn[4][4] = {{1026, 1093, 515, 285}, {352, 1397, 1880, 1727}, {108, 1091, 2679, 6051}, {70, 1285, 3789, 23208}};
                        static const char* bl2[4] = {"<12", "12-18", "18-25", "25-35"}; static const char* gl[4] = {"0-1", "2-3", "4-5", "6+"};
                        std::printf("\n   SHOT CHOICE (open-play releases by distance x GOAL-SIDE; real StatsBomb 360 in brackets): share of the band's releases %% [shot %%]");
                        for (int d = 0; d < 4; ++d) {
                            long tn = 0, rt = 0; for (int g = 0; g < 4; ++g) { tn += S.sch_n[d][g]; rt += rn[d][g]; }
                            std::printf("\n     %-5s n%ld:", bl2[d], tn);
                            for (int g = 0; g < 4; ++g)
                                std::printf(" %s %.0f%% (%.0f) [%.1f (%.1f)];", gl[g], 100.0 * S.sch_n[d][g] / std::max(1L, tn), 100.0 * rn[d][g] / rt,
                                            100.0 * S.sch_s[d][g] / std::max(1L, S.sch_n[d][g]), rsp[d][g]);
                        }
                    }
                    {   // §8.291 SHOT ORIGIN — benchmarks_statsbomb_shotorigin.py (real in brackets; penalties out of both)
                        static const char* on[5] = {"direct fk", "corner", "free kick", "throw-in", "other"};
                        static const double rn[5][4] = {{0, 0, 0.30, 0.23}, {1.32, 0.33, 0.40, 0.14}, {0.61, 0.53, 0.51, 0.23}, {0.65, 0.69, 0.74, 0.36}, {1.37, 1.86, 1.92, 0.72}};
                        static const double rg[5][4] = {{0, 0, 6.2, 6.3}, {11.6, 6.3, 3.0, 2.8}, {18.2, 7.2, 3.9, 0.6}, {20.5, 9.0, 3.5, 1.8}, {22.9, 10.5, 3.3, 1.1}};
                        static const double rmed[5] = {0.0, 3.5, 10.1, 18.2, 19.2};
                        const double tmo = std::max(1.0, 2.0 * matches);
                        std::printf("\n   SHOT ORIGIN (the possession's restart; real StatsBomb PL 15/16 in brackets): shots a team-match [goal %%] by band <12 / 12-18 / 18-25 / 25+ | median s since it began");
                        for (int o = 0; o < 5; ++o) {
                            std::printf("\n     %-9s", on[o]);
                            for (int d = 0; d < 4; ++d)
                                std::printf(" %.2f (%.2f) [%.1f (%.1f)];", S.so_n[o][d] / tmo, rn[o][d], 100.0 * S.so_g[o][d] / std::max(1L, S.so_n[o][d]), rg[o][d]);
                            auto v = S.so_dt[o]; std::sort(v.begin(), v.end());
                            std::printf(" | %.1f (%.1f)", v.empty() ? 0.0 : v[v.size() / 2], rmed[o]);
                        }
                        long pn = 0, pg = 0; for (int d = 0; d < 4; ++d) { pn += S.so_n[5][d]; pg += S.so_g[5][d]; }
                        std::printf("\n     penalties taken %.2f, scored %ld of %ld", pn / tmo, pg, pn);
                    }
                }
            }
        }
        {   // §8.223 FINISH — benchmarks_statsbomb_finish.py (real StatsBomb PL 15/16 in brackets)
            static const double rgs[5][4] = {{39.4, 25.2, 0.0, 35.4}, {21.5, 27.3, 11.6, 39.6}, {14.9, 27.5, 18.7, 38.9}, {9.3, 24.4, 26.3, 40.0}, {4.5, 20.6, 36.4, 38.5}};
            static const double rbg[4][3][4] = {{{30.5, 22.2, 7.4, 39.8}, {15.0, 23.0, 19.4, 42.7}, {8.6, 17.2, 26.5, 47.7}},
                                                {{19.5, 38.7, 8.4, 33.4}, {10.4, 28.0, 26.1, 35.5}, {6.7, 20.9, 42.0, 30.5}},
                                                {{15.4, 46.2, 7.7, 30.8}, {5.2, 29.4, 28.7, 36.7}, {3.0, 22.1, 39.6, 35.3}},
                                                {{25.0, 25.0, 0.0, 50.0}, {3.9, 29.4, 13.7, 52.9}, {1.1, 20.2, 29.9, 48.9}}};
            static const double rgk[4][3] = {{1.9, 1.5, 1.1}, {4.8, 2.6, 2.0}, {5.3, 3.1, 2.2}, {6.6, 2.8, 2.0}};
            auto row = [](const long* v, const double* r) {
                const long n = std::max(1L, v[0] + v[1] + v[2] + v[3]);
                std::printf(" n%-4ld", v[0] + v[1] + v[2] + v[3]);
                for (int i = 0; i < 4; ++i) std::printf(" %4.1f (%4.1f)", 100.0 * v[i] / n, r[i]);
                std::printf(" | saves %4.1f%% (%4.1f)", 100.0 * v[1] / std::max(1L, v[0] + v[1]), 100.0 * r[1] / std::max(0.1, r[0] + r[1]));
            };
            std::printf("\n   FINISH (goal / saved incl. parries / blocked / off target %%, real in brackets) by GOAL-SIDE:");
            for (int g = 0; g < 5; ++g) { std::printf("\n     %d%s", g, g == 4 ? "+" : " "); row(S.fn_gs[g], rgs[g]); }
            static const char* bl[4] = {"  <12", "12-18", "18-25", "  25+"}; static const char* gl[3] = {"0-1", "2-3", " 4+"};
            std::printf("\n     by distance x goal-side, + keeper off his line median m:");
            for (int d = 0; d < 4; ++d)
                for (int g = 0; g < 3; ++g) {
                    std::printf("\n     %s %s", bl[d], gl[g]); row(S.fn_bg[d][g], rbg[d][g]);
                    auto v = S.fn_gk[d][g]; std::sort(v.begin(), v.end());
                    std::printf(" | GK %.1f (%.1f)", v.empty() ? 0.0 : v[v.size() / 2], rgk[d][g]);
                }
        }
        {   // §8.225 ARRIVE — benchmarks_tracking_arrive.py (real DFL in brackets)
            static const char* tl[5] = {"  -1", "   0", "+0.6", "  +1", "  +2"};
            static const double rb[5] = {24.3, 11.0, 7.4, 8.6, 10.1}, rg[5] = {6, 2, 1, 2, 3}, rg3[5] = {80.6, 41.4, 27.2, 41.7, 51.5}, rdl[5] = {2, 1, 1, 1, 1},
                                rdp[5] = {9.8, 7.7, 6.6, 5.6, 5.4}, rdr[5] = {2.2, 1.7, 1.2, 0.7, -0.2}, rf[5] = {1.90, 1.32, 0.91, 0.34, 0.07};
            std::printf("\n   ARRIVE (the ball inside 12 m of their goal centre from 16 m+ within 2 s; %.1f a team-match (22.1)) — median at t s:", S.ar[1].size() / tm);
            for (int t = 0; t < 5; ++t) {
                std::vector<double> b, g, dl, dp, dr, bl, ay; double g3 = 0, fs = 0, wd = 0;
                for (const auto& r : S.ar[t]) if (r.ok) { b.push_back(r.db); g.push_back(r.gs); dl.push_back(r.dl); dp.push_back(r.deep); dr.push_back(r.drop); g3 += r.gs >= 3; fs += r.fast; bl.push_back(r.bl); ay.push_back(r.ay); wd += r.ay >= 14; }
                if (b.empty()) continue;
                auto md = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                const double n = b.size();
                std::printf("\n     t %s: ball %4.1f (%4.1f) m | goal-side %.0f (%.0f), 3+ %4.1f%% (%4.1f) | deeper than it %.0f (%.0f) | deepest two %4.1f (%4.1f) m off | dropping %+4.1f (%+4.1f) m/s, men 4+ m/s back %.2f (%.2f)",
                            tl[t], md(b), rb[t], md(g), rg[t], 100 * g3 / n, rg3[t], md(dl), rdl[t], md(dp), rdp[t], md(dr), rdr[t], fs / n, rf[t]);
                if (t <= 1) std::printf(" | ball off the line %4.1f (%4.1f) |y| %4.1f (%4.1f), wide %3.0f%% (%.0f)", md(bl), t ? 7.5 : 12.5, md(ay), t ? 7.3 : 17.1, 100 * wd / n, t ? 0.0 : 65.0);
            }
        }
        std::printf("\n   how they ended:");
        for (int i = 0; i < 5; ++i) std::printf(" %s %.1f%%;", kOutName[i], 100.0 * S.shot_out[i] / sh);
        {   const double tmo = std::max(1.0, 2.0 * matches); static const double rg[4][5] = {{7.13, 6.65, 6.62, 6.91, 8.07}, {6.86, 6.51, 6.65, 7.13, 7.44}, {6.78, 6.10, 6.35, 6.43, 5.79}, {6.67, 6.35, 6.78, 6.35, 6.70}}; static const int rl[4][5] = {{8, 7, 6, 4, 4}, {1, 5, 6, 4, 6}, {4, 3, 8, 5, 0}, {3, 6, 3, 6, 3}}; static const double rn[4] = {10.57, 15.36, 3.29, 7.07}; static const char* zn[4] = {"0-18 held <3 s ", "18-35 held <3 s", "0-18 held 3 s+ ", "18-35 held 3 s+"};
            std::printf("\n   §8.314 LOSS THEN GOAL-SIDE (a loss within 35 m of the loser's line; its outfielders goal-side of the ball at 0 / 1 / 2 / 3 / 5 s, mean (%% with 0-1); real DFL in brackets):");
            for (int z = 0; z < 4; ++z) { std::printf("\n     %s %.2f a team-match (%.2f):", zn[z], S.lgs_n[z] / tmo, rn[z]); static const char* tl[5] = {"0", "1", "2", "3", "5"};
                for (int j = 0; j < 5; ++j) std::printf(" %s s %.2f (%.0f%%) [%.2f (%d%%)];", tl[j], S.lgs_g[z][j] / std::max(1L, S.lgs_k[z][j]), 100.0 * S.lgs_le1[z][j] / std::max(1L, S.lgs_k[z][j]), rg[z][j], rl[z][j]); } }
        {   const double tmo = std::max(1.0, 2.0 * matches); auto md2 = [](std::vector<double> v) { if (v.empty()) return 0.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
            static const double rg[6] = {93.0, 79.2, 68.5, 43.4, 42.6, 17.6}, rm[6] = {15.0, 18.3, 23.1, 34.3, 32.0, 48.4}, ry[6] = {8.0, 12.2, 12.4, 11.5, 13.9, 11.9}, rb[6] = {7.8, 4.4, -0.6, -11.6, -8.5, -22.6};
            {   // §8.371 TURN REACTION — real: benchmarks_tracking_turnreact.py (DFL, 7 matches)
                static const char* bn[4] = {"0-10 m ", "10-20 m", "20-35 m", "35+ m  "};
                static const double rmed[4] = {1.8, 2.0, 2.2, 2.4}, rw1[4] = {20, 13, 9, 8}, rw2[4] = {47, 35, 26, 20}, rno[4] = {24, 32, 43, 54};
                auto qq = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<std::size_t>(p * v.size()))]; };
                std::printf("\n   §8.371 TURN REACTION (after a loss, the loser's outfielders not already going home: first 2 m/s+ toward their own goal line, up to 5 s; real DFL in brackets): %.1f losses a team-match (200.1)", S.tr_loss / tmo);
                for (int b = 0; b < 4; ++b) {
                    const double n = static_cast<double>(S.tr_t[b].size() + S.tr_none[b]); if (n <= 0) continue;
                    long w1 = 0, w2 = 0; for (double x : S.tr_t[b]) { w1 += x <= 1.0; w2 += x <= 2.0; }
                    std::printf("\n     %s median %.1f s (%.1f) p25 %.1f p75 %.1f | within 1 s %.0f%% (%.0f), 2 s %.0f%% (%.0f), not in 5 s %.0f%% (%.0f) | n %.0f",
                                bn[b], qq(S.tr_t[b], 0.5), rmed[b], qq(S.tr_t[b], 0.25), qq(S.tr_t[b], 0.75), 100 * w1 / n, rw1[b], 100 * w2 / n, rw2[b], 100 * S.tr_none[b] / n, rno[b], n);
                }
                std::printf("\n   MARK OVERLAP (attackers 15 m+ from the ball; real DFL benchmarks_tracking_markdup.py in brackets): 0-18 m doubled %.1f%% (15.4), free %.1f%% (21.5) | 18-35 m doubled %.1f%% (1.0), free %.1f%% (44.3)",
                            100.0 * S.md_dbl[0] / std::max(1L, S.md_n[0]), 100.0 * S.md_free[0] / std::max(1L, S.md_n[0]), 100.0 * S.md_dbl[1] / std::max(1L, S.md_n[1]), 100.0 * S.md_free[1] / std::max(1L, S.md_n[1]));
                {   // real (DFL): 0:2% 1 | 1:2% 3 | 2:5% 4 | 3:10% 5 | 4:13% 7 | 5:16% 12 | 6:14% 15 | 7:14% 16 | 8:12% 23 | 9:7% 32 | 10:6% 42
                    long tot = 0; for (long v : S.md_dn) tot += v;
                    std::printf("\n     box attackers by defending outfielders within 18 m of the line (|y|<25): share of frames, doubled %%\n       ");
                    for (int k = 0; k < 12; ++k) if (S.md_dn[k]) std::printf("%d: %.0f%% %.0f | ", k, 100.0 * S.md_dn[k] / std::max(1L, tot), 100.0 * S.md_dd[k] / S.md_dn[k]);
                    std::printf("\n     by the ball's |y| (real <10 17%%/9.0, 10-20 28%%/17.6, 20+ 56%%/16.3): <10 %.0f%%/%.1f, 10-20 %.0f%%/%.1f, 20+ %.0f%%/%.1f",
                                100.0 * S.md_bn[0] / std::max(1L, tot), 100.0 * S.md_bd[0] / std::max(1L, S.md_bn[0]), 100.0 * S.md_bn[1] / std::max(1L, tot), 100.0 * S.md_bd[1] / std::max(1L, S.md_bn[1]),
                                100.0 * S.md_bn[2] / std::max(1L, tot), 100.0 * S.md_bd[2] / std::max(1L, S.md_bn[2]));
                    std::printf("\n     attackers in their half standing offside, by the ball's m off the line (real 0-35 2.2%%, 35-70 4.2, 70+ 11.8): %.1f%% | %.1f | %.1f",
                                100.0 * S.os_k[0] / std::max(1L, S.os_n[0]), 100.0 * S.os_k[1] / std::max(1L, S.os_n[1]), 100.0 * S.os_k[2] / std::max(1L, S.os_n[2]));
                    {   auto md = [](std::vector<double> v) { if (v.empty()) return 0.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        std::printf("\n     the last man, by the ball's m off the line: deepest outfielder m off line / gap to the 3rd deepest / gap > 5 m %%: ");
                        for (int u = 0; u < 3; ++u) { long g5 = 0; for (double g : S.ln_g[u]) g5 += g > 5; std::printf("%s %.1f / %.1f / %.0f%% | ", u == 0 ? "0-35" : u == 1 ? "35-70" : "70+", md(S.ln_d[u]), md(S.ln_g[u]), 100.0 * g5 / std::max<std::size_t>(1, S.ln_g[u].size())); }
                    }
                    for (int u = 0; u < 2; ++u) {
                        std::printf("\n       gap > 5 m, ball %s: deep man by role r0 CB r1 FB r2 DM r3 AM r4 wide r5 ST [hold mark press chase other]", u == 0 ? "0-35" : "35-70");
                        for (int r = 0; r < 8; ++r) if (S.ln_rn[u][r]) { std::printf(" | r%d %ld [", r, S.ln_rn[u][r]); for (int w = 0; w < 8; ++w) std::printf("%ld ", S.ln_rw[u][r][w]); std::printf("]"); }
                    }
                    {   auto md = [](std::vector<double> v) { if (v.empty()) return 0.0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                        for (int u = 0; u < 2; ++u) std::printf("\n       ball %s, the deep CB: his target further up than he is, m med — holding %.1f (n %zu), marking %.1f (n %zu)", u == 0 ? "0-35" : "35-70", md(S.ln_lag[u][0]), S.ln_lag[u][0].size(), md(S.ln_lag[u][1]), S.ln_lag[u][1].size());
                    }
                    {   auto qq = [](std::vector<double> v, double fq) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[static_cast<std::size_t>(fq * (v.size() - 1))]; };
                        static const char* kn[4] = {"cb      ", "fb_ball ", "fb_far  ", "spread  "};
                        static const char* rl[4] = {"-0.8 -1.2 -1.3 -1.4 -1.7", "+0.3 +1.5 +1.8 +2.3 +2.9", "+1.0 +0.3 +0.2 +0.2 +0.7", "5.4 5.7 6.6 7.0 9.1"};
                        std::printf("\n     THE LINE (benchmarks_tracking_lineflat.py): CB/FB m above their line's mean med [p25, p75] by ball 0-18/18-35/35-52/52-70/70+; spread = highest − deepest med");
                        for (int k = 0; k < 4; ++k) {
                            std::printf("\n       %s", kn[k]);
                            for (int b = 0; b < 5; ++b) std::printf(" %+.1f [%+.1f, %+.1f]", qq(S.tl_v[k][b], .5), qq(S.tl_v[k][b], .25), qq(S.tl_v[k][b], .75));
                            std::printf("   (real %s)", rl[k]);
                        }
                        static const char* wn[5] = {"hold", "mark", "press", "chase", "other"};
                        std::printf("\n       ball 35 m+, by his job: share % · m above the line actual / his target, med");
                        for (int k = 0; k < 3; ++k) {
                            long tot = 0; for (int w = 0; w < 5; ++w) tot += S.ln3_n[k][w];
                            std::printf("\n       %s", kn[k]);
                            for (int w = 0; w < 5; ++w) if (S.ln3_n[k][w]) std::printf(" | %s %.0f%% %+.1f / %+.1f", wn[w], 100.0 * S.ln3_n[k][w] / std::max(1L, tot), qq(S.tl_a[k][w], .5), qq(S.tl_t[k][w], .5));
                        }
                    }
                    std::printf("\n     by the ball's m off the line: ");
                    for (int u = 0; u < 3; ++u) std::printf("%s %.0f%% of frames, in box mean %.1f, <=2 %.0f%% | ", u == 0 ? "0-18" : u == 1 ? "18-35" : "35+", 100.0 * S.md_xn[u] / std::max(1L, tot), double(S.md_xk[u]) / std::max(1L, S.md_xn[u]), 100.0 * S.md_x2[u] / std::max(1L, S.md_xn[u]));
                }
                // 12/04 by role (real: benchmarks_tracking_turnreact_roles.py, DFL PlayingPosition; HL/HR wing-backs left out)
                static const double rn[6][2] = {{14, 45}, {15, 38}, {14, 44}, {32, 50}, {20, 42}, {43, 59}}, r1[6][2] = {{25, 7}, {23, 10}, {24, 7}, {15, 6}, {14, 7}, {6, 5}};
                std::printf("\n     by role — not in 5 s %% / within 1 s %% (real), ahead of the ball | goal-side of it:");
                for (int r = 0; r < 6; ++r) {
                    std::printf("\n     %-6s", kRoleName[r]);
                    for (int ab = 0; ab < 2; ++ab) { const double n = static_cast<double>(std::max(1L, S.trr_n[r][ab]));
                        std::printf(" %s %3.0f (%2.0f) / %3.0f (%2.0f) n %4ld", ab ? "| goal-side" : "ahead", 100 * S.trr_none[r][ab] / n, rn[r][ab], 100 * S.trr_w1[r][ab] / n, r1[r][ab], S.trr_n[r][ab]); }
                }
            }
            std::printf("\n   §8.315 LOSS ROLES (build-up losses, held 3 s+, within 35 m of the loser's line; real DFL in brackets): %.2f a team-match (8.29); ball m off the line med %.1f (25.7), |y| med %.1f (23.7)", S.lr_cnt / tmo, md2(S.lr_bm), md2(S.lr_by));
            std::printf("\n     role: goal-side %% | m off his line med | |y| med | m behind the ball med");
            for (int r = 0; r < 6; ++r) if (S.lr_n[r]) std::printf("\n     %-6s %5.1f (%4.1f) | %5.1f (%4.1f) | %5.1f (%4.1f) | %+5.1f (%+5.1f)  n %ld", kRoleName[r], 100.0 * S.lr_g[r] / S.lr_n[r], rg[r], md2(S.lr_m[r]), rm[r], md2(S.lr_y[r]), ry[r], md2(S.lr_b[r]), rb[r], S.lr_n[r]); }
        { static const char* nl[5] = {"rebound (our shot <5 s)", "off their clearance <3 s", "off a deflection / block / keeper <3 s", "regain <5 s", "other"}; const double tmo = std::max(1.0, 2.0 * matches);
          { static const char* zl[3] = {"0-18", "18-35", "35+"}; static const char* kl[7] = {"pass", "clearance", "block", "header pass", "ball forward", "other", "-"}; std::printf("\n   §8.312 regain <5 s, 0-1 goal-side, a team-match, where won (m off the goal attacked) / off their:"); for (int z = 0; z < 3; ++z) { std::printf(" %s:", zl[z]); for (int c = 0; c < 7; ++c) if (S.np_rz[z][c]) std::printf(" %s %.2f", kl[c], S.np_rz[z][c] / tmo); std::printf(";"); } }
          { static const char* dkl[7] = {"?", "tackle", "keeper parry out", "keeper spill", "loose touch", "body block", "duel header"}; for (int a = 0; a < 2; ++a) { std::printf("\n   G5.264 OFF WHAT (no-pass shots off a deflection <3 s), goal-side %s, a team-match [goals] their body / ours:", a ? "2+" : "0-1"); for (int d = 1; d < 7; ++d) std::printf(" %s %.2f [%.2f] / %.2f [%.2f];", dkl[d], S.np_dk[a][d][0] / tmo, S.np_dg[a][d][0] / tmo, S.np_dk[a][d][1] / tmo, S.np_dg[a][d][1] / tmo); } }
          for (int a = 0; a < 2; ++a) { std::printf("\n   §8.312 NO-PASS shots, goal-side %s, a team-match (StatsBomb 0-1: rebound 0.136, clearance/block/keeper 0.062, regain 0.009, other 0.08; 2+: 0.507 / 0.978 / 0.130 / 1.04):", a ? "2+" : "0-1"); for (int c = 0; c < 5; ++c) std::printf(" %s %.2f;", nl[c], S.np_k[a][c] / tmo); } }
        { static const char* tl[5] = {"defender <0.3 s", "0.3-1 s", "1-2 s", "2+ s", "out untouched"}; for (int a = 0; a < 2; ++a) { std::printf("\n   §8.310 aimed %s target, ended:", a ? "OFF" : "on"); for (int c = 0; c < 5; ++c) std::printf(" %s %ld;", tl[c], S.sbk[a][c]); } }
        std::printf("\n   goals by the last kick before them:");
        for (int i = 0; i <= ai::kWhyCount; ++i) if (S.goal_by[i]) std::printf(" %s %ld;", i < ai::kWhyCount ? ai::kWhyNames[i] : "none", S.goal_by[i]);
        std::printf(" (own goals %ld)", S.goal_own);
        static const char* rbn[5] = {"<12 m", "12-18", "18-25", "25-35", "35+"};
        std::printf("\n   of the balls let go in open play, the share that were shots:");
        for (int i = 0; i < 5; ++i) std::printf(" %s %.1f%% (of %.1f a team-match);", rbn[i], 100.0 * S.rel_shot[i] / std::max(1L, S.rel_n[i]), S.rel_n[i] / tm);
        std::printf("\n");
    }
    {   // §8.265 SHOTS PAST THE DEFENCE v benchmarks_statsbomb_shotpast.py (StatsBomb PL 15/16)
        static const char* gn[3] = {"0-1", "2-3", "4+ "}; static const char* kn[5] = {"through ball", "cross", "cut-back", "other pass", "no pass"};
        static const char* rr[3] = {"13.9% | 27.6% | 17 / 31 / 1 / 34 / 17", "23.8% | 11.8% | 5 / 23 / 3 / 50 / 19", "62.3% | 4.5% | 0 / 6 / 2 / 65 / 27"};
        const double nt = std::max(1L, S.spd_n[0] + S.spd_n[1] + S.spd_n[2]);
        auto md = [](std::vector<double> v) { if (v.empty()) return -1.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
        std::printf("SHOTS PAST THE DEFENCE (goal-side outfielders at the strike; real StatsBomb PL 15/16 in brackets): share | goal %% | set up by %s / %s / %s / %s / %s %% || goal-side 2 s / 4 s before, med", kn[0], kn[1], kn[2], kn[3], kn[4]);
        for (int b = 0; b < 3; ++b) {
            const double n = std::max(1L, S.spd_n[b]);
            std::printf("\n   %s %4.1f%% | %4.1f%% | %.0f / %.0f / %.0f / %.0f / %.0f  (%s) || %.0f / %.0f", gn[b], 100 * S.spd_n[b] / nt, 100 * S.spd_g[b] / n,
                        100 * S.spd_k[b][0] / n, 100 * S.spd_k[b][1] / n, 100 * S.spd_k[b][2] / n, 100 * S.spd_k[b][3] / n, 100 * S.spd_k[b][4] / n, rr[b], md(S.spd_b2[b]), md(S.spd_b4[b]));
        }
        std::printf("\n");
    }
    std::printf("CONCEPT ACTS a team-match (StatsBomb cuts; real PL 15/16 in brackets): pressures %.1f (151.8), counter-press %.1f = %.1f%% (21.0%%); passes %.1f (433.8): switches %.2f (10.69), crosses %.2f (11.47), cut-backs %.2f (1.03); take-ons %.2f tried (18.05), %.2f completed (10.59); return passes %.2f (42.11) = %.1f%% of passes after a receipt (15.7%%); carries 10 m+ %.2f (34.64)\n",
                S.press / tm, S.cpress / tm, 100.0 * S.cpress / std::max(1L, S.press), S.passes / tm, S.switches / tm, S.crosses / tm, S.cutbacks / tm,
                S.takeon / tm, S.takeon_ok / tm, S.ret / tm, 100.0 * S.ret / std::max(1L, S.ret_base), S.carry10 / tm);
    {   // §8.366 TAKE-ON ENDS (benchmarks_statsbomb_takeon_fail.py)
        static const char* zn[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
        static const double rn[5] = {4.00, 4.84, 4.04, 3.11, 2.06}, rk[5] = {47.9, 57.3, 62.3, 65.5, 65.5};
        std::printf("   TAKE-ON ENDS a team-match (StatsBomb PL 15/16 in brackets) by m off their line: tried / completed %%:");
        for (int z = 0; z < 5; ++z) std::printf(" %s %.2f / %.1f%% (%.2f / %.1f%%)%s", zn[z], S.tko_n[z] / tm, 100.0 * S.tko_ok[z] / std::max(1L, S.tko_n[z]), rn[z], rk[z], z < 4 ? ";" : "\n");
        static const char* cn[5] = {"tackle won", "taken off his feet (nick)", "touch-tight steal", "heavy touch", "other / loose"};
        long fl = 0; for (int c = 0; c < 5; ++c) for (int n = 0; n < 4; ++n) fl += S.toe_n[c][n];
        std::printf("      failed %.2f (7.46): next ball ours / theirs / dead, our restart / dead, theirs —", fl / tm);
        for (int c = 0; c < 5; ++c) std::printf(" %s %.2f = %.2f / %.2f / %.2f / %.2f%s", cn[c], (S.toe_n[c][0] + S.toe_n[c][1] + S.toe_n[c][2] + S.toe_n[c][3]) / tm, S.toe_n[c][0] / tm, S.toe_n[c][1] / tm, S.toe_n[c][2] / tm, S.toe_n[c][3] / tm, c < 4 ? ";" : "\n");
        std::printf("      faced, loose and NOT booked (none since G5.262, §8.368: a faced spell knocked loose is a take-on):");
        for (int c = 0; c < 4; ++c) std::printf(" %s %.2f / %.2f / %.2f / %.2f%s", cn[c], S.toe_x[c][0] / tm, S.toe_x[c][1] / tm, S.toe_x[c][2] / tm, S.toe_x[c][3] / tm, c < 3 ? ";" : "; his order:");
        for (int w = 0; w < 64; ++w) if (S.toe_why[w]) std::printf(" %s %.2f", (w < static_cast<int>(ai::kWhyCount) ? ai::kWhyNames[w] : "?"), S.toe_why[w] / tm);
        std::printf("\n");
        std::printf("      (real: tackled, theirs 3.81 · tackled, knocked loose in play 1.29 (ours next 92%%) · knocked out 1.39 (ours 96%%) · past him then lost it 0.95 (theirs 96%%); Dispossessed beside them 13.84, Miscontrol 14.19)\n");
    }
    std::printf("   passes completed %.1f%% (77.5%%; open play, Recovery / Interception passes in, §8.263 — was 79.1 on the old 377.7-pass cut)\n", 100.0 * S.pass_ok / std::max(1L, S.passes));
    {
        if (!S.top_speed.empty()) {   // mig 5096: the pace rating's spread is fitted to this (real DFL, benchmarks_tracking_topspeed.py)
            std::vector<double> v = S.top_speed; std::sort(v.begin(), v.end());
            auto q = [&](double p) { return v[std::min(v.size() - 1, static_cast<std::size_t>(p * v.size()))]; };
            std::printf("TOP SPEED (each outfield man's best smooth 1-s speed a match, m/s; real DFL in brackets): p10 %.2f (7.71) | p25 %.2f (8.01) | p50 %.2f (8.35) | p75 %.2f (8.75) | p90 %.2f (9.08) | n %zu\n",
                        q(0.1), q(0.25), q(0.5), q(0.75), q(0.9), v.size());
        }
        std::printf("BALL IN PLAY %.1f%% of the match (real DFL 55.2%%); dead before each restart, a team-match / median s (real):", 100.0 * S.tick_live / std::max(1L, S.tick_n));
        static const char* kn[15] = {"?", "goal", "throw-in", "goal kick", "corner", "kick-off", "", "", "", "", "offside FK", "", "free kick", "penalty", "drop ball (other)"};
        static const char* rl[15] = {"", "", "19.9 / 13.8", "7.1 / 23.2", "3.2 / 32.8", "1.0 / 64.2", "", "", "", "", "offsides ~1.1", "", "10.5 / 32.5", "0.12 / -", "8.0 / 18.4"};
        for (int i = 0; i < 15; ++i) {
            if (!S.dead_n[i]) continue;
            auto v = S.dead_s[i]; std::sort(v.begin(), v.end());
            std::printf(" %s %.1f / %.1f (%s);", kn[i], S.dead_n[i] / tm, v[v.size() / 2], rl[i]);
        }
        std::printf("\n");
        {   // §8.244 DEAD TIME: seconds dead a team-match by the restart that ends it; real DFL (benchmarks_tracking_dead.py:
            // 52.7 of 95.5 min in play, shares of the dead time x 1284 s a team-match)
            static const int ord[8] = {2, 3, 4, 12, 5, 13, 14, 10};
            static const double rs[15] = {0, 0, 312, 194, 109, 55, 0, 0, 0, 0, 0, 0, 363, 26, 225};
            double tot = 0; for (int i = 0; i < 15; ++i) for (double x : S.dead_s[i]) tot += x;
            std::printf("   DEAD TIME a team-match, s (real DFL; plus 225 s 'other' — injuries, subs, drop balls — we don't stop for): total %.0f (1284) | in play %.1f min a match (52.7 of 95.5) |",
                        tot / tm, S.tick_live / 30.0 / 60.0 / static_cast<double>(matches));
            for (int i : ord) { if (!S.dead_n[i]) continue; double t = 0; for (double x : S.dead_s[i]) t += x;
                auto v = S.dead_s[i]; std::sort(v.begin(), v.end());
                std::printf(" %s %.0f (%.0f) p25/p75 %.1f/%.1f;", kn[i], t / tm, rs[i], v[v.size() / 4], v[3 * v.size() / 4]); }
            std::printf("\n");
        }
        for (int g = 0; g < 3; ++g) {   // what put it out: the last kick's why, or carried out (§8.245: throw-ins too)
            std::printf("   %s by what put it out (a team-match; StatsBomb PL 15/16 %s):", g == 2 ? "throw-ins" : g ? "corners" : "goal kicks",
                        g == 2 ? "23.1: pass 7.31 (air 5.88), clearance 4.70, block 3.10, dispossessed 2.31, miscontrol 2.11, interception 1.42, dribble 1.32"
                        : g ? "5.4: clearance 1.38, block 1.34, shot 0.92, keeper save 0.60, dispossessed 0.43, dribble 0.23"
                          : "8.3: shot 4.28, pass 2.65 (air 2.18), miscontrol 0.64, block 0.39, dribble 0.11");
            for (int y = 0; y <= ai::kWhyCount; ++y)
                if (S.out_by[g][y]) std::printf(" %s %.2f;", y == ai::kWhyCount ? "carried out" : ai::kWhyNames[y], S.out_by[g][y] / tm);
            std::printf("\n");
        }
    }
    std::printf("   TACKLES a team-match won / lost, by the tackler's own third / middle / their third (StatsBomb tackle duels 10.30 7.82 2.20, fouls 2.78 6.71 3.02):");
    for (int z = 0; z < 3; ++z) std::printf(" %.1f/%.1f", S.tkl[0][z] / tm, S.tkl[1][z] / tm);
    std::printf("; fouls %.1f (12.52, advantage 1.73)\n", S.fouls / tm);
    {   // §8.367 TACKLE ENDS (benchmarks_statsbomb_tackle_ends.py)
        const long a = S.tke[0][0] + S.tke[1][0] + S.tke[1][1] + S.tke[1][2] + S.tke[1][3];
        std::printf("   TACKLE ENDS a team-match, won tackles by who has the ball next (StatsBomb PL 15/16, take-on tackles in brackets): clean %.2f, squirted %.2f = tackler %.2f + his restart %.2f / carrier %.2f + his restart %.2f; all: tackler's side %.1f%% (57.3%%), carrier's live %.1f%% (21.4%%), carrier's restart %.1f%% (20.9%%)\n",
                    S.tke[0][0] / tm, (S.tke[1][0] + S.tke[1][1] + S.tke[1][2] + S.tke[1][3]) / tm, S.tke[1][0] / tm, S.tke[1][1] / tm, S.tke[1][2] / tm, S.tke[1][3] / tm,
                    100.0 * (S.tke[0][0] + S.tke[1][0] + S.tke[1][1]) / std::max(1L, a), 100.0 * S.tke[1][2] / std::max(1L, a), 100.0 * S.tke[1][3] / std::max(1L, a));
        static const char* bn[4] = {"<5 m", "5-12", "12-20", "20+"}; static const double rb[4] = {4.70, 5.22, 4.43, 5.98}, ro[4] = {50.5, 26.0, 12.2, 4.2};
        std::printf("      by m off the touchline: won tackles / out of play %% (StatsBomb tackle duels / out %%):");
        for (int z = 0; z < 4; ++z) std::printf(" %s %.2f / %.1f%% (%.2f / %.1f%%)%s", bn[z], S.tkb_n[z] / tm, 100.0 * S.tkb_out[z] / std::max(1L, S.tkb_n[z]), rb[z], ro[z], z < 3 ? ";" : "\n");
        for (int q = 1; q >= 0; --q) {
            const long got = S.tkq_got[q][0] + S.tkq_got[q][1];
            std::printf("      squirts <5 m off the line %s: %.2f a team-match, out %.1f%%, taken by the tackler's side %.2f / the carrier's %.2f, rolled %.1f m before taken\n",
                        q ? "toward it" : "away from it", S.tkq_n[q] / tm, 100.0 * S.tkq_out[q] / std::max(1L, S.tkq_n[q]), S.tkq_got[q][1] / tm, S.tkq_got[q][0] / tm, S.tkq_d[q] / std::max(1L, got));
        }
    }
    {   // G5.263 (§8.369)
        static const char* kn[6] = {"throw-in", "goal kick", "corner", "free kick", "kick-off", "other"};
        static const double rv[6] = {1.10, 1.29, 0.50, 0.90, 0.55, 1.03}, rm[6] = {48.1, 58.9, 13.7, 38.5, 18.4, 44.9};
        std::printf("   DEAD MOVE: the last 5 s before each restart, the men off the ball — mean speed m/s / moving 1 m/s+ %% (real DFL):");
        for (int z = 0; z < 6; ++z) std::printf(" %s %.2f / %.1f%% (%.2f / %.1f%%)%s", kn[z], S.dm_sum[z] / std::max(1L, S.dm_cnt[z]), 100.0 * S.dm_mov[z] / std::max(1L, S.dm_cnt[z]), rv[z], rm[z], z < 5 ? ";" : "\n");
        static const double rp[6][5] = {{1.68, 1.36, 1.10, 0.91, 0.72}, {1.60, 1.82, 1.56, 1.20, 1.19}, {1.39, 1.45, 1.31, 0.88, 0.53}, {1.43, 1.38, 1.24, 1.00, 0.79}, {2.02, 2.25, 1.85, 1.14, 0.99}, {1.53, 1.44, 1.23, 0.92, 0.79}};
        std::printf("      from the ball going dead, s 1-3 / 4-6 / 7-10 / 11-20 / 21-30, mean speed m/s (real DFL):");
        for (int z = 0; z < 6; ++z) { std::printf(" %s", kn[z]); for (int q = 0; q < 5; ++q) std::printf(" %.2f (%.2f)", S.dmp_sum[z][q] / std::max(1L, S.dmp_cnt[z][q]), rp[z][q]); std::printf(z < 5 ? ";" : "\n"); }
    }
    std::printf("   STALLS (one man on it, ball within 1 m, 5 s+): %.2f a team-match, %.2f of 10 s+, %.1f s each\n", S.stall_n / tm, S.stall_10 / tm, S.stall_s / std::max(1L, S.stall_n));
    {   // G5.262 (§8.368) FACED: how it ended (a take-on = past him, lost clean or knocked loose)
        static const char* en[5] = {"past him", "lost clean", "knocked loose", "kicked it away", "other"};
        long n = 0; for (int e = 0; e < 5; ++e) n += S.fc[e];
        std::printf("   FACED (a man goal-side within 1.5 m in his 45 deg cone), how it ended: %.2f a team-match =", n / tm);
        for (int e = 0; e < 5; ++e) std::printf(" %s %.2f%s", en[e], S.fc[e] / tm, e < 4 ? ";" : "\n");
        std::printf("      (StatsBomb PL 15/16: take-ons 18.05 tried, 10.59 past, 6.49 ended in a tackle duel; tackles with no take-on 13.83 = every Dispossessed)\n");
    }
    std::printf("   BODY BLOCKS (G4.25 sweep, any ball above capture speed; §8.269): %.2f a team-match\n", S.bblk / tm);
    std::printf("   PASSES CHARGED DOWN (§8.271: their touch in a pass's first 0.4 s / 8 m; StatsBomb PL 15/16 blocked passes 11.97 a team-match = 2.8%% of 433.8, the blocker 2.2 / 3.0 / 4.4 m off the passer, 0.1-0.3 s on): %.2f a team-match of %.1f kicks (%.1f%%) — kept %.2f, off him loose %.2f\n",
                (S.ch_kept + S.ch_loose) / tm, S.ch_k / tm, 100.0 * (S.ch_kept + S.ch_loose) / std::max(1L, S.ch_k), S.ch_kept / tm, S.ch_loose / tm);
    {   // by their nearest outfielder at the kick (real: StatsBomb 360, benchmarks_statsbomb_360_chargedown.py — all passes)
        static const double kReal[5] = {10.2, 6.6, 3.7, 1.9, 0.4};
        long kb[5] = {}, cb[5] = {};
        for (int a = 1; a < 4; ++a) for (int q = 0; q < 5; ++q) { kb[q] += S.chb_k[a][q]; cb[q] += S.chb_kept[a][q] + S.chb_loose[a][q]; }
        std::printf("      by their nearest outfielder at the kick, 0-1 / 1-2 / 2-3 / 3-5 / 5+ m: kicks %% | charged down %% (StatsBomb 360 open-play passes: 6.4 / 17.1 / 18.7 / 25.9 / 31.9%% | 10.2 / 6.6 / 3.7 / 1.9 / 0.4%%):");
        for (int q = 0; q < 5; ++q) std::printf(" %.1f", 100.0 * kb[q] / std::max(1L, S.ch_k));
        std::printf(" |");
        for (int q = 0; q < 5; ++q) std::printf(" %.1f (%.1f)", 100.0 * cb[q] / std::max(1L, kb[q]), kReal[q]);
        std::printf("\n");
    }
    {   // §8.270
        auto q = [](std::vector<double> a) { if (a.empty()) return std::string("-"); std::sort(a.begin(), a.end()); char t[64]; std::snprintf(t, sizeof t, "%.1f / %.1f / %.1f", a[a.size() / 4], a[a.size() / 2], a[3 * a.size() / 4]); return std::string(t); };
        std::printf("      open-play kicks by m off the touchline 0-5 / 5-10 / 10-20 / 20+: %.1f / %.1f / %.1f / %.1f%% (StatsBomb PL 15/16 passes 13.6 / 16.6 / 30.5 / 39.3); off the goal line attacked 0-18 / 18-35 / 35-70 / 70+: %.1f / %.1f / %.1f / %.1f%% (7.1 / 16.9 / 52.5 / 23.5)\n",
                    100.0 * S.ch_tl[0] / std::max(1L, S.ch_k), 100.0 * S.ch_tl[1] / std::max(1L, S.ch_k), 100.0 * S.ch_tl[2] / std::max(1L, S.ch_k), 100.0 * S.ch_tl[3] / std::max(1L, S.ch_k),
                    100.0 * S.ch_gl[0] / std::max(1L, S.ch_k), 100.0 * S.ch_gl[1] / std::max(1L, S.ch_k), 100.0 * S.ch_gl[2] / std::max(1L, S.ch_k), 100.0 * S.ch_gl[3] / std::max(1L, S.ch_k));
        {   long r = 0; for (int q = 0; q < 4; ++q) r += S.ch_rtl[q];
            std::printf("      passes received by m off the touchline 0-5 / 5-10 / 10-20 / 20+: %.1f / %.1f / %.1f / %.1f%% (StatsBomb PL 15/16 completed open-play passes' end 15.7 / 15.9 / 29.5 / 38.9)\n",
                        100.0 * S.ch_rtl[0] / std::max(1L, r), 100.0 * S.ch_rtl[1] / std::max(1L, r), 100.0 * S.ch_rtl[2] / std::max(1L, r), 100.0 * S.ch_rtl[3] / std::max(1L, r)); }
        {   // §8.273
            long r0 = 0; for (int q = 0; q < 4; ++q) r0 += S.ch_r0f[q];
            std::printf("      … met 0-5 m off the touchline: he stood at the kick 0-5 / 5-10 / 10-20 / 20+: %.1f / %.1f / %.1f / %.1f%% (DFL 74.7 / 17.6 / 6.7 / 1.0)\n",
                        100.0 * S.ch_r0f[0] / std::max(1L, r0), 100.0 * S.ch_r0f[1] / std::max(1L, r0), 100.0 * S.ch_r0f[2] / std::max(1L, r0), 100.0 * S.ch_r0f[3] / std::max(1L, r0));
            static const double rw[2][4] = {{62.0, 20.9, 14.5, 2.6}, {22.7, 18.7, 28.6, 30.1}};
            for (int sd = 0; sd < 2; ++sd)
                std::printf("      at a kick, the kicker's widest mate on the %s side, m off that touchline 0-5 / 5-10 / 10-20 / 20+: %.1f / %.1f / %.1f / %.1f%% (DFL %.1f / %.1f / %.1f / %.1f)\n", sd ? "far" : "ball's",
                            100.0 * S.ch_wide[sd][0] / std::max(1L, S.ch_k), 100.0 * S.ch_wide[sd][1] / std::max(1L, S.ch_k), 100.0 * S.ch_wide[sd][2] / std::max(1L, S.ch_k), 100.0 * S.ch_wide[sd][3] / std::max(1L, S.ch_k),
                            rw[sd][0], rw[sd][1], rw[sd][2], rw[sd][3]);
            // §8.274 real DFL benchmarks_tracking_widerecv.py: within 5 m %, 5-10 %, then role % of those (CB FB DM/CM AM WIDE ST - kicker)
            static const double rz[2][3][2] = {{{50.4, 26.6}, {64.1, 19.7}, {65.0, 19.8}}, {{3.1, 9.6}, {23.8, 18.4}, {31.6, 24.2}}};
            static const double rr[2][3][8] = {{{3, 26, 10, 4, 25, 4, 0, 28}, {2, 37, 13, 2, 25, 4, 0, 17}, {1, 46, 17, 1, 23, 2, 0, 9}},
                                               {{5, 50, 0, 5, 40, 0, 0, 0}, {0, 72, 9, 1, 17, 1, 0, 0}, {1, 62, 16, 0, 19, 1, 0, 0}}};
            static const char* const zn[3] = {"0-35", "35-70", "70+"}; static const char* const rn[8] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST", "?", "kicker"};
            for (int sd = 0; sd < 2; ++sd) {
                std::printf("      WIDEST AT THE KICK, %s side, by the ball's m off the goal line attacked: within 5 m %% (5-10) | who, role %% of those (real DFL in brackets)\n", sd ? "far" : "ball's");
                for (int z = 0; z < 3; ++z) {
                    const double nz = std::max(1L, S.wk_n[z]), n5 = std::max(1L, S.wk_b[sd][z][0]);
                    std::printf("        %-6s %.1f (%.1f) [%.1f (%.1f)] |", zn[z], 100.0 * S.wk_b[sd][z][0] / nz, rz[sd][z][0], 100.0 * S.wk_b[sd][z][1] / nz, rz[sd][z][1]);
                    for (int r = 0; r < 8; ++r) if (r != 6) std::printf(" %s %.0f (%.0f)", rn[r], 100.0 * S.wk_r[sd][z][r] / n5, rr[sd][z][r]);
                    std::printf("\n"); } }
            {   static const double rq[3][2][3][5] = {   // p10 / p25 / med / p75 / within 5 m %, real DFL
                    {{{2.1, 5.7, 11.1, 18.5, 23}, {0.6, 2.2, 6.7, 13.3, 42}, {0.6, 1.8, 4.9, 11.0, 51}}, {{10.1, 15.6, 21.2, 26.1, 2}, {2.0, 5.2, 14.1, 22.7, 24}, {1.4, 4.2, 10.2, 21.4, 28}}},
                    {{{8.4, 15.2, 21.5, 27.3, 5}, {6.7, 14.0, 21.0, 26.9, 8}, {5.7, 14.9, 22.3, 28.0, 9}}, {{14.4, 22.1, 28.0, 31.6, 0}, {8.1, 17.1, 25.7, 30.4, 4}, {5.4, 16.2, 25.5, 30.5, 9}}},
                    {{{2.9, 7.2, 14.8, 25.8, 17}, {2.3, 6.5, 14.4, 23.7, 21}, {2.3, 6.9, 13.8, 21.2, 19}}, {{13.4, 20.2, 25.7, 29.6, 2}, {7.5, 14.7, 21.2, 26.4, 6}, {6.0, 12.0, 19.0, 25.0, 8}}}};
                static const char* const rn3[3] = {"FB", "DM", "WIDE"};
                std::printf("      BY ROLE AT THE KICK: each FB / DM / WIDE of the kicker's side, m off the touchline his side: p10 / p25 / med / p75, within 5 m %% (real DFL)\n");
                for (int r = 0; r < 3; ++r) for (int sd = 0; sd < 2; ++sd) {
                    std::printf("        %-5s %-4s", rn3[r], sd ? "far" : "near");
                    for (int z = 0; z < 3; ++z) { std::vector<double> a = S.wk_rw[r][z][sd]; if (a.empty()) continue; std::sort(a.begin(), a.end());
                        long n5 = 0; for (double x : a) n5 += x < 5;
                        auto qq = [&](double p) { return a[std::min(a.size() - 1, static_cast<std::size_t>(p * a.size()))]; };
                        std::printf(" | %s %.1f / %.1f / %.1f / %.1f, %.0f%% (%.1f / %.1f / %.1f / %.1f, %.0f%%)", zn[z], qq(.1), qq(.25), qq(.5), qq(.75), 100.0 * n5 / a.size(),
                                    rq[r][sd][z][0], rq[r][sd][z][1], rq[r][sd][z][2], rq[r][sd][z][3], rq[r][sd][z][4]); }
                    std::printf("\n"); }
                for (int z = 0; z < 3; ++z) {
                    long nf = 0; for (int w = 0; w < 32; ++w) nf += S.wk_fw[z][w];
                    std::printf("        FB orders at the kick, ball %s:", zn[z]);
                    for (int w = 0; w < ai::kWhyCount; ++w) if (S.wk_fw[z][w] * 100 >= nf) std::printf(" %s %.0f%%", ai::kWhyNames[w], 100.0 * S.wk_fw[z][w] / std::max(1L, nf));
                    for (int sd = 0; sd < 2; ++sd) { std::vector<double> a = S.wk_ft[z][sd]; if (a.empty()) continue; std::sort(a.begin(), a.end());
                        std::printf(" | %s: holding, target m off the line p25 / med / p75 %.1f / %.1f / %.1f", sd ? "far" : "near", a[a.size() / 4], a[a.size() / 2], a[3 * a.size() / 4]); }
                    std::printf("\n"); } } }
        {   // §8.276 WIDEST BY SPELL AGE — benchmarks_tracking_widesince.py (DFL, settled spells, completed passes)
            static const double rk[3] = {21.2, 28.7, 50.1}, rn_[3][2] = {{46.7, 6.2}, {55.5, 13.3}, {77.8, 40.4}};
            static const double rzz[3][2][3] = {{{47, 46, 48}, {2, 5, 11}}, {{48, 57, 57}, {3, 11, 22}}, {{56, 79, 84}, {5, 42, 51}}};
            static const double rww[3][2] = {{80, 35}, {71, 49}, {82, 76}};   // ball's side within 5 m: restart / won
            static const char* const an[3] = {"0-3", "3-8", "8+"};
            long nt = 0; for (int a = 0; a < 3; ++a) for (int z = 0; z < 3; ++z) nt += S.ws_zn[a][z];
            std::vector<double> ag = S.ws_age; std::sort(ag.begin(), ag.end());
            auto qa = [&](double p) { return ag.empty() ? -1.0 : ag[std::min(ag.size() - 1, static_cast<std::size_t>(p * ag.size()))]; };
            std::printf("      WIDEST BY SPELL AGE: kick's spell age s p25 / med / p75 %.1f / %.1f / %.1f (DFL 3.4 / 8.0 / 17.5); widest mate within 5 m %% (DFL)\n", qa(.25), qa(.5), qa(.75));
            for (int a = 0; a < 3; ++a) {
                long n = 0, in0 = 0, in1 = 0; for (int z = 0; z < 3; ++z) { n += S.ws_zn[a][z]; in0 += S.ws_in[a][0][z]; in1 += S.ws_in[a][1][z]; }
                std::printf("        age %-3s s: %.1f%% of kicks (%.1f) | ball's side %.1f (%.1f), far %.1f (%.1f) | by ball 0-35/35-70/70+ ball's side", an[a], 100.0 * n / std::max(1L, nt), rk[a],
                            100.0 * in0 / std::max(1L, n), rn_[a][0], 100.0 * in1 / std::max(1L, n), rn_[a][1]);
                for (int z = 0; z < 3; ++z) std::printf(" %.0f (%.0f)", 100.0 * S.ws_in[a][0][z] / std::max(1L, S.ws_zn[a][z]), rzz[a][0][z]);
                std::printf(" far");
                for (int z = 0; z < 3; ++z) std::printf(" %.0f (%.0f)", 100.0 * S.ws_in[a][1][z] / std::max(1L, S.ws_zn[a][z]), rzz[a][1][z]);
                std::printf(" | restart / won ball's side %.0f (%.0f) / %.0f (%.0f), won %.0f%% of these\n", 100.0 * S.ws_win[a][0] / std::max(1L, S.ws_wn[a][0]), rww[a][0],
                            100.0 * S.ws_win[a][1] / std::max(1L, S.ws_wn[a][1]), rww[a][1], 100.0 * S.ws_wn[a][1] / std::max(1L, n)); }
            static const double rra[3][2][3][3] = {   // DFL settled: within 5 m of his line %, [FB/DM/WIDE][near/far][ball band][age]
                {{{26, 15, 29}, {24, 32, 61}, {36, 43, 70}}, {{0, 1, 4}, {6, 10, 40}, {8, 19, 43}}},
                {{{6, 7, 4}, {8, 7, 8}, {4, 8, 12}}, {{0, 0, 0}, {1, 3, 6}, {5, 4, 13}}},
                {{{17, 20, 17}, {19, 21, 22}, {20, 17, 22}}, {{2, 1, 2}, {2, 3, 9}, {3, 7, 11}}}};
            static const char* const rn3[3] = {"FB", "DM", "WIDE"}; static const char* const zn[3] = {"0-35", "35-70", "70+"};
            std::printf("        BY ROLE AND AGE: within 5 m of his touchline %%, ball band, age 0-3 / 3-8 / 8+ s (DFL)\n");
            for (int r = 0; r < 3; ++r) for (int sd = 0; sd < 2; ++sd) {
                std::printf("          %-5s %-4s", rn3[r], sd ? "far" : "near");
                for (int z = 0; z < 3; ++z) { std::printf(" | %s", zn[z]);
                    for (int a = 0; a < 3; ++a) std::printf(" %.0f (%.0f)", 100.0 * S.ws_r5[r][z][sd][a] / std::max(1L, S.ws_rn[r][z][sd][a]), rra[r][sd][z][a]); }
                std::printf("\n"); }
        }
        {   // §8.278 SWITCH BY FAR WIDEST — benchmarks_tracking_switchwide.py (DFL, completed open-play passes)
            static const double rs[4][2] = {{22.9, 2.88}, {18.7, 1.69}, {28.8, 1.09}, {29.6, 1.26}}; static const double rw[4] = {39, 55, 64, 69};
            static const double rz[3][4] = {{0.00, 0.00, 0.43, 0.72}, {3.25, 2.33, 1.42, 1.36}, {2.52, 1.19, 0.94, 1.65}};
            static const char* const lb[4] = {"0-5", "5-10", "10-20", "20+"};
            long n = 0, k = 0; for (int b = 0; b < 4; ++b) { n += S.swf_n[b]; k += S.swf_k[b]; }
            std::printf("      SWITCH BY FAR WIDEST (completed passes): switch %.2f%% of them (DFL 1.66); by the far widest mate at the release, m off his line: share | switch %% | met by him %% | ball 0-35/35-70/70+ switch %% (DFL)\n", 100.0 * k / std::max(1L, n));
            for (int b = 0; b < 4; ++b) {
                std::printf("        %-5s %.1f (%.1f) | %.2f (%.2f) | %.0f (%.0f) |", lb[b], 100.0 * S.swf_n[b] / std::max(1L, n), rs[b][0], 100.0 * S.swf_k[b] / std::max(1L, S.swf_n[b]), rs[b][1],
                            100.0 * S.swf_w[b] / std::max(1L, S.swf_k[b]), rw[b]);
                for (int z = 0; z < 3; ++z) std::printf(" %.2f (%.2f)", 100.0 * S.swf_kz[z][b] / std::max(1L, S.swf_nz[z][b]), rz[z][b]);
                std::printf("\n"); }
        }
        {   static const double rw[2][3] = {{187, 43, 213}, {6, 19, 15}};
            for (int oc = 0; oc < 2; ++oc) { const double n = std::max(1L, S.wng[oc][0]), o = std::max(1L, S.wng[oc][2]);
                std::printf("      WING (%s origin, completed passes into a wide zone, n %ld): far %.0f permille (DFL %.0f); its far wing held a mate %.0f%% (%.0f); far given a mate there %.0f (%.0f)\n",
                            oc ? "wide" : "centre", S.wng[oc][0], 1000.0 * S.wng[oc][1] / n, rw[oc][0], 100.0 * S.wng[oc][2] / n, rw[oc][1], 1000.0 * S.wng[oc][3] / o, rw[oc][2]); }
        }
        {   // §8.280 FB DEPTH (DFL: ahead med, off med, within 5 m %; ahead of those within 5 m)
            static const double rr[2][3][3][4] = {
                {{{-12.6, 13.0, 24, -3.1}, {-15.8, 11.3, 17, -2.3}, {-8.8, 8.9, 26, -1.3}}, {{-4.7, 11.3, 23, -0.5}, {-3.6, 9.6, 26, 1.1}, {3.0, 3.9, 57, 8.5}}, {{1.8, 14.7, 19, 8.8}, {8.5, 8.9, 34, 14.5}, {18.5, 3.1, 65, 20.2}}},
                {{{-18.1, 25.0, 0, -14.2}, {-21.2, 22.4, 1, -4.5}, {-16.8, 17.6, 3, -7.2}}, {{-7.4, 24.1, 3, 17.3}, {-6.2, 19.4, 9, 13.6}, {5.1, 8.3, 35, 14.2}}, {{3.8, 26.3, 6, 15.5}, {11.8, 15.8, 15, 19.4}, {18.9, 6.4, 42, 23.8}}}};
            auto qd = [](std::vector<double> a, double p) { if (a.empty()) return -99.0; std::sort(a.begin(), a.end()); return a[std::min(a.size() - 1, static_cast<std::size_t>(p * a.size()))]; };
            static const char* const zn[3] = {"0-35", "35-70", "70+"}; static const char* const an[3] = {"0-3", "3-8", "8+"};
            std::printf("      FB DEPTH, every 0.2 s of a spell, the side on the ball's FBs: m ahead of the ball med | m off his line med, within 5 m %% | those within 5 m: ahead med (DFL)\n");
            for (int sd = 0; sd < 2; ++sd) for (int z = 0; z < 3; ++z) for (int a = 0; a < 3; ++a) {
                const auto& o = S.fbd_o[sd][z][a]; long n5 = 0; for (double x : o) n5 += x < 5;
                std::printf("        %-4s %-5s %-3s | %5.1f (%5.1f) | %4.1f (%4.1f), %3.0f (%2.0f) | %5.1f (%5.1f)\n", sd ? "far" : "near", zn[z], an[a], qd(S.fbd_a[sd][z][a], .5), rr[sd][z][a][0],
                            qd(o, .5), rr[sd][z][a][1], 100.0 * n5 / std::max<std::size_t>(1, o.size()), rr[sd][z][a][2], qd(S.fbd_a5[sd][z][a], .5), rr[sd][z][a][3]); }
        }
        {   // §8.286 CLEARANCES (foot, Why::Clear) by spot v StatsBomb (all clearances, head + foot): a team-match | corner % | throw-in %
            static const double rr[8][3] = {{3.43, 17.4, 13.8}, {0.27, 7.7, 49.8}, {12.43, 5.8, 9.7}, {1.11, 1.7, 48.4}, {4.19, 0.5, 10.5}, {2.06, 0.2, 41.7}, {2.70, 0.0, 7.1}, {2.28, 0.0, 37.3}};
            static const char* const dn[4] = {"0-6", "6-18", "18-35", "35+"};
            std::printf("      CLEARANCES by spot (ours: foot clears, Why::Clear; StatsBomb PL 15/16 all clearances, head + foot, 28.48 a team-match): a team-match | corner %% | throw-in %%; headed clearances %.2f (15.78)\n", S.aer_c / std::max(1.0, 2.0 * matches));
            for (int b = 0; b < 8; ++b) std::printf("        %-5s %-6s %.2f (%.2f) | %.1f (%.1f) | %.1f (%.1f)\n", dn[b / 2], b % 2 ? "wide" : "inside", S.cl_n[b] / std::max(1.0, 2.0 * matches), rr[b][0],
                                                    100.0 * S.cl_c[b] / std::max(1L, S.cl_n[b]), rr[b][1], 100.0 * S.cl_t[b] / std::max(1L, S.cl_n[b]), rr[b][2]);
            std::printf("      HEADED CLEARANCES by spot (ours; StatsBomb headed: corner %% from 0-6 inside 16, 6-18 inside 5): a team-match | corner %% | throw-in %%\n");
            for (int b = 0; b < 8; ++b) std::printf("        %-5s %-6s %.2f | %.1f | %.1f\n", dn[b / 2], b % 2 ? "wide" : "inside", S.hc_n[b] / std::max(1.0, 2.0 * matches),
                                                    100.0 * S.hc_c[b] / std::max(1L, S.hc_n[b]), 100.0 * S.hc_t[b] / std::max(1L, S.hc_n[b]));
        }
        {   // §8.287 HEADERS by spot v StatsBomb PL 15/16 (benchmarks_statsbomb_headers.py): a team-match | clear % | nods a team-match, next owner ours %
            static const double rr[10][4] = {{1.93, 96.9, 0.06, 73.9}, {0.03, 76.0, 0.01, 66.7}, {7.75, 85.4, 1.14, 71.5}, {0.43, 53.8, 0.20, 59.9}, {6.08, 38.4, 3.75, 65.9},
                                             {2.61, 38.0, 1.62, 58.2}, {6.96, 27.3, 5.06, 56.5}, {4.14, 30.0, 2.90, 52.2}, {7.76, 2.9, 5.42, 54.6}, {3.88, 8.9, 3.54, 51.7}};
            static const char* const dn[5] = {"0-6", "6-18", "18-35", "35-52", "52+"};
            std::printf("      HEADERS by spot (m off his own goal line; real StatsBomb PL 15/16 headed clearance / pass / shot, 41.58 a team-match): a team-match | clear %% | at goal %% | nods a team-match, next owner ours %% (real headed passes, completed %%)\n");
            for (int b = 0; b < 10; ++b) std::printf("        %-5s %-6s %5.2f (%5.2f) | %5.1f (%5.1f) | %4.1f | %5.2f (%5.2f), %4.1f (%4.1f)\n", dn[b / 2], b % 2 ? "wide" : "inside", S.hdr_n[b] / std::max(1.0, 2.0 * matches), rr[b][0],
                                                     100.0 * S.hdr_k[b][0] / std::max(1L, S.hdr_n[b]), rr[b][1], 100.0 * S.hdr_k[b][1] / std::max(1L, S.hdr_n[b]), S.hdr_k[b][2] / std::max(1.0, 2.0 * matches), rr[b][2],
                                                     100.0 * S.hdr_nod_own[b] / std::max(1L, S.hdr_nod_end[b]), rr[b][3]);
        }
        {   // §8.288 BOX HEADERS by delivery v StatsBomb PL 15/16 (benchmarks_statsbomb_boxheaders.py; 8.56 a team-match)
            static const double rr[6] = {2.63, 2.01, 1.15, 0.59, 0.25, 1.92};
            static const char* const dn[6] = {"cross", "corner", "free kick", "long ball", "throw-in", "other"};
            long t = 0; for (long v : S.bxh) t += v;
            std::printf("      BOX HEADERS by delivery (a side heading it inside its 18 m, the box's width; the other side's last kick within 10 s): %.2f (8.56) a team-match:", t / std::max(1.0, 2.0 * matches));
            for (int d = 0; d < 6; ++d) std::printf(" %s %.2f (%.2f);", dn[d], S.bxh[d] / std::max(1.0, 2.0 * matches), rr[d]);
            std::printf("\n");
            static const double fr[8][3] = {{0.48, 17.9, 74.7}, {0.81, 86.4, 2.3}, {0.63, 57.6, 23.8}, {0.61, 71.1, 0.2}, {1.43, 31.2, 0.1}, {1.23, 28.1, 0.0}, {4.59, 5.4, 0.0}, {2.79, 7.1, 0.0}};
            static const char* const fn[4] = {"0-25", "25-35", "35-52", "52+"};
            {   // §8.289 AT THE KICK v StatsBomb 360 (benchmarks_statsbomb360_setpiece.py)
                static const double rr[3][5] = {{5.4, 8.9, 3.5, 6.9, 9.3}, {3.9, 5.8, 0.0, 6.4, 9.2}, {1.4, 2.3, 0.0, 5.8, 8.6}};
                static const char* const kn[3] = {"corner", "fk 18-35 into box", "fk 35-52 into box"};
                std::printf("      AT THE KICK (outfielders; StatsBomb 360): n a team-match | in their box attackers, defenders | defenders in the 6-yd box | within 25 m attackers, defenders\n");
                for (int k2 = 0; k2 < 3; ++k2) { const double n = std::max(1L, S.atk_n[k2]);
                    std::printf("        %-18s %.2f | %.1f (%.1f), %.1f (%.1f) | %.1f (%.1f) | %.1f (%.1f), %.1f (%.1f)\n", kn[k2], S.atk_n[k2] / std::max(1.0, 2.0 * matches),
                                S.atk_c[k2][0] / n, rr[k2][0], S.atk_c[k2][1] / n, rr[k2][1], S.atk_c[k2][2] / n, rr[k2][2], S.atk_c[k2][3] / n, rr[k2][3], S.atk_c[k2][4] / n, rr[k2][4]); }
            }
            std::printf("      FREE KICKS by spot (m off their goal line; StatsBomb PL 15/16): a team-match | aimed into their box %% | shot %%; given %.2f a team-match, never kicked by the taker %.1f%%, taker on the ball median %.1f s\n",
                        S.fkb_all / std::max(1.0, 2.0 * matches), 100.0 * S.fkb_lost / std::max(1L, S.fkb_all), [](std::vector<double> a) { if (a.empty()) return -1.0; std::sort(a.begin(), a.end()); return a[a.size() / 2]; }(S.fkb_hold));
            for (int b = 0; b < 8; ++b) std::printf("        %-5s %-6s %.2f (%.2f) | %.1f (%.1f) | %.1f (%.1f)\n", fn[b / 2], b % 2 ? "wide" : "inside", S.fkb_n[b] / std::max(1.0, 2.0 * matches), fr[b][0],
                                                    100.0 * S.fkb_box[b] / std::max(1L, S.fkb_n[b]), fr[b][1], 100.0 * S.fkb_shot[b] / std::max(1L, S.fkb_n[b]), fr[b][2]);
        }
        {   // §8.285 BALL STATE (DFL: s a match, %, runs a match, run med s)
            static const char* const sn[4] = {"on a man", "contested", "travelling", "loose"};
            static const double rr[4][4] = {{1619, 51.6, 1358, 0.6}, {314, 10.0, 491, 0.4}, {1161, 37.0, 1198, 0.8}, {46, 1.5, 69, 0.4}};
            long n = 0; for (int i = 0; i < 4; ++i) n += S.bs_st[i];
            std::printf("      BALL STATE in play, 5 Hz (2 m: a man / both sides; else 4 m/s+ travelling, slower loose): s a match | %% | runs a match | run med s (DFL)\n");
            for (int i = 0; i < 4; ++i) { std::vector<int> a = S.bs_len[i]; std::sort(a.begin(), a.end());
                std::printf("        %-10s %5.0f (%4.0f) | %4.1f (%4.1f) | %5.0f (%4.0f) | %.1f (%.1f)\n", sn[i], S.bs_st[i] / 5.0 / std::max(1, matches), rr[i][0], 100.0 * S.bs_st[i] / std::max(1L, n), rr[i][1],
                            S.bs_runs[i] / std::max(1.0, 1.0 * matches), rr[i][2], a.empty() ? 0.0 : a[a.size() / 2] / 5.0, rr[i][3]); }
        }
        {   // §8.284 PASS CANDIDATES BY LENGTH (ball 35-70 m off their line; summed over every match of the run)
            const auto& pd = s_last_pdiag;
            double pre = 0, post = 0; long ch = 0; for (int b = 0; b < 6; ++b) { pre += pd.pre[b]; post += pd.post[b]; ch += pd.chosen[b]; }
            std::printf("      PASS CANDIDATES BY LENGTH (our passes, ball 35-70 m off their line; %ld decisions, %.0f%% to feet): 0-10 ... 50+ m | candidates a decision | weight share before the read %% | after %% | cut by the read %% of them | chosen %%\n", pd.dec, 100.0 * ch / std::max(1L, pd.dec));
            for (int b = 0; b < 6; ++b) std::printf("        %d-%s m | %.2f | %.1f | %.1f | %.0f | %.1f\n", b * 10, b == 5 ? "" : std::to_string(b * 10 + 10).c_str(), pd.n[b] / std::max(1.0, 1.0 * pd.dec),
                                                    100.0 * pd.pre[b] / std::max(1.0, pre), 100.0 * pd.post[b] / std::max(1.0, post), 100.0 * pd.cut[b] / std::max(1L, pd.n[b]), 100.0 * pd.chosen[b] / std::max(1L, ch));
        
            {   // §8.300 BY DESTINATION ZONE: a mate there %, the real policy share (the zone table, averaged over decisions), weight before / after the read, chosen
                static const char* zn[10] = {"0-18 c", "0-18 w", "18-35 c", "18-35 w", "35-52 c", "35-52 w", "52-70 c", "52-70 w", "70+ c", "70+ w"};
                {   // §8.354 THE CHOOSER'S CHAIN by origin x destination
                    static const char* zn2[10] = {"0-18 c", "0-18 w", "18-35 c", "18-35 w", "35-52 c", "35-52 w", "52-70 c", "52-70 w", "70+ c", "70+ w"};
                    std::printf("        §8.354 THE CHOOSER'S CHAIN (to-feet candidates; each column its share %% of the origin's total): destination: a mate there %% of decisions | the table | table x kappa, mates there | after the wing split + pick | after the lifts | before the read | after the read | chosen\n");
                    for (int o : {4, 6, 5, 7}) { if (!pd.od_dec[o]) continue;
                        double t[6] = {}; long tc = 0; for (int e2 = 0; e2 < 10; ++e2) { t[0] += pd.od_tab[o][e2]; t[1] += pd.od_tk[o][e2]; t[2] += pd.od_s1[o][e2]; t[3] += pd.od_s2[o][e2]; t[4] += pd.od_s3[o][e2]; t[5] += pd.od_s4[o][e2]; tc += pd.od_ch[o][e2]; }
                        std::printf("          from %s (%ld decisions)\n", zn2[o], pd.od_dec[o]);
                        for (int e2 = 0; e2 < 10; ++e2) { if (pd.od_tab[o][e2] * 200 < t[0]) continue;
                            std::printf("            %-8s %5.1f | %5.1f | %5.1f | %5.1f | %5.1f | %5.1f | %5.1f | %5.1f\n", zn2[e2], 100.0 * pd.od_has[o][e2] / pd.od_dec[o], 100 * pd.od_tab[o][e2] / std::max(1.0, t[0]), 100 * pd.od_tk[o][e2] / std::max(1.0, t[1]),
                                        100 * pd.od_s1[o][e2] / std::max(1.0, t[2]), 100 * pd.od_s2[o][e2] / std::max(1.0, t[3]), 100 * pd.od_s3[o][e2] / std::max(1.0, t[4]), 100 * pd.od_s4[o][e2] / std::max(1.0, t[5]), 100.0 * pd.od_ch[o][e2] / std::max(1L, tc)); } }
                }
                double zr = 0, zp = 0, zq = 0; long zc = 0; for (int z = 0; z < 10; ++z) { zr += pd.zreal[z]; zp += pd.zpre[z]; zq += pd.zpost[z]; zc += pd.zch[z]; }
                std::printf("        by destination zone: a mate there %% of decisions | real policy share %% | weight before the read %% | after %% | chosen %%\n");
                for (int z = 0; z < 10; ++z)
                    std::printf("          %-8s %5.1f | %5.1f | %5.1f | %5.1f | %5.1f\n", zn[z], 100.0 * pd.zhas[z] / std::max(1L, pd.dec), 100.0 * pd.zreal[z] / std::max(1.0, zr),
                                100.0 * pd.zpre[z] / std::max(1.0, zp), 100.0 * pd.zpost[z] / std::max(1.0, zq), 100.0 * pd.zch[z] / std::max(1L, zc));
                std::printf("        ball into space by zone (empty zones ahead, ball 35-70 m out): tried %% of decisions | out of reach / no mate in time / theirs first / added %% of tried\n");
                for (int z = 0; z < 10; ++z) if (pd.sp_try[z]) std::printf("          %-8s %5.1f | %4.0f / %4.0f / %4.0f / %4.0f\n", zn[z], 100.0 * pd.sp_try[z] / std::max(1L, pd.dec),
                    100.0 * pd.sp_far[z] / pd.sp_try[z], 100.0 * pd.sp_late[z] / pd.sp_try[z], 100.0 * pd.sp_theirs[z] / pd.sp_try[z], 100.0 * pd.sp_add[z] / pd.sp_try[z]);
            }
        }
        {   // §8.281 INTO THE BOX FROM WIDE (StatsBomb PL 15/16 open play, attempted: a team-match, into the box %)
            static const double rr[3][3][2] = {{{2.53, 43}, {1.11, 69}, {1.92, 86}}, {{12.01, 34}, {3.36, 52}, {4.26, 65}}, {{18.21, 15}, {5.82, 20}, {9.48, 22}}};
            static const char* const an[3] = {"0-6", "6-18", "18-30"}; static const char* const wn[3] = {"24+", "20-24", "14-20"};
            std::printf("      INTO THE BOX FROM WIDE (open-play passes by m off their line x |y|): a team-match | into the box %% (StatsBomb PL 15/16); crosses on the geometric cut %.2f a team-match (11.47), completed %.1f%% (32.2), Why::Cross %.2f\n",
                        S.crosses / std::max(1.0, 2.0 * matches), 100.0 * S.crosses_ok / std::max(1L, S.crosses), S.crosses_why / std::max(1.0, 2.0 * matches));
            for (int a = 0; a < 3; ++a) { std::printf("       "); for (int w = 0; w < 3; ++w) std::printf(" | %s %s %.2f (%.2f) %.0f%% (%.0f)", an[a], wn[w], S.ib_n[a][w] / std::max(1.0, 2.0 * matches), rr[a][w][0], 100.0 * S.ib_k[a][w] / std::max(1L, S.ib_n[a][w]), rr[a][w][1]); std::printf("\n"); }
        }
        {   // §8.277 TOUCH HOLD
            auto qd = [](std::vector<double> a, double p) { if (a.empty()) return -1.0; std::sort(a.begin(), a.end()); return a[std::min(a.size() - 1, static_cast<std::size_t>(p * a.size()))]; };
            static const char* const en[6] = {"spell ended", "ball changed band", "ball switched side", "order not Hold", "spot branch changed", "other"};
            const double n = std::max(1L, S.th_n);
            std::printf("      TOUCH HOLD: FB episodes with his spot on the touchline, %.1f a team-match; length s p25 / med / p75 %.1f / %.1f / %.1f; got within 5 m %.0f%% (in s med %.1f; those last med %.1f s)\n",
                        S.th_n / std::max(1.0, 2.0 * matches), qd(S.th_dur, .25), qd(S.th_dur, .5), qd(S.th_dur, .75), 100.0 * S.th_got / n, qd(S.th_t5, .5), qd(S.th_dur_got, .5));
            std::printf("        ended by:"); for (int e = 0; e < 6; ++e) std::printf(" %s %.0f%%", en[e], 100.0 * S.th_end[e] / n);
            std::printf(" | m off the line at the end med %.1f | m off his target while on it p25 / med / p75 %.1f / %.1f / %.1f\n", qd(S.th_d_end, .5), qd(S.th_gap, .25), qd(S.th_gap, .5), qd(S.th_gap, .75));
            auto w5 = [](const std::vector<double>& a) { long n = 0; for (double x : a) n += x < 5; return 100.0 * n / std::max<std::size_t>(1, a.size()); };
            for (int z = 0; z < 3; ++z) std::printf("        8 s+, ball %s: m ahead of the ball, his target med %.1f | he med %.1f | their offside line med %.1f (p25 %.1f)\n", z == 0 ? "0-35" : z == 1 ? "35-70" : "70+",
                                                    qd(S.th_ta[z], .5), qd(S.th_ma[z], .5), qd(S.th_ln[z], .5), qd(S.th_ln[z], .25));
            std::printf("        while on it: gap along / across med %.1f / %.1f (p75 %.1f / %.1f), his speed med %.1f m/s; within 5 m of the line by spell age 0-3 / 3-8 / 8+ s %.0f / %.0f / %.0f%% (m off med %.1f / %.1f / %.1f)\n",
                        qd(S.th_gx, .5), qd(S.th_gy, .5), qd(S.th_gx, .75), qd(S.th_gy, .75), qd(S.th_v, .5), w5(S.th_age[0]), w5(S.th_age[1]), w5(S.th_age[2]), qd(S.th_age[0], .5), qd(S.th_age[1], .5), qd(S.th_age[2], .5));
        }
        {   // §8.275 WIDE PACE — benchmarks_tracking_widepace.py (DFL)
            auto med = [](std::vector<double> a, double p) { if (a.empty()) return -1.0; std::sort(a.begin(), a.end()); return a[std::min(a.size() - 1, static_cast<std::size_t>(p * a.size()))]; };
            static const double rd[2][3] = {{165.4, 3.0, 16.8}, {50.6, 5.4, 22.4}};   // a team-match, med s, p90 s: won / restart
            for (int w = 1; w >= 0; --w) { const int ww = w;
                std::printf("      WIDE PACE spells %s: %.1f a team-match, length med %.1f s, p75 %.1f, p90 %.1f (DFL %.1f, med %.1f, p90 %.1f)\n", ww ? "won" : "from a restart",
                            S.wp_dur[ww].size() / std::max(1.0, 2.0 * matches), med(S.wp_dur[ww], .5), med(S.wp_dur[ww], .75), med(S.wp_dur[ww], .9), rd[1 - ww][0], rd[1 - ww][1], rd[1 - ww][2]); }
            // won spells 1 s+: his m off his touchline, median at the start / 3 s / 8 s [FB/DM/WIDE][near/far][ball 0-35/35-70/70+]
            static const double rw[3][2][3][3] = {
                {{{12.3, 12.4, 9.6}, {12.3, 11.8, 11.1}, {17.8, 15.9, 12.1}}, {{23.8, 22.7, 18.4}, {24.5, 23.4, 17.5}, {28.2, 26.4, 16.8}}},
                {{{20.8, 20.2, 20.6}, {18.8, 20.0, 24.8}, {22.6, 22.8, 27.4}}, {{27.0, 30.3, 30.1}, {25.5, 27.8, 24.4}, {29.1, 30.6, 29.2}}},
                {{{16.7, 16.2, 17.6}, {15.2, 16.1, 19.5}, {17.1, 15.6, 15.7}}, {{26.3, 27.2, 26.9}, {24.8, 24.3, 21.6}, {25.6, 24.9, 19.0}}}};
            // pooled (won + restart, every band): from 10 m+ off, reach 5 m %, time med s, pace med, peak med
            static const double rp[3][2][4] = {{{10, 7.2, 1.6, 3.3}, {12, 9.2, 1.9, 3.4}}, {{3, 5.4, 2.4, 4.3}, {5, 8.0, 1.9, 3.6}}, {{8, 5.4, 2.1, 4.0}, {8, 10.6, 1.5, 3.8}}};
            static const char* const rn3[3] = {"FB", "DM", "WIDE"}; static const char* const zn[3] = {"0-35", "35-70", "70+"};
            std::printf("      WIDE PACE, won spells 1 s+: m off his touchline, med at the start / 3 s / 8 s, by the ball's m off the goal line attacked (DFL)\n");
            for (int r = 0; r < 3; ++r) for (int sd = 0; sd < 2; ++sd) {
                std::printf("        %-5s %-4s", rn3[r], sd ? "far" : "near");
                for (int z = 0; z < 3; ++z) { const auto& C = S.wp[r][1][z][sd];
                    std::printf(" | %s %.1f / %.1f / %.1f (%.1f / %.1f / %.1f)", zn[z], med(C.d0, .5), med(C.dt[2], .5), med(C.dt[4], .5), rw[r][sd][z][0], rw[r][sd][z][1], rw[r][sd][z][2]); }
                std::printf("\n"); }
            std::printf("      WIDE PACE, every spell 1 s+, from 10 m+ off his line: reach 5 m %%, time s med, pace across m/s med, peak 0.2 s med (DFL)\n");
            for (int r = 0; r < 3; ++r) for (int sd = 0; sd < 2; ++sd) {
                long f0 = 0, rc = 0; std::vector<double> tt, pc, pk;
                for (int w = 0; w < 2; ++w) for (int z = 0; z < 3; ++z) { const auto& C = S.wp[r][w][z][sd]; f0 += C.far0; rc += C.reach;
                    tt.insert(tt.end(), C.tt.begin(), C.tt.end()); pc.insert(pc.end(), C.pace.begin(), C.pace.end()); pk.insert(pk.end(), C.peak.begin(), C.peak.end()); }
                std::printf("        %-5s %-4s reach %.0f%% of %ld (%.0f), %.1f s (%.1f), %.1f m/s (%.1f), peak %.1f (%.1f)\n", rn3[r], sd ? "far" : "near", 100.0 * rc / std::max(1L, f0), f0, rp[r][sd][0],
                            med(tt, .5), rp[r][sd][1], med(pc, .5), rp[r][sd][2], med(pk, .5), rp[r][sd][3]); }
        }
        {   // §8.272
            static const char* const kT[4] = {"0-5", "5-10", "10-20", "20+"}; static const char* const kG[4] = {"0-18", "18-35", "35-70", "70+"};
            static const double rs[2][4] = {{18.5, 21.7, 31.6, 28.2}, {32.8, 19.4, 31.8, 16.0}};
            static const double ro[2][4][3] = {{{3.6, 54.5, 1.5}, {7.3, 35.2, 2.3}, {16.0, 14.6, 2.1}, {11.7, 2.5, 1.1}}, {{30.9, 15.6, 1.4}, {2.3, 20.1, 0.0}, {0.0, 26.1, 0.0}, {0.2, 36.1, 8.1}}};
            for (int w = 0; w < 2; ++w) {
                long tot = 0; for (int q = 0; q < 4; ++q) tot += S.bp_where[w][q];
                std::printf("      blocked passes by m off %s (StatsBomb PL 15/16 in brackets): share %% | corner / throw-in / goal kick %%:", w ? "the goal line they defend" : "the touchline");
                for (int q = 0; q < 4; ++q) { const double k = std::max(1L, S.bp_where[w][q]);
                    std::printf("  %s %.0f (%.0f) | %.0f/%.0f/%.0f (%.0f/%.0f/%.0f)", w ? kG[q] : kT[q], 100.0 * S.bp_where[w][q] / std::max(1L, tot), rs[w][q],
                                100 * S.bp_out[w][q][0] / k, 100 * S.bp_out[w][q][1] / k, 100 * S.bp_out[w][q][2] / k, ro[w][q][0], ro[w][q][1], ro[w][q][2]); }
                std::printf("\n");
            }
        }
        for (int kd = 0; kd < 2; ++kd) {
            const double n = std::max(1L, S.bs_n[kd]);
            std::printf(kd == 0 ? "   BLOCKED SHOTS (§8.270; StatsBomb PL 15/16: corner 24.0%%, out else 6.0%%, attackers 33.5, defenders 31.0, keeper 5.5; next touch in play 1.2 / 1.8 / 2.6 s, 7.1 / 13.1 / 21.2 m): %.2f a team-match — "
                                : "   BLOCKED PASSES / ANY OTHER BALL (§8.271; StatsBomb PL 15/16 blocked passes 11.97 a team-match: corner 10.7%%, out else 25.1%%, attackers 27.8, defenders 36.5 (keeper in); next touch in play 1.1 / 1.6 / 2.2 s, 4.8 / 8.9 / 14.4 m): %.2f a team-match — ",
                        S.bs_n[kd] / tm);
            std::printf("corner %.1f%%, out else %.1f, attackers %.1f, defenders %.1f, keeper %.1f; next touch %s s, %s m\n",
                        100 * S.bs_end[kd][0] / n, 100 * S.bs_end[kd][1] / n, 100 * S.bs_end[kd][2] / n, 100 * S.bs_end[kd][3] / n, 100 * S.bs_end[kd][4] / n, q(S.bs_t[kd]).c_str(), q(S.bs_d[kd]).c_str());
        }
    }
    std::printf("   PENALTIES (Law 14) %.3f a team-match (StatsBomb PL 15/16 0.120), scored %ld of %ld (81.3%%); tackles in his own area %.2f a team-match (tackle duels there 1.61)\n", S.pens / tm, S.pen_goals, S.pens, S.tkl_area / tm);
    std::printf("   CARDS (Law 12.4) a team-match: fouls %.2f; cautions %.2f (%.1f%% of fouls), second cautions %.3f, straight reds %.3f; abandoned %ld (StatsBomb PL 15/16 from fouls: 12.45; 1.36 (10.9%%), 0.033, 0.038; besides misconduct 0.25 cautions + 0.007 reds not modelled)\n",
                S.fouls / tm, S.yel / tm, 100.0 * S.yel / std::max(1L, S.fouls), S.yel2 / tm, S.red / tm, S.abandoned);
    std::printf("   THEIR MAN ON THE BALL IN OUR AREA a team-match (StatsBomb PL 15/16, benchmarks_statsbomb_area_duels.py): spells begun there %.2f (receipts 12.83), on the ball %.1f s (carries 10.7 s); tackles per second on it %.3f (0.151)\n", S.area_rec / tm, S.area_ticks / 30.0 / tm, S.tkl_area / std::max(1e-9, S.area_ticks / 30.0));
    {   // §8.254 FREE BALL v benchmarks_tracking_freeball.py (DFL)
        const double tmin = 2.0 * S.fb_live / 5.0 / 60.0; double fr = 0; long nn = 0;
        for (int q = 0; q < 2; ++q) for (double x : S.fb_d[q]) { fr += x; ++nn; }
        std::printf("   FREE BALL (5 Hz, nobody within 2 m, in play; real DFL in brackets): %.1f%% of in-play time (36.9) | runs %.2f a team-minute (11.24), mean %.2f s (0.98)",
                    100.0 * fr / std::max(1.0, S.fb_live / 5.0), nn / std::max(1e-9, tmin), fr / std::max(1L, nn));
        static const char* qn[2] = {"struck 8+ m/s", "a touch"}; static const double rq[2][3] = {{9.60, 1.02, 0.80}, {1.64, 0.75, 0.60}}; static const int re[2][3] = {{65, 30, 5}, {59, 33, 9}};
        for (int q = 0; q < 2; ++q) {
            auto v = S.fb_d[q]; if (v.empty()) continue; std::sort(v.begin(), v.end()); double m = 0; for (double x : v) m += x;
            const long t = S.fb_end[q][0] + S.fb_end[q][1] + S.fb_end[q][2];
            std::printf(" | %s %.2f (%.2f) mean %.2f (%.2f) med %.2f (%.2f), ends same / other / dead %.0f / %.0f / %.0f%% (%d / %d / %d)", qn[q], v.size() / tmin, rq[q][0], m / v.size(), rq[q][1], v[v.size() / 2], rq[q][2],
                        100.0 * S.fb_end[q][0] / std::max(1L, t), 100.0 * S.fb_end[q][1] / std::max(1L, t), 100.0 * S.fb_end[q][2] / std::max(1L, t), re[q][0], re[q][1], re[q][2]);
        }
        std::printf("\n");
    }
    {   // §8.250 PER MINUTE IN PLAY: the volumes on one clock — real per team-match ÷ DFL's 52.7 min in play a match
        const double mip = S.tick_live / 30.0 / 60.0 / static_cast<double>(matches);   // minutes in play a match
        std::printf("   PER MINUTE IN PLAY (%.1f min a match, DFL 52.7; a team): passes %.2f (8.23) | spells %.2f (12.15) | shots %.3f (0.245) | fouls %.3f (0.238) | throw-ins %.3f (0.378)\n",
                    mip, S.passes / tm / mip, S.tk_spells / tm / mip, (S.shots[0] + S.shots[1]) / tm / mip, S.fouls / tm / mip, S.dead_n[2] / tm / mip);
    }
    std::printf("   THE DFL CUT (5 Hz, man on the ball = nearest within 2 m; real DFL benchmarks_tracking_pressure.py): spells %.1f (640.4), %.2f s each (1.21); pressures %.1f (375.2) = %.2f a spell (0.59), by the carrier's metres off their line",
                S.tk_spells / tm, 0.2 * S.tk_frames / std::max(1L, S.tk_spells), S.tk_press / tm, static_cast<double>(S.tk_press) / std::max(1L, S.tk_spells));
    { static const double rz[5] = {40.8, 80.1, 89.0, 91.1, 74.2}; for (int i = 0; i < 5; ++i) std::printf(" %.1f (%.1f)", S.tk_press_z[i] / tm, rz[i]); }
    std::printf("; take-ons %.1f (109.3, §8.231)\n", S.tk_takeon / tm);
    std::printf("   pressures by the presser's why:");
    for (int i = 0; i < ai::kWhyCount; ++i) if (S.press_why[i]) std::printf(" %s %.1f;", ai::kWhyNames[i], S.press_why[i] / tm);
    std::printf("\n   pressures by the ball's metres from the pressers' own line... (carrier off THEIR line 0-18/18-35/35-52/52-70/70+):");
    for (int i = 0; i < 5; ++i) std::printf(" %.1f", S.press_d[i] / tm);
    std::printf("\n");
    {
        static const char* zz[10] = {"0-18 centre", "0-18 wide", "18-35 centre", "18-35 wide", "35-52 centre", "35-52 wide", "52-70 centre", "52-70 wide", "70+ centre", "70+ wide"};
        std::printf("   PASS POLICY as played (origin: passes a team-match | share to each end zone [0]..[9] as benchmarks_statsbomb_passes.py):\n");
        for (int o = 0; o < 10; ++o) {
            if (!S.pz_n[o]) continue;
            std::printf("     %-12s %6.1f |", zz[o], S.pz_n[o] / tm);
            for (int d = 0; d < 10; ++d) std::printf(" %4.1f", 100.0 * S.pz_to[o][d] / S.pz_n[o]);
            std::printf("\n");
        }
    }
    {   // §8.243 PASS ROLES (benchmarks_statsbomb_passroles.py the same; real PL 15/16 in brackets)
        static const char* rn[7] = {"CB", "FB", "DM", "AM", "Wide", "ST", "GK"};
        // real: [own half][passer][receiver + 1], a team-match (filled from the script's output)
        static const double rl[2][7][8] = {
#include "passroles_real.inc"
        };
        {   // §8.248 PASS LENGTH v StatsBomb PL 15/16 (pass length, set pieces by type, keeper by position)
            static const char* kn3[3] = {"outfield, open play", "keeper, open play", "goal kicks"};
            static const double rl[3][5] = {{290.49, 103.88, 13.20, 7.14, 0.44}, {3.97, 4.86, 2.90, 6.11, 0.81}, {0.57, 0.97, 0.49, 5.66, 0.66}};
            std::printf("   PASS LENGTH a team-match, 0-20 / 20-40 / 40-50 / 50-70 / 70+ m (StatsBomb PL 15/16 in brackets):");
            for (int q = 0; q < 3; ++q) { std::printf(" %s", kn3[q]); for (int b = 0; b < 5; ++b) std::printf(" %.2f (%.2f)", S.plk_n[q][b] / tm, rl[q][b]); std::printf(";"); }
            std::printf("\n");
            {   static const double r10[6] = {118.3, 175.7, 72.9, 28.4, 12.7, 7.1};   // §8.283 StatsBomb PL 15/16, outfield open play, by 10 m (the len_lift bins)
                std::printf("   PASS LENGTH BY 10 m (outfield, open play; 0-10 ... 50+; StatsBomb PL 15/16): "); for (int b = 0; b < 6; ++b) std::printf(" %.1f (%.1f)", S.pl10[b] / tm, r10[b]); std::printf("\n"); }
            // §8.249 SHORT PASSES v benchmarks_statsbomb_shortpass.py
            static const double rn5[5][3] = {{2.6, 15.4, 6.2}, {17.6, 29.8, 11.5}, {25.8, 40.2, 16.0}, {26.8, 38.3, 13.3}, {21.9, 22.0, 6.5}};
            static const double rc5[5][3] = {{60.4, 47.9, 90.0}, {67.5, 83.9, 94.1}, {72.0, 90.3, 94.6}, {74.1, 92.3, 95.8}, {73.1, 91.2, 96.5}};
            static const char* bn5[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
            std::printf("   SHORT PASSES (<20 m, open play, outfield; StatsBomb PL 15/16 in brackets) a team-match by m off their line, forward / lateral / back, completed %%:");
            for (int b = 0; b < 5; ++b) { std::printf(" %s", bn5[b]); for (int d = 0; d < 3; ++d) std::printf(" %.1f (%.1f) %.0f%% (%.0f)", S.shp_n[b][d] / tm, rn5[b][d], 100.0 * S.shp_ok[b][d] / std::max(1L, S.shp_n[b][d]), rc5[b][d]); std::printf(";"); }
            std::printf("\n");
        }
        std::printf("   PASSES BY WHY (a team-match):");
        for (int w = 0; w <= ai::kWhyCount; ++w) if (S.pwhy_n[w]) std::printf(" %s %.1f;", w < ai::kWhyCount ? ai::kWhyNames[w] : "other", S.pwhy_n[w] / tm);
        std::printf("\n");
        {   const long cn = S.clr_out[0] + S.clr_out[1] + S.clr_out[2];
            std::printf("   CLEARANCES (foot, open play; StatsBomb PL 15/16 12.7 a team-match, 11.4 in the own third): %.1f a team-match; to a mate %.0f%% (23.5) / theirs %.0f%% / out %.0f%% (29)\n",
                        cn / tm, 100.0 * S.clr_out[0] / std::max(1L, cn), 100.0 * S.clr_out[1] / std::max(1L, cn), 100.0 * S.clr_out[2] / std::max(1L, cn));
            static const char* zn3[3] = {"centre", "mid", "wide"};
            static const double rdx[3][3] = {{4.3, 15.2, 28.2}, {5.8, 18.7, 32.2}, {2.6, 16.9, 30.3}}, ray[3] = {10.9, 17.0, 26.3};
            std::printf("     next touch in play by where struck |y| 0-12 / 12-24 / 24+: n, m forward p25/med/p75 | next |y| med (real):");
            for (int z = 0; z < 3; ++z) {
                auto& a = S.clr_dx[z]; auto& b = S.clr_ay[z]; if (a.size() < 4) continue;
                std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end());
                std::printf(" %s %zu %.1f/%.1f/%.1f (%.1f/%.1f/%.1f) | %.1f (%.1f);", zn3[z], a.size(), a[a.size() / 4], a[a.size() / 2], a[3 * a.size() / 4], rdx[z][0], rdx[z][1], rdx[z][2], b[b.size() / 2], ray[z]);
            }
            std::printf("\n"); }
        for (int t = 0; t < 3; ++t) {
            std::printf("   RELEASES BY WHY, %s third (open play, a team-match):", t == 0 ? "own" : t == 1 ? "middle" : "their");
            for (int w = 0; w < ai::kWhyCount; ++w) if (S.rwhy_n[t][w]) std::printf(" %s %.1f;", ai::kWhyNames[w], S.rwhy_n[t][w] / tm);
            std::printf("\n");
        }
        for (int h = 1; h >= 0; --h) {
            std::printf("   PASS ROLES, passer in %s half (a team-match, passer -> receiver none/CB/FB/DM/AM/Wide/ST/GK; real in brackets):\n", h ? "his own" : "their");
            for (int a = 0; a < 7; ++a) {
                double t = 0, tr = 0; for (int b = 0; b < 8; ++b) { t += S.pro_n[h][a][b]; tr += rl[h][a][b]; }
                std::printf("     %-4s %5.1f (%5.1f) |", rn[a], t / tm, tr);
                for (int b = 0; b < 8; ++b) std::printf(" %4.1f (%4.1f)", S.pro_n[h][a][b] / tm, rl[h][a][b]);
                std::printf("\n");
            }
        }
    }
    {
        static const char* nbn[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
        static const double real_med[5] = {2.1, 3.0, 3.9, 5.5, 8.0};
        std::printf("   NEAREST DEFENDER to the man on the ball, median by the ball's metres from their line (real DFL):");
        for (int i = 0; i < 5; ++i) {
            auto& v = S.near_band[i];
            if (v.empty()) continue;
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            std::printf(" %s %.1f (%.1f);", nbn[i], v[v.size() / 2], real_med[i]);
        }
        std::printf("\n   ...goal-side of him (nearer the defenders' goal line), by band:");
        for (int i = 0; i < 5; ++i) if (S.near_n[i]) std::printf(" %s %.1f%%;", nbn[i], 100.0 * S.near_gs[i] / S.near_n[i]);
        std::printf("\n");
        for (int g = 0; g < 2; ++g) {
            long t = 0; for (int w = 0; w < ai::kWhyCount; ++w) t += S.near_why[g][w];
            if (!t) continue;
            std::printf("   ...ball 0-35 m out, nearest %s: carrier toward goal %.2f m/s, on it %.2f s; his order:", g ? "goal-side" : "NOT goal-side",
                        S.near_cv[g] / S.near_cvn[g], S.near_held[g] / S.near_cvn[g]);
            for (int w = 0; w < ai::kWhyCount; ++w) if (S.near_why[g][w] * 50 >= t) std::printf(" %s %.0f%%;", ai::kWhyNames[w], 100.0 * S.near_why[g][w] / t);
            std::printf("\n");
        }
    }
    {
        static const char* bzn[6] = {"0-18 centre", "0-18 wide", "18-35 centre", "18-35 wide", "35-52 centre", "35-52 wide"};
        static const double real_in[6] = {3.45, 2.29, 1.04, 0.79, 0.13, 0.09};
        std::printf("   IN THE BOX (ours, 0-18 m |y| < 20.16) by the ball's zone (real DFL):");
        for (int z = 0; z < 6; ++z) if (S.bx_f[z]) std::printf(" %s %.2f (%.2f) [runners %.2f, target %.1f m];", bzn[z], static_cast<double>(S.bx_in[z]) / S.bx_f[z], real_in[z],
                                                             static_cast<double>(S.bx_run[z]) / S.bx_f[z], S.bx_run_tl[z] / std::max(1L, S.bx_run[z]));
        {   // §8.157: real DFL benchmarks_tracking_box.py "in the wide channels"
            static const double real_ch[6] = {0.51, 1.35, 0.12, 0.20, 0.01, 0.02};
            std::printf("\n     ours in their WIDE CHANNELS (0-18 m, |y| 20.16+) by the ball's zone (real DFL):");
            for (int z = 0; z < 6; ++z) if (S.bx_f[z]) std::printf(" %s %.2f (%.2f);", bzn[z], static_cast<double>(S.bx_ch[z]) / S.bx_f[z], real_ch[z]);
        }
        {   // §8.162: real DFL benchmarks_tracking_boxprior.py: of the men in the box, in it 2 s before / moved m
            static const double real_was[6] = {68, 74, 70, 71, 91, 91}, real_mv[6] = {5.8, 4.1, 4.4, 3.6, 4.1, 3.7};
            std::printf("\n     of ours in the box, there 2 s before / moved m in those 2 s (real DFL):");
            for (int z = 0; z < 6; ++z) if (S.bx_i2[z]) std::printf(" %s %.0f%% (%.0f%%) / %.1f (%.1f);", bzn[z], 100.0 * S.bx_was[z] / S.bx_i2[z], real_was[z], S.bx_mv[z] / S.bx_i2[z], real_mv[z]);
        }
        {   // §8.162: real DFL benchmarks_tracking_boxsince.py: by seconds since the ball was last dead, share of frames / in the box
            static const double rf[6][3] = {{16, 10, 73}, {18, 8, 74}, {5, 8, 86}, {10, 7, 82}, {5, 9, 86}, {10, 8, 83}};
            static const double ri[6][3] = {{5.24, 4.06, 2.97}, {3.21, 2.65, 2.03}, {2.52, 2.05, 0.86}, {1.46, 0.92, 0.70}, {0.25, 0.29, 0.11}, {0.16, 0.15, 0.07}};
            std::printf("\n     in the box by seconds since the ball was dead <3 / 3-6 / 6+, %% of frames (real) in box (real):");
            for (int z = 0; z < 6; ++z) if (S.bx_f[z]) { std::printf(" %s", bzn[z]); for (int q = 0; q < 3; ++q) std::printf(" %.0f%% (%.0f) %.2f (%.2f)%s", 100.0 * S.bx_sf[z][q] / S.bx_f[z], rf[z][q], static_cast<double>(S.bx_si[z][q]) / std::max(1L, S.bx_sf[z][q]), ri[z][q], q < 2 ? " /" : ";"); }
        }
        {   // §8.163: real DFL benchmarks_tracking_box.py (G5.53 lines): by their line inside 16 m / 16+, % of frames and in the box
            static const double rf[6] = {97, 97, 35, 38, 3, 3}, ri[6][2] = {{0.40, 3.54}, {0.15, 2.37}, {0.15, 2.71}, {0.09, 1.97}, {0.05, 2.39}, {0.03, 1.62}};
            std::printf("\n     in the box by their line inside 16 m: %% of frames (real), in the box (real), they stand m off the line | 16+: in the box (real):");
            for (int z = 0; z < 6; ++z) if (S.bx_f[z]) std::printf(" %s %.0f%% (%.0f) %.2f (%.2f) %.1f m | %.2f (%.2f);", bzn[z], 100.0 * S.bx_lf[z][1] / S.bx_f[z], rf[z],
                static_cast<double>(S.bx_li[z][1]) / std::max(1L, S.bx_lf[z][1]), ri[z][1], S.bx_lsd[z][1] / std::max(1L, S.bx_lst[z][1]), static_cast<double>(S.bx_li[z][0]) / std::max(1L, S.bx_lf[z][0]), ri[z][0]);
        }
        {   // §8.163: real DFL benchmarks_tracking_linegaps.py
            static const double rg[2][2][5] = {{{0.15, 0.60, 1.06, 1.38, 6.72}, {0.35, 1.14, 1.50, 1.61, 5.25}}, {{0.09, 0.52, 1.09, 1.43, 6.79}, {0.18, 0.94, 1.41, 1.61, 5.75}}};
            std::printf("\n     ours by metres short of their line, past / 0-2 / 2-5 / 5-10 / 10+ (real):");
            for (int z = 0; z < 2; ++z) for (int d = 1; d >= 0; --d) if (S.bx_gf[z][d]) {
                std::printf(" ball 18-35 %s line %s:", z ? "wide" : "centre", d ? "<16" : "16+");
                for (int q = 0; q < 5; ++q) std::printf(" %.2f (%.2f)", static_cast<double>(S.bx_g[z][d][q]) / S.bx_gf[z][d], rg[z][d][q]);
                std::printf(";");
            }
        }
        std::printf("\n     their offside line / our most advanced outfielder, m off their line (real DFL):");
        static const double real_ln[6] = {8.7, 9.0, 18.8, 18.5, 28.2, 27.8}, real_lead[6] = {9.1, 10.1, 20.2, 20.2, 30.1, 29.8};
        for (int z = 0; z < 6; ++z) if (S.bx_f[z]) std::printf(" %s %.1f (%.1f) / %.1f (%.1f);", bzn[z], S.bx_ln[z] / S.bx_f[z], real_ln[z], S.bx_lead[z] / S.bx_f[z], real_lead[z]);
        if (!S.fj_ten.empty()) {   // §8.164: real DFL benchmarks_tracking_frontjob.py, 1 m hysteresis
            auto q3 = [](std::vector<double> v, char* o) { if (v.empty()) { std::snprintf(o, 40, "-"); return; } std::sort(v.begin(), v.end());
                                                             std::snprintf(o, 40, "%.1f/%.1f/%.1f", v[v.size() / 4], v[v.size() / 2], v[v.size() * 3 / 4]); };
            char a1[40], a2[40], a3[40], a4[40], a5[40], a6[40], a7[40], a8[40];
            q3(S.fj_ten, a1); q3(S.fj_end, a2); q3(S.fj_new, a3); q3(S.fj_old, a4); q3(S.fj_mv, a5); q3(S.fe_ten, a6); q3(S.fe_new, a7); q3(S.fe_mv, a8);
            const double n = static_cast<double>(S.fj_ten.size());
            std::printf("\n   THE FRONT MAN (ours nearest their goal, not on the ball, 1 m hysteresis; real DFL benchmarks_tracking_frontjob.py): handovers %.1f a team-match (192.5), one per %.1f s (8.2); tenure p25/med/p75 %s s (1.4/3.0/5.8), to the spell's end %s (0.8/1.6/3.4)",
                        n / tm, S.fj_t / 5.0 / std::max(1.0, n), a1, a2);
            std::printf("\n     why: on ball %.0f%% (22.8), old dropped %.0f%% (22.8), new on %.0f%% (42.5), drift %.0f%% (11.9); gap to their line new man %s (1.2/2.7/5.2), old %s (2.4/3.8/5.9); new man moved on over 2 s %s m (0.0/3.2/7.8)",
                        100 * S.fj_why[0] / n, 100 * S.fj_why[2] / n, 100 * S.fj_why[3] / n, 100 * S.fj_why[4] / n, a3, a4, a5);
            {   // §8.171: real DFL benchmarks_tracking_frontjob.py
                static const char* sbn[5] = {"<3 s", "3-6", "6-10", "10-20", "20+"};
                static const double r_med[5] = {2.1, 2.1, 1.7, 1.3, 1.2}, r_4[5] = {29.4, 25.6, 18.7, 10.6, 7.0}, r_2[5] = {3.6, 3.1, 2.5, 2.1, 2.0};
                std::printf("\n     by seconds since the spell began, front man m short (real) / 4+ m short %% (real) / the second man behind him (real):");
                for (int b = 0; b < 5; ++b) {
                    if (S.fs_1[b].empty()) continue;
                    std::vector<double> v = S.fs_1[b], w = S.fs_2[b];
                    std::sort(v.begin(), v.end()); std::sort(w.begin(), w.end());
                    long f4 = 0; for (double x : v) f4 += x >= 4;
                    std::printf(" %s %.1f (%.1f) / %.0f%% (%.0f) / %.1f (%.1f);", sbn[b], v[v.size() / 2], r_med[b], 100.0 * f4 / v.size(), r_4[b], w[w.size() / 2], r_2[b]);
                }
                static const double r_top[10] = {42.0, 45.7, 49.8, 53.6, 57.7, 63.2, 67.6, 74.5, 82.5, 91.6};   // benchmarks_tracking_blockspread.py
                std::printf("\n     the block's most advanced outfielder, m off its own line, median by the ball's band (real):");
                for (int b2 = 0; b2 < 10; ++b2) {
                    if (S.bk_top[b2].empty()) continue;
                    std::vector<double> v = S.bk_top[b2]; std::sort(v.begin(), v.end());
                    std::printf(" %d-%d %.1f (%.1f);", b2 * 10, b2 * 10 + 10, v[v.size() / 2], r_top[b2]);
                }
                {   // §8.172: real DFL benchmarks_tracking_turnline.py
                    static const double rLn[4] = {12.9, 24.8, 37.0, 51.8}, rB[4] = {23.9, 45.2, 61.8, 87.2}, rG[4] = {-6.3, -7.4, -4.6, -2.2}, rF[4] = {4.3, 12.8, 17.2, 15.1}, rD[4] = {2.0, 3.2, 3.6, 5.4}, rN[4] = {26.4, 29.8, 37.4, 71.8};
                    auto md = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                    const double tmn = 2.0 * matches;
                    std::printf("\n     §8.172 the side in possession's own line as it loses the ball (last frame before, in play), m off its goal, by the ball's band: losses a team-match (real) / line med (real) / ball med (real) / line minus its usual there (real) / ball forward over 3 s (real) / spell s (real)");
                    for (int z = 0; z < 4; ++z) {
                        if (S.tn_L[z].empty()) continue;
                        std::vector<double> gp; for (const auto& [b5, L] : S.tn_g[z]) if (S.tn_an[b5]) gp.push_back(L - S.tn_as[b5] / S.tn_an[b5]);
                        static const char* tzn[4] = {"ball 0-35", "35-52", "52-70", "70+"};
                        std::printf("\n        %s %5.1f (%4.1f) / %4.1f (%4.1f) / %4.1f (%4.1f) / %+4.1f (%+4.1f) / %4.1f (%4.1f) / %3.1f (%3.1f)", tzn[z], S.tn_n[z] / tmn, rN[z],
                                    md(S.tn_L[z]), rLn[z], md(S.tn_b[z]), rB[z], md(gp), rG[z], md(S.tn_f[z]), rF[z], md(S.tn_d[z]), rD[z]);
                        static const double rNk[4] = {14.9, 20.3, 24.3, 48.1}, rGk[4] = {-7.2, -9.2, -5.9, -2.9}, rDk[4] = {2.2, 3.4, 3.6, 5.6};
                        std::vector<double> gk; for (const auto& [b5, L] : S.tn_gk[z]) if (S.tn_an[b5]) gk.push_back(L - S.tn_as[b5] / S.tn_an[b5]);
                        std::printf(" | kept 2 s+ by the winner %4.1f (%4.1f), line minus usual %+4.1f (%+4.1f), spell s %3.1f (%3.1f)", S.tn_nk[z] / tmn, rNk[z], md(gk), rGk[z], md(S.tn_dk[z]), rDk[z]);
                    }
                    {
                        static const double rW[4] = {48.3, 23.6, 21.1, 14.5}, rL3[4][3] = {{15.1, 40.4, 54.6}, {13.3, 42.1, 55.5}, {16.9, 42.2, 57.1}, {20.2, 49.8, 62.1}}, rF3[4] = {8.1, 6.5, 8.3, 0.5}, rF6[4] = {14.9, 6.2, 10.2, -1.0};
                        static const char* wzn[4] = {"ball 0-35", "35-52", "52-70", "70+"};
                        std::printf("\n        spells won in play and kept 2 s+, by the ball's band (m off the winner's goal) at the win: a team-match (real) | lost again by 3 / 6 / 10 s %% (real) | ball forward at +3 s / +6 s med (real)");
                        for (int z = 0; z < 4; ++z) if (S.wsp_n[z]) {
                            const double n = S.wsp_n[z];
                            std::printf("\n          %s %5.1f (%4.1f) | %4.1f / %4.1f / %4.1f (%4.1f / %4.1f / %4.1f) | %5.1f / %5.1f (%4.1f / %4.1f)", wzn[z], n / tmn, rW[z],
                                        100 * S.wsp_l[z][0] / n, 100 * S.wsp_l[z][1] / n, 100 * S.wsp_l[z][2] / n, rL3[z][0], rL3[z][1], rL3[z][2], md(S.wsp_f[z][0]), md(S.wsp_f[z][1]), rF3[z], rF6[z]);
                        }
                    }
                    {
                        static const double rK[3] = {68.4, 38.9, 58.1}, rKk[3] = {43.4, 25.3, 38.8}, rKs[3][3] = {{13.4, 22.0, 64.6}, {11.4, 20.9, 67.7}, {19.1, 24.4, 56.6}}, rKks[3][3] = {{15.3, 22.9, 61.8}, {12.7, 20.3, 66.9}, {20.3, 26.0, 53.8}};
                        static const char* an[3] = {"<3 s", "3-6", "6+"};
                        std::printf("\n        losses by the spell's age: a team-match (real) | ball at the change ground / air / feet %% (real) || kept 2 s+ by the winner: a team-match (real) | ground / air / feet %% (real)");
                        for (int ab = 0; ab < 3; ++ab) {
                            const double n = S.lk_n[ab][0] + S.lk_n[ab][1] + S.lk_n[ab][2], nk = S.lk_k[ab][0] + S.lk_k[ab][1] + S.lk_k[ab][2];
                            if (n <= 0) continue;
                            std::printf("\n          %-4s %5.1f (%4.1f) | %4.1f / %4.1f / %4.1f (%4.1f / %4.1f / %4.1f) || %5.1f (%4.1f) | %4.1f / %4.1f / %4.1f (%4.1f / %4.1f / %4.1f)", an[ab], n / tmn, rK[ab],
                                        100 * S.lk_n[ab][0] / n, 100 * S.lk_n[ab][1] / n, 100 * S.lk_n[ab][2] / n, rKs[ab][0], rKs[ab][1], rKs[ab][2],
                                        nk / tmn, rKk[ab], 100 * S.lk_k[ab][0] / std::max(1.0, nk), 100 * S.lk_k[ab][1] / std::max(1.0, nk), 100 * S.lk_k[ab][2] / std::max(1.0, nk), rKks[ab][0], rKks[ab][1], rKks[ab][2]);
                        }
                    }
                    {   // §8.198 REWIN: real DFL benchmarks_tracking_rewin.py
                        long n = 0, bk = 0, dd = 0; for (int i = 0; i < 5; ++i) { n += S.rw_n[i]; bk += S.rw_back[i]; dd += S.rw_dead[i]; }
                        if (n > 0) {
                            static const double rS[5] = {46.0, 29.3, 15.3, 6.5, 2.9}, rBk[5] = {38.3, 32.5, 27.0, 11.1, 3.3}, rD1[5] = {3.3, 4.1, 4.4, 7.0, 16.0}, rKs[3] = {18.9, 13.4, 67.7}, rKb[3] = {27.5, 39.9, 31.8}, rKl[3] = {2.9, 2.2, 1.9}, rKw[3] = {1.7, 1.3, 0.8}, rS1[5] = {19.3, 29.3, 30.1, 16.5, 4.8}, rB1[5] = {49.6, 33.1, 21.9, 12.8, 0.0};
                            static const char* bn[5] = {"0-2", "2-4", "4-7", "7-12", "12+"}; static const char* kn[3] = {"kicked", "air", "feet"};
                            { static const double rn[5] = {7.7, 15.2, 19.6, 37.4, 171.4}, rk[5][3] = {{28.7, 13.0, 58.3}, {31.5, 10.3, 58.2}, {27.0, 6.6, 66.4}, {38.2, 7.1, 54.8}, {67.2, 1.2, 31.6}};
                              static const char* bnm[5] = {"0-1", "1-2", "2-3", "3-5", "5+"};
                              std::printf("\n        CONTESTED TOUCH (ours: every change of owner, NOT DFL's free-ball cut — compare the shares, not the counts; by his nearest opponent at the touch; 1 s on the nearest man within 1.5 m: kept / theirs / neither %%; real DFL benchmarks_tracking_firsttouch.py receptions):");
                              for (int q = 0; q < 5; ++q) { const long t = S.ctt_n[q][0] + S.ctt_n[q][1] + S.ctt_n[q][2]; std::printf(" %s m %.1f (%.1f) %.0f / %.0f / %.0f (%.0f / %.0f / %.0f);", bnm[q], t / tm, rn[q], 100.0 * S.ctt_n[q][0] / std::max(1L, t), 100.0 * S.ctt_n[q][1] / std::max(1L, t), 100.0 * S.ctt_n[q][2] / std::max(1L, t), rk[q][0], rk[q][1], rk[q][2]); } }
                            { static const char* cn[6] = {"none", "tackled (ground duel; real air duels 9.4 too)", "shot", "other ball action", "pass (completed)", "pass (failed)"};
                              static const double cr[6] = {41.9, 17.6, 3.5, 27.3, 12.2, 36.5};
                              std::printf("\n        REWIN CAUSE (the loser's last act in the 3 s before; real DFL events in brackets), a team-match:");
                              for (int q = 0; q < 6; ++q) std::printf(" %s %.1f (%.1f);", cn[q], S.rcz_n[q] / tm, cr[q]); }
                            std::printf("\n        REWIN (the ball changes side in play, the loser had it 1 s+; real DFL benchmarks_tracking_rewin.py): %.1f a team-match (148.4); given straight back by 3 s %.1f%% (32.1), dead by 3 s %.1f%% (15.4); at the win nearest outfielder med loser %.1f (2.2) / winner %.1f (1.0) m",
                                        n / tmn, 100.0 * bk / n, 100.0 * dd / n, md(S.rw_dL), md(S.rw_dW));
                            std::printf("\n          by the loser's nearest at the win: share %% (real) | given back %% (real) | his nearest 1 s on med (real):");
                            for (int i = 0; i < 5; ++i) if (S.rw_n[i]) std::printf(" %s %.1f (%.1f) | %.1f (%.1f) | %.1f (%.1f);", bn[i], 100.0 * S.rw_n[i] / n, rS[i], 100.0 * S.rw_back[i] / S.rw_n[i], rBk[i], md(S.rw_d1[i]), rD1[i]);
                            std::printf("\n          by the ball at the win: share %% (real) | given back %% (real) | loser's / winner's nearest med (real):");
                            for (int i = 0; i < 3; ++i) if (S.rw_kn[i]) std::printf(" %s %.1f (%.1f) | %.1f (%.1f) | %.1f / %.1f (%.1f / %.1f);", kn[i], 100.0 * S.rw_kn[i] / n, rKs[i], 100.0 * S.rw_kb[i] / S.rw_kn[i], rKb[i], md(S.rw_kdL[i]), md(S.rw_kdW[i]), rKl[i], rKw[i]);
                            long n1 = 0; for (int i = 0; i < 5; ++i) n1 += S.rw_n1[i];
                            const long cl = S.ct_loss[0] + S.ct_loss[1] + S.ct_loss[2];
                            {
                                static const double rN[4] = {44.7, 132.4, 70.0, 16.1}, rT[4] = {13.3, 25.9, 38.2, 65.8}, rOk[4][2] = {{86.7, 96.4}, {93.7, 91.3}, {98.7, 89.3}, {96.1, 85.1}};
                                static const char* bn2[4] = {"5-10", "10-20", "20-30", "30+"};
                                std::printf("\n          CRUDE RACE (ground passes to a man 5 m+, ball 11 m/s to where he stands, men 7 m/s after 0.3 s, reach 0.5 m; real DFL benchmarks_tracking_passrace.py): passes a team-match (real) | theirs first %% (real) | completed theirs first / the rest %% (real):");
                                for (int b = 0; b < 4; ++b) { const long nb = S.cr2_n[b][0] + S.cr2_n[b][1]; if (nb) std::printf(" %s %.1f (%.1f) | %.1f (%.1f) | %.1f / %.1f (%.1f / %.1f);", bn2[b], nb / tmn, rN[b], 100.0 * S.cr2_n[b][1] / nb, rT[b], 100.0 * S.cr2_ok[b][1] / std::max(1L, S.cr2_n[b][1]), 100.0 * S.cr2_ok[b][0] / std::max(1L, S.cr2_n[b][0]), rOk[b][1], rOk[b][0]); }
                                static const double rMn[4] = {31.6, 20.0, 15.9, 10.1}, rMok[4] = {92.6, 92.1, 89.2, 80.1};
                                std::printf("\n            theirs first, by how much their man wins it 0-0.2 / 0.2-0.4 / 0.4-0.7 / 0.7+ s: a team-match (real) | completed %% (real):");
                                for (int b = 0; b < 4; ++b) std::printf(" %.1f (%.1f) | %.1f (%.1f);", S.cr2_mn[b] / tmn, rMn[b], 100.0 * S.cr2_mok[b] / std::max(1L, S.cr2_mn[b]), rMok[b]);
                                static const char* r_opt[2] = {"2 / 16 / 35 / 27 / 20", "10 / 30 / 31 / 19 / 10"};
                                for (int f = 1; f >= 0; --f) { long nn = 0; for (int q = 0; q < 5; ++q) nn += S.cr2_opt[f][q];
                                    std::printf("\n            passes %s: his other mates 5 m+ the race calls ours 0/1/2/3/4+ %%:", f ? "theirs first" : "ours first");
                                    for (int q = 0; q < 5; ++q) std::printf(" %.0f", 100.0 * S.cr2_opt[f][q] / std::max(1L, nn));
                                    std::printf(" (%s)", r_opt[f]); }
                            }
                            {   // §8.203 real DFL benchmarks_tracking_balltime.py
                                static const double rT[5] = {130.9, 208.0, 294.3, 395.4, 551.9}, rV[5] = {56.7, 95.2, 131.5, 151.4, 121.7}, rL[5] = {1.8, 1.8, 1.6, 1.6, 2.8}, rE[5][4] = {{0.0, 13.1, 64.1, 22.8}, {43.2, 13.7, 37.2, 5.9}, {48.4, 18.4, 27.1, 6.1}, {53.6, 20.8, 20.9, 4.8}, {64.6, 0.0, 21.7, 13.7}};
                                static const char* bz[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                                long tt = 0; for (int q = 0; q < 5; ++q) tt += S.bt_t[q];
                                std::printf("\n          WHERE THE BALL LIVES (in play, last touch's side; m off the line it attacks; real DFL benchmarks_tracking_balltime.py, 1580 s on it a team-match): %.0f s a team-match | band: s a team-match (real) | share %% | visits a team-match (real) | visit s med (real) | ends forward / back / lost / dead %% (real):", tt / 5.0 / tmn);
                                for (int q = 0; q < 5; ++q) { long nv = 0; for (int e = 0; e < 4; ++e) nv += S.bt_e[q][e];
                                    std::printf("\n            %-5s %.1f (%.1f) | %.1f | %.1f (%.1f) | %.1f (%.1f) | %.1f / %.1f / %.1f / %.1f (%.1f / %.1f / %.1f / %.1f)", bz[q], S.bt_t[q] / 5.0 / tmn, rT[q], 100.0 * S.bt_t[q] / std::max(1L, tt), nv / tmn, rV[q], md(S.bt_len[q]), rL[q],
                                                100.0 * S.bt_e[q][0] / std::max(1L, nv), 100.0 * S.bt_e[q][1] / std::max(1L, nv), 100.0 * S.bt_e[q][2] / std::max(1L, nv), 100.0 * S.bt_e[q][3] / std::max(1L, nv), rE[q][0], rE[q][1], rE[q][2], rE[q][3]); }
                            }
                            {   // §8.204 POSSESSION WIDTH, real DFL benchmarks_tracking_posswidth.py
                                static const double rY[6][10] = {{11.9, 13.3, 14.5, 15.3, 17.0, 19.1, 20.3, 20.8, 20.8, 18.0}, {30.3, 32.6, 36.0, 37.4, 40.0, 42.3, 44.6, 44.0, 43.1, 36.7}, {10.5, 10.7, 11.1, 10.6, 11.1, 10.6, 10.7, 10.7, 10.7, 10.2}, {}, {21.9, 24.7, 25.6, 26.5, 28.4, 30.7, 31.9, 31.9, 32.3, 31.6}, {}};
                                static const double rX[6][10] = {{4.4, 5.2, 4.9, 4.7, 4.1, 4.1, 3.9, 4.1, 4.5, 4.2}, {13.8, 13.3, 10.9, 9.4, 8.3, 7.5, 7.5, 7.5, 7.7, 7.8}, {11.2, 10.8, 9.9, 9.1, 8.2, 8.2, 8.4, 8.5, 9.2, 8.0}, {}, {9.3, 7.5, 6.6, 6.6, 6.3, 6.3, 5.9, 5.9, 5.7, 7.0}, {}};
                                static const char* rn2[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                std::printf("\n          POSSESSION WIDTH (the side on it, in play; ball m off the line it attacks, 0-10 ... 90-100; real DFL benchmarks_tracking_posswidth.py in brackets): the pair's gap across mean m, then how deep apart:");
                                for (int r : {0, 1, 2, 4}) { std::printf("\n            %-5s", rn2[r]); for (int q = 0; q < 10; ++q) std::printf(" %.1f (%.1f)", S.pw_y[r][q] / std::max(1L, S.pw_n[r][q]), rY[r][q]);
                                    std::printf("\n             deep"); for (int q = 0; q < 10; ++q) std::printf(" %.1f (%.1f)", S.pw_x[r][q] / std::max(1L, S.pw_n[r][q]), rX[r][q]); }
                            }
                            {   // §8.204 PRESS SHAPE, real DFL benchmarks_tracking_pressshape.py
                                static const double rN[6] = {3841, 2944, 3918, 1405, 4008, 2939}, rD[6] = {8.1, 9.4, 5.3, 4.8, 5.2, 3.6}, rS[6][3] = {{14.2, 15.3, 70.5}, {11.3, 22.0, 66.8}, {19.5, 20.4, 60.1}, {21.5, 25.3, 53.2}, {21.3, 24.0, 54.7}, {37.2, 22.3, 40.5}};
                                static const int rB[6][6] = {{4, 2, 8, 12, 18, 56}, {2, 6, 9, 14, 35, 34}, {3, 2, 22, 22, 19, 31}, {11, 7, 43, 12, 15, 13}, {7, 23, 25, 11, 22, 13}, {53, 6, 21, 7, 7, 6}};
                                static const double rDb[6] = {32.1, 32.1, 21.8, 15.4, 21.4, 15.3}, rDs[6][3] = {{23.4, 1.3, 75.2}, {17.3, 2.6, 80.1}, {17.8, 15.0, 67.2}, {18.6, 31.7, 49.7}, {12.0, 17.3, 70.7}, {19.8, 30.8, 49.4}}, rDl[6] = {42.5, 46.6, 54.1, 63.8, 61.0, 69.6};
                                static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                static const double rC[6] = {19.7, 27.6, 18.7, 26.2, 29.3, 32.0};
                                std::printf("\n          PRESS SHAPE (their carrier within 2 m, ball 52 m+ off the line they attack; ON = ours within 3 m, SHADOW = ours within 1.5 m of the carrier->him lane at 15-85%%, real DFL benchmarks_tracking_pressshape.py in brackets): their man by role: frames a team-match (real) | nearest of ours med (real) | ON / SHADOW / FREE %% (real) | by whom CB/FB/DM/AM/WIDE/ST %% (real) | m from the carrier med (real):");
                                { long n70 = 0; for (double v : S.ps_bl) n70 += v < 70; std::printf("\n            frames a team-match %.0f (2137); the ball m off our line med %.1f (69.6), 52-70 m %.1f%% (51.2)", S.ps_bl.size() / tmn, md(S.ps_bl), 100.0 * n70 / std::max<std::size_t>(1, S.ps_bl.size())); }
                                for (int r = 0; r < 6; ++r) { const long n = S.ps_a[r][0] + S.ps_a[r][1] + S.ps_a[r][2]; long nc = 0; for (int q = 0; q < 6; ++q) nc += S.ps_by[r][q];
                                    std::printf("\n            %-5s %.0f (%.0f) | %.1f (%.1f) | %.1f / %.1f / %.1f (%.1f / %.1f / %.1f) |", rn[r], n / tmn, rN[r], md(S.ps_nd[r]), rD[r],
                                                100.0 * S.ps_a[r][0] / std::max(1L, n), 100.0 * S.ps_a[r][1] / std::max(1L, n), 100.0 * S.ps_a[r][2] / std::max(1L, n), rS[r][0], rS[r][1], rS[r][2]);
                                    for (int q = 0; q < 6; ++q) std::printf("%s%.0f", q ? "/" : " ", 100.0 * S.ps_by[r][q] / std::max(1L, nc));
                                    std::printf(" ("); for (int q = 0; q < 6; ++q) std::printf("%s%d", q ? "/" : "", rB[r][q]); std::printf(") | %.1f (%.1f)", md(S.ps_cd[r]), rC[r]); }
                                std::printf("\n            ours by role: m to the ball med (real) | on a man / shadowing / neither %% (real) | m off our line med (real):");
                                for (int r = 0; r < 6; ++r) { const long n = S.ps_d[r][0] + S.ps_d[r][1] + S.ps_d[r][2];
                                    std::printf("\n            %-5s %.1f (%.1f) | %.1f / %.1f / %.1f (%.1f / %.1f / %.1f) | %.1f (%.1f)", rn[r], md(S.ps_db[r]), rDb[r],
                                                100.0 * S.ps_d[r][0] / std::max(1L, n), 100.0 * S.ps_d[r][1] / std::max(1L, n), 100.0 * S.ps_d[r][2] / std::max(1L, n), rDs[r][0], rDs[r][1], rDs[r][2], md(S.ps_dl[r]), rDl[r]); }
                            }
                            {   // §8.216 FORWARDS ON THEIR CBS, real DFL benchmarks_tracking_fwdcb.py
                                static const double rF[6][3][3] = {{{14.6, 14.7, 66.0}, {18.7, 16.9, 60.8}, {23.8, 25.0, 56.6}}, {{9.4, 18.8, 71.2}, {13.2, 19.3, 65.3}, {16.6, 19.4, 63.5}},
                                                                   {{8.8, 12.5, 68.8}, {14.4, 11.8, 62.6}, {16.0, 18.8, 61.1}}, {{6.8, 17.6, 74.5}, {11.7, 12.3, 69.3}, {14.3, 16.1, 65.8}},
                                                                   {{5.7, 18.4, 77.4}, {12.8, 13.9, 70.1}, {14.3, 17.3, 69.7}}, {{5.1, 20.0, 79.7}, {12.3, 16.2, 68.6}, {14.4, 18.7, 70.6}}};
                                static const double rCb[6][2] = {{10.6, 7.4}, {8.2, 13.6}, {7.9, 14.0}, {6.0, 21.9}, {5.3, 24.2}, {4.7, 28.2}};
                                static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"}; static const char* fn[3] = {"ST", "AM", "WIDE"};
                                std::printf("\n          FORWARDS ON THEIR CBS (PRESS SHAPE frames; real DFL benchmarks_tracking_fwdcb.py in brackets): by their carrier's role: our ST / AM / WIDE m to their nearest CB | to the ball | off our line, med; their CBs: our nearest med, within 3 m %%:");
                                for (int c = 0; c < 6; ++c) { if (S.fc_cb[c].empty()) continue;
                                    std::printf("\n            %-5s", rn[c]);
                                    for (int f = 0; f < 3; ++f) std::printf(" %s %.1f %.1f %.1f (%.1f %.1f %.1f) |", fn[f], md(S.fc_d[c][f][0]), md(S.fc_d[c][f][1]), md(S.fc_d[c][f][2]), rF[c][f][0], rF[c][f][1], rF[c][f][2]);
                                    std::printf(" CB %.1f %.1f%% (%.1f %.1f%%)", md(S.fc_cb[c]), 100.0 * S.fc_cb3[c] / S.fc_cb[c].size(), rCb[c][0], rCb[c][1]);
                                    { static const double rBl[6] = {73.7, 69.0, 67.1, 62.0, 65.1, 63.1}; std::printf(" | ball %.1f (%.1f)", md(S.fc_bl[c]), rBl[c]); }
                                    long nw = 0; for (int i = 0; i < ai::kWhyCount; ++i) nw += S.fc_why[c][i];
                                    std::printf(" | our ST:"); for (int i = 0; i < ai::kWhyCount; ++i) if (100 * S.fc_why[c][i] >= 3 * nw && nw) std::printf(" %s %.0f%%", ai::kWhyNames[i], 100.0 * S.fc_why[c][i] / nw); }
                            }
                            {   // §8.205 RACE OPTIONS, real DFL benchmarks_tracking_raceopts.py
                                static const double rSp[3] = {85.6, 85.2, 232.9}, rNd[3][2] = {{5.0, 5.5}, {5.1, 5.8}, {5.2, 6.2}};
                                static const double rR[3][6][3] = {{{2.16, 14, 0.77}, {1.43, 20, 0.84}, {1.82, 24, 0.55}, {0.59, 22, 0.48}, {1.58, 24, 0.61}, {1.17, 18, 0.63}},
                                                                   {{2.06, 31, 0.56}, {1.37, 24, 0.74}, {1.75, 33, 0.44}, {0.56, 25, 0.54}, {1.69, 25, 0.65}, {1.31, 20, 0.64}},
                                                                   {{1.75, 45, 0.46}, {1.34, 30, 0.86}, {1.80, 33, 0.48}, {0.66, 19, 0.75}, {1.84, 18, 0.89}, {1.34, 10, 1.01}}};
                                static const double rDd[3][4][3] = {{{0.78, 71, 0.10}, {2.32, 36, 0.26}, {2.37, 12, 0.56}, {3.26, 2, 1.19}},
                                                                    {{0.80, 77, 0.10}, {2.89, 46, 0.24}, {2.57, 15, 0.53}, {2.48, 2, 1.19}},
                                                                    {{0.68, 80, 0.09}, {2.39, 53, 0.24}, {2.37, 22, 0.52}, {3.31, 2, 1.22}}};
                                static const char* zn[3] = {"0-35", "35-52", "52+"}; static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"}; static const char* dn[4] = {"5-10", "10-20", "20-30", "30+"};
                                std::printf("\n          RACE OPTIONS (the man on the ball's mates 5 m+ at a spell's start, crude race; real DFL benchmarks_tracking_raceopts.py in brackets): by the ball's m off the line he attacks, per mate role / distance: mates a spell | free %% | margin med s when theirs");
                                for (int z = 0; z < 3; ++z) { const double sp = std::max(1L, S.rx_sp[z]);
                                    std::printf("\n            %-5s spells a team-match %.1f (%.1f); nearest opponent to a mate med not / free %.1f / %.1f (%.1f / %.1f)", zn[z], S.rx_sp[z] / tmn, rSp[z], md(S.rx_nd[z][0]), md(S.rx_nd[z][1]), rNd[z][0], rNd[z][1]);
                                    std::printf("\n              role"); for (int r = 0; r < 6; ++r) std::printf("  %s %.2f %.0f%% %.2f (%.2f %.0f%% %.2f)", rn[r], S.rx_n[z][0][r] / sp, 100.0 * S.rx_f[z][0][r] / std::max(1L, S.rx_n[z][0][r]), md(S.rx_m[z][0][r]), rR[z][r][0], rR[z][r][1], rR[z][r][2]);
                                    std::printf("\n              dist"); for (int q = 0; q < 4; ++q) std::printf("  %s %.2f %.0f%% %.2f (%.2f %.0f%% %.2f)", dn[q], S.rx_n[z][1][q] / sp, 100.0 * S.rx_f[z][1][q] / std::max(1L, S.rx_n[z][1][q]), md(S.rx_m[z][1][q]), rDd[z][q][0], rDd[z][q][1], rDd[z][q][2]); }
                            }
                            {   // §8.217 THE PASS IN FLIGHT, real DFL benchmarks_tracking_flight.py
                                static const double rN[3] = {40.8, 45.0, 114.9}, rF[3] = {1.2, 1.2, 1.4}, rV[3][3] = {{2.54, 2.21, -0.07}, {2.42, 1.96, -0.17}, {2.09, 1.68, -0.17}};
                                static const double rO[3][5][3] = {{{1.82, 27, 5.0}, {1.74, 27, 5.0}, {1.71, 26, 5.1}, {1.82, 27, 5.2}, {1.89, 30, 5.3}},
                                                                   {{2.16, 36, 5.2}, {2.10, 36, 5.3}, {2.11, 37, 5.4}, {2.18, 38, 5.6}, {2.30, 41, 5.8}},
                                                                   {{2.09, 31, 5.6}, {2.04, 30, 5.7}, {2.01, 29, 5.8}, {2.04, 30, 5.9}, {2.14, 33, 6.0}}};
                                static const char* zn[3] = {"0-35", "35-52", "52+"};
                                std::printf("\n          THE PASS IN FLIGHT (receipts: a mate's spell 0.4-3 s before; the receiver's crude-race options from where he stands; real DFL benchmarks_tracking_flight.py in brackets): receipts a team-match | flight s med | at -0.8 / -0.4 / 0 / +0.4 / +0.8 s options mean, 3+ %%, mates' nearest opponent med m | over the flight defenders' / mates' speed med m/s, defenders closing on mates med m");
                                for (int z = 0; z < 3; ++z) {
                                    std::printf("\n            %-5s %.1f (%.1f) %.1f s (%.1f) |", zn[z], S.fl_n[z] / tmn, rN[z], md(S.fl_fl[z]), rF[z]);
                                    for (int oi = 0; oi < 5; ++oi) { const double n = std::max(1L, S.fl_o[z][oi]); std::printf(" %.2f %.0f%% %.1f (%.2f %.0f%% %.1f)", S.fl_os[z][oi] / n, 100.0 * S.fl_o3[z][oi] / n, md(S.fl_nd[z][oi]), rO[z][oi][0], rO[z][oi][1], rO[z][oi][2]); }
                                    std::printf(" | vd %.2f (%.2f) va %.2f (%.2f) close %.2f (%.2f)", md(S.fl_vd[z]), rV[z][0], md(S.fl_va[z]), rV[z][1], md(S.fl_cl[z]), rV[z][2]);
                                    { static const double rS[3][6] = {{1.6, 1.8, 68, 72, 21, 29}, {1.5, 2.0, 64, 74, 27, 36}, {1.1, 2.2, 59, 71, 34, 39}}; const double sn = std::max(1L, S.fl_sn[z]);
                                      std::printf("\n              mates 10-30 m at the receipt, their nearest opponent med %+.1f m toward the ball (%+.1f), %+.1f toward the goal he attacks (%+.1f); ball-side %.0f%% (%.0f), beyond him %.0f%% (%.0f); free when he is ball-side %.0f%% (%.0f) / not %.0f%% (%.0f)",
                                                  md(S.fl_u[z]), rS[z][0], md(S.fl_g[z]), rS[z][1], 100.0 * S.fl_bs[z] / sn, rS[z][2], 100.0 * S.fl_gs[z] / sn, rS[z][3], 100.0 * S.fl_bf[z][1] / std::max(1L, S.fl_bn[z][1]), rS[z][4], 100.0 * S.fl_bf[z][0] / std::max(1L, S.fl_bn[z][0]), rS[z][5]); }
                                    { static const double rR[3][6][2] = {{{31.9, -25.0}, {30.0, -11.4}, {21.5, -10.0}, {19.5, -1.0}, {21.0, 0.2}, {21.1, 4.6}}, {{24.8, -14.7}, {28.7, -1.3}, {19.4, -1.7}, {21.4, 9.7}, {23.6, 9.5}, {23.6, 14.0}}, {{21.9, -5.7}, {31.1, 10.9}, {21.6, 10.7}, {28.8, 20.9}, {32.3, 22.3}, {34.3, 28.5}}};
                                      static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                      { static const double rRr[3][7] = {{4, 18, 16, 10, 34, 19, 22.8}, {13, 22, 26, 9, 21, 10, 21.9}, {47, 17, 23, 3, 7, 2, 18.3}}; std::printf("\n              the receiver's role %%:"); for (int r = 0; r < 6; ++r) std::printf(" %s %.0f (%.0f)", rn[r], 100.0 * S.fl_rr[z][r] / std::max(1L, S.fl_n[z]), rRr[z][r]); std::printf("; his m off the centre line med %.1f (%.1f), by role", md(S.fl_ry[z]), rRr[z][6]);
                                        static const double rY[3][6] = {{25.1, 29.6, 21.1, 15.7, 24.7, 14.7}, {16.1, 28.4, 19.8, 16.3, 25.0, 20.0}, {16.6, 28.6, 13.5, 20.5, 20.6, 18.7}}; for (int r = 0; r < 6; ++r) std::printf(" %s %.1f (%.1f)", rn[r], md(S.fl_ryr[z][r]), rY[z][r]); }
                                      std::printf("\n              by the receiver's m off the centre line 0-10 / 10-20 / 20+: share %% | options mean | 3+ %%:"); for (int w = 0; w < 3; ++w) std::printf("  %.0f%% %.2f %.0f%%", 100.0 * S.fl_wy[z][w] / std::max(1L, S.fl_n[z]), static_cast<double>(S.fl_wys[z][w]) / std::max(1L, S.fl_wy[z][w]), 100.0 * S.fl_wy3[z][w] / std::max(1L, S.fl_wy[z][w]));
                                      { static const double rL[3][4] = {{0.91, 3.20, 2.39, 5.53}, {0.69, 3.46, 1.68, 4.83}, {0.46, 2.84, 0.98, 3.27}}; const double n = std::max(1L, S.fl_n[z]);
                                        std::printf("\n              round the receiver, mean: his mates within 10 / 20 m %.2f / %.2f (%.2f / %.2f), their men %.2f / %.2f (%.2f / %.2f)", S.fl_ln[z][1][0] / n, S.fl_ln[z][1][1] / n, rL[z][0], rL[z][1], S.fl_ln[z][0][0] / n, S.fl_ln[z][0][1] / n, rL[z][2], rL[z][3]); }
                                      { static const double rP[3][13] = {{68, 2.12, 23.1, 11.6, 0.46, 0.60, 10.4, 14.1, 3.6, -6.8, 56, 60, 72}, {76, 2.15, 20.5, 14.3, 0.31, 0.50, 12.1, 14.7, 0.9, -1.6, 45, 49, 79}, {85, 1.94, 16.4, 14.3, 0.20, 0.46, 15.0, 15.7, 1.5, 5.8, 42, 40, 89}};
                                        static const double rF[3] = {59, 34, 24};
                                        auto mean = [](const std::vector<double>& v) { double t = 0; for (double x : v) t += x; return v.empty() ? 0.0 : t / v.size(); };
                                        const double pn = std::max(1L, S.pi_m[z]);
                                        std::printf("\n              THE PICK: receiver free at the passer's last frame %.0f%% (%.0f); with other free options (%.2f (%.2f) of them) picked v others: med |y| %.1f v %.1f (%.1f v %.1f), mates within 10 m mean %.2f v %.2f (%.2f v %.2f), length med %.1f v %.1f (%.1f v %.1f), forward med %+.1f v %+.1f (%+.1f v %+.1f); picked the nearest %.0f%% (%.0f), widest %.0f%% (%.0f), loneliest %.0f%% (%.0f), most forward %.0f%% (%.0f)",
                                            100.0 * S.pi_f[z] / std::max(1L, S.pi_n[z]), rP[z][0], S.pi_o[z] / pn, rP[z][1], md(S.pi_g[z][0]), md(S.pi_x[z][0]), rP[z][2], rP[z][3], mean(S.pi_g[z][1]), mean(S.pi_x[z][1]), rP[z][4], rP[z][5],
                                            md(S.pi_g[z][2]), md(S.pi_x[z][2]), rP[z][6], rP[z][7], md(S.pi_g[z][3]), md(S.pi_x[z][3]), rP[z][8], rP[z][9], 100.0 * S.pi_near[z] / pn, rP[z][10], 100.0 * S.pi_wide[z] / pn, rP[z][11], 100.0 * S.pi_lone[z] / pn, rP[z][12], 100.0 * S.pi_fwd[z] / pn, rF[z]); }
                                      { static const double rNb[3][10] = {{0}}; (void)rNb; long tn = 0; for (int b = 0; b < 5; ++b) tn += S.nb_n[z][b]; std::printf("\n              mates 10-30 m by their nearest opponent 0-2 / 2-4 / 4-6 / 6-9 / 9+ m: share %% | free %%:"); for (int b = 0; b < 5; ++b) std::printf("  %.0f %.0f%%", 100.0 * S.nb_n[z][b] / std::max(1L, tn), 100.0 * S.nb_f[z][b] / std::max(1L, S.nb_n[z][b])); }
                                      std::printf("\n              mates by role at the receipt, m from the receiver med / m ahead of him med:"); for (int r = 0; r < 6; ++r) std::printf("  %s %.1f %+.1f (%.1f %+.1f)", rn[r], md(S.fl_rd[z][r]), md(S.fl_rl[z][r]), rR[z][r][0], rR[z][r][1]); } }
                            }
                            {   // §8.219 SPACING, real DFL benchmarks_tracking_flight.py
                                static const double rS[3][3] = {{9.9, 11, 51}, {10.7, 8, 44}, {11.7, 7, 37}}, rR[3][6] = {{11.3, 12.5, 9.6, 8.2, 9.2, 7.5}, {11.8, 12.7, 9.8, 9.3, 10.4, 9.5}, {12.7, 14.1, 10.8, 10.0, 11.8, 11.1}}, rP[3][2] = {{0.61, 0.25}, {0.70, 0.55}, {0.78, 0.56}};
                                static const char* zn[3] = {"0-35", "35-52", "52+"}; static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                std::printf("\n          SPACING (spell frames, the side on the ball's outfielders; real DFL benchmarks_tracking_flight.py in brackets): nearest mate med m, <5 / <10 m %%, by role med | pairs within 0-4 / 4-8 m (carrier out): distance change over 1 s med");
                                for (int z = 0; z < 3; ++z) { const auto& v = S.spc[z]; long a5 = 0, a10 = 0; for (double x : v) { a5 += x < 5; a10 += x < 10; } const double n = std::max<std::size_t>(1, v.size());
                                    std::printf("\n            %-5s %.1f m (%.1f), %.0f / %.0f%% (%.0f / %.0f) |", zn[z], md(v), rS[z][0], 100.0 * a5 / n, 100.0 * a10 / n, rS[z][1], rS[z][2]);
                                    for (int r = 0; r < 6; ++r) std::printf(" %s %.1f (%.1f)", rn[r], md(S.spc_r[z][r]), rR[z][r]);
                                    std::printf(" | pairs %+.2f (%+.2f) / %+.2f (%+.2f)", md(S.spc_p[z][0]), rP[z][0], md(S.spc_p[z][1]), rP[z][1]);
                                    std::printf("\n                  m off the centre line med, every spell frame:"); for (int r = 0; r < 6; ++r) std::printf(" %s %.1f", rn[r], md(S.ay_r[z][r]));
                                    { auto v = S.ay_b[z]; std::sort(v.begin(), v.end()); auto q = [&](double f) { return v.empty() ? 0.0 : v[static_cast<std::size_t>(f * (v.size() - 1))]; }; std::printf(" | the ball p25 / med / p75 %.1f / %.1f / %.1f", q(.25), q(.5), q(.75)); }
                                    { static const double rB[3][3] = {{14.6, 23.6, 29.5}, {12.9, 21.5, 28.2}, {10.3, 18.7, 26.3}}, rC[3][3] = {{0.2, -0.1, -0.1}, {0.6, 0.0, 0.0}, {0.3, 0.3, 0.2}}, rPa[3][3] = {{4.6, 1.0, -2.9}, {8.2, -2.0, -3.8}, {11.4, 3.4, -5.7}};
                                      std::printf(" (%.1f / %.1f / %.1f)\n                  INWARD, the ball's |y| change med by its |y| at the start 0-10 / 10-20 / 20+ m: carry", rB[z][0], rB[z][1], rB[z][2]);
                                      for (int w = 0; w < 3; ++w) std::printf(" %+.1f (%+.1f)", md(S.in_c[z][w]), rC[z][w]); std::printf(" | pass");
                                      for (int w = 0; w < 3; ++w) std::printf(" %+.1f (%+.1f)", md(S.in_p[z][w]), rPa[z][w]); } }
                            }
                            {   // §8.220 WIDTH BY THE BALL
                                static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                std::printf("\n          WIDTH BY THE BALL (spell frames, the side on the ball): each role's m off the centre line med, by the ball's m off it 0-8 / 8-16 / 16-24 / 24+");
                                for (int r = 0; r < 6; ++r) { std::printf("\n            %-5s", rn[r]); for (int b = 0; b < 4; ++b) std::printf(" %.1f", md(S.ay_yb[b][r])); }
                            }
                            {   // §8.221 ROLE WIDTH, real DFL benchmarks_tracking_rolewidth.py
                                static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                static const double rPc[6][8] = {{1.0, 2.1, 3.3, 4.7, 5.8, 6.4, 7.7, 9.1}, {0.5, 1.8, 2.3, 3.3, 4.5, 5.0, 6.4, 8.2}, {0.0, 1.5, 4.2, 5.1, 5.9, 7.8, 9.8, 12.0}, {0}, {0.8, 2.8, 3.6, 4.2, 5.0, 5.9, 7.5, 7.9}, {0.5, 1.5, 1.9, 3.4, 4.6, 6.6, 7.1, 7.6}};
                                static const double rPg[6][8] = {{14.5, 12.9, 13.0, 13.9, 14.1, 15.3, 15.0, 17.4}, {45.8, 45.9, 45.9, 43.5, 43.6, 44.7, 41.3, 36.1}, {9.7, 9.7, 10.4, 10.8, 11.2, 10.5, 10.6, 11.5}, {0}, {29.7, 30.6, 30.7, 29.9, 32.4, 31.9, 32.2, 31.0}, {12.3, 11.7, 11.7, 13.3, 12.1, 11.6, 11.2, 12.5}};
                                static const double rLb[6][8] = {{0}, {0}, {53, 61, 63, 65, 67, 82, 89, 91}, {48, 58, 55, 64, 68, 72, 73, 77}, {47, 46, 49, 43, 51, 53, 62, 58}, {47, 57, 62, 64, 62, 67, 76, 78}};
                                static const double rLn[6][8] = {{0}, {0}, {8.0, 12.1, 10.8, 10.9, 9.8, 14.0, 13.9, 15.2}, {10.2, 10.4, 10.5, 10.6, 11.7, 11.7, 13.2, 14.6}, {15.1, 14.6, 15.5, 18.0, 12.8, 15.3, 16.4, 19.3}, {6.3, 7.1, 8.2, 9.0, 8.5, 8.7, 9.8, 10.3}};
                                static const double rLf[6][8] = {{0}, {0}, {-6.7, -5.0, -5.2, -7.1, -4.8, -3.7, -4.8, -4.7}, {-9.6, -8.6, -8.0, -5.3, -6.3, -5.4, -6.2, -5.1}, {-14.9, -12.0, -11.2, -12.9, -9.8, -8.3, -5.7, -6.2}, {-5.9, -5.7, -4.3, -4.4, -3.5, -3.1, -4.0, -3.1}};
                                static const double rLk[6][2] = {{0, 0}, {100, 18.3}, {97, 7.9}, {95, 9.8}, {95, 13.9}, {95, 6.0}};
                                auto mn = [](const std::vector<double>& v) { double t = 0; for (double x : v) t += x; return v.empty() ? 0.0 : t / v.size(); };
                                std::printf("\n          ROLE WIDTH (spell frames, the side on the ball, carrier out; s = m toward the ball's side; real DFL benchmarks_tracking_rolewidth.py in brackets), by the ball's m off the centre line 0-4 / 4-8 / … / 24-28 / 28+");
                                for (int r = 0; r < 6; ++r) { std::size_t np = 0, nl = 0; for (int b = 0; b < 8; ++b) { np += S.rw_pc[b][r].size(); nl += S.rw_ln[b][r]; }
                                    if (np > 200) { std::printf("\n            %-5s PAIR centre s mean", rn[r]); for (int b = 0; b < 8; ++b) std::printf(" %+.1f (%+.1f)", mn(S.rw_pc[b][r]), rPc[r][b]);
                                        std::printf("\n                  gap med          "); for (int b = 0; b < 8; ++b) std::printf(" %.1f (%.1f)", md(S.rw_pg[b][r]), rPg[r][b]); }
                                    if (nl > 200) { std::printf("\n            %-5s LONE ball side %%  ", rn[r]); for (int b = 0; b < 8; ++b) std::printf(" %.0f (%.0f)", 100.0 * S.rw_lb[b][r] / std::max(1L, S.rw_ln[b][r]), rLb[r][b]);
                                        std::printf("\n                  ball side s med  "); for (int b = 0; b < 8; ++b) std::printf(" %+.1f (%+.1f)", md(S.rw_lnr[b][r]), rLn[r][b]);
                                        std::printf("\n                  far side s med   "); for (int b = 0; b < 8; ++b) std::printf(" %+.1f (%+.1f)", md(S.rw_lfr[b][r]), rLf[r][b]);
                                        std::printf("\n                  ball within 8 m: one side the whole spell %.0f%% (%.0f) of %ld, |y| med %.1f (%.1f)", 100.0 * S.rw_lsk[r] / std::max(1L, S.rw_lsp[r]), rLk[r][0], S.rw_lsp[r], md(S.rw_lcy[r]), rLk[r][1]); } }
                            }
                            {   // §8.226 WING MATES, real DFL benchmarks_tracking_wingmates.py
                                static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"}; static const char* bn[3] = {"0-18", "18-35", "35-52"};
                                static const double rK[3][4] = {{61, 28, 9, 1}, {38, 43, 15, 4}, {38, 41, 16, 4}};
                                static const double rR[3][6] = {{0.01, 0.12, 0.08, 0.05, 0.18, 0.06}, {0.04, 0.18, 0.18, 0.06, 0.29, 0.10}, {0.08, 0.19, 0.21, 0.06, 0.23, 0.10}};
                                static const double rC[3][6] = {{2, 25, 10, 7, 42, 14}, {4, 25, 16, 8, 34, 13}, {10, 29, 22, 6, 22, 9}};
                                static const double rA[3][2] = {{-0.5, 0.3}, {1.5, 0.5}, {0.9, 0.5}};
                                static const double rRA[3][6][2] = {{{0, 0}, {-2.2, -3.5}, {-1.3, 5.3}, {1.0, 3.4}, {-0.2, -0.1}, {0.2, 2.2}},
                                                                    {{-6.5, 3.3}, {-0.2, -2.1}, {-0.7, 2.6}, {2.5, 5.0}, {3.5, -1.6}, {4.2, 2.6}},
                                                                    {{-6.6, 3.6}, {-1.7, -3.6}, {-0.8, 3.9}, {2.8, 2.6}, {4.4, -2.3}, {4.4, 3.2}}};
                                std::printf("\n          WING MATES (spell frames, the ball wide |y| 20.16+; the side on it's men in the ball's own zone; real DFL benchmarks_tracking_wingmates.py in brackets):");
                                for (int b = 0; b < 3; ++b) { const double f = std::max(1L, S.wm_f[b]); double tot = 0; for (int r = 0; r < 6; ++r) tot += S.wm_r[b][r];
                                    std::printf("\n            ball %-5s wide %.1f spell frames a team-match | there 0/1/2/3+ %%", bn[b], S.wm_f[b] / tmn); for (int k = 0; k < 4; ++k) std::printf(" %.0f (%.0f)", 100 * S.wm_k[b][k] / f, rK[b][k]);
                                    std::printf(" | mean %.2f (%.2f):", tot / f, rR[b][0] + rR[b][1] + rR[b][2] + rR[b][3] + rR[b][4] + rR[b][5]); for (int r = 0; r < 6; ++r) std::printf(" %s %.2f (%.2f)", rn[r], S.wm_r[b][r] / f, rR[b][r]);
                                    std::printf("\n              on the ball:"); for (int r = 0; r < 6; ++r) std::printf(" %s %.0f%% (%.0f)", rn[r], 100 * S.wm_car[b][r] / f, rC[b][r]);
                                    std::printf(" | from the ball AHEAD / IN med %+.1f (%+.1f) / %+.1f (%+.1f) m;", md(S.wm_ah[b]), rA[b][0], md(S.wm_in[b]), rA[b][1]);
                                    for (int r = 0; r < 6; ++r) if (S.wm_rah[b][r].size() >= 30) std::printf(" %s %+.1f %+.1f (%+.1f %+.1f)", rn[r], md(S.wm_rah[b][r]), md(S.wm_rin[b][r]), rRA[b][r][0], rRA[b][r][1]); }
                            }
                            {   // §8.217 THE SLIDE, real DFL benchmarks_tracking_flight.py
                                static const double rS[4][6] = {{1.1, 1.1, 1.8, 1.4, 1.7, 1.1}, {3.6, 2.5, 5.6, 4.5, 4.2, 3.8}, {6.2, 4.6, 7.9, 7.5, 6.2, 6.2}, {9.3, 7.3, 11.6, 10.4, 9.2, 8.8}};
                                static const char* yn[4] = {"0-8", "8-16", "16-24", "24+"}; static const char* rn[6] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                                std::printf("\n          THE SLIDE (spell frames, the side on the ball; real DFL benchmarks_tracking_flight.py in brackets): each role's m toward the ball's side, mean, by the ball's m off the centre line");
                                for (int yb = 0; yb < 4; ++yb) { std::printf("\n            ball %-5s", yn[yb]); for (int r = 0; r < 6; ++r) std::printf("  %s %+.1f (%+.1f)", rn[r], S.sl_s2[yb][r] / std::max(1L, S.sl_n2[yb][r]), rS[yb][r]); }
                            }
                            {   // §8.203 ON THE BALL by band, real DFL benchmarks_tracking_shut.py
                                static const double rZ[5] = {27.1, 58.4, 85.2, 112.9, 120.0}, rZo[5][4] = {{26.1, 38.7, 21.6, 13.7}, {12.6, 27.8, 27.8, 31.9}, {7.0, 19.9, 29.3, 43.7}, {5.0, 20.5, 33.5, 40.9}, {4.8, 23.6, 31.6, 40.1}}, rZe[5][3] = {{34.7, 35.5, 29.7}, {51.7, 30.3, 18.0}, {69.0, 20.2, 10.8}, {74.7, 17.4, 7.8}, {69.0, 19.8, 11.1}};
                                static const char* bz2[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                                std::printf("\n          ON THE BALL by the ball's m off the line he attacks: spells a team-match (real) | options 0 / 1 / 2 / 3+ %% (real) | next on it mate / theirs / dead %% (real):");
                                for (int q = 0; q < 5; ++q) { const double n = std::max(1L, S.ob_z[q]);
                                    std::printf("\n            %-5s %.1f (%.1f) | %.1f / %.1f / %.1f / %.1f (%.1f / %.1f / %.1f / %.1f) | %.1f / %.1f / %.1f (%.1f / %.1f / %.1f)", bz2[q], S.ob_z[q] / tmn, rZ[q],
                                                100 * S.ob_zo[q][0] / n, 100 * S.ob_zo[q][1] / n, 100 * S.ob_zo[q][2] / n, 100 * S.ob_zo[q][3] / n, rZo[q][0], rZo[q][1], rZo[q][2], rZo[q][3],
                                                100 * S.ob_ze[q][0] / n, 100 * S.ob_ze[q][1] / n, 100 * S.ob_ze[q][2] / n, rZe[q][0], rZe[q][1], rZe[q][2]); }
                            }
                            {   // §8.202 real DFL benchmarks_tracking_shut.py
                                static const double rS[4] = {7.9, 23.6, 30.4, 38.1}, rD[4] = {1.2, 1.2, 1.0, 0.8}, rC[4] = {3.0, 2.7, 2.6, 2.3}, rE[4][3] = {{49.4, 29.7, 20.9}, {66.3, 21.2, 12.5}, {69.9, 19.9, 10.2}, {65.6, 22.1, 12.3}};
                                long tn = 0; for (int q = 0; q < 4; ++q) tn += S.ob_n[q];
                                std::printf("\n          ON THE BALL (outfielder nearest within 1.5 m, 2+ frames; real DFL benchmarks_tracking_shut.py) %.1f spells a team-match (403.6), by crude-race options at the start 0/1/2/3+: share %% (real) | on the ball s med (real) | carry m med (real) | next on it mate / theirs / dead %% (real) | options at the end med:", tn / tmn);
                                for (int q = 0; q < 4; ++q) if (S.ob_n[q]) { const double n = S.ob_n[q];
                                    std::printf("\n            %d%s %.1f (%.1f) | %.1f (%.1f) | %.1f (%.1f) | %.1f / %.1f / %.1f (%.1f / %.1f / %.1f) | %.0f", q, q == 3 ? "+" : " ", 100.0 * n / std::max(1L, tn), rS[q], md(S.ob_d[q]), rD[q], md(S.ob_c[q]), rC[q],
                                                100.0 * S.ob_e[q][0] / n, 100.0 * S.ob_e[q][1] / n, 100.0 * S.ob_e[q][2] / n, rE[q][0], rE[q][1], rE[q][2], md(S.ob_o1[q])); }
                            }
                            std::printf("\n          CONTROL SPELLS (a man nearest within 1.5 m, ball under 1.5 m, two 5 Hz frames running): changes %.1f a team-match (80.8), by the losing spell's age <3 / 3-6 / 6+ s %.1f / %.1f / %.1f (21.4 / 14.5 / 44.9); wins (loser 1 s+) %.1f (73.1), given back by 3 s %.1f%% (18.9)",
                                        cl / tmn, S.ct_loss[0] / tmn, S.ct_loss[1] / tmn, S.ct_loss[2] / tmn, S.ct_win / tmn, 100.0 * S.ct_back / std::max(1L, S.ct_win));
                            std::printf("\n          spells 1 s+, by the loser's nearest 1 s on: share %% (real) | given back %% (real):");
                            for (int i = 0; i < 5; ++i) if (S.rw_n1[i]) std::printf(" %s %.1f (%.1f) | %.1f (%.1f);", bn[i], 100.0 * S.rw_n1[i] / std::max(1L, n1), rS1[i], 100.0 * S.rw_b1[i] / S.rw_n1[i], rB1[i]);
                        }
                    }
                    {   // §8.174
                        auto mdh = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                        static const char* zn3[3] = {"0-35", "35-70", "70+"}; static const double rn[3] = {3.3, 26.3, 29.3}, rc[3] = {57.0, 46.0, 36.0}, rl[3] = {22.7, 36.2, 37.8}, rd[3] = {4.2, 16.2, 11.7};
                        std::printf("\n        HIGH PASSES, open play, crosses out (benchmarks_statsbomb_highpass.py, real PL 15/16 in brackets), by the aim's m off the passer's own goal: a team-match | completed %% | length med | aerial duel at it within 5 s %% (on completed %%)");
                        for (int z = 0; z < 3; ++z) if (S.hp_n[z]) std::printf("\n          %-5s %5.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) (%4.1f)", zn3[z], S.hp_n[z] / tmn, rn[z], 100.0 * S.hp_ok[z] / S.hp_n[z], rc[z], mdh(S.hp_len[z]), rl[z], 100.0 * S.hp_du[z] / S.hp_n[z], rd[z], 100.0 * S.hp_duc[z] / std::max(1L, S.hp_ok[z]));
                        {   // §8.185 LOFT FLIGHT v benchmarks_tracking_loft.py
                            static const char* rf[5] = {"5.9 | 5.6 | 2.52 | 2.88", "8.9 | 5.9 | 2.24 | 2.48", "16.7 | 5.8 | 2.20 | 2.48", "11.1 | 7.3 | 2.64 | 2.92", "12.6 | 9.9 | 3.28 | 3.60"};
                            static const char* bn[5] = {"10-20", "20-30", "30-40", "40-50", "50-70"};
                            { static const char* lb5[5] = {"10-20", "20-30", "30-40", "40-50", "50-70"};
                              std::printf("\n        LOFT BY WHAT (a team-match, by carry; pass / clearance / keeper / cross / other kick / header-deflection-touch):");
                              for (int q = 0; q < 5; ++q) { std::printf(" %s", lb5[q]); for (int w = 0; w < 6; ++w) std::printf(" %.1f", S.lfw_n[q][w] / tmn); std::printf(";"); } }
                            std::printf("\n        LOFT FLIGHT (rose past 4 m, in play; benchmarks_tracking_loft.py, real DFL in brackets), by carry m: a team-match | launch deg med | peak m med | down through 2.4 m s med | landing s med | launch m/s med  (real: a team-match | peak | down | landing)");
                            for (int q = 0; q < 5; ++q) if (S.lf_n[q]) std::printf("\n          %s %5.1f | %4.1f | %4.1f | %4.2f | %4.2f | %4.1f  (%s)", bn[q], S.lf_n[q] / tmn, mdh(S.lf_ang[q]), mdh(S.lf_pk[q]), mdh(S.lf_dn[q]), mdh(S.lf_ld[q]), mdh(S.lf_v[q]), rf[q]);
                            {   // §8.259 CHIP HEIGHT
                                static const char* cb[6] = {" 5-10", "10-20", "20-30", "30-40", "40-50", "50-70"};
                                static const char* cr[6] = {"17.6 | 51.0 / 31.6 / 11.3 /  6.1 | 2.48 | 1.36", "17.4 | 27.0 / 39.3 / 18.0 / 15.6 | 3.24 | 1.68",
                                                            "17.9 | 15.1 / 35.1 / 26.3 / 23.5 | 3.99 | 1.92", "19.0 |  0.4 / 11.7 / 48.5 / 39.5 | 5.45 | 2.36",
                                                            "11.6 |  0.0 /  4.3 / 25.9 / 69.8 | 7.07 | 2.84", "12.6 |  0.0 /  0.0 /  2.8 / 97.2 | 9.94 | 3.56"};
                                std::printf("\n        CHIP HEIGHT (every flight past 1.8 m, in play; benchmarks_tracking_chip.py, real DFL in brackets), by carry m: a team-match | peak 1.8-2.5 / 2.5-4 / 4-6 / 6+ m %% | peak med | landing s med | §8.261 peak / (g t^2 / 8) med");
                                for (int q = 0; q < 6; ++q) if (S.ch_n[q]) { const double n = S.ch_n[q];
                                    std::printf("\n          %s %5.1f | %4.1f / %4.1f / %4.1f / %4.1f | %4.2f | %4.2f  (%s)", cb[q], n / tmn, 100 * S.ch_p[q][0] / n, 100 * S.ch_p[q][1] / n, 100 * S.ch_p[q][2] / n, 100 * S.ch_p[q][3] / n, mdh(S.ch_pk[q]), mdh(S.ch_ld[q]), cr[q]); std::printf(" | %4.2f", mdh(S.ch_hr[q])); }
                            }
                        }
                        {   // §8.185 HIGH OUTCOME v benchmarks_statsbomb_highpass.py
                            static const char* ro[3] = {"57.0 / 17.6 / 0.0 / 6.4 / 19.0 / 0.0 / 0.0", "46.0 / 5.1 / 0.7 / 26.8 / 21.5 / 0.0 / 0.0", "36.0 / 7.3 / 2.0 / 26.5 / 26.8 / 1.4 / 0.0"};
                            std::printf("\n        HIGH OUTCOME (%% of the zone's high passes; real StatsBomb PL 15/16 in brackets): completed / out / offside / lost: in the air / on the ground / their keeper / no touch in 5 s");
                            for (int z = 0; z < 3; ++z) { long t = 0; for (int q = 0; q < 7; ++q) t += S.hp_oc[z][q]; const double n = static_cast<double>(std::max(1L, t));
                                std::printf("\n          %-5s", zn3[z]); for (int q = 0; q < 7; ++q) std::printf(" %4.1f", 100 * S.hp_oc[z][q] / n); std::printf("  (%s)", ro[z]); }
                        }
                        static const double rh[3][6] = {{5.5, 5.2, 14.3, 53.9, 90.2, 97.9}, {5.3, 5.4, 12.3, 41.9, 77.5, 92.7}, {5.5, 7.4, 21.4, 46.2, 74.4, 87.4}};
                        static const double rhc[3][6] = {{35, 49, 45, 42, 35, 28}, {50, 51, 46, 47, 49, 40}, {33, 38, 39, 55, 67, 64}};
                        std::printf("\n        PASS PICK (benchmarks_tracking_passpick.py, DFL): passer m off own goal | the man it is for, his zone at the kick holding 2+ mates: share of passes, he is the nearest %% (even), his m v the zone's mean, wide to wide with both flanks held own flank %%");
                        {   static const double rk[3] = {81, 71, 69}, rn[3] = {49.5, 61.8, 62.4}, rf[3] = {94.6, 96.7, 100.0};
                            static const char* nm[3] = {"0-35", "35-70", "70+"};
                            for (int ob = 0; ob < 3; ++ob) { const long kk = std::max(1L, S.pk_k[ob]);
                                std::printf("\n          %-5s 2+ %3.0f%% (%2.0f), nearest %4.1f%% (%4.1f) even %4.1f, %4.1f m v %4.1f, own flank %4.1f%% of %ld (%5.1f)", nm[ob], 100.0 * S.pk_k[ob] / std::max(1L, S.pk_n[ob]), rk[ob],
                                            100.0 * S.pk_near[ob] / kk, rn[ob], 100.0 * S.pk_even[ob] / kk, S.pk_drc[ob] / kk, S.pk_dm[ob] / kk, 100.0 * S.pk_same[ob] / std::max(1L, S.pk_w2[ob]), S.pk_w2[ob], rf[ob]); } }
                        {   // §8.184 MARKED PICK v benchmarks_tracking_passpick.py (DFL, completed passes naming a Recipient)
                            static const char* real[3] = {"5 / 10 / 10 / 18 / 56 | 3 / 5 / 5 / 12 / 75", "9 / 15 / 16 / 25 / 35 | 7 / 12 / 13 / 25 / 43", "20 / 26 / 18 / 20 / 17 | 16 / 24 / 18 / 22 / 19"};
                            static const char* nm[3] = {"0-35", "35-70", "70+"};
                            std::printf("\n        MARKED PICK (his zone holding 2+ mates; each mate by his nearest opponent 0-2 / 2-3.5 / 3.5-5 / 5-8 / 8+ m; real DFL completed passes in brackets), by the receiver's m off own goal: mates %% | receivers %%, completed passes || all passes");
                            for (int rb = 0; rb < 3; ++rb) {
                                std::printf("\n          %-5s", nm[rb]);
                                for (int g = 1; g >= 0; --g) {
                                    long ta = 0; for (int q = 0; q < 5; ++q) ta += S.mp_av[g][rb][q];
                                    const double n = static_cast<double>(std::max(1L, S.mp_n[g][rb])), a = static_cast<double>(std::max(1L, ta));
                                    std::printf(" %s", g ? "" : "||");
                                    for (int q = 0; q < 5; ++q) std::printf(" %.0f", 100 * S.mp_av[g][rb][q] / a);
                                    std::printf(" |"); for (int q = 0; q < 5; ++q) std::printf(" %.0f", 100 * S.mp_pk[g][rb][q] / n);
                                }
                                std::printf("  (%s)", real[rb]);
                            }
                        }
                        std::printf("\n        HIGH BY LENGTH (benchmarks_statsbomb_highpass.py --length): origin m off own goal | by the pass's length 0-10/10-20/20-30/30-40/40-50/50+: a team-match, high %% (real), high completed %% (real) / ground completed %%");
                        for (int oz = 0; oz < 3; ++oz) {
                            std::printf("\n          %-5s", zn3[oz]);
                            for (int lb = 0; lb < 6; ++lb) { const long nn = S.hl_n[oz][lb], hh = S.hl_h[oz][lb]; std::printf(" [%4.1f %4.1f%% (%4.1f) %3.0f (%2.0f)/%3.0f]", nn / tmn, 100.0 * hh / std::max(1L, nn), rh[oz][lb], 100.0 * S.hl_hc[oz][lb] / std::max(1L, hh), rhc[oz][lb], 100.0 * S.hl_gc[oz][lb] / std::max(1L, nn - hh)); }
                        }
                    }
                    {   // §8.176
                        std::printf("\n        HIGH BY DIRECTION (benchmarks_statsbomb_highpass.py --dir): origin m off own goal, forward (within 60 deg) / lateral / back | by length 0-10/10-20/20-30/30-40/40-50/50+: a team-match (real), high %% (real)");
                        static const double rn[3][3][6] = {{{6.4, 14.6, 8.3, 5.6, 6.0, 9.4}, {3.3, 8.8, 6.9, 2.0, 0.4, 0.1}, {2.5, 4.0, 2.8, 0.5, 0.0, 0.0}},
                                                           {{18.5, 35.5, 14.1, 7.6, 4.9, 2.8}, {16.1, 31.8, 16.2, 5.2, 1.7, 0.6}, {15.0, 20.6, 5.3, 1.7, 0.3, 0.0}},
                                                           {{11.8, 13.4, 4.2, 0.9, 0.2, 0.0}, {13.8, 13.5, 3.5, 1.0, 0.4, 0.1}, {11.9, 10.5, 1.4, 0.2, 0.0, 0.0}}};
                        static const double rp[3][3][6] = {{{7.8, 7.8, 27.6, 72.9, 93.1, 98.2}, {3.6, 2.4, 3.6, 12.2, 47.3, 78.6}, {2.1, 1.9, 1.1, 4.4, 4.4, 4.4}},
                                                           {{8.5, 9.2, 24.9, 64.3, 84.0, 93.7}, {3.6, 3.0, 4.0, 20.6, 69.2, 89.6}, {3.2, 2.4, 4.0, 7.8, 21.0, 21.0}},
                                                           {{7.6, 10.7, 31.3, 62.5, 88.1, 88.1}, {6.2, 8.1, 16.3, 38.6, 73.7, 89.2}, {2.5, 2.4, 4.9, 14.3, 36.1, 36.1}}};
                        static const char* zd[3] = {"0-35", "35-70", "70+"}; static const char* dn[3] = {"fwd", "lat", "back"};
                        for (int oz = 0; oz < 3; ++oz) for (int d = 0; d < 3; ++d) {
                            std::printf("\n          %-5s %-4s", zd[oz], dn[d]);
                            for (int lb = 0; lb < 6; ++lb) { const long nn = S.hd_n[oz][d][lb];
                                std::printf(" [%4.1f (%4.1f) %4.1f%% (%4.1f)]", nn / tmn, rn[oz][d][lb], 100.0 * S.hd_h[oz][d][lb] / std::max(1L, nn), rp[oz][d][lb]); }
                        }
                    }
                    {   // §8.177
                        static const double rk[10] = {0.25, 1.43, 2.63, 2.20, 0.94, 0.23, 0.07, 0.01, 0.01, 0.00}, rl[10] = {16.1, 17.9, 22.2, 28.3, 34.0, 38.5, 41.1, 22.3, 17.8, 11.0};
                        std::printf("\n        TO OUR KEEPER (open-play passes, crosses out; real StatsBomb PL 15/16 in brackets), passer 10 m bins off his own goal: a team-match | share of the bin's passes %% | length med | high %% | completed %%");
                        static const double rs[10] = {5.42, 12.07, 9.83, 4.81, 1.54, 0.42, 0.12, 0.03, 0.02, 0.02};
                        for (int b = 0; b < 8; ++b) std::printf("\n          %2d-%-3d %5.2f (%4.2f) | %5.2f (%5.2f) | %4.1f (%4.1f) | %4.1f | %5.1f", b * 10, b * 10 + 10, S.gp_k[b] / tmn, rk[b], 100.0 * S.gp_k[b] / std::max(1L, S.gp_n[b]), rs[b], [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; }(S.gp_len[b]), rl[b], 100.0 * S.gp_h[b] / std::max(1L, S.gp_k[b]), 100.0 * S.gp_ok[b] / std::max(1L, S.gp_k[b]));
                    }
                    {   // §8.181 FIRST TOUCH v benchmarks_tracking_firsttouch.py (DFL controlled first touches)
                        auto qf = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<std::size_t>(v.size() * p))]; };
                        std::printf("\n        FIRST TOUCH (controlled: a free ground ball 3 m/s+ made his, off the touch < 0.7 x; real DFL in brackets): %.1f a team-match (146.8) | off-touch / incoming p25 %.2f med %.2f p75 %.2f (0.20 / 0.33 / 0.48) | gap 0.5 s p25 %.2f med %.2f p90 %.2f (0.59 / 0.81 / 1.51) | gap 1 s med %.2f (0.94) | kept 1 s %.1f%% (72.3)",
                                    S.ft_n / tmn, qf(S.ft_r, .25), qf(S.ft_r, .5), qf(S.ft_r, .75), qf(S.ft_g5, .25), qf(S.ft_g5, .5), qf(S.ft_g5, .9), qf(S.ft_g10, .5), 100.0 * S.ft_kept / std::max(1L, S.ft_n));
                        const double pn = static_cast<double>(std::max(1L, S.pt_n));
                        std::printf("\n        PRESSED TOUCH (controlled, an opponent inside 3 m at the touch; real DFL in brackets): %.1f a team-match (10.0) | touch toward / across / away / still %.0f / %.0f / %.0f / %.0f%% (14 / 27 / 56 / 2) | 0.5 s on: ball nearer him than the receiver %.0f%% (19) | his gap to it med %.2f (2.16)",
                                    S.pt_n / tmn, 100 * S.pt_rel[0] / pn, 100 * S.pt_rel[1] / pn, 100 * S.pt_rel[2] / pn, 100 * S.pt_rel[3] / pn, 100 * S.pt_near / pn, qf(S.pt_q5, .5));
                        // §8.183 RECEIVER SPACE v benchmarks_tracking_firsttouch.py (DFL): his nearest opponent at the touch / release
                        static const char* rs_rl[2] = {"6 / 11 / 15 / 22 / 46 med 7.42 | release 3 / 6 / 9 / 19 / 64 med 10.20 | closed 2.21 m over 1.28 s | 27", "2 / 4 / 10 / 23 / 60 med 9.25 | release 1 / 2 / 5 / 15 / 77 med 11.94 | closed 2.32 m over 1.28 s | 26"};
                        static const double rs_rn[2] = {251.3, 146.8};
                        for (int g = 0; g < 2; ++g) {
                            const auto& T = S.rs_t[g]; const auto& R = S.rs_r[g]; const double n = static_cast<double>(std::max<std::size_t>(1, T.size()));
                            auto bins = [&](const std::vector<double>& v) { static char b[64]; double c[5] = {}; for (double x : v) ++c[x < 1.5 ? 0 : x < 3 ? 1 : x < 5 ? 2 : x < 8 ? 3 : 4]; std::snprintf(b, sizeof b, "%.0f / %.0f / %.0f / %.0f / %.0f", 100 * c[0] / n, 100 * c[1] / n, 100 * c[2] / n, 100 * c[3] / n, 100 * c[4] / n); return std::string(b); };
                            std::printf("\n        RECEIVER SPACE %s (a free ground ball 0.4 s+, 3 m/s+, reaching a man; real DFL in brackets): %.1f a team-match (%.1f) | nearest opp at the touch %% 0-1.5/1.5-3/3-5/5-8/8+ %s med %.2f | release %s med %.2f | closed %.2f m over %.2f s | of those inside 3 m at the touch, 5 m+ at the release %.0f%%  (%s)",
                                        g ? "controlled" : "all", T.size() / tmn, rs_rn[g], bins(T).c_str(), qf(T, .5), bins(R).c_str(), qf(R, .5), qf(S.rs_c[g], .5), qf(S.rs_dt[g], .5), 100.0 * S.rs_far[g] / std::max(1L, S.rs_in3[g]), rs_rl[g]);
                            std::printf("\n          from a mate's pass %.1f a team-match, inside 3 m %.1f%% | other (theirs / loose) %.1f, inside 3 m %.1f%% | the man inside 3 m doing:", S.rs_kind[g][1] / tmn, 100.0 * S.rs_kin3[g][1] / std::max(1L, S.rs_kind[g][1]), S.rs_kind[g][0] / tmn, 100.0 * S.rs_kin3[g][0] / std::max(1L, S.rs_kind[g][0]));
                            for (int w = 0; w < ai::kWhyCount; ++w) if (S.rs_why[g][w] * 25 >= S.rs_in3[g]) std::printf(" %s %.0f%%;", ai::kWhyNames[w], 100.0 * S.rs_why[g][w] / std::max(1L, S.rs_in3[g]));
                            std::printf("\n          mate's pass by the ball's travel release->touch 0-10/10-20/20-30/30+ m: n %.1f / %.1f / %.1f / %.1f | inside 3 m at the touch %.0f / %.0f / %.0f / %.0f%% | at the release %.0f / %.0f / %.0f / %.0f%%  (%s)",
                                        S.rs_ln[g][0] / tmn, S.rs_ln[g][1] / tmn, S.rs_ln[g][2] / tmn, S.rs_ln[g][3] / tmn,
                                        100.0 * S.rs_lt3[g][0] / std::max(1L, S.rs_ln[g][0]), 100.0 * S.rs_lt3[g][1] / std::max(1L, S.rs_ln[g][1]), 100.0 * S.rs_lt3[g][2] / std::max(1L, S.rs_ln[g][2]), 100.0 * S.rs_lt3[g][3] / std::max(1L, S.rs_ln[g][3]),
                                        100.0 * S.rs_lr3[g][0] / std::max(1L, S.rs_ln[g][0]), 100.0 * S.rs_lr3[g][1] / std::max(1L, S.rs_ln[g][1]), 100.0 * S.rs_lr3[g][2] / std::max(1L, S.rs_ln[g][2]), 100.0 * S.rs_lr3[g][3] / std::max(1L, S.rs_ln[g][3]),
                                        g ? "32.9 / 70.6 / 28.4 / 2.2 | 10 / 5 / 2 / 0 | 4 / 1 / 1 / 0" : "69.9 / 103.0 / 41.1 / 4.9 | 24 / 10 / 5 / 1 | 12 / 4 / 2 / 3");
                            {   // §8.199 PASS PACE: real DFL benchmarks_tracking_firsttouch.py
                                static const char* rp[2][2] = {{"0.92 | 1.36 | 2.44 | 3.52 (n 19.6 / 10.7 / 1.6 / 0.4)", "0.92 | 1.36 | 1.88 | 2.80"}, {"0.76 | 1.24 | 2.28 | 2.88 (n 7.1 / 4.6 / 0.6 / 0.2)", "0.88 | 1.32 | 1.80 | 2.72"}};
                                static const char* rc[2] = {"-0.11 | -0.51 | -2.10 | -4.44", "0.01 | -0.43 | -1.76 | -2.38"};
                                std::printf("\n          COMES TO IT (mate's pass: receiver's m nearer the release spot at the touch than at the release) med by travel 0-10/10-20/20-30/30+:");
                                for (int b = 0; b < 4; ++b) std::printf(" %.2f", qf(S.pp_c[g][b], .5));
                                std::printf(" (%s)", rc[g]);
                                std::printf("\n          PASS PACE by travel 0-10/10-20/20-30/30+ m, s release->touch med: mate's pass");
                                for (int b = 0; b < 4; ++b) std::printf(" %.2f", qf(S.pp_t[g][1][b], .5));
                                std::printf(" (%s) || other, theirs or loose:", rp[g][1]);
                                for (int b = 0; b < 4; ++b) std::printf(" %.2f", qf(S.pp_t[g][0][b], .5));
                                std::printf(" (n %.1f / %.1f / %.1f / %.1f) (%s)", S.pp_t[g][0][0].size() / tmn, S.pp_t[g][0][1].size() / tmn, S.pp_t[g][0][2].size() / tmn, S.pp_t[g][0][3].size() / tmn, rp[g][0]);
                            }
                            {
                                long tn = 0; for (int b = 0; b < 4; ++b) tn += S.rs_sn[g][b];
                                std::printf("\n          mate's pass, the man nearest at the touch by his m at the release 0-5/5-10/10-15/15+: share");
                                for (int b = 0; b < 4; ++b) std::printf(" %.0f", 100.0 * S.rs_sn[g][b] / std::max(1L, tn));
                                std::printf("%% | closed med"); for (int b = 0; b < 4; ++b) std::printf(" %.2f", qf(S.rs_sc[g][b], .5));
                                std::printf(" m | inside 3 m at the touch"); for (int b = 0; b < 4; ++b) std::printf(" %.0f", 100.0 * S.rs_s3[g][b] / std::max(1L, S.rs_sn[g][b]));
                                std::printf("%%  (%s)", g ? "5 / 25 / 36 / 33 | 1.07 / 1.68 / 2.99 / 4.58 | 66 / 7 / 1 / 0" : "12 / 28 / 31 / 29 | 0.83 / 2.17 / 3.29 / 4.90 | 71 / 13 / 3 / 0");
                            }
                            if (g == 1) std::printf(" | by the receiver's m off own goal 0-35/35-70/70+: n %.1f / %.1f / %.1f, inside 3 m %.0f / %.0f / %.0f%%", S.rs_zn[0] / tmn, S.rs_zn[1] / tmn, S.rs_zn[2] / tmn, 100.0 * S.rs_z3[0] / std::max(1L, S.rs_zn[0]), 100.0 * S.rs_z3[1] / std::max(1L, S.rs_zn[1]), 100.0 * S.rs_z3[2] / std::max(1L, S.rs_zn[2]));
                        }
                    }
                    {   // §8.180 KICK FOOT v benchmarks_statsbomb_foot.py (StatsBomb PL 15/16)
                        long nw = 0, ns = 0; for (int lb = 0; lb < 3; ++lb) { ns += S.kf_n[0][lb]; nw += S.kf_n[1][lb]; }
                        static const double rS[3] = {87.6, 86.3, 58.8}, rW[3] = {85.4, 85.2, 54.2};
                        std::printf("\n        KICK FOOT (open-play passes; real StatsBomb PL 15/16 in brackets): weak foot %.1f%% (13.8) | completed strong / weak by length 0-15 / 15-30 / 30+ m:", 100.0 * nw / std::max(1L, nw + ns));
                        for (int lb = 0; lb < 3; ++lb) std::printf(" %.1f / %.1f (%.1f / %.1f)", 100.0 * S.kf_ok[0][lb] / std::max(1L, S.kf_n[0][lb]), 100.0 * S.kf_ok[1][lb] / std::max(1L, S.kf_n[1][lb]), rS[lb], rW[lb]);
                        std::printf(" | short passes by set-up wait 0 / 1-3 / 4-8 / 9+ ticks: n %ld %ld %ld %ld completed %.1f %.1f %.1f %.1f", S.kw_n[0], S.kw_n[1], S.kw_n[2], S.kw_n[3],
                                    100.0 * S.kw_ok[0] / std::max(1L, S.kw_n[0]), 100.0 * S.kw_ok[1] / std::max(1L, S.kw_n[1]), 100.0 * S.kw_ok[2] / std::max(1L, S.kw_n[2]), 100.0 * S.kw_ok[3] / std::max(1L, S.kw_n[3]));
                        std::printf(" | waited for a plant %.0f a team-match, %.0f ms on average; given up (never in reach) %.1f", S.kf_wait / tmn, 1000.0 * S.kf_wt / std::max(1L, S.kf_wait) / 30.0, S.kf_cancel / tmn);
                    }
                    {   // §8.179 CARRY v benchmarks_tracking_carry.py (DFL 7 matches)
                        static const double rM[7] = {0.44, 0.52, 0.59, 0.63, 0.69, 0.76, 0.79}, rQ[7] = {0.03, 0.23, 0.35, 0.41, 0.49, 0.55, 0.60}, rN[7] = {0.93, 1.02, 1.06, 1.07, 1.13, 1.19, 1.24},
                                            rS[7] = {0.28, 0.27, 0.25, 0.24, 0.23, 0.20, 0.18}, rT[7] = {0.88, 0.96, 0.94, 0.90, 0.88, 0.93, 0.99}, rI[7] = {0.68, 0.76, 0.88, 0.88, 0.88, 0.88, 0.88}, rP[7] = {0.57, 0.62, 0.72, 0.79, 0.82, 0.88, 0.95};
                        auto qc = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<std::size_t>(v.size() * p))]; };
                        std::printf("\n        CARRY: lost to a heavy touch %.2f a team-match (StatsBomb PL 15/16 open-play losses by miscontrol 4.1), stolen off his feet %.2f (by a duel / dispossessed 8.0)", S.cr_lost / tmn, S.cr_steal / tmn);
                        std::printf("\n        CARRY (carrier 1 m/s+, ball on the ground; real DFL carries in brackets), by his speed m/s: ball ahead p25 / med / p90 m | side med m | touches/s | interval med s | farthest ahead between touches med m");
                        for (int bi = 0; bi < 7; ++bi) {
                            const double secs = S.cr_f[bi] / 30.0;
                            std::printf("\n          %d-%s  %5.2f / %5.2f / %5.2f (%4.2f / %4.2f / %4.2f) | %4.2f (%4.2f) | %4.2f (%4.2f) | %4.2f (%4.2f) | %4.2f (%4.2f)", bi + 1, bi == 6 ? "+ " : std::to_string(bi + 2).c_str(),
                                        qc(S.cr_ah[bi], .25), qc(S.cr_ah[bi], .5), qc(S.cr_ah[bi], .9), rQ[bi], rM[bi], rN[bi], qc(S.cr_sd[bi], .5), rS[bi],
                                        S.cr_t[bi] / std::max(1e-9, secs), rT[bi], qc(S.cr_iv[bi], .5), rI[bi], qc(S.cr_pk[bi], .5), rP[bi]);
                        }
                    }
                    {   // §8.178 BODY ENVELOPE v benchmarks_tracking_envelope.py (DFL 7 matches)
                        static const double rA[9][2] = {{2.6, 4.4}, {2.5, 4.2}, {3.0, 4.6}, {2.8, 4.1}, {2.7, 3.7}, {2.5, 3.2}, {2.1, 2.7}, {1.7, 2.4}, {0, 0}};
                        static const double rB[9][2] = {{2.9, 4.8}, {2.7, 4.7}, {3.2, 5.3}, {3.0, 5.1}, {3.2, 5.2}, {3.3, 5.1}, {3.2, 4.8}, {3.0, 4.7}, {0, 0}};
                        static const double rL[9][2] = {{2.5, 4.3}, {2.5, 4.2}, {3.3, 5.2}, {3.5, 5.4}, {3.9, 5.8}, {4.2, 5.9}, {4.3, 6.1}, {4.1, 5.8}, {0, 0}};
                        static const double rR[9] = {0.10, 0.39, 1.04, 2.04, 3.20, 4.71, 6.40, 9.05, 0}, rT[9] = {12.9, 32.0, 21.1, 17.9, 9.3, 4.2, 1.8, 0.6, 0.2};
                        auto qv = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<std::size_t>(v.size() * p))]; };
                        long tot = 0; for (long x : S.ev_n) tot += x;
                        std::printf("\n        BODY ENVELOPE (outfielders, in play; real DFL in brackets), by speed m/s: share of time %% | speeding up p95 / p99 | braking p95 / p99 | lateral p95 / p99 m/s2 | tightest turn radius p1 m");
                        for (int bnd = 0; bnd < 8; ++bnd)
                            std::printf("\n          %d-%d %5.1f (%4.1f) | %4.1f / %4.1f (%3.1f / %3.1f) | %4.1f / %4.1f (%3.1f / %3.1f) | %4.1f / %4.1f (%3.1f / %3.1f) | %5.2f (%5.2f)", bnd, bnd + 1,
                                        100.0 * S.ev_n[bnd] / std::max(1L, tot), rT[bnd], qv(S.ev_acc[bnd], .95), qv(S.ev_acc[bnd], .99), rA[bnd][0], rA[bnd][1],
                                        qv(S.ev_brk[bnd], .95), qv(S.ev_brk[bnd], .99), rB[bnd][0], rB[bnd][1], qv(S.ev_lat[bnd], .95), qv(S.ev_lat[bnd], .99), rL[bnd][0], rL[bnd][1], qv(S.ev_rad[bnd], .01), rR[bnd]);
                    }
                    std::printf("\n        HEADERS (benchmarks_statsbomb_aerial.py, real PL 15/16 in brackets): aerial duels a match %.1f (44.1), lone headers a match %.1f, headed clearances a team %.1f (16.1), headers at goal a team %.1f", S.aer_d / static_cast<double>(matches), S.aer_l / static_cast<double>(matches), S.aer_c / tmn, S.aer_g / tmn);
                    {
                        static const double rN[3] = {15.5, 41.8, 27.6}, rA[3] = {1.7, 1.8, 1.8}, rD[3] = {2.0, 1.6, 1.2}, rB[3] = {36.4, 39.3, 43.0}, rO[3] = {49.8, 56.8, 65.3}, rX[3] = {24.0, 19.3, 18.7}, rL[3] = {61.8, 71.6, 74.4};
                        static const char* hzn[3] = {"0-35", "35-70", "70+"};
                        auto md2 = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                        {   // §8.173 (benchmarks_tracking_marking.py)
                            static const double rM[2][3] = {{81.4, 125.9, 41.5}, {9.4, 30.7, 9.5}}, rR[2][3] = {{13.8, 8.3, 5.0}, {8.7, 4.7, 3.4}}, r2[2][3] = {{2.2, 4.5, 12.7}, {7.6, 15.1, 24.1}}, r35[2][3] = {{5.9, 13.6, 32.7}, {16.7, 35.3, 51.1}}, r5[2][3] = {{89.7, 75.6, 50.3}, {72.0, 47.2, 26.3}}, rP[2][3] = {{7.9, 5.7, 4.0}, {4.3, 4.4, 3.5}}, rLn[2][3] = {{18.4, 16.2, 12.9}, {17.3, 19.2, 15.0}},
                                                rAm[2][3] = {{7.9, 6.3, 4.1}, {5.3, 5.3, 3.6}}, rA2[2][3] = {{5.5, 6.7, 18.8}, {11.9, 10.2, 21.6}}, rA5[2][3] = {{72.3, 63.0, 39.0}, {51.8, 54.5, 32.5}};
                            std::printf("\n        RECEIVER'S MARKER AT THE KICK, completed open-play passes (benchmarks_tracking_marking.py, real DFL in brackets; high = peak 1.5 m+), by the receiver's m off the passer's own goal: a team-match | receiver's nearest opponent med | within 2 m %% | within 3.5 m %% | 5 m+ free %% | passer's nearest opponent med | length med");
                            for (int hi = 0; hi < 2; ++hi) for (int z = 0; z < 3; ++z) if (S.mk_n[hi][z]) {
                                const double n = S.mk_n[hi][z];
                                std::printf("\n          %s %-5s %5.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%3.1f) | %4.1f (%4.1f)", hi ? "high" : "flat", hzn[z], n / tmn, rM[hi][z], md2(S.mk_r[hi][z]), rR[hi][z],
                                            100 * S.mk_2[hi][z] / n, r2[hi][z], 100 * S.mk_35[hi][z] / n, r35[hi][z], 100 * S.mk_5[hi][z] / n, r5[hi][z], md2(S.mk_pa[hi][z]), rP[hi][z], md2(S.mk_len[hi][z]), rLn[hi][z]);
                                long a2 = 0, a5 = 0; for (double d : S.mk_al[hi][z]) { a2 += d < 2; a5 += d >= 5; }
                                const double na = std::max<std::size_t>(1, S.mk_al[hi][z].size());
                                std::printf(" || every mate in that zone then: med %4.1f (%3.1f), within 2 m %4.1f%% (%4.1f), 5 m+ %4.1f%% (%4.1f)", md2(S.mk_al[hi][z]), rAm[hi][z], 100 * a2 / na, rA2[hi][z], 100 * a5 / na, rA5[hi][z]);
                            }
                        }
                        {   // §8.173 (benchmarks_tracking_markers.py)
                            static const double rMd[2][4][2] = {{{2.5, 2.6}, {3.8, 4.6}, {4.4, 5.6}, {5.2, 7.4}}, {{2.6, 2.6}, {3.8, 4.5}, {4.7, 5.7}, {6.7, 8.7}}},
                                                rM2[2][4][2] = {{{39.0, 36.7}, {18.4, 13.3}, {14.1, 9.4}, {12.4, 5.9}}, {{34.1, 35.1}, {17.1, 13.7}, {11.4, 8.6}, {7.1, 4.0}}},
                                                rMg[2][4][2] = {{{72.7, 72.5}, {73.9, 71.0}, {70.6, 74.4}, {72.2, 75.7}}, {{74.7, 77.3}, {75.3, 71.6}, {73.3, 75.4}, {80.0, 78.7}}},
                                                rCd[3][5] = {{3.2, 3.9, 4.6, 5.0, 5.0}, {3.7, 4.3, 5.4, 5.8, 6.3}, {4.1, 4.5, 4.9, 5.2, 5.7}}, rC3[3][5] = {{46.7, 36.2, 28.7, 23.7, 25.5}, {40.0, 32.3, 21.7, 19.8, 18.5}, {33.9, 27.6, 23.4, 20.9, 19.3}};
                            static const char* mzn[4] = {"0-18", "18-35", "35-52", "52+"};
                            for (int s2 = 0; s2 < 2; ++s2) {
                                std::printf("\n        MARKING, EVERY FRAME %s (benchmarks_tracking_markers.py, real DFL in brackets): each attacker by his m off their goal, ball within 20 m of him || further: nearest defender med | within 2 m %% | goal-side %%", s2 ? "settled 6 s+" : "all");
                                for (int z = 0; z < 4; ++z) {
                                    std::printf("\n          %-5s", mzn[z]);
                                    for (int nb = 0; nb < 2; ++nb) { const double n = std::max(1L, S.mf_n[s2][z][nb]);
                                        std::printf("%s%4.1f (%3.1f) | %4.1f (%4.1f) | %4.1f (%4.1f)", nb ? "  ||  " : " ", md2(S.mf_d[s2][z][nb]), rMd[s2][z][nb], 100 * S.mf_2[s2][z][nb] / n, rM2[s2][z][nb], 100 * S.mf_gs[s2][z][nb] / n, rMg[s2][z][nb]); }
                                }
                            }
                            std::printf("\n        marked (G5.72): each attacker by his m off their goal: share with a marker %% | marker off him med | marker goal-side %%");
                            for (int z = 0; z < 4; ++z) std::printf(" || %s %4.1f%% %4.1f %4.1f%%", mzn[z], 100.0 * S.mf_mk[z] / std::max(1L, S.mf_all[z]), md2(S.mf_md[z]), 100.0 * S.mf_mgs[z] / std::max(1L, S.mf_mk[z]));
                            std::printf("\n        each CB / FB / DM by the ball's 18 m band off his own line: nearest attacker med | within 3 m %%");
                            static const char* rn3[3] = {"CB", "FB", "DM/CM"};
                            for (int r = 0; r < 3; ++r) { std::printf("\n          %-5s", rn3[r]);
                                for (int bb = 0; bb < 5; ++bb) { const double n = std::max(1L, S.mf_cn[r][bb]); std::printf(" %4.1f (%3.1f) %4.1f%% (%4.1f) |", md2(S.mf_cb[r][bb]), rCd[r][bb], 100 * S.mf_c3[r][bb] / n, rC3[r][bb]); } }
                        }
                        {   // §8.317 — real: benchmarks_tracking_longball.py (DFL, 7 matches, 120 balls)
                            static const double R[4][16] = {{5.64, 2.4, 1.9, 50.6, 34.2, 24.1, 70.9, 9.9, 9.7, 0.75, 0.80, 1.47, 1.95, 46.9, 16.1, 2.32}, {2.07, 4.1, 1.9, 51.7, 27.6, 31.0, 79.3, 13.8, 11.9, 0.41, 0.62, 1.17, 1.86, 61.0, 15.1, 2.80},
                                                            {0.86, 2.1, 1.5, 66.7, 41.7, 16.7, 75.0, 17.9, 15.2, 0.25, 0.17, 1.33, 1.92, 70.0, 22.9, 3.48}, {8.57, 2.6, 1.9, 52.5, 33.3, 25.0, 73.3, 12.0, 10.4, 0.62, 0.69, 1.38, 1.93, 53.2, 16.1, 2.56}};
                            static const char* bn[4] = {"30-40", "40-50", "50+", "all"};
                            static const char* RO[4] = {"5.3/9.3/16.3 | +3.7 (-2.8, +10.3), 46%, 15% | 4.2", "8.7/12.6/16.1 | +8.8 (+4.3, +13.5), 72%, 3% | 4.7", "11.3/16.9/20.7 | +15.9 (+9.5, +20.6), 83%, 8% | 1.4", "6.0/10.9/16.7 | +6.2 (-0.6, +13.2), 56%, 12% | 4.2"};
                            auto md = [](std::vector<double> a) { if (a.empty()) return -1.0; std::sort(a.begin(), a.end()); return a[a.size() / 2]; };
                            std::printf("\n        §8.317 LONG BALL FROM THE BACK (high, launched within 35 m of the kicker's goal in open play, outfield, 30 m+ to the drop; real DFL in brackets), by carry: a team-match | nearest of the kicker's side med | of the other side med | other side within 2 m %% | both %% | nobody within 3 m %% | other side touches it within 3 s %% | at the launch, off the drop: his man, their man | within 10 m of the drop at the launch ours / theirs, at the drop ours / theirs | drop m off the kicker's goal, |y| | flight s");
                            for (int i = 0; i < 4; ++i) { const double n = std::max(1L, S.lb_n[i]); const double* r = R[i];
                                std::printf("\n          %-6s %5.2f (%.2f) | %4.1f (%.1f) | %4.1f (%.1f) | %4.1f (%.1f) | %4.1f (%.1f) | %4.1f (%.1f) | %4.1f (%.1f) | %4.1f (%.1f), %4.1f (%.1f) | %.2f (%.2f) / %.2f (%.2f), %.2f (%.2f) / %.2f (%.2f) | %4.1f (%.1f), %4.1f (%.1f) | %.2f (%.2f)",
                                            bn[i], S.lb_n[i] / std::max(1.0, 2.0 * matches), r[0], md(S.lb_a[i]), r[1], md(S.lb_d[i]), r[2], 100.0 * S.lb_o2[i] / n, r[3], 100.0 * S.lb_both[i] / n, r[4], 100.0 * S.lb_none[i] / n, r[5], 100.0 * S.lb_lost[i] / n, r[6],
                                            md(S.lb_la[i]), r[7], md(S.lb_ld[i]), r[8], S.lb_c[i][0] / n, r[9], S.lb_c[i][1] / n, r[10], S.lb_c[i][2] / n, r[11], S.lb_c[i][3] / n, r[12], md(S.lb_own[i]), r[13], md(S.lb_ay[i]), r[14], md(S.lb_fl[i]), r[15]);
                                auto qq = [](std::vector<double> a, double f) { if (a.empty()) return -1.0; std::sort(a.begin(), a.end()); return a[std::min(a.size() - 1, static_cast<std::size_t>(f * a.size()))]; };
                                long f5 = 0, s5 = 0; for (double x : S.lb_ox[i]) { f5 += x >= 5; s5 += x <= -5; } const double no = std::max<std::size_t>(1, S.lb_ox[i].size());
                                std::printf("\n              the drop off the kicker's-side man nearest it at the launch: m p25/med/p75 %.1f/%.1f/%.1f | on toward their goal med %+.1f (p25 %+.1f, p75 %+.1f), 5 m+ beyond him %.0f%%, 5 m+ short %.0f%% | across med %.1f  (real %s)",
                                            qq(S.lb_od[i], .25), qq(S.lb_od[i], .5), qq(S.lb_od[i], .75), qq(S.lb_ox[i], .5), qq(S.lb_ox[i], .25), qq(S.lb_ox[i], .75), 100.0 * f5 / no, 100.0 * s5 / no, qq(S.lb_oy[i], .5), RO[i]); }
                        }
                        std::printf("\n        HIGH BALLS COMING DOWN through 2.4 m in open play (benchmarks_tracking_aerial.py, real DFL in brackets), by m off the kicker's own goal: a team-match | nearest of the kicker's side med | of the other side med | both within 2 m %% | other side within 2 m %% | nobody within 3 m %% | other side touches it within 3 s %%");
                        for (int z = 0; z < 3; ++z) if (S.hb_n[z]) {
                            const double n = S.hb_n[z];
                            std::printf("\n          %-5s %5.1f (%4.1f) | %4.1f (%3.1f) | %4.1f (%3.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f)", hzn[z], n / tmn, rN[z], md2(S.hb_a[z]), rA[z], md2(S.hb_d[z]), rD[z],
                                        100 * S.hb_both[z] / n, rB[z], 100 * S.hb_o2[z] / n, rO[z], 100 * S.hb_none[z] / n, rX[z], 100 * S.hb_lost[z] / n, rL[z]);
                            std::printf(" || what:"); for (int w = 0; w <= ai::kWhyCount; ++w) if (S.hb_why[z][w] * 100 >= 5 * n) std::printf(" %s %.0f%%", w < ai::kWhyCount ? ai::kWhyNames[w] : "header/deflection", 100 * S.hb_why[z][w] / n);
                            std::printf(", kicked from %.1f m off his goal", md2(S.hb_from[z]));
                            std::printf(" || their chaser then %4.1f%%, off the ball %4.1f m, his target off it %4.1f m, at %3.1f m/s", 100 * S.hb_c[z] / n, md2(S.hb_cd[z]), md2(S.hb_ct[z]), md2(S.hb_cv[z]));
                            std::printf("\n                 §8.174 the other side's nearest at the drop, by job: ");
                            for (int w = 0; w < ai::kWhyCount; ++w) if (S.hn_why[z][w] * 100 >= 3 * n) std::printf(" %s %.0f%% (%.1f m)", ai::kWhyNames[w], 100 * S.hn_why[z][w] / n, md2(S.hn_d[z][w]));
                            if (S.hm_n[z]) std::printf(" || the kicker's side's nearest marked %.0f%%, marker off him %.1f m", 100.0 * S.hm_on[z] / S.hm_n[z], md2(S.hm_d[z]));
                            {   // §8.185 AT THE LAUNCH v benchmarks_tracking_aerial.py
                                static const char* rl[3] = {"9.4 | 8.8 | 6.9 | 2.76 | 2.21", "8.4 | 8.3 | 7.1 | 3.04 | 1.92", "9.7 | 10.9 | 5.1 | 2.52 | 2.72"};
                                std::printf("\n                 §8.185 at the launch, the men nearest at the drop: defender off the drop med %.1f | attacker off it %.1f | defender off the attacker %.1f | flight %.2f s | defender closing %.2f m/s  (%s)",
                                            md2(S.hl_d[z]), md2(S.hl_a[z]), md2(S.hl_da[z]), md2(S.hl_t[z]), md2(S.hl_v[z]), rl[z]);
                                std::printf("\n                 §8.185 that defender through the flight, s since the launch: off the drop m / his target off it m / speed m/s / jobs");
                                if (S.hf_all[z]) std::printf(" — never chased it %.0f%%, began chasing at med %.2f s", 100.0 * S.hf_never[z] / S.hf_all[z], md2(S.hf_c0[z]));
                                if (S.wc_n[z]) {
                                    const double n2 = S.wc_n[z];
                                    std::printf("\n                 §8.258 who contests it 0.5 s in: the nearest at the drop %.0f%% / nobody %.0f%% (his job:", 100 * S.wc_me[z] / n2, 100 * S.wc_none[z] / n2);
                                    { static const char* kBj[5] = {"none", "contester", "chaser", "presser (flight)", "presser"}; for (int q = 0; q < 5; ++q) if (S.wc_nbj[z][q]) std::printf(" %s %.0f%%", kBj[q], 100.0 * S.wc_nbj[z][q] / std::max(1L, S.wc_none[z])); }
                                    std::printf("; our keeper the chaser %.0f%%, ours last on it at the drop %.0f%%", 100.0 * S.wc_kc[z] / std::max(1L, S.wc_none[z]), 100.0 * S.wc_ta[z] / std::max(1L, S.wc_none[z]));
                                    std::printf(") / another %.0f%% (his job then:", 100.0 * S.wc_od1[z].size() / n2);
                                    for (int w = 0; w <= ai::kWhyCount; ++w) if (S.wc_ow[z][w]) std::printf(" %s %.0f%%", w < ai::kWhyCount ? ai::kWhyNames[w] : "-", 100.0 * S.wc_ow[z][w] / S.wc_od1[z].size());
                                    std::printf("; at the drop:"); for (int w = 0; w <= ai::kWhyCount; ++w) if (S.wc_owd[z][w]) std::printf(" %s %.0f%%", w < ai::kWhyCount ? ai::kWhyNames[w] : "-", 100.0 * S.wc_owd[z][w] / S.wc_od1[z].size());
                                    std::printf("): he off the drop %.1f then, %.1f at it; the nearest %.1f then; the contest spot off the drop %.1f, off the nearest %.1f, off him %.1f",
                                                md2(S.wc_od1[z]), md2(S.wc_odn[z]), md2(S.wc_nd1[z]), md2(S.wc_ca[z]), md2(S.wc_cn[z]), md2(S.wc_cc[z]));
                                }
                                for (int bi = 0; bi < 8; ++bi) if (S.hf_n[z][bi]) {
                                    std::printf("\n                   %.1f-%s %5.1f / %5.1f / %4.1f |", bi * 0.5, bi == 7 ? "   " : (std::to_string(bi * 0.5 + 0.5).substr(0, 3)).c_str(), md2(S.hf_d[z][bi]), md2(S.hf_t[z][bi]), md2(S.hf_v[z][bi]));
                                    for (int w = 0; w <= ai::kWhyCount; ++w) if (S.hf_w[z][bi][w] * 100 >= 5 * S.hf_n[z][bi]) std::printf(" %s %.0f%%", w < ai::kWhyCount ? ai::kWhyNames[w] : "-", 100.0 * S.hf_w[z][bi][w] / S.hf_n[z][bi]);
                                    { static const char* kBj[5] = {"no block job", "contester", "chaser", "presser (flight)", "presser"}; std::printf(" | block:"); for (int q = 0; q < 5; ++q) if (S.hf_bj[z][bi][q]) std::printf(" %s %.0f%%", kBj[q], 100.0 * S.hf_bj[z][bi][q] / S.hf_n[z][bi]); }
                                    if (!S.hf_cv[z][bi].empty()) std::printf(" || chasing: off the drop %.1f, speed %.1f", md2(S.hf_cd[z][bi]), md2(S.hf_cv[z][bi]));
                                }
                            }
                        }
                    }
                    static const double rU[21] = {6.6, 9.6, 14.2, 16.8, 19.8, 22.9, 25.6, 28.9, 31.3, 34.0, 37.4, 40.4, 42.7, 45.1, 48.0, 49.9, 52.3, 54.2, 56.5, 57.8, 60.5};
                    std::printf("\n        its line in all possession frames, ball 5 m bins off its goal (real):");
                    for (int b5 = 0; b5 < 21; ++b5) if (S.tn_an[b5]) std::printf(" %d %.1f (%.1f);", b5 * 5, S.tn_as[b5] / S.tn_an[b5], rU[b5]);
                }
                static const char* zbn[4] = {"ball 0-35", "35-52", "52-70", "70+"};
                static const double rL[4] = {11.5, 25.2, 36.9, 50.5}, rA[4] = {12.1, 27.7, 41.0, 53.0};
                std::printf("\n     in the spell's first second, m off their goal, their line (real) / our front man (real):");
                for (int z = 0; z < 4; ++z) {
                    if (S.ft_L[z].empty()) continue;
                    std::vector<double> v = S.ft_L[z], w = S.ft_A[z];
                    std::sort(v.begin(), v.end()); std::sort(w.begin(), w.end());
                    std::printf(" %s %.1f (%.1f) / %.1f (%.1f);", zbn[z], v[v.size() / 2], rL[z], w[w.size() / 2], rA[z]);
                }
            }
            const double e = static_cast<double>(std::max<std::size_t>(1, S.fe_ten.size()));
            std::printf("\n     the engine's front JOB: changes %.1f a team-match, tenure %s s; old man on the ball %.0f%% / the pass's man %.0f%% / box runner %.0f%% / channel run %.0f%% / overtaken by a freed man %.0f%% / overtaken %.0f%%; new man's gap %s, moved on over 2 s %s m",
                        e / tm, a6, 100 * S.fe_why[0] / e, 100 * S.fe_why[1] / e, 100 * S.fe_why[2] / e, 100 * S.fe_why[3] / e, 100 * S.fe_why[4] / e, 100 * S.fe_why[5] / e, a7, a8);
        }
        if (S.is_n) {   // §8.156: the ball into space (G5.54), how it ends
            const double n = static_cast<double>(S.is_n);
            std::printf("\n   BALLS INTO SPACE (G5.54): %.1f a team-match; got by him %.0f%% / a mate %.0f%% / them %.0f%% / out %.0f%% / nobody %.0f%%; at the kick him %.1f m from the spot, their nearest %.1f m; his closest to the ball %.1f m after %.1f s, then %.1f m from the spot",
                        n / tm, 100 * S.is_got[0] / n, 100 * S.is_got[1] / n, 100 * S.is_got[2] / n, 100 * S.is_got[3] / n, 100 * S.is_got[4] / n, S.is_rd0 / n, S.is_od0 / n, S.is_best / std::max(1L, S.is_bn), S.is_t / std::max(1L, S.is_bn), S.is_spot / std::max(1L, S.is_bn));
        }
        {   // §8.160: mates by zone (not the man on the ball), by the ball's zone; real DFL benchmarks_tracking_zonemates.py
            static const char* bn[5] = {"0-18", "18-35", "35-52", "52-70", "70+"}; static const char* sd[3] = {"centre", "wide", "far wide"};
            std::printf("\n   MATES BY ZONE, by the ball's zone (mean, none %%):");
            for (int bz : {1, 3, 4, 6, 7}) if (S.zm_f[bz]) {
                std::printf("\n     ball %s %s:", bn[bz / 3], sd[bz % 3]);
                for (int z = 0; z < 15; ++z) if (S.zm_n[bz][z]) std::printf(" %s %s %.2f (%.0f%%);", bn[z / 3], sd[z % 3], static_cast<double>(S.zm_n[bz][z]) / S.zm_f[bz], 100.0 * S.zm_0[bz][z] / S.zm_f[bz]);
                static const char* rn[ai::kRoleCount] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
                const double f = static_cast<double>(S.zm_f[bz]);
                std::printf("\n       on the ball:"); for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %.0f%%", rn[r], 100 * S.zm_c[bz][r] / f);
                for (int z = 1; z < 15; z += 3)   // §8.190: ST / AM / WIDE share of their frames in each ball-side wide zone, and where
                    for (int r : {5, 3, 4}) {
                        const long n = S.zm_r[bz][z][r]; if (n < 0.02 * f) continue;
                        long tot = S.zm_c[bz][r]; for (int zz = 0; zz < 15; ++zz) tot += S.zm_r[bz][zz][r];
                        std::printf("\n       %s in %s %s: %.1f%% of his frames, m off their line %.1f, |y| %.1f", rn[r], bn[z / 3], sd[z % 3],
                                    100.0 * n / std::max(1L, tot), S.zm_tl[bz][z][r] / n, S.zm_ay[bz][z][r] / n);
                    }
                for (int z = 0; z < 15; ++z) if (S.zm_n[bz][z] >= 0.3 * f) {   // §8.189: who stands there
                    std::printf("\n       in %s %s by role:", bn[z / 3], sd[z % 3]);
                    for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %.2f", rn[r], S.zm_r[bz][z][r] / f);
                }
            }
        }
        {   // §8.155: real StatsBomb benchmarks_statsbomb_wide.py
            static const double kF[6] = {78, 11, 5, 4, 2, 0};
            static const char* kFn[6] = {"18-35 wide", "0-18 wide", "18-35 centre", "35+ wide", "0-18 centre", "35+ centre"};
            static const double kA[9] = {30.2, 16.9, 14.5, 13.3, 9.7, 7.0, 5.9, 2.2, 0}, kAo[9] = {24.7, 16.3, 10.2, 0, 8.0, 0, 2.4, 0, 0};
            static const char* kAn[9] = {"pass to 18-35 wide", "pass to 35+", "pass to 0-18 wide", "lost", "pass to 18-35 centre", "cross", "pass to 0-18 centre", "shot", "other"};
            long t = 0; for (long v : S.ws_from) t += v;
            {   // §8.227 HOLD BY ZONE, real StatsBomb PL 15/16 benchmarks_statsbomb_holdzone.py (free receipts)
                static const double rN[10] = {13.3, 14.6, 27.3, 33.0, 45.4, 41.7, 53.6, 34.9, 46.4, 18.7}, rT[10] = {0.1, 1.2, 0.9, 1.4, 1.0, 1.2, 1.2, 1.1, 1.3, 1.1}, rT9[10] = {2.2, 4.1, 3.1, 4.2, 3.3, 3.8, 3.6, 3.6, 4.3, 3.7};
                static const double r1[10] = {61.3, 27.5, 32.9, 21.0, 29.5, 25.4, 24.9, 25.3, 24.5, 26.5}, rD9[10] = {6.6, 10.4, 10.1, 13.9, 11.8, 13.2, 12.9, 12.0, 13.7, 12.6}, r10[10] = {4.2, 11.0, 10.3, 16.9, 13.2, 14.5, 15.0, 12.7, 15.9, 13.8};
                static const double rIn[10] = {-0.1, 4.2, 0.0, 4.4, -1.5, 2.8, -2.0, 1.4, -2.5, 0.2}, rFw[10] = {3.5, 3.2, 4.7, 5.9, 5.3, 6.4, 6.0, 6.6, 6.8, 7.2};
                static const char* zn[10] = {"0-18 centre", "0-18 wide", "18-35 centre", "18-35 wide", "35-52 centre", "35-52 wide", "52-70 centre", "52-70 wide", "70+ centre", "70+ wide"};
                auto q = [](std::vector<double> v, double p) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, static_cast<std::size_t>(p * v.size()))]; };
                std::printf("\n   HOLD BY ZONE (a mate's pass to his release, free = none of theirs within 2.5 m; real StatsBomb PL 15/16 free receipts, benchmarks_statsbomb_holdzone.py): receipts a team-match | on the ball s med / p90, one-touch %% | let go m from the receipt p90, 10 m+ %% | of 5 m+ in / forward m med; pressed %%");
                for (int z = 0; z < 10; ++z) { const auto& t = S.hz_t[z][0]; const auto& d = S.hz_d[z][0]; if (t.empty()) continue; long one = 0, ten = 0; for (double x : t) one += x < 0.3; for (double x : d) ten += x >= 10;
                    std::printf("\n     %-12s %5.1f (%4.1f) | %.1f (%.1f) / %.1f (%.1f), %4.1f (%4.1f) | %4.1f (%4.1f), %4.1f (%4.1f) | %+.1f (%+.1f) / %+.1f (%+.1f); %.0f%%", zn[z], t.size() / tm, rN[z], q(t, .5), rT[z], q(t, .9), rT9[z], 100.0 * one / t.size(), r1[z],
                                q(d, .9), rD9[z], 100.0 * ten / d.size(), r10[z], q(S.hz_in[z][0], .5), rIn[z], q(S.hz_fw[z][0], .5), rFw[z], 100.0 * S.hz_t[z][1].size() / (t.size() + S.hz_t[z][1].size())); }
            }
            std::printf("\n   SPELLS STARTING WIDE (|y| 14+) 18-35 m out: %.1f a team-match (57.8 real StatsBomb); let go from:", S.ws_n / tm);
            for (int i = 0; i < 6; ++i) std::printf(" %s %.0f%% (%.0f);", kFn[i], 100.0 * S.ws_from[i] / std::max(1L, t), kF[i]);
            std::printf("\n     let go as, %% of spells (real) [completed]:");
            for (int i = 0; i < 8; ++i) std::printf(" %s %.1f (%.1f) [%.1f (%.1f)];", kAn[i], 100.0 * S.ws_as[i] / std::max(1L, t), kA[i], 100.0 * S.ws_ok[i] / std::max(1L, t), kAo[i]);
        }
        {   // §8.152b: their line's spread, real DFL benchmarks_tracking_box.py
            static const int kLq[6][5] = {{2, 4, 7, 10, 13}, {2, 5, 8, 11, 13}, {11, 14, 18, 22, 26}, {11, 14, 17, 22, 26}, {19, 22, 27, 33, 37}, {19, 23, 27, 32, 36}};
            static const int kL16[6] = {97, 97, 35, 38, 3, 3};
            std::printf("\n     their line (min with the ball) p10/p25/p50/p75/p90 m, inside 16 m %% (real DFL):");
            for (int z = 0; z < 6; ++z) {
                long t = 0; for (long v : S.lq_h[z]) t += v;
                if (!t) continue;
                auto q = [&](double f) { long acc = 0; for (int m = 0; m <= 60; ++m) { acc += S.lq_h[z][m]; if (acc >= f * t) return m; } return 60; };
                long in16 = 0; for (int m = 0; m < 16; ++m) in16 += S.lq_h[z][m];
                std::printf(" %s %d/%d/%d/%d/%d (%d/%d/%d/%d/%d) %.0f%% (%d);", bzn[z], q(.1), q(.25), q(.5), q(.75), q(.9), kLq[z][0], kLq[z][1], kLq[z][2], kLq[z][3], kLq[z][4], 100.0 * in16 / t, kL16[z]);
            }
        }
        std::printf("\n     their deepest outfielder / their CBs' mean / the next man higher, m (real DFL); deepest by role CB FB DM AM WIDE ST %%:");
        static const double real_deep[6] = {8.7, 9.0, 18.8, 18.5, 28.2, 27.8}, real_cbm[6] = {11.2, 11.5, 21.1, 20.3, 30.4, 29.8}, real_gap2[6] = {1.6, 1.9, 1.4, 1.5, 1.6, 1.6};
        for (int z = 0; z < 4; ++z) if (S.bx_f[z]) {
            long dn = 0; for (int r = 0; r < ai::kRoleCount; ++r) dn += S.bx_drole[z][r];
            std::printf(" %s %.1f (%.1f) / %.1f (%.1f) / %.1f (%.1f) [", bzn[z], S.bx_deep[z] / std::max(1L, dn), real_deep[z], S.bx_cbm[z] / std::max(1L, dn), real_cbm[z], S.bx_gap2[z] / std::max(1L, dn), real_gap2[z]);
            for (int r = 0; r < ai::kRoleCount; ++r) std::printf("%s%.0f", r ? " " : "", 100.0 * S.bx_drole[z][r] / std::max(1L, dn));
            std::printf("];");
        }
        std::printf("\n");
    }
    {
        auto med = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
        const double nb = std::max(1L, S.bh_n);
        std::printf("   IN BEHIND (met past their line as it stood at the kick; real DFL in brackets): %.1f a team-match (37.7) = %.1f%% of named passes (10.4%%), completed %.0f%% (47.5%%), in the air %.0f%% (58%%)\n",
                    S.bh_n / tm, 100.0 * S.bh_n / std::max(1L, S.bh_pass), 100.0 * S.bh_ok / nb, 100.0 * S.bh_air / nb);
        {   // §8.266 IN BEHIND BY HEIGHT (real DFL: high 22.0 | 35.7% | 1.9 / 35.4 / 26.9 | 25.6; low 15.7 | 64.1% | 1.8 / 24.1 / 10.0 | 19.6)
            static const char* hn[2] = {"high", "low "}; static const char* rr[2] = {"22.0 | 35.7% | 1.9 / 35.4 / 26.9 | 25.6", "15.7 | 64.1% | 1.8 / 24.1 / 10.0 | 19.6"};
            std::printf("     IN BEHIND BY HEIGHT: a team-match | completed %% | not completed, theirs next: keeper / outfielder / nobody %% of all | met m off their line med (real DFL)");
            for (int a2 = 0; a2 < 2; ++a2) { const double n = std::max(1L, S.bhh_n[a2]); auto v = S.bhh_tl[a2]; std::sort(v.begin(), v.end());
                std::printf("\n       %s %5.1f | %4.1f%% | %4.1f / %4.1f / %4.1f | %4.1f  (%s)", hn[a2], S.bhh_n[a2] / tm, 100 * S.bhh_ok[a2] / n, 100 * S.bhh_who[a2][0] / n,
                            100 * S.bhh_who[a2][1] / n, 100 * S.bhh_who[a2][2] / n, v.empty() ? 0.0 : v[v.size() / 2], rr[a2]); }
            std::printf("\n");
        }
        std::printf("     medians: his gap short of the line at the kick %.1f m (2.0), speed %.1f m/s (3.8), toward goal %.1f (2.7); runs to it %.1f m (10.2); ball to him %.1f s (2.8); pass %.1f m (24.6); met %.1f m past the line (5.2), %.1f m off their line (23.2)\n",
                    med(S.bh_gap), med(S.bh_spd), med(S.bh_vx), med(S.bh_lead), med(S.bh_t), med(S.bh_len), med(S.bh_past), med(S.bh_mtl));
        static const double real_z[10] = {2.00, 1.43, 4.79, 4.43, 6.14, 4.00, 4.79, 3.36, 4.57, 2.21};
        static const char* zz[10] = {"0-18c", "0-18w", "18-35c", "18-35w", "35-52c", "35-52w", "52-70c", "52-70w", "70+c", "70+w"};
        std::printf("     balls played in behind (the led pass): %.1f a team-match\n", S.led / tm);
        {   // §8.186 GOAL-SIDE — benchmarks_tracking_goalside.py
            static const char* bl[4] = {"<12", "12-18", "18-25", "25-30"};
            static const double rs[4] = {3.6, 10.4, 24.4, 30.4}; static const int rq[4][3] = {{0, 2, 3}, {2, 3, 5}, {3, 5, 6}, {4, 6, 8}};
            static const double rk[4][4] = {{25.3, 39.0, 26.1, 9.6}, {10.8, 25.6, 32.2, 31.4}, {6.7, 17.3, 24.8, 51.1}, {2.6, 9.8, 23.8, 63.8}};
            static const double rd[4][3] = {{-0.7, 0.4, 2.2}, {-1.0, 1.4, 5.0}, {-0.6, 2.7, 6.3}, {1.2, 5.3, 8.8}};
            std::printf("   GOAL-SIDE (5 Hz, ball under 7 m/s; their outfielders nearer their goal centre than the ball; real DFL in brackets):\n");
            for (int d = 0; d < 4; ++d) {
                auto v = S.gsd_g[d]; auto w = S.gsd_deep[d]; if (v.empty()) continue;
                std::sort(v.begin(), v.end()); std::sort(w.begin(), w.end()); const double n = static_cast<double>(v.size());
                std::printf("     ball %-5s m: %.1f s a team-match (%.1f) | goal-side p25/med/p75 %d / %d / %d (%d / %d / %d) | 0 %.1f%% (%.1f) 1-2 %.1f (%.1f) 3-4 %.1f (%.1f) 5+ %.1f (%.1f) | deepest above the ball %.1f / %.1f / %.1f (%.1f / %.1f / %.1f)\n",
                            bl[d], n * 0.2 / tm, rs[d], v[v.size() / 4], v[v.size() / 2], v[v.size() * 3 / 4], rq[d][0], rq[d][1], rq[d][2],
                            100 * S.gsd_k[d][0] / n, rk[d][0], 100 * S.gsd_k[d][1] / n, rk[d][1], 100 * S.gsd_k[d][2] / n, rk[d][2], 100 * S.gsd_k[d][3] / n, rk[d][3],
                            w[w.size() / 4], w[w.size() / 2], w[w.size() * 3 / 4], rd[d][0], rd[d][1], rd[d][2]);
                {   // §8.187 — benchmarks_tracking_goalside.py
                    static const int rdl[4][3] = {{0, 1, 3}, {0, 2, 5}, {0, 3, 5}, {1, 4, 6}}, rbx[4][3] = {{4, 6, 8}, {3, 5, 7}, {1, 4, 5}, {0, 2, 5}};
                    static const double ray[4][3] = {{1.6, 4.1, 7.9}, {1.7, 4.8, 9.9}, {3.0, 7.8, 14.2}, {3.2, 9.0, 17.4}}, rby[4] = {5.2, 10.1, 15.4, 18.7};
                    auto q = [](std::vector<int> x, double f) { std::sort(x.begin(), x.end()); return x.empty() ? 0 : x[static_cast<std::size_t>(x.size() * f)]; };
                    auto qd = [](std::vector<double> x, double f) { std::sort(x.begin(), x.end()); return x.empty() ? 0.0 : x[static_cast<std::size_t>(x.size() * f)]; };
                    std::printf("            deeper than the ball %d / %d / %d (%d / %d / %d) | in their box %d / %d / %d (%d / %d / %d) | those deeper, m across from the ball %.1f / %.1f / %.1f (%.1f / %.1f / %.1f) | ball |y| med %.1f (%.1f)\n",
                                q(S.gsd_dl[d], .25), q(S.gsd_dl[d], .5), q(S.gsd_dl[d], .75), rdl[d][0], rdl[d][1], rdl[d][2],
                                q(S.gsd_box[d], .25), q(S.gsd_box[d], .5), q(S.gsd_box[d], .75), rbx[d][0], rbx[d][1], rbx[d][2],
                                qd(S.gsd_ay[d], .25), qd(S.gsd_ay[d], .5), qd(S.gsd_ay[d], .75), ray[d][0], ray[d][1], ray[d][2], qd(S.gsd_by[d], .5), rby[d]);
                    std::printf("            by their targets (§8.292): goal-side %d / %d / %d, in their box %d / %d / %d | the men outside the box %.2f a frame, doing:",
                                q(S.gsd_tg[d], .25), q(S.gsd_tg[d], .5), q(S.gsd_tg[d], .75), q(S.gsd_tbox[d], .25), q(S.gsd_tbox[d], .5), q(S.gsd_tbox[d], .75),
                                S.gsd_on[d] / std::max(1.0, static_cast<double>(S.gsd_n[d])));
                    for (int w = 0; w <= ai::kWhyCount; ++w)
                        if (S.gsd_ow[d][w] * 50 >= S.gsd_on[d] && S.gsd_on[d]) std::printf(" %s %.0f%%", w < ai::kWhyCount ? ai::kWhyNames[w] : "-", 100.0 * S.gsd_ow[d][w] / S.gsd_on[d]);
                    std::printf("\n");
                }
            }
        }
        {   // §8.292 BY THE BALL'S CELL — benchmarks_tracking_goalside.py (real DFL in brackets; within 30 m of the goal centre, as the real cut)
            static const double rr[3][3][3] = {{{2.79, 5.49, 3.00}, {4.01, 4.48, 2.02}, {5.81, 3.89, 1.73}}, {{3.94, 2.47, 4.39}, {5.21, 2.74, 4.81}, {5.61, 2.82, 4.26}},
                                               {{4.54, 0.92, 4.98}, {5.57, 1.75, 5.62}, {0, 0, 0}}};
            static const char* xl[3] = {"0-16.5", "16.5-25", "25-35"}; static const char* yl[3] = {"central", "mid", "wide"};
            std::printf("   GOAL-SIDE BY THE BALL'S CELL (m off the line x |y|; means; real DFL in brackets): s a team-match | goal-side | in their box | deeper than the ball || by their targets: goal-side | in box\n");
            for (int x = 0; x < 3; ++x) for (int y = 0; y < 3; ++y) {
                const double n = static_cast<double>(S.gc_n[x][y]); if (n <= 0 || (x == 2 && y == 2)) continue;
                std::printf("     %-7s %-7s %5.1f | %.2f (%.2f) | %.2f (%.2f) | %.2f (%.2f) || %.2f | %.2f\n", xl[x], yl[y], n / 5.0 / std::max(1.0, 2.0 * matches),
                            S.gc_g[x][y] / n, rr[x][y][0], S.gc_box[x][y] / n, rr[x][y][1], S.gc_dl[x][y] / n, rr[x][y][2], S.gc_tg[x][y] / n, S.gc_tbox[x][y] / n);
            }
        }
        {   // §8.186 IN BEHIND THEN — benchmarks_tracking_behind.py
            static const double rs[2] = {18.6, 6.8}, rg[2] = {3.6, 1.3}, rn[2] = {15.7, 22.0};
            std::printf("     IN BEHIND THEN (a shot / goal by the passer's side within 10 s; real DFL in brackets):");
            for (int h = 1; h >= 0; --h) {
                const long n = S.bt_n[h][0] + S.bt_n[h][1], sh = S.bt_shot[h][0] + S.bt_shot[h][1], gl = S.bt_goal[h][0] + S.bt_goal[h][1];
                std::printf(" %s %.1f a team-match (%.1f): shot %.1f%% (%.1f) goal %.1f%% (%.1f) [%ld goals];", h ? "high" : "flat", n / tm, rn[h],
                            100.0 * sh / std::max(1L, n), rs[h], 100.0 * gl / std::max(1L, n), rg[h], gl);
            }
            for (int o = 1; o >= 0; --o) {
                const long n = S.bt_n[0][o] + S.bt_n[1][o], sh = S.bt_shot[0][o] + S.bt_shot[1][o], gl = S.bt_goal[0][o] + S.bt_goal[1][o];
                std::printf(" %s shot %.1f%% (%s) goal %.1f%% (%s);", o ? "completed" : "not completed", 100.0 * sh / std::max(1L, n), o ? "21.5" : "2.9",
                            100.0 * gl / std::max(1L, n), o ? "4.4" : "0.4");
            }
            std::printf("\n");
        }
        static const double real_gh[10] = {8.0, 5.9, 5.0, 4.5, 4.9, 4.5, 4.6, 4.3, 3.9, 53.1};
        std::printf("     named passes by the man's gap short of their line (2 m bins, 0..18+; real DFL %%):");
        for (int g = 0; g < 10; ++g) std::printf(" %d: %.1f%% (%.1f);", 2 * g, 100.0 * S.gap_h[g] / std::max(1L, S.bh_pass), real_gh[g]);
        std::printf("\n");
        std::printf("     from (a team-match):");
        for (int z = 0; z < 10; ++z) std::printf(" %s %.2f (%.2f);", zz[z], S.bh_z[z] / tm, real_z[z]);
        std::printf("\n     forward passes (5+ m on) %.1f a team-match (145.3); runners at the line (within 3 m, 4+ m/s at goal) %.2f a pass (0.06)\n",
                    S.bh_fwd / tm, static_cast<double>(S.bh_frun) / std::max(1L, S.bh_fwd));
    }
    std::printf("   PHASES (share of time, both teams):");
    for (int q = 0; q < ai::kPhaseCount; ++q) std::printf(" %s %.1f%%;", ai::kPhaseNames[q], 50.0 * S.ph[q] / std::max(1L, S.ph_n));
    std::printf("\n");
    {   // 12/03 PHASE AGREEMENT — each man's own read of whose ball it is v his team's (CONCEPTS.md brain slice 2)
        auto v = S.pa_split_s; std::sort(v.begin(), v.end());
        const auto q = [&](double f) { return v.empty() ? 0.0 : v[static_cast<std::size_t>(f * (v.size() - 1))]; };
        std::printf("   PHASE AGREEMENT (his read v his team's, 5 Hz): men agreeing %.1f%%; all ten agreeing %.1f%% of team samples; "
                    "team-minutes with a split %.1f%%; splits %.1f a team-match, length med %.1f s p75 %.1f p95 %.1f\n",
                    100.0 * S.pa_agree / std::max(1L, S.pa_n), 100.0 * S.pa_team_all / std::max(1L, S.pa_team_n),
                    100.0 * S.pa_min_split / std::max(1L, S.pa_min_n), v.size() / std::max(1.0, 2.0 * matches), q(0.5), q(0.75), q(0.95));
    }
    if (S.en) {
        const double e = S.en, e3 = std::max(1L, S.en3);
        std::printf("   ENTRIES inside 30 m (real DFL in brackets): %.1f a team-match; ball speed at the entry under 7 m/s %.0f%%, 7-12 %.0f%%, 12+ %.0f%%\n     at the entry: goal-side %.2f, their deepest outfielder %.1f m off his line\n     3 s before: ball %.1f m out, goal-side %.2f, deepest %.1f m, second-deepest (the line) %.1f m\n",
                    e / tm, 100.0 * S.en_spd[0] / e, 100.0 * S.en_spd[1] / e, 100.0 * S.en_spd[2] / e, S.en_gs / e, S.en_deep / e,
                    S.en3_b / e3, S.en3_gs / e3, S.en3_deep / e3, S.en3_line / e3);
    }
    if (S.cy) {
        const double c = S.cy;
        std::printf("   CARRY THROUGH THE BLOCK (35 m+ out to inside 30, one carrier): %.1f a team-match (%.0f%% of entries); %.1f s, %.1f m toward goal (%.1f m/s)\n     goal-side at its start %.2f, left behind by the entry %.2f, goal-side at the entry %.2f; nearest defender at the start %.1f m, closest along it %.1f m\n     a defender within 2 m %.0f%% of its frames; defenders within 5 m %.2f; first man within 2 m:",
                    c / tm, 100.0 * c / std::max(1L, S.en), S.cy_du / c, S.cy_m / c, S.cy_m / std::max(1e-9, S.cy_du),
                    S.cy_gs0 / c, S.cy_pass / c, S.cy_gs1 / c, S.cy_near0 / c, S.cy_close / c, 100.0 * S.cy_eng / c, S.cy_w5 / c);
        static const char* rf[8] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST", "?", "none"};
        for (int r = 0; r < 8; ++r) for (int q = 0; q < 2; ++q) if (S.cy_first[r][q]) std::printf(" %s%s %.0f%%", rf[r], r == 7 ? "" : q ? "/not" : "/gs", 100.0 * S.cy_first[r][q] / c);
        std::printf("\n     at its start by role, goal-side share / metres goal-side of the ball:");
        for (int r = 0; r < ai::kRoleCount; ++r) if (S.cy_rn[r]) std::printf(" %s %.0f%% %+.1f;", kRoleName[r], 100.0 * S.cy_rgs[r] / S.cy_rn[r], S.cy_rd[r] / S.cy_rn[r]);
        std::printf("\n");
    }
    {
        long tot = 0; for (int i = 0; i < 5; ++i) tot += S.rc_n[i];
        static const char* lab[5] = {"0-2", "2-4", "4-6", "6-10", "10+"};
        {   // §8.189 SLIDE BY ROLE — benchmarks_tracking_slide.py (DFL)
            static const char* rn[ai::kRoleCount] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
            static const double rs[ai::kRoleCount] = {0.33, 0.24, 0.40, 0.34, 0.32, 0.30}, rnr[ai::kRoleCount] = {14.2, 27.2, 14.3, 13.4, 20.0, 10.8}, rfr[ai::kRoleCount] = {6.9, 15.9, 7.9, 5.8, 10.8, 4.5};
            std::printf("SLIDE BY ROLE (§8.189; in possession, ball 25-60 m off their line, the man on the ball out; real DFL in brackets): slope of his y on the ball's y | |y| med, ball wide (14+) his side / far side\n  ");
            for (int r = 0; r < ai::kRoleCount; ++r) {
                if (S.sl_xx[r] <= 0) continue;
                auto med = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                std::printf(" %s %.2f (%.2f) | %.1f (%.1f) / %.1f (%.1f);", rn[r], S.sl_xy[r] / S.sl_xx[r], rs[r], med(S.sl_w[r][0]), rnr[r], med(S.sl_w[r][1]), rfr[r]);
            }
            std::printf("\n");
        }
        {   // §8.188 INWARD — benchmarks_tracking_inward.py (DFL)
            static const double rn[2][3] = {{25.9, 46.7, 108.2}, {32.8, 47.8, 59.3}}, ry[2][3] = {{2.3, -8.7, 10.0}, {-25.1, -180.5, -188.9}},
                                rx[2][3] = {{41.6, 91.2, 172.2}, {208.0, 270.3, 234.9}};
            static const char* yl[3] = {"centre 0-9", "mid 9-20", "wide 20+"};
            std::printf("INWARD (§8.188; 5 Hz, the attack's ball within 35 m of the goal line it attacks, a team-match; real DFL in brackets):\n");
            for (int kk = 0; kk < 2; ++kk) {
                std::printf("   %s:", kk ? "passed (7+ m/s)" : "carried (under 7 m/s)");
                for (int yb = 0; yb < 3; ++yb)
                    std::printf(" from %s %.1f s (%.1f), |y| %+.1f m (%+.1f), toward the line %+.1f m (%+.1f);", yl[yb], S.iw_n[kk][yb] * 0.2 / tm, rn[kk][yb],
                                S.iw_dy[kk][yb] / tm, ry[kk][yb], S.iw_dx[kk][yb] / tm, rx[kk][yb]);
                std::printf("\n");
            }
            {   // §8.188 RELEASES BY ZONE — benchmarks_statsbomb_cross.py crosses (StatsBomb PL 15/16)
                static const double rn[3][3] = {{2.5, 3.0, 1.1}, {12.0, 7.6, 4.6}, {18.2, 15.3, 14.3}}, rc[3][3] = {{32, 54, 51}, {25, 31, 1}, {10, 6, 0}};
                static const char* zl[3] = {"0-6", "6-18", "18-30"}; static const char* yl2[3] = {"wide 24+", "half-space 14-24", "centre"};
                std::printf("   RELEASES BY ZONE (open-play passes, m off their line x |y|; a team-match, cross %%; real StatsBomb PL 15/16 in brackets):");
                for (int zx = 0; zx < 3; ++zx) {
                    std::printf("\n      %-5s:", zl[zx]);
                    for (int ay = 0; ay < 3; ++ay)
                        std::printf(" %s %.1f (%.1f) cross %.0f%% (%.0f);", yl2[ay], S.xz_n[zx][ay] / tm, rn[zx][ay], 100.0 * S.xz_c[zx][ay] / std::max(1L, S.xz_n[zx][ay]), rc[zx][ay]);
                }
                std::printf("\n");
            }
            {   // §8.191 DOWN THE LINE by kind
                long n = 0; for (long v : S.dwl_n) n += v;
                std::printf("   DOWN THE LINE (spells starting wide 18-35 m: passes to 0-18 wide; real StatsBomb completed 70%% of 14.5%% of spells) %.2f a team-match, by kind: completed %% / median length m:", n / tm);
                for (int w = 0; w < ai::kWhyCount; ++w) if (S.dwl_n[w]) {
                    auto v = S.dwl_len[w]; std::sort(v.begin(), v.end());
                    std::printf(" %s %.2f %.0f%% %.1f m (failed: out %.0f%%, their keeper %.0f%%, an outfielder %.0f%%);", ai::kWhyNames[w], S.dwl_n[w] / tm, 100.0 * S.dwl_ok[w] / S.dwl_n[w], v[v.size() / 2],
                                100.0 * S.dwl_out[w] / S.dwl_n[w], 100.0 * S.dwl_gk[w] / S.dwl_n[w], 100.0 * (S.dwl_n[w] - S.dwl_ok[w] - S.dwl_out[w] - S.dwl_gk[w]) / S.dwl_n[w]);
                }
                std::printf("\n");
            }
            {   // §8.192 RACE for the channel ball in behind (down the line)
                auto med = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
                long n = 0; for (long v : S.rce_n) n += v;
                std::printf("   RACE for the ball in behind down the line (%ld): at the kick, m to the spot median ours %.1f / their nearest outfielder %.1f / their keeper %.1f; our runner toward it %.1f m/s | ours minus theirs < -3 / -3..0 / 0..3 / 3+ m: share %% (completed %%)",
                            n, med(S.rce_me), med(S.rce_def), med(S.rce_gk), med(S.rce_vt));
                for (int a2 = 0; a2 < 4; ++a2) std::printf(" %.0f (%.0f)", 100.0 * S.rce_n[a2] / std::max(1L, n), 100.0 * S.rce_ok[a2] / std::max(1L, S.rce_n[a2]));
                static const char* rn2[ai::kRoleCount + 1] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST", "GK"};
                std::printf(" | their nearest:"); for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %ld", rn2[r], S.rce_role[r]);
                std::printf(" | lost to:"); for (int r = 0; r <= ai::kRoleCount; ++r) std::printf(" %s %ld", rn2[r], S.rce_won_by[r]);
                std::printf("\n");
            }
            {   // §8.228 FUNNEL — benchmarks_statsbomb_funnel.py (StatsBomb PL 15/16)
                static const double rr[4] = {90.1, 69.7, 50.7, 30.7}, re[4][4] = {{0, 33, 8, 59}, {0, 30, 18, 51}, {10, 24, 18, 47}, {31, 15, 10, 44}};
                static const char* bn[4] = {"52+", "35-52", "18-35", "0-18"};
                std::printf("   FUNNEL (spells by the deepest band our man had the ball in, m off their line; real StatsBomb PL 15/16 possessions in brackets): reaching");
                for (int q = 0; q < 4; ++q) std::printf(" %s %.1f (%.1f);", bn[q], S.fn_reach[q] / tm, rr[q]);
                std::printf(" on 35-52 → 18-35 %.0f%% (73), 18-35 → 0-18 %.0f%% (61)\n     ending there, shot / lost pass / lost on the ball / dead %%:", 100.0 * S.fn_reach[2] / std::max(1L, S.fn_reach[1]), 100.0 * S.fn_reach[3] / std::max(1L, S.fn_reach[2]));
                for (int q = 0; q < 4; ++q) { long n = 0; for (long v : S.fn_end[q]) n += v; n = std::max(1L, n);
                    std::printf(" %s %.1f:", bn[q], n / tm); for (int h = 0; h < 4; ++h) std::printf(" %.0f (%.0f)", 100.0 * S.fn_end[q][h] / n, re[q][h]); std::printf(";"); }
                std::printf("\n     ENTRY into a band (first time in the spell, from a shallower band): carried / passed a team-match (real):");
                static const double rc[4][2] = {{0, 0}, {9.6, 19.8}, {10.7, 18.1}, {8.1, 12.0}};
                for (int q = 1; q < 4; ++q) std::printf(" %s %.1f / %.1f (%.1f / %.1f);", bn[q], S.fn_entry[q][0] / tm, S.fn_entry[q][1] / tm, rc[q][0], rc[q][1]);
                std::printf("\n");
            }
            {   // §8.228 CARRY BY THIRD — benchmarks_statsbomb_carry.py (StatsBomb PL 15/16 Carry events)
                static const double rn[2][3] = {{54.1, 122.7, 56.2}, {22.8, 56.7, 40.7}}, rl[2][3] = {{5.5, 4.8, 3.8}, {7.0, 6.6, 5.8}}, rf[2][3] = {{3.3, 2.4, 1.3}, {3.1, 2.8, 1.9}},
                                    rs[2][3] = {{2.29, 1.62, 1.48}, {1.99, 1.85, 1.93}}, rv[2][3] = {{2.63, 3.42, 3.03}, {3.67, 3.76, 3.14}}, r10[2][3] = {{11.6, 9.1, 4.6}, {12.8, 12.8, 9.3}};
                static const char* thn[3] = {"own third", "middle", "final third"};
                std::printf("   CARRY BY THIRD (outfielders' spells in play, receipt to release; pressed = theirs within 2.5 m on it; real StatsBomb carries in brackets): a team-match | length m | forward m | s | m/s (1 m+) | forward 10 m+ %%\n");
                for (int pr = 0; pr < 2; ++pr) for (int th = 0; th < 3; ++th) { const double n = std::max(1L, S.ct_n[pr][th]);
                    std::printf("     %s %-11s %6.1f (%5.1f) | %4.1f (%4.1f) | %+4.1f (%+4.1f) | %4.2f (%4.2f) | %4.2f (%4.2f) | %4.1f (%4.1f)\n", pr ? "pressed" : "free   ", thn[th], S.ct_n[pr][th] / tm, rn[pr][th],
                                S.ct_len[pr][th] / n, rl[pr][th], S.ct_fw[pr][th] / n, rf[pr][th], S.ct_s[pr][th] / n, rs[pr][th], S.ct_mlen[pr][th] / std::max(1e-9, S.ct_ms[pr][th]), rv[pr][th], 100.0 * S.ct_n10[pr][th] / n, r10[pr][th]); }
            }
            {   // §8.229 CARRY LINE — benchmarks_statsbomb_carryline.py (StatsBomb PL 15/16 Carry events 2 m+)
                static const double ra[2][10] = {{10.8, 12.9, 11.3, 14.4, 13.3, 15.1, 13.5, 15.6, 18.6, 16.5}, {9.4, 12.4, 11.6, 11.5, 13.1, 12.4, 13.0, 12.5, 13.8, 11.7}};
                static const double rfw[2][10] = {{29.4, 29.8, 27.9, 38.3, 29.7, 42.6, 32.4, 45.4, 39.6, 41.5}, {28.5, 26.6, 27.3, 33.4, 26.1, 33.8, 27.5, 35.9, 28.9, 32.8}};   // within 30 deg of forward
                static const double rbk[2][10] = {{35.3, 40.6, 32.1, 31.2, 27.7, 29.7, 24.0, 29.8, 17.8, 28.2}, {33.8, 39.0, 34.8, 38.1, 36.5, 39.4, 34.6, 38.8, 30.3, 40.2}};   // 90 deg+ off forward
                static const double rin[2][10] = {{54.0, 68.5, 54.2, 71.9, 49.3, 65.3, 47.9, 60.0, 46.4, 52.1}, {51.4, 58.2, 52.5, 64.8, 50.5, 60.1, 46.2, 52.2, 37.1, 39.3}};   // inward
                static const char* zn[10] = {"0-18 c", "0-18 w", "18-35 c", "18-35 w", "35-52 c", "35-52 w", "52-70 c", "52-70 w", "70+ c", "70+ w"};
                std::printf("   CARRY LINE (§8.229; spells 2 m+, line off forward; real StatsBomb carries in brackets): a team-match | length m | at goal +-15 deg %% | within 30 deg of forward %% | 90 deg+ %% | inward %%\n");
                for (int pr = 0; pr < 2; ++pr) for (int z = 0; z < 10; ++z) { long t = 0, fw = 0, bk = 0, in = 0; for (int q = 0; q < 12; ++q) { t += S.cl_h[z][pr][q]; if (q % 6 == 0) fw += S.cl_h[z][pr][q]; if (q % 6 >= 3) bk += S.cl_h[z][pr][q]; if (q < 6) in += S.cl_h[z][pr][q]; }
                    const double n = std::max(1L, t);
                    std::printf("     %s %-8s %5.1f | %4.1f | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f)\n", pr ? "pressed" : "free   ", zn[z], t / tm, S.cl_len[z][pr] / n, 100.0 * S.cl_atg[z][pr] / n, ra[pr][z],
                                100.0 * fw / n, rfw[pr][z], 100.0 * bk / n, rbk[pr][z], 100.0 * in / n, rin[pr][z]); }
                std::printf("   CARRY LINE HIST free, per zone: count then %% in 0-30..150-180 | out 0-30..150-180\n");
                for (int z = 0; z < 10; ++z) { long t = 0; for (int q = 0; q < 12; ++q) t += S.cl_h[z][0][q]; const double n = std::max(1L, t);
                    std::printf("     CLH %d %ld", z, t); for (int q = 0; q < 12; ++q) std::printf(" %.1f", 100.0 * S.cl_h[z][0][q] / n); std::printf("\n"); }
                for (int z = 0; z < 10; ++z) { long t = 0; for (int q = 0; q < 12; ++q) t += S.cl_h[z][1][q]; const double n = std::max(1L, t);   // G5.129 pressed
                    std::printf("     CLHP %d %ld", z, t); for (int q = 0; q < 12; ++q) std::printf(" %.1f", 100.0 * S.cl_h[z][1][q] / n); std::printf("\n"); }
            }
            {   // §8.231 FACED — benchmarks_tracking_takeon.py (DFL 7 matches, the same cut)
                static const double rn[5] = {15.3, 21.5, 25.8, 23.5, 23.2}, rp[5] = {4.7, 3.3, 1.7, 4.0, 2.2}, rl[5] = {37.9, 38.5, 29.4, 28.3, 22.8};
                static const char* zn[5] = {"0-18", "18-35", "35-52", "52-70", "70+"};
                std::printf("   FACED (§8.231; theirs goal-side within 1.5 m in his 45 deg cone; real DFL in brackets): a team-match | past %% | lost %% | kept %%\n");
                for (int z = 0; z < 5; ++z) { const double n = std::max(1L, S.fo_n[z]);
                    std::printf("     %-6s %5.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f) | %4.1f (%4.1f)\n", zn[z], S.fo_n[z] / tm, rn[z], 100.0 * S.fo_past[z] / n, rp[z], 100.0 * S.fo_lost[z] / n, rl[z], 100.0 * S.fo_kept[z] / n, 100 - rp[z] - rl[z]); }
            }
            {   // §8.232 SPELL PACE — benchmarks_tracking_spellpace.py (DFL; their man on the ball = nearest within 2 m)
                static const double rs[10] = {2.79, 2.77, 2.84, 2.98, 3.17, 3.36, 3.49, 3.59, 3.68, 3.75}, rb[5] = {3.20, 3.35, 3.29, 3.14, 3.08};
                static const double rn[4] = {2.2, 4.0, 6.8, 11.6}, rv[4] = {2.84, 2.90, 3.22, 3.66};
                std::printf("   SPELL PACE (§8.232; outfield spells 0.6 s+ in play, 5 Hz; real DFL in brackets): m/s by s since he got it:");
                for (int q = 0; q < 10; ++q) std::printf(" %.1f %.2f (%.2f)", 0.2 * (q + 1), S.sp_since[q] / std::max(1L, S.sp_since_n[q]), rs[q]);
                std::printf("; before the release:"); for (int q = 0; q < 5; ++q) std::printf(" -%.1f %.2f (%.2f)", 0.2 * q, S.sp_before[q] / std::max(1L, S.sp_before_n[q]), rb[q]);
                static const char* bl[4] = {"0.6-1.2", "1.2-2", "2-3", "3-5"};
                { long vt = 0; for (int q = 0; q < 8; ++q) vt += S.sp_vb[q]; std::printf("\n     settled pace (1 s+ in), %% of 5 Hz frames by m/s 0-1..7+:"); for (int q = 0; q < 8; ++q) std::printf(" %d %.1f", q, 100.0 * S.sp_vb[q] / std::max(1L, vt)); }
                { static const double rp[15] = {0.8, 3.4, 7.7, 8.6, 9.5, 9.9, 10.3, 9.3, 10.8, 9.2, 7.2, 5.4, 3.0, 2.3, 2.5}, re[3] = {2.79, 3.72, 4.62}, rq[3] = {41, 34, 25};
                  long pt = 0; for (int q = 0; q < 15; ++q) pt += S.ps_h[q]; pt = std::max(1L, pt);
                  std::printf("\n     per spell 1.6 s+, settled pace %% by 0.5 m/s 0..7+:"); for (int q = 0; q < 15; ++q) std::printf(" %.1f %.1f (%.1f)", q / 2.0, 100.0 * S.ps_h[q] / pt, rp[q]);
                  std::printf("\n     per spell, settled pace by pace he got it at 0-2 / 2-4 / 4+ m/s:"); for (int b = 0; b < 3; ++b) std::printf(" %.2f (%.2f) %.0f%% (%.0f%%)", S.pe_v[b] / std::max(1L, S.pe_n[b]), re[b], 100.0 * S.pe_n[b] / pt, rq[b]); }
                {   const double obt = std::max(1L, S.ob_h[0] + S.ob_h[1] + S.ob_h[2] + S.ob_h[3]);
                    std::printf("\n     OFF THE BALL (§8.237; the side on the ball's other outfielders, 5 Hz): %% by m/s <1 / 1-2 / 2-4 / 4+: %.1f / %.1f / %.1f / %.1f (13.4 / 34.6 / 38.4 / 13.6)", 100 * S.ob_h[0] / obt, 100 * S.ob_h[1] / obt, 100 * S.ob_h[2] / obt, 100 * S.ob_h[3] / obt);
                    {   static const char* cl[3] = {"<1", "1-3", "3+"}; static const char* cr[3] = {"12%: 19.3 / 40.9 / 32.6 / 7.2", "38%: 16.6 / 39.1 / 35.3 / 8.9", "50%: 9.5 / 29.8 / 42.0 / 18.7"};
                        long ct = 0; for (int b = 0; b < 3; ++b) for (int q = 0; q < 4; ++q) ct += S.obc[b][q];
                        std::printf("\n       by the carrier's pace (§8.238):");
                        for (int b = 0; b < 3; ++b) { const double n = std::max(1L, S.obc[b][0] + S.obc[b][1] + S.obc[b][2] + S.obc[b][3]);
                            std::printf(" carrier %s %.0f%%: %.1f / %.1f / %.1f / %.1f (%s);", cl[b], 100 * n / std::max(1L, ct), 100 * S.obc[b][0] / n, 100 * S.obc[b][1] / n, 100 * S.obc[b][2] / n, 100 * S.obc[b][3] / n, cr[b]); } }
                    {   static const char* dl[4] = {"0-10", "10-20", "20-30", "30+"}; static const char* dr[4] = {"10%: 14.0 / 25.6 / 38.2 / 22.1", "28%: 12.2 / 29.4 / 41.2 / 17.2", "27%: 12.7 / 34.4 / 39.5 / 13.4", "35%: 14.6 / 41.7 / 35.2 / 8.5"};
                        long ct = 0; for (int b = 0; b < 4; ++b) for (int q = 0; q < 4; ++q) ct += S.obd[b][q];
                        std::printf("\n       by distance to the man on the ball (§8.242):");
                        for (int b = 0; b < 4; ++b) { const double n = std::max(1L, S.obd[b][0] + S.obd[b][1] + S.obd[b][2] + S.obd[b][3]);
                            std::printf(" %s m %.0f%%: %.1f / %.1f / %.1f / %.1f (%s);", dl[b], 100 * n / std::max(1L, ct), 100 * S.obd[b][0] / n, 100 * S.obd[b][1] / n, 100 * S.obd[b][2] / n, 100 * S.obd[b][3] / n, dr[b]); } }
                    std::printf("\n       by his order (%% of frames: <1 / 1-2 / 2-4 / 4+ m/s %%):");
                    for (int q = 0; q < ai::kWhyCount; ++q) { const long n = S.ob_w[q][0] + S.ob_w[q][1] + S.ob_w[q][2] + S.ob_w[q][3]; if (n * 50 < obt) continue;
                        std::printf("\n         %s %.0f%%: %.0f / %.0f / %.0f / %.0f", ai::kWhyNames[q], 100.0 * n / obt, 100.0 * S.ob_w[q][0] / n, 100.0 * S.ob_w[q][1] / n, 100.0 * S.ob_w[q][2] / n, 100.0 * S.ob_w[q][3] / n); }
                    {   const double n = std::max(1L, S.hq_n);
                        std::printf("\n       HOLD SHAPE (§8.238): his spot's speed %% <1 / 1-2 / 2-4 / 4-8 / 8+ m/s:"); for (int q = 0; q < 5; ++q) std::printf(" %.0f", 100 * S.hq_sv[q] / n);
                        std::printf(" (mean %.2f) | his speed by it:", S.hq_sv_m / n); for (int q = 0; q < 5; ++q) std::printf(" %.2f", S.hq_v_by_sv[q] / std::max(1L, S.hq_v_by_sv_n[q]));
                        std::printf(" | his gap to it %% <1 / 1-2 / 2-4 / 4-8 / 8+ m:"); for (int q = 0; q < 5; ++q) std::printf(" %.0f", 100 * S.hq_gap[q] / n);
                        std::printf(" (mean %.1f m)", S.hq_gap_m / n);
                        { const double dn = std::max(1L, S.hq_dir[3]); std::printf(" | gap 4 m+: spot ahead %.0f%%, behind %.0f%%, across %.0f%%", 100 * S.hq_dir[0] / dn, 100 * S.hq_dir[1] / dn, 100 * S.hq_dir[2] / dn); }
                        { const double bt = std::max(1L, S.hq_br[0] + S.hq_br[1] + S.hq_br[2] + S.hq_br[3] + S.hq_br[4]); static const char* bl[5] = {"base", "drift", "wing", "lone", "front"};
                          std::printf(" | spot branch %%:"); for (int q = 0; q < 5; ++q) std::printf(" %s %.0f", bl[q], 100 * S.hq_br[q] / bt);
                          std::printf(" | jumps, branch same / changed %%:"); for (int q = 0; q < 5; ++q) std::printf(" %s %.0f / %.0f", bl[q], 100.0 * S.hq_brj[0][q] / std::max(1L, S.hq_j[4]), 100.0 * S.hq_brj[1][q] / std::max(1L, S.hq_j[4])); }
                        const double jn = std::max(1L, S.hq_j[4]); std::printf(" | jumps (8+ m/s): owner changed %.0f%%, ball moved 1.6 m+ %.0f%%, ball crossed a band / |y| 20.16 %.0f%%, none %.0f%%", 100 * S.hq_j[0] / jn, 100 * S.hq_j[1] / jn, 100 * S.hq_j[2] / jn, 100 * S.hq_j[3] / jn); }
                    static const char* rvl[4] = {"in <1", "in 1-4", "in 4+", "all"}; static const char* rvr[4] = {"1.76, 28%, -0.11", "2.59, 11%, -0.18", "4.57, 2%, +0.04", "2.86, 12%, -0.13"};
                    static const char* flr[3] = {"1.76 (28) 1.59 (33) 1.28 (42) 0.96 (58) 0.61 (100)", "2.59 (11) 2.54 (11) 2.53 (8) 2.49 (4) 2.31 (0)", "4.57 (2) 4.86 (1) 5.20 (0) 5.46 (0) 5.49 (0)"};
                    std::printf("\n     THROUGH THE FLIGHT (§8.237): his m/s (under 1 %%) at 0 / 25 / 50 / 75 / 100%% of it:");
                    for (int q = 0; q < 3; ++q) { const double n = std::max(1L, S.tf_n[q]); std::printf("\n       %s", rvl[q]); for (int f = 0; f < 5; ++f) std::printf(" %.2f (%.0f)", S.tf_v[q][f] / n, 100.0 * S.tf_s[q][f] / n); std::printf("  [%s]", flr[q]); }
                    {   const double pa = std::max(1L, S.pk_a[0] + S.pk_a[1] + S.pk_a[2] + S.pk_a[3]), pp = std::max(1L, S.pk_p[0] + S.pk_p[1] + S.pk_p[2] + S.pk_p[3]);
                        std::printf("\n     PICK BY PACE (§8.237): mates at the release <1 / 1-2 / 2-4 / 4+ m/s %%: %.1f / %.1f / %.1f / %.1f (16.3 / 35.3 / 36.9 / 11.4) | the receiver %%: %.1f / %.1f / %.1f / %.1f (11.6 / 22.3 / 41.2 / 25.0) | lift:", 100 * S.pk_a[0] / pa, 100 * S.pk_a[1] / pa, 100 * S.pk_a[2] / pa, 100 * S.pk_a[3] / pa, 100 * S.pk_p[0] / pp, 100 * S.pk_p[1] / pp, 100 * S.pk_p[2] / pp, 100 * S.pk_p[3] / pp);
                        for (int q = 0; q < 4; ++q) std::printf(" %.2f", (S.pk_p[q] / pp) / std::max(1e-9, S.pk_a[q] / pa));
                        std::printf(" (0.71 / 0.63 / 1.12 / 2.19)"); }
                    std::printf("\n     THE RECEIVER AT THE RELEASE (§8.237; mean m/s, under 1 m/s %%, away from the passer m/s):");
                    for (int q = 0; q < 4; ++q) { const double n = std::max(1L, S.rv_n[q]); std::printf(" %s %.2f, %.0f%%, %+.2f (%s);", rvl[q], S.rv_v[q] / n, 100.0 * S.rv_still[q] / n, S.rv_away[q] / n, rvr[q]); } }
                {   static const double rpre[2][5] = {{3.41, 3.55, 3.63, 3.63, 3.57}, {2.68, 2.80, 2.90, 2.93, 2.95}}, rf0[2] = {3.29, 2.59}, rsl[2] = {34, 45}, rn2[2] = {91.4, 222.4};
                    static const char* gl[2] = {"won / loose", "pass received"};
                    for (int g = 0; g < 2; ++g) { const double n = std::max(1L, S.rp_n[g]);
                        std::printf("\n     RECEIPT PACE (§8.234) %s: %.1f (%.1f) a team-match; his speed in the second before, windows ending -0.8 .. 0 s:", gl[g], S.rp_n[g] / tm, rn2[g]);
                        for (int q = 4; q >= 0; --q) std::printf(" %.2f (%.2f)", S.rp_pre[g][q] / n, rpre[g][q]);
                        std::printf(" | first 0.2 s %.2f (%.2f), under 2 m/s %.0f%% (%.0f%%)", S.rp_f0[g] / n, rf0[g], 100.0 * S.rp_slow[g] / n, rsl[g]);
                        static const double rhi[2][7] = {{12.5, 17.7, 17.5, 16.3, 11.9, 10.2, 14.0}, {16.7, 25.4, 23.3, 14.1, 8.8, 5.6, 6.1}}, rhf[2][7] = {{13.9, 20.2, 16.8, 14.2, 12.0, 10.2, 12.7}, {19.5, 25.6, 21.2, 14.0, 8.5, 5.7, 5.5}};
                        std::printf("\n       %% by m/s 0-1..6+, into it:"); for (int q = 0; q < 7; ++q) std::printf(" %.1f (%.1f)", 100.0 * S.rp_hin[g][q] / n, rhi[g][q]);
                        std::printf(" | first 0.2 s:"); for (int q = 0; q < 7; ++q) std::printf(" %.1f (%.1f)", 100.0 * S.rp_hf0[g][q] / n, rhf[g][q]);
                        static const char* ibl[3] = {"in under 1 m/s", "1-4", "4+"};
                        for (int ib = 0; ib < 3; ++ib) { const double bn = std::max(1L, S.rp_bn[g][ib]);
                            std::printf("\n       %s (%.0f%%): his order then", ibl[ib], 100.0 * S.rp_bn[g][ib] / n);
                            for (int q = 0; q < ai::kWhyCount; ++q) if (S.rp_why[g][ib][q] * 20 > S.rp_bn[g][ib]) std::printf(" %s %.0f%%", ai::kWhyNames[q], 100.0 * S.rp_why[g][ib][q] / bn);
                            if (g == 1) { std::printf(" | pass %.1f m, flight %.2f s", S.rp_len[ib] / bn, S.rp_ft[ib] / bn);
                                static const char* rl[3] = {"4.2 23.7 31.4 23.7 11.8 3.9 1.0 0.4", "7.4 25.3 26.3 20.0 11.4 5.9 2.4 1.3", "9.4 22.4 26.3 16.4 12.1 7.8 3.1 2.5"};
                                std::printf("\n         length %% by 5 m 0-5..35+:"); for (int q = 0; q < 8; ++q) std::printf(" %.1f", 100.0 * S.rp_lh[ib][q] / bn);
                                std::printf(" (%s) | flight over 3 s %.1f%% (0, the real cut)", rl[ib], 100.0 * S.rp_l3[ib] / bn);
                                const char* kn[4] = {"short", "to feet", "die-at", "lofted"};
                                for (int q = 0; q < 4; ++q) if (S.rp_kk[ib][q]) { const double kn2 = S.rp_kk[ib][q]; std::printf("\n         %s %.0f%%: %.1f m, struck %.1f, arrives %.1f m/s", kn[q], 100.0 * kn2 / bn, S.rp_kl[ib][q] / kn2, S.rp_v0[ib][q] / kn2, S.rp_va[ib][q] / kn2); } } } } }
                std::printf("\n     by spell length: "); for (int b = 0; b < 4; ++b) { const double n = std::max(1L, S.sp_n[b]);
                    std::printf("%s s %.1f a team-match, net %.1f (%.1f) m, %.2f (%.2f) m/s; ", bl[b], S.sp_n[b] / tm, S.sp_net[b] / n, rn[b], S.sp_path[b] / std::max(1e-9, S.sp_dur[b]), rv[b]); }
                std::printf("\n");
            }
            {   // §8.233 CARRY DIAG (World::carryDiag; the carrier 1 s+ into his spell, in play, per tick)
                const auto& D = S.cd; const double n = std::max(1L, D.n);
                std::printf("   CARRY DIAG (§8.233): %ld ticks | brain wish %.2f (full %.0f%%) | after share %.2f | final desire %.2f, going back to the ball %.0f%% | gait %.2f | top %.2f m/s | wanted %.2f | speed %.2f | cos(vel, desire) %.2f\n",
                            D.n, D.wish / n, 100 * D.wfull / n, D.after / n, D.desire / n, 100 * D.chase / n, D.gait / n, D.top / n, D.vw / n, D.v1 / n, D.ang / std::max(1L, D.contact));
                std::printf("     speed %% by m/s 0..7+:"); for (int q = 0; q < 8; ++q) std::printf(" %.1f", 100 * D.vb[q] / n);
                { long tn = 0; for (int q = 0; q < ai::kWhyCount; ++q) tn += S.cw_n[q];
                  std::printf("     by his why (%% of ticks | cos(vel, move) | m/s):"); for (int q = 0; q < ai::kWhyCount; ++q) if (S.cw_n[q] * 100 > tn) std::printf(" %s %.0f%% %.2f %.2f;", ai::kWhyNames[q], 100.0 * S.cw_n[q] / tn, S.cw_cos[q] / S.cw_n[q], S.cw_v[q] / S.cw_n[q]);
                  std::printf(" his move turns %.1f deg a tick, 45+ deg %.1f%% of ticks\n", S.cw_turn / std::max(1L, S.cw_fn), 100.0 * S.cw_flip / std::max(1L, S.cw_fn)); }
                std::printf(" | wanted %% by m/s:"); for (int q = 0; q < 8; ++q) std::printf(" %.1f", 100 * D.vwb[q] / n); std::printf("\n");
            }
            {   // §8.232 HOLD OVERRUN
                const double n = std::max(1L, S.ov_spells);
                std::printf("   HOLD OVERRUN (§8.232; outfield spells 0.3 s+ in play): drawn hold mean %.2f s, spell %.2f s, past the hold %.2f s; past by <=0.1 / 0.1-0.5 / 0.5-1 / 1-2 / 2+ s %%: %.1f / %.1f / %.1f / %.1f / %.1f; overrun ticks by his why:",
                            S.ov_drawn / n, S.ov_act / n, S.ov_sum / n, 100 * S.ov_n[0] / n, 100 * S.ov_n[1] / n, 100 * S.ov_n[2] / n, 100 * S.ov_n[3] / n, 100 * S.ov_n[4] / n);
                for (int q = 0; q < ai::kWhyCount; ++q) if (S.ov_why[q] * 50 > S.ov_ticks) std::printf(" %s %.0f%%", ai::kWhyNames[q], 100.0 * S.ov_why[q] / std::max(1L, S.ov_ticks));
                std::printf("\n");
            }
            std::printf("   ARRIVE in their crossing zone (0-18 m, |y| 14+), a team-match (real StatsBomb PL 15/16, benchmarks_statsbomb_cross.py arrive): carried in %.2f (8.76); completed passes in %.2f (12.89), from wide %.2f (8.53); within it %.2f (5.79)\n",
                        S.ar_carry / tm, S.ar_pass / tm, S.ar_pass_wide / tm, S.ar_within / tm);
            static const double re[2][3] = {{2.6, 4.5, 9.8}, {9.4, 15.1, 22.1}};
            std::printf("   ENTRIES into the last 35 m by |y| there, centre / mid / wide:");
            for (int kk = 0; kk < 2; ++kk)
                std::printf(" %s %.1f / %.1f / %.1f (%.1f / %.1f / %.1f);", kk ? "passed" : "carried", S.iw_e[kk][0] / tm, S.iw_e[kk][1] / tm, S.iw_e[kk][2] / tm, re[kk][0], re[kk][1], re[kk][2]);
            std::printf("\n");
        }
        for (int f = 0; f < 2; ++f) {   // §8.187 HOLD SPOT
            const double n = std::max(1L, S.hs_n[f]);
            std::printf("HOLD SPOT (§8.187; the side without it, holders, 5 Hz, ball %s): %.0f a team-match | spot moves under 2 / 2-5 / 5-10 / 10+ m/s %.1f / %.1f / %.1f / %.1f%%; "
                        "he moves %.1f / %.1f / %.1f / %.1f%% | lag mean %.2f m; per 0.2 s the spot adds %.3f m (jumps 10+ m/s %.3f), he closes %.3f\n",
                        f ? "free (their pass / loose)" : "carried by them", S.hs_n[f] / tm, 100 * S.hs_sp[f][0] / n, 100 * S.hs_sp[f][1] / n, 100 * S.hs_sp[f][2] / n, 100 * S.hs_sp[f][3] / n,
                        100 * S.hs_mv[f][0] / n, 100 * S.hs_mv[f][1] / n, 100 * S.hs_mv[f][2] / n, 100 * S.hs_mv[f][3] / n, S.hs_lag[f] / n, S.hs_add[f] / n, S.hs_jump_add[f] / n, S.hs_close[f] / n);
            static const char* rn[ai::kRoleCount] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
            std::printf("   his lag p25 / median / p75 m by role:");
            for (int r = 0; r < ai::kRoleCount; ++r) {
                auto v = S.hs_rl[f][r]; if (v.empty()) continue; std::sort(v.begin(), v.end());
                std::printf(" %s %.1f / %.1f / %.1f (%zu);", rn[r], v[v.size() / 4], v[v.size() / 2], v[v.size() * 3 / 4], v.size());
            }
            std::printf("\n");
        }
        std::printf("RECOVERY (the side without it, outfielders, 5 Hz, by s since it lost it; real DFL benchmarks_tracking_recover.py):\n"
                    "   since  share | under 2 / 2-5 / 5+ m/s | 5+ back | mean m/s, back m/s\n");
        long s0 = 0, s1 = 0, s2 = 0, fb = 0; double sv = 0, sb = 0;
        for (int i = 0; i < 5; ++i) {
            const long n = S.rc_n[i]; if (!n) continue;
            std::printf("   %5s %5.1f%% | %5.1f %5.1f %5.1f | %5.1f | %.2f, %+.2f\n", lab[i], 100.0 * n / tot, 100.0 * S.rc_s[i][0] / n,
                        100.0 * S.rc_s[i][1] / n, 100.0 * S.rc_s[i][2] / n, 100.0 * S.rc_fb[i] / n, S.rc_v[i] / n, S.rc_back[i] / n);
            s0 += S.rc_s[i][0]; s1 += S.rc_s[i][1]; s2 += S.rc_s[i][2]; fb += S.rc_fb[i]; sv += S.rc_v[i]; sb += S.rc_back[i];
        }
        long fast = 0; for (int w = 0; w < ai::kWhyCount; ++w) fast += S.rc_fast[w][0] + S.rc_fast[w][1] + S.rc_fast[w][2];
        if (fast) {
            std::printf("   5+ m/s by why, %% of the side's 5+ steps (back / up / across):");
            for (int w = 0; w < ai::kWhyCount; ++w) {
                const long n = S.rc_fast[w][0] + S.rc_fast[w][1] + S.rc_fast[w][2];
                if (n * 200 >= fast) std::printf(" %s %.1f (%.1f/%.1f/%.1f);", ai::kWhyNames[w], 100.0 * n / fast, 100.0 * S.rc_fast[w][0] / fast,
                                                 100.0 * S.rc_fast[w][1] / fast, 100.0 * S.rc_fast[w][2] / fast);
            }
            static const char* rn[ai::kRoleCount] = {"CB", "FB", "DM/CM", "AM", "WIDE", "ST"};
            std::printf("\n   of which hold shape with the ball inside 40 m of their goal %.1f (%.1f/%.1f/%.1f)", 100.0 * (S.rc_hold_near[0] + S.rc_hold_near[1] + S.rc_hold_near[2]) / fast,
                        100.0 * S.rc_hold_near[0] / fast, 100.0 * S.rc_hold_near[1] / fast, 100.0 * S.rc_hold_near[2] / fast);
            for (int z = 0; z < 2; ++z)
                if (S.rc_zn[z])
                    std::printf("\n   5+ m/s %s: %.1f%% of steps; back / up / across %.2f / %.2f / %.2f%% of them", z ? "further out" : "ball inside 40 m of their goal",
                                100.0 * S.rc_zn[z] / tot, 100.0 * S.rc_z[z][0] / S.rc_zn[z], 100.0 * S.rc_z[z][1] / S.rc_zn[z], 100.0 * S.rc_z[z][2] / S.rc_zn[z]);
            static const char* kl[5] = {"0-2", "2-4", "4-6", "6-10", "10+"};
            for (int z = 0; z < 2; ++z) {
                std::printf("\n   5+ m/s back %s by s since lost (share of the zone's steps):", z ? "further out" : "inside 40 m");
                for (int i = 0; i < 5; ++i)
                    if (S.rc_zk[z][i]) std::printf(" %s %.1f (%.0f%%);", kl[i], 100.0 * S.rc_zkb[z][i] / S.rc_zk[z][i], 100.0 * S.rc_zk[z][i] / S.rc_zn[z]);
            }
            std::printf("\n   holders inside 40 m by metres off their spot <3 / 3-8 / 8-15 / 15+: share of holder steps, 5+ back:");
            {
                long gt = 0; for (long g : S.rc_gap) gt += g;
                for (int i = 0; i < 4; ++i) if (gt && S.rc_gap[i]) std::printf(" %.0f%% %.1f;", 100.0 * S.rc_gap[i] / gt, 100.0 * S.rc_gapb[i] / S.rc_gap[i]);
            }
            std::printf("\n   5+ m/s by role, %% of the side's 5+ steps:");
            for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %.1f%%;", rn[r], 100.0 * S.rc_fast_role[r] / fast);
            std::printf("\n");
        }
        if (tot) std::printf("     all        | %5.1f %5.1f %5.1f | %5.1f | %.2f, %+.2f\n", 100.0 * s0 / tot, 100.0 * s1 / tot, 100.0 * s2 / tot,
                             100.0 * fb / tot, sv / tot, sb / tot);
    }
    for (int ph = 0; ph < 2; ++ph) {
        long tot = 0, tt = 0;
        for (int bd = 0; bd < 10; ++bd) for (int r = 0; r < ai::kRoleCount; ++r) { tot += S.dp_n[ph][bd][r]; tt += S.dp_n[0][bd][r] + S.dp_n[1][bd][r]; }
        std::printf("DEFENDING SHAPE, %s (benchmarks_tracking_possession.py the same; %.1f%% of frames): band, by role\n",
                    ph ? "TRANSITION (0-6 s since it lost it)" : "SETTLED (6 s+ since it lost it)", tt ? 100.0 * tot / tt : 0.0);
        for (int bd = 0; bd < 10; ++bd) {
            std::printf("  %3d-%-3d", bd * 10, bd * 10 + 10);
            for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %6.1f", S.dp_n[ph][bd][r] ? S.dp_s[ph][bd][r] / S.dp_n[ph][bd][r] : 0.0);
            std::printf("\n");
        }
    }
    {   // §8.142: real DFL, benchmarks_tracking_lag.py (CB FB DM/CM AM WIDE ST)
        static const double kReal[10][4][6] = {
            {{6.3, 8.7, 12.0, 26.2, 17.1, 38.0}, {7.7, 10.4, 13.8, 27.4, 19.3, 39.0}, {9.9, 13.7, 18.2, 32.5, 24.7, 40.6}, {11.8, 14.9, 20.4, 32.6, 26.1, 43.7}},
            {{9.3, 12.1, 15.1, 23.9, 19.0, 35.5}, {11.6, 14.5, 17.6, 28.5, 23.8, 37.4}, {14.7, 18.5, 22.0, 35.8, 28.3, 43.1}, {17.2, 20.8, 25.8, 37.2, 31.9, 46.7}},
            {{14.0, 16.1, 19.5, 26.1, 23.3, 37.3}, {17.0, 18.9, 23.0, 30.7, 26.6, 40.2}, {19.8, 22.3, 27.3, 37.7, 32.1, 47.4}, {23.5, 26.5, 33.0, 43.8, 38.3, 52.4}},
            {{19.3, 21.5, 26.0, 33.6, 30.0, 41.3}, {22.8, 25.3, 30.8, 39.1, 35.2, 47.1}, {25.4, 28.6, 34.7, 42.9, 38.6, 51.5}, {29.8, 32.7, 40.0, 49.8, 45.2, 57.8}},
            {{25.7, 26.9, 32.5, 41.1, 36.4, 47.8}, {27.5, 29.0, 35.8, 44.4, 39.2, 50.2}, {30.8, 32.8, 39.0, 48.2, 43.9, 55.1}, {35.1, 38.5, 45.7, 56.0, 51.0, 62.7}},
            {{30.9, 33.2, 39.2, 48.6, 42.9, 53.7}, {32.7, 34.9, 41.4, 51.0, 45.6, 56.6}, {35.3, 38.4, 45.0, 53.7, 49.1, 59.8}, {39.8, 42.9, 51.1, 61.9, 56.7, 67.8}},   // G5.104: 50-100 m
            {{35.9, 38.4, 44.9, 54.8, 49.4, 59.2}, {36.8, 39.1, 46.1, 56.2, 50.7, 61.1}, {39.6, 42.3, 50.0, 59.5, 54.5, 64.7}, {43.4, 46.8, 55.5, 66.9, 61.6, 72.8}},
            {{40.0, 42.5, 50.3, 61.1, 55.3, 65.4}, {41.6, 44.6, 52.7, 62.7, 57.4, 67.6}, {43.8, 46.7, 55.4, 65.2, 60.2, 70.5}, {46.4, 49.5, 59.0, 72.3, 65.8, 77.8}},
            {{43.2, 46.0, 54.9, 67.6, 60.9, 72.4}, {44.9, 47.5, 56.5, 70.3, 62.1, 73.7}, {46.6, 49.7, 59.6, 71.5, 65.4, 77.3}, {49.5, 52.1, 62.8, 77.4, 71.5, 84.1}},
            {{47.6, 50.5, 61.3, 77.4, 68.8, 82.0}, {49.7, 53.2, 61.9, 77.2, 71.3, 82.9}, {50.8, 53.4, 63.8, 80.5, 72.3, 86.1}, {52.1, 54.9, 65.0, 81.5, 74.5, 89.6}}};
        static const char* kVb[4] = {"away", "still", "coming 2-5", "coming 5+"};
        std::printf("SETTLED SHAPE BY THE BALL'S SPEED AT THEM over 1 s (benchmarks_tracking_lag.py; real DFL in brackets): band, ball, frames | CB FB DM/CM AM WIDE ST\n");
        for (int bd = 0; bd < 10; ++bd)
            for (int vb = 0; vb < 4; ++vb) {
                if (S.dl_n[bd][vb] < 20) continue;
                std::printf("  %3d-%-3d %-11s %6ld |", bd * 10, bd * 10 + 10, kVb[vb], S.dl_n[bd][vb]);
                for (int r = 0; r < ai::kRoleCount; ++r)
                    std::printf(" %5.1f (%4.1f)", S.dl_k[bd][vb][r] ? S.dl_s[bd][vb][r] / S.dl_k[bd][vb][r] : 0.0, kReal[bd][vb][r]);
                std::printf("\n");
            }
    }
    {   // §8.143: real DFL, benchmarks_tracking_lag.py, the side in possession (CB FB DM/CM AM WIDE ST | line / front)
        static const double kReal[5][4][8] = {
            {{25.0, 22.6, 17.9, 10.5, 13.6, 8.5, 3.5, 2.2}, {36.9, 25.7, 23.2, 14.4, 14.4, 9.6, 4.8, 5.0}, {42.7, 31.3, 28.0, 18.6, 17.2, 13.3, 6.5, 7.5}, {44.0, 34.1, 30.1, 19.6, 19.2, 15.2, 8.5, 9.2}},
            {{36.1, 25.5, 23.2, 16.4, 15.7, 11.0, 7.3, 7.7}, {39.7, 28.7, 26.7, 18.4, 18.0, 13.1, 9.6, 10.8}, {44.3, 34.2, 31.0, 22.1, 21.4, 16.6, 11.9, 13.6}, {47.7, 38.0, 34.8, 25.7, 24.4, 19.8, 14.4, 15.6}},
            {{40.0, 30.2, 27.8, 21.6, 20.6, 15.2, 12.0, 12.8}, {44.8, 33.6, 31.6, 23.6, 23.8, 19.5, 15.3, 16.5}, {50.0, 38.6, 36.4, 27.0, 27.3, 22.8, 17.8, 19.6}, {55.1, 43.9, 42.0, 32.5, 31.7, 26.3, 21.1, 23.0}},
            {{45.1, 35.4, 33.6, 26.4, 25.8, 20.8, 17.1, 18.0}, {50.6, 40.0, 37.8, 30.9, 30.3, 25.6, 20.8, 22.2}, {55.5, 44.7, 42.6, 34.7, 33.9, 28.9, 23.8, 26.0}, {60.8, 50.5, 48.3, 39.2, 38.3, 33.1, 27.5, 29.7}},
            {{52.5, 41.9, 39.7, 31.5, 31.2, 27.1, 22.6, 23.7}, {56.5, 45.3, 43.9, 35.7, 35.3, 30.4, 26.0, 27.6}, {61.1, 50.4, 48.4, 40.3, 40.2, 34.5, 29.6, 31.7}, {66.5, 56.9, 54.4, 46.0, 44.3, 38.8, 33.4, 35.9}}};
        static const char* kVb[4] = {"back", "still", "forward 2-5", "forward 5+"};
        {   // §8.145: real DFL, benchmarks_tracking_runs.py
            static const double kG[4][11] = {{0.03, 0.19, 0.82, 0.86, 0.73, 0.58, 0.55, 0.47, 0.42, 0.37, 0.37}, {0.02, 0.14, 0.73, 0.87, 0.66, 0.60, 0.57, 0.54, 0.48, 0.45, 0.44},
                                             {0.03, 0.16, 0.58, 0.68, 0.60, 0.53, 0.51, 0.50, 0.52, 0.50, 0.51}, {0.05, 0.18, 0.54, 0.59, 0.47, 0.42, 0.41, 0.39, 0.39, 0.40, 0.41}};
            static const char* kZ[4] = {"0-18", "18-35", "35-52", "52+"};
            std::printf("MEN BY GAP short of their line a frame (2 m bins from -4, - = past it; benchmarks_tracking_runs.py, real DFL count in brackets) count / speed at goal:\n");
            for (int z = 0; z < 4; ++z) {
                if (!S.gb_f[z]) continue;
                std::printf("   ball %-5s", kZ[z]);
                for (int g = 0; g < 11; ++g) std::printf(" %.2f (%.2f) /%4.1f;", static_cast<double>(S.gb_k[z][g]) / S.gb_f[z], kG[z][g], S.gb_v[z][g] / std::max(1L, S.gb_k[z][g]));
                std::printf("\n");
            }
            static const double kQ[4][ai::kRoleCount][5] = {
                {{4.2, 25.6, 37.0, 43.3, 48.1}, {4.5, 11.8, 23.5, 33.4, 40.5}, {4.3, 10.8, 19.9, 27.6, 35.2}, {1.7, 4.5, 9.7, 16.2, 21.6}, {1.1, 3.6, 8.7, 15.9, 22.9}, {0.6, 1.9, 4.1, 8.4, 14.4}},
                {{14.7, 28.7, 33.9, 38.0, 41.7}, {6.9, 13.6, 21.6, 29.4, 35.4}, {6.2, 11.9, 18.7, 24.7, 30.4}, {2.1, 4.5, 9.4, 14.9, 19.8}, {1.9, 4.2, 8.2, 13.4, 20.2}, {0.5, 1.5, 3.2, 6.9, 11.8}},
                {{23.5, 28.6, 32.5, 35.9, 39.2}, {8.9, 15.6, 22.1, 28.3, 33.4}, {8.1, 14.1, 19.5, 24.2, 28.9}, {2.7, 5.6, 10.5, 15.0, 19.6}, {1.9, 4.6, 9.2, 14.7, 20.2}, {0.3, 1.5, 3.7, 7.6, 12.7}},
                {{26.7, 31.1, 35.4, 40.0, 44.6}, {11.5, 18.6, 25.9, 32.2, 37.8}, {11.9, 17.6, 23.2, 29.1, 34.2}, {3.4, 7.0, 11.4, 16.6, 22.4}, {2.0, 5.0, 10.6, 18.4, 25.9}, {-0.3, 1.2, 3.1, 7.0, 14.7}}};
            static const char* kRn[ai::kRoleCount] = {"CB", "FB", "DM", "AM", "WIDE", "ST"};
            std::printf("EACH ROLE's gap short of their line, p10/p25/median/p75/p90 (benchmarks_tracking_runs.py, real DFL in brackets):\n");
            for (int z = 0; z < 4; ++z) {
                std::printf("   ball %-5s", kZ[z]);
                for (int r = 0; r < ai::kRoleCount; ++r) {
                    auto& v = S.rq[z][r];
                    if (v.empty()) continue;
                    std::sort(v.begin(), v.end());
                    auto at = [&](double f) { return static_cast<double>(v[std::min(v.size() - 1, static_cast<std::size_t>(f * v.size()))]); };
                    std::printf(" %s %.1f/%.1f/%.1f/%.1f/%.1f (%.1f/%.1f/%.1f/%.1f/%.1f);", kRn[r], at(.1), at(.25), at(.5), at(.75), at(.9),
                                kQ[z][r][0], kQ[z][r][1], kQ[z][r][2], kQ[z][r][3], kQ[z][r][4]);
                }
                std::printf("\n");
            }
            {   // §8.148: a MAN of each role — % of his frames -2..0 / 0..2 / 2..4 m short (benchmarks_tracking_runs.py EACH MAN)
                static const double kM[4][ai::kRoleCount][3] = {
                    {{0.8, 4.6, 4.0}, {1.1, 3.6, 3.7}, {1.0, 3.9, 3.9}, {2.2, 8.7, 10.8}, {2.7, 11.1, 11.8}, {3.9, 20.5, 23.1}},
                    {{0.6, 2.6, 2.1}, {0.6, 1.7, 3.2}, {0.4, 1.9, 3.4}, {1.1, 7.9, 11.8}, {1.6, 8.6, 13.1}, {4.4, 26.3, 25.7}},
                    {{0.2, 0.6, 0.6}, {0.4, 1.2, 2.0}, {0.4, 1.1, 1.9}, {1.5, 5.4, 8.3}, {2.0, 7.8, 11.3}, {5.8, 22.9, 22.5}},
                    {{0.1, 0.1, 0.1}, {0.2, 0.8, 1.3}, {0.2, 0.5, 1.0}, {1.6, 3.3, 6.3}, {2.1, 7.0, 10.0}, {7.9, 24.7, 21.9}}};
                std::printf("EACH MAN by role, %% of his frames -2..0 / 0..2 / 2..4 m short of their line (real DFL in brackets):\n");
                for (int z = 0; z < 4; ++z) {
                    std::printf("   ball %-5s", kZ[z]);
                    for (int r = 0; r < ai::kRoleCount; ++r) {
                        const auto& v = S.rq[z][r];
                        if (v.empty()) continue;
                        double k[3] = {};
                        for (float x : v) { if (x >= -2 && x < 0) ++k[0]; else if (x >= 0 && x < 2) ++k[1]; else if (x >= 2 && x < 4) ++k[2]; }
                        std::printf(" %s %.1f/%.1f/%.1f (%.1f/%.1f/%.1f);", kRn[r], 100 * k[0] / v.size(), 100 * k[1] / v.size(), 100 * k[2] / v.size(), kM[z][r][0], kM[z][r][1], kM[z][r][2]);
                    }
                    std::printf("\n");
                }
            }
            auto med = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
            long rt = 0; for (int z = 0; z < 4; ++z) rt += S.rn_n[z];
            std::printf("RUNS (0-12 m short or past, 4+ m/s at goal, 0.6 s+; real DFL in brackets): %.1f a team-match (209.1); by the ball's zone 0-18 %.1f (22.9) 18-35 %.1f (61.7) 35-52 %.1f (64.5) 52+ %.1f (60.0)\n",
                        rt / tm, S.rn_n[0] / tm, S.rn_n[1] / tm, S.rn_n[2] / tm, S.rn_n[3] / tm);
            std::printf("   by role CB %.1f (7.9) FB %.1f (17.4) DM %.1f (24.9) AM %.1f (22.7) WIDE %.1f (73.9) ST %.1f (62.4); medians: starts %.1f m short (8.4), gets to %.1f (3.9), lasts %.1f s (1.8); past the line %.0f%% (7%%)\n",
                        S.rn_r[0] / tm, S.rn_r[1] / tm, S.rn_r[2] / tm, S.rn_r[3] / tm, S.rn_r[4] / tm, S.rn_r[5] / tm, med(S.rn_g0), med(S.rn_min), med(S.rn_len), 100.0 * S.rn_past / std::max(1L, rt));
            if (!S.rn_mv.empty()) {   // §8.194 run speed — benchmarks_tracking_runs.py
                auto q = [](std::vector<double> v, double f) { std::sort(v.begin(), v.end()); return v[static_cast<std::size_t>(f * (v.size() - 1))]; };
                long six = 0; for (double v : S.rn_pk) six += v >= 6;
                std::printf("   speed at their goal over the run, mean p25/med/p75 %.2f / %.2f / %.2f m/s (4.48 / 4.93 / 5.55); peak %.2f / %.2f / %.2f (4.75 / 5.45 / 6.40); peak 6+ m/s %.0f%% (34)\n",
                            q(S.rn_mv, .25), q(S.rn_mv, .5), q(S.rn_mv, .75), q(S.rn_pk, .25), q(S.rn_pk, .5), q(S.rn_pk, .75), 100.0 * six / S.rn_pk.size());
            }
            {   // §8.193 every run by his order at its start
                std::printf("   RUNS by his order at the start: a team-match | gets to m short median | his target's gap at the end median:");
                for (int w = 0; w < ai::kWhyCount + 2; ++w) {
                    if (S.rn_wm[w].size() < 8) continue;
                    const char* nm = w == ai::kWhyCount ? "FRONT MAN" : w == ai::kWhyCount + 1 ? "SECOND MAN" : ai::kWhyNames[w];
                    std::printf(" %s %.1f | %.1f | %.1f;", nm, S.rn_wm[w].size() / tm, med(S.rn_wm[w]), med(S.rn_wt[w]));
                }
                std::printf("\n");
            }
            std::printf("   the ball not going forward: %.1f a team-match (41.7), gets to %.1f m short (4.3); going forward 2+: %.1f (167.4), gets to %.1f (3.9); men on a RunLine job %.2f a frame\n",
                        S.rn_nb[0] / tm, med(S.rn_minb[0]), S.rn_nb[1] / tm, med(S.rn_minb[1]), static_cast<double>(S.run_why) / std::max(1L, S.gb_f[0] + S.gb_f[1] + S.gb_f[2] + S.gb_f[3]));
            std::printf("   RunLine: eligible man-seconds (0-12 m short, ball under 2 m/s on) / starts a team-match:");
            for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %.0f / %.1f;", kRn[r], S.run_el[r] / 5.0 / tm, S.run_st[r] / tm);
            std::printf(" (0-12 m man-s %.0f, carried %.0f, slow %.0f)\n", S.run_c[0] / 5.0 / tm, S.run_c[1] / 5.0 / tm, S.run_c[2] / 5.0 / tm);
        }
        {   // §8.151: the front man 4+ m short with the ball 20-50 m out — what he is
            static const char* kC[9] = {"on the ball", "the pass's man", "FRONT job", "SECOND job", "box runner", "RunLine", "no front job (not ours/live)", "hold, no line job", "other"};
            long t = 0; for (long v : S.ft_c) t += v;
            std::printf("FRONT MAN 4+ m SHORT (ball 20-50 m out), what he is: share %% / mean gap:");
            for (int i = 0; i < 9; ++i) if (S.ft_c[i]) std::printf(" %s %.0f%% / %.1f;", kC[i], 100.0 * S.ft_c[i] / std::max(1L, t), S.ft_g[i] / S.ft_c[i]);
            if (S.ft_c[2]) {
                std::sort(S.ft_age.begin(), S.ft_age.end());
                std::printf("\n   the FRONT job man then: his target %.1f m short, his speed at goal %.2f m/s (ordered %.2f), the line's %.2f m/s, in the job p25/median/p75 %.1f / %.1f / %.1f s",
                            S.ft_tg / S.ft_c[2], S.ft_v / S.ft_c[2], S.ft_cmd / S.ft_c[2], S.ft_lv / S.ft_c[2], S.ft_age[S.ft_age.size() / 4], S.ft_age[S.ft_age.size() / 2], S.ft_age[3 * S.ft_age.size() / 4]);
            }
            std::printf("\n");
        }
        {   // §8.150: ball-still runs by the runner's order at the run's start
            std::printf("BALL-STILL RUNS by his order at the start (a team-match):");
            for (int w = 0; w < ai::kWhyCount + 2; ++w)
                if (S.rn_whn[w]) std::printf(" %s %.1f;", w < ai::kWhyCount ? ai::kWhyNames[w] : w == ai::kWhyCount ? "FRONT MAN" : "SECOND MAN", S.rn_whn[w] / tm);
            std::printf("\n");
        }
        {   // §8.148: the sides' role mix (real: the 7 DFL matches' starters, 14 sides) — the strip by their line is 58% STs (DFL)
            static const double kRo[ai::kRoleCount] = {2.21, 1.57, 2.07, 0.79, 2.00, 1.36};
            static const char* kRn3[ai::kRoleCount] = {"CB", "FB", "DM", "AM", "WIDE", "ST"};
            std::printf("ROLES ON a side (outfield at full time, real DFL starters in brackets):");
            for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %s %.2f (%.2f);", kRn3[r], S.ro_n[r] / static_cast<double>(std::max(1L, S.ro_sides)), kRo[r]);
            std::printf("\n");
        }
        {   // §8.146: real DFL, benchmarks_tracking_linegap.py — [bm][band]: share %, front man median, men dA, d(gap), gap median; slope by role
            static const double kL[2][5][5] = {{{11.9, 2.4, -2.43, 0.44, 7.2}, {24.7, 1.7, -1.04, 0.10, 6.4}, {24.2, 1.2, -0.03, -0.03, 5.8}, {29.1, 0.5, 0.83, -0.37, 5.0}, {10.1, -0.1, 1.85, -0.81, 4.2}},
                                               {{57.5, 2.3, -3.34, 0.49, 6.9}, {22.8, 1.9, -1.15, 0.12, 6.6}, {10.3, 1.4, -0.13, -0.08, 5.9}, {6.4, 0.8, 0.78, -0.32, 5.4}, {3.0, 0.5, 2.18, -0.66, 4.6}}};
            static const double kS[2][ai::kRoleCount] = {{0.77, 0.79, 0.79, 0.78, 0.78, 0.77}, {0.92, 0.85, 0.77, 0.74, 0.76, 0.77}};
            static const double kGm[2][ai::kRoleCount][5] = {{{4.5, 3.6, 4.0, 3.2, 3.5}, {9.9, 9.1, 8.8, 8.8, 7.5}, {10.5, 9.8, 9.7, 8.9, 8.3}, {8.6, 7.2, 7.2, 5.7, 5.2}, {7.8, 7.0, 6.1, 5.1, 4.6}, {4.0, 3.1, 2.6, 1.9, 1.6}},
                                                             {{6.6, 7.2, 6.0, 7.7, 6.6}, {9.4, 10.1, 9.4, 9.6, 9.2}, {10.8, 9.9, 9.3, 9.5, 9.1}, {9.1, 7.9, 7.0, 6.4, 6.0}, {7.3, 6.8, 6.4, 5.9, 5.2}, {4.1, 3.4, 3.0, 2.1, 2.3}}};
            static const char* kD[5] = {"drop 2+", "drop .5-2", "still", "up .5-2", "up 2+"};
            static const char* kRn2[ai::kRoleCount] = {"CB", "FB", "DM", "AM", "WIDE", "ST"};
            auto medf = [](std::vector<float>& v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return static_cast<double>(v[v.size() / 2]); };
            {
                static const double kB[ai::kRoleCount][2] = {{8.0, 3.7}, {8.6, 4.5}, {7.8, 3.7}, {5.9, 3.3}, {6.3, 3.8}, {4.2, 2.8}};
                std::printf("EACH MAN's SPELL (5 s+ with the ball 18-52 m out; benchmarks_tracking_gapspread.py, real DFL in brackets): between-spell sd / within-spell sd of his gap:");
                for (int r = 0; r < ai::kRoleCount; ++r) {
                    auto& v = S.sp_mean[r];
                    if (v.size() < 10) continue;
                    double mu = 0; for (double x : v) mu += x; mu /= v.size();
                    double bv = 0; for (double x : v) bv += (x - mu) * (x - mu);
                    std::printf(" %s %.1f (%.1f) / %.1f (%.1f);", kRn2[r], std::sqrt(bv / v.size()), kB[r][0], std::sqrt(std::max(0.0, S.sp_w[r]) / std::max(1L, S.sp_wn[r])), kB[r][1]);
                }
                std::printf("\n");
            }
            std::printf("THEIR LINE MOVES over 1 s, our men 0-15 m short 1 s ago (ball ours 1 s, 18-52 m out; benchmarks_tracking_linegap.py, real DFL in brackets):\n");
            for (int bm = 0; bm < 2; ++bm) {
                long tot = 0; for (int kq = 0; kq < 5; ++kq) tot += S.lg_n[bm][kq];
                if (!tot) continue;
                std::printf("   %s: band | share %% | front man gap med | men dA | d(gap) | gap med\n", bm ? "ball going forward 2+" : "ball NOT going forward");
                for (int kq = 0; kq < 5; ++kq) {
                    const double m = static_cast<double>(std::max(1L, S.lg_m[bm][kq][ai::kRoleCount]));
                    std::printf("     %-10s | %4.1f (%4.1f) | %4.1f (%4.1f) | %5.2f (%5.2f) | %5.2f (%5.2f) | %4.1f (%4.1f)\n", kD[kq], 100.0 * S.lg_n[bm][kq] / tot, kL[bm][kq][0],
                                medf(S.lg_f[bm][kq]), kL[bm][kq][1], S.lg_dA[bm][kq][ai::kRoleCount] / m, kL[bm][kq][2], S.lg_dg[bm][kq][ai::kRoleCount] / m, kL[bm][kq][3],
                                medf(S.lg_g[bm][kq][ai::kRoleCount]), kL[bm][kq][4]);
                }
                std::printf("     slope dA/dL by role (1 = keeps his gap, 0 = holds his ground), gap med drop 2+ .. up 2+:\n");
                for (int r = 0; r < ai::kRoleCount; ++r) {
                    const double n1 = static_cast<double>(S.lg_s1[bm][r]);
                    if (n1 < 50) continue;
                    const double sl = (S.lg_xy[bm][r] - S.lg_sx[bm][r] * S.lg_sy[bm][r] / n1) / std::max(1e-9, S.lg_xx[bm][r] - S.lg_sx[bm][r] * S.lg_sx[bm][r] / n1);
                    std::printf("       %-4s %4.2f (%4.2f) |", kRn2[r], sl, kS[bm][r]);
                    for (int kq = 0; kq < 5; ++kq) std::printf(" %4.1f (%4.1f)", medf(S.lg_g[bm][kq][r]), kGm[bm][r][kq]);
                    std::printf("\n");
                }
            }
        }
        {   // §8.144: real DFL, benchmarks_tracking_shoulder.py: short of line, 0-1 %, 0-2 %, 4+ %, past %, 2nd behind, ST %, WIDE %
            static const double kR[10][8] = {{1.8, 30, 45, 16, 28.6, 4.1, 29, 36}, {1.6, 28, 54, 8, 16.3, 2.7, 46, 27}, {1.7, 22, 49, 10, 14.9, 2.8, 53, 25},
                                             {1.9, 18, 40, 15, 15.6, 3.1, 58, 26}, {2.0, 18, 38, 18, 17.1, 3.2, 61, 25}, {2.1, 15, 35, 20, 18.6, 3.4, 66, 22},
                                             {2.1, 16, 35, 21, 20.8, 3.7, 68, 21}, {2.1, 16, 34, 20, 23.5, 4.2, 71, 20}, {2.2, 17, 36, 18, 23.2, 4.5, 70, 20},
                                             {3.1, 17, 36, 25, 19.1, 5.6, 73, 18}};
            std::printf("FRONT MAN v THEIR LINE (our most advanced outfielder; benchmarks_tracking_shoulder.py, real DFL in brackets): band | m short | 0-1 m %% | 0-2 m %% | 4+ m %% | past %% | 2nd man behind m | ST %% | WIDE %%\n");
            for (int bd = 0; bd < 10; ++bd) {
                const double n = static_cast<double>(S.fm_n[bd]);
                if (n < 20) continue;
                std::printf("  %3d-%-3d | %4.1f (%3.1f) | %3.0f (%2.0f) | %3.0f (%2.0f) | %3.0f (%2.0f) | %4.1f (%4.1f) | %4.1f (%3.1f) | %3.0f (%2.0f) | %3.0f (%2.0f)\n", bd * 10, bd * 10 + 10,
                            S.fm_gap[bd] / n, kR[bd][0], 100 * S.fm_w1[bd] / n, kR[bd][1], 100 * S.fm_w2[bd] / n, kR[bd][2], 100 * S.fm_w4[bd] / n, kR[bd][3],
                            100 * S.fm_past[bd] / n, kR[bd][4], S.fm_gap2[bd] / n, kR[bd][5], 100 * S.fm_r[bd][5] / n, kR[bd][6], 100 * S.fm_r[bd][4] / n, kR[bd][7]);
            }
        }
        {
            static const double kQ[10][5] = {{0.8, 2.5, 5.5, 10.4, 16.7}, {0.6, 1.6, 3.3, 6.6, 12.3}, {0.5, 1.5, 3.2, 6.7, 11.6}, {0.5, 1.6, 3.5, 7.7, 12.5},
                                             {0.3, 1.5, 3.6, 7.5, 12.6}, {0.1, 1.5, 3.5, 7.0, 12.4}, {-0.3, 1.2, 3.1, 6.7, 13.0}, {-0.6, 1.1, 3.0, 6.5, 13.5},
                                             {-0.5, 1.0, 2.7, 6.3, 15.6}, {-0.2, 1.1, 3.1, 9.2, 21.1}};
            std::printf("   every ST, m short of their line p10 / p25 / p50 / p75 / p90 (real DFL in brackets):\n");
            for (int bd = 0; bd < 10; ++bd) {
                auto& w = S.st_short[bd];
                if (w.size() < 50) continue;
                std::sort(w.begin(), w.end());
                std::printf("  %3d-%-3d", bd * 10, bd * 10 + 10);
                const double at[5] = {0.1, 0.25, 0.5, 0.75, 0.9};
                for (int q = 0; q < 5; ++q) std::printf(" %5.1f (%5.1f)", w[static_cast<std::size_t>(at[q] * (w.size() - 1))], kQ[bd][q]);
                std::printf("\n");
            }
        }
        std::printf("POSSESSION SIDE, BALL STILL: by role, share / at / target (m off their line) for hold shape | attack the box | anything else\n");
        for (int bd = 0; bd < 5; ++bd) {
            std::printf("  %3d-%-3d", bd * 10, bd * 10 + 10);
            for (int r = 0; r < ai::kRoleCount; ++r) {
                const long t = S.sh_n[bd][r][0] + S.sh_n[bd][r][1] + S.sh_n[bd][r][2];
                std::printf(" |");
                for (int w = 0; w < 3; ++w)
                    if (S.sh_n[bd][r][w]) std::printf(" %2.0f%% %4.1f/%4.1f", 100.0 * S.sh_n[bd][r][w] / t, S.sh_at[bd][r][w] / S.sh_n[bd][r][w], S.sh_tg[bd][r][w] / S.sh_n[bd][r][w]);
                    else std::printf("  -");
            }
            std::printf("\n");
        }
        std::printf("POSSESSION SHAPE BY THE BALL'S SPEED FORWARD over 1 s (m off THEIR line; benchmarks_tracking_lag.py, real DFL in brackets): band, ball, frames | CB FB DM/CM AM WIDE ST | their line / our front man\n");
        for (int bd = 0; bd < 5; ++bd)
            for (int vb = 0; vb < 4; ++vb) {
                if (S.pl_n[bd][vb] < 20) continue;
                std::printf("  %3d-%-3d %-11s %6ld |", bd * 10, bd * 10 + 10, kVb[vb], S.pl_n[bd][vb]);
                for (int r = 0; r < ai::kRoleCount; ++r)
                    std::printf(" %5.1f (%4.1f)", S.pl_k[bd][vb][r] ? S.pl_s[bd][vb][r] / S.pl_k[bd][vb][r] : 0.0, kReal[bd][vb][r]);
                std::printf(" | %5.1f (%4.1f) / %5.1f (%4.1f)\n", S.pl_line[bd][vb] / S.pl_n[bd][vb], kReal[bd][vb][6], S.pl_front[bd][vb] / S.pl_n[bd][vb], kReal[bd][vb][7]);
            }
    }
    if (S.lo_f)
        std::printf("LANE in open play (settled 6 s+, ball 10-35 m out, |y| < 12; real DFL in brackets): a man within 1 m %.1f%% (43.6); 0/1/2/3+ %.1f / %.1f / %.1f / %.1f%% (56.4 / 36.9 / 6.3 / 0.4)\n",
                    100.0 * S.lo_1 / S.lo_f, 100.0 * S.lo_k[0] / S.lo_f, 100.0 * S.lo_k[1] / S.lo_f, 100.0 * S.lo_k[2] / S.lo_f, 100.0 * S.lo_k[3] / S.lo_f);
    if (S.cb_n)
        std::printf("   CENTRE-BACK PAIR there: gap %.1f m (7.1), their middle %.1f m off the ball's y (5.1)\n", S.cb_gap / S.cb_n, S.cb_mid / S.cb_n);
    std::printf("SETTLED WIDTH by band (ball m off the defenders' line), the pair's gap in m:\n");
    {
        static const char* wr[4] = {"CB", "FB", "WIDE", "DM/CM"};
        for (int r = 0; r < 4; ++r) {
            std::printf("    %-6s", wr[r]);
            long n = 0;
            for (int bd = 0; bd < 10; ++bd) { std::printf(" %5.1f", S.wg[r][bd] / std::max(1L, S.wg_n[r][bd])); n += S.wg_n[r][bd]; }
            std::printf("   (n %ld)\n", n);
        }
    }
    std::printf("DEFENDING SHAPE (the side without it; metres from its own line, ball band = ball m from that line):\n   band    frames  middle      CB      FB   DM/CM      AM    WIDE      ST\n");
    for (int k = 0; k < 10; ++k) {
        if (!S.ds_f[k]) continue;
        std::printf("   %2d-%-3d %7ld  %5.1f   ", 10 * k, 10 * k + 10, S.ds_f[k], S.ds_mid[k] / S.ds_f[k]);
        for (int r = 0; r < ai::kRoleCount; ++r) std::printf("  %6.1f", S.ds_n[k][r] ? S.ds_s[k][r] / S.ds_n[k][r] : 0.0);
        std::printf("   holders' target");
        for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %5.1f", S.dt_n[k][r] ? S.dt_s[k][r] / S.dt_n[k][r] : 0.0);
        std::printf(" | holders at");
        for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %5.1f", S.dt_n[k][r] ? S.dt_a[k][r] / S.dt_n[k][r] : 0.0);
        std::printf(" | back m/s");
        for (int r = 0; r < ai::kRoleCount; ++r) std::printf(" %4.1f", S.dt_n[k][r] ? S.dt_v[k][r] / S.dt_n[k][r] : 0.0);
        std::printf("\n");
    }
    std::printf("POSSESSION SHAPE (last touch, in play; metres from THEIR line by the ball's band):\n   band    frames  back/middle/front  ");
    for (int r = 0; r < ai::kRoleCount; ++r) std::printf("  %6s", kRoleName[r]);
    std::printf("\n");
    for (int k = 0; k < 10; ++k) {
        if (!S.ps_f[k]) continue;
        const double f = S.ps_f[k];
        std::printf("   %2d-%-3d %7ld  %5.1f/%5.1f/%5.1f   ", 10 * k, 10 * k + 10, S.ps_f[k], S.ps_back[k] / f, S.ps_mid[k] / f, S.ps_front[k] / f);
        for (int r = 0; r < ai::kRoleCount; ++r) { if (S.ps_n[k][r]) std::printf("  %6.1f", S.ps_s[k][r] / S.ps_n[k][r]); else std::printf("       -"); }
        std::printf("\n");
    }
    {
        const double n = std::max(1.0, S.fit_n), sl = (S.fit_bm - S.fit_b * S.fit_m / n) / std::max(1e-9, S.fit_bb - S.fit_b * S.fit_b / n);
        std::printf("   middle on the ball, from our goal: slope %.2f, offset %.1f m\n   each role ahead of the middle, ball 25-75 m off their line:", sl, S.fit_m / n - sl * S.fit_b / n);
        for (int r = 0; r < ai::kRoleCount; ++r) if (S.gap_n[r]) std::printf(" %s %+.1f;", kRoleName[r], S.gap_s[r] / S.gap_n[r]);
        std::printf("\n");
    }
    if (gt) std::fclose(gt);
    if (const char* tq = std::getenv("GAME_TECHNIQUES")) {   // R2: per technique, a team-match (+ tackles won)
        if (FILE* f = std::fopen(tq, "w")) {
            std::fprintf(f, "{\"team_matches\": %d, \"n\": {", 2 * matches);
            bool first = true;
            for (const auto& [c, n] : S.tq_n) { std::fprintf(f, "%s\"%s\": %ld", first ? "" : ", ", c.c_str(), n); first = false; }
            std::fprintf(f, "}, \"ok\": {");
            first = true;
            for (const auto& [c, n] : S.tq_ok) { std::fprintf(f, "%s\"%s\": %ld", first ? "" : ", ", c.c_str(), n); first = false; }
            std::fprintf(f, "}, \"players\": {");
            first = true;
            for (const auto& [k, n] : S.pq_n) { std::fprintf(f, "%s\"%s\": [%ld, %ld]", first ? "" : ", ", k.c_str(), n, S.pq_ok[k]); first = false; }
            std::fprintf(f, "}}\n");
            std::fclose(f);
        }
    }
    if (const char* pr = std::getenv("GAME_PIECE_RATES")) {   // mig 5132 calibration output
        if (FILE* f = std::fopen(pr, "w")) {
            std::fprintf(f, "{");
            bool first = true;
            for (const auto& [team, ch] : pr_chances) {
                std::fprintf(f, "%s\n \"%s\": {\"chances\": [", first ? "" : ",", team.c_str()); first = false;
                for (std::size_t i = 0; i < ch.size(); ++i) std::fprintf(f, "%s%ld", i ? "," : "", ch[i]);
                std::fprintf(f, "], \"presses\": [");
                const auto& pp = pr_presses[team];
                for (std::size_t i = 0; i < pp.size(); ++i) std::fprintf(f, "%s%ld", i ? "," : "", pp[i]);
                std::fprintf(f, "]}");
            }
            std::fprintf(f, "\n}\n");
            std::fclose(f);
        }
    }
    // §8.263 SCORECARD: GAME_SCORECARD=<path> writes the headline numbers as JSON for
    // game/scripts/scorecard.py (real side: benchmarks_statsbomb_scorecard.py). Same cuts as the lines above.
    if (const char* sc = std::getenv("GAME_SCORECARD")) {
        if (std::FILE* f = std::fopen(sc, "w")) {
            const double shots = S.shots[0] + S.shots[1], goals = S.goals[0] + S.goals[1];
            long fin[4] = {}; for (int g = 0; g < 5; ++g) for (int q = 0; q < 4; ++q) fin[q] += S.fn_gs[g][q];
            const double fn = std::max(1L, fin[0] + fin[1] + fin[2] + fin[3]);
            long tk = 0; for (int a = 0; a < 2; ++a) for (int z = 0; z < 3; ++z) tk += S.tkl[a][z];
            const double sb = std::max(1.0, shots);
            std::fprintf(f, "{\n  \"matches\": %d,\n  \"seed\": \"%s\",\n  \"stats\": {\n", matches, std::getenv("GAME_MATCH_SEED") ? std::getenv("GAME_MATCH_SEED") : "");
            const std::pair<const char*, double> kv[] = {
                {"goals_tm", goals / tm}, {"shots_tm", shots / tm}, {"conversion_pct", 100.0 * goals / sb},
                {"on_target_pct", 100.0 * (fin[0] + fin[1]) / fn}, {"blocked_pct", 100.0 * fin[2] / fn}, {"off_target_pct", 100.0 * fin[3] / fn},
                {"shots_lt12_pct", 100.0 * S.shot_band[0] / sb}, {"shots_12_18_pct", 100.0 * S.shot_band[1] / sb},
                {"shots_18_25_pct", 100.0 * S.shot_band[2] / sb}, {"shots_25p_pct", 100.0 * S.shot_band[3] / sb},
                {"scored_lt12_pct", 100.0 * S.band_goal[0] / std::max(1L, S.shot_band[0])}, {"scored_12_18_pct", 100.0 * S.band_goal[1] / std::max(1L, S.shot_band[1])},
                {"scored_18_25_pct", 100.0 * S.band_goal[2] / std::max(1L, S.shot_band[2])}, {"scored_25p_pct", 100.0 * S.band_goal[3] / std::max(1L, S.shot_band[3])},
                {"penalties_tm", S.pens / tm},
                {"passes_tm", S.passes / tm}, {"pass_completion_pct", 100.0 * S.pass_ok / std::max(1L, S.passes)},
                {"passes_under_pressure_pct", 100.0 * S.up_sum / std::max(1L, S.passes)},
                {"crosses_tm", S.crosses / tm}, {"switches_tm", S.switches / tm}, {"cutbacks_tm", S.cutbacks / tm},
                {"takeons_tm", S.takeon / tm}, {"takeon_success_pct", 100.0 * S.takeon_ok / std::max(1L, S.takeon)},
                {"carries10_tm", S.carry10 / tm}, {"pressures_tm", S.press / tm}, {"home_pressures_m", S.side_press[0] / (tm / 2)}, {"away_pressures_m", S.side_press[1] / (tm / 2)}, {"home_press_their_third_m", S.side_press_hi[0] / (tm / 2)}, {"away_press_their_third_m", S.side_press_hi[1] / (tm / 2)}, {"home_poss_pct", 100.0 * S.side_pass[0] / std::max(1L, S.side_pass[0] + S.side_pass[1])}, {"home_ppda", static_cast<double>(S.ppda_pass[1]) / std::max(1L, S.ppda_act[0])}, {"away_ppda", static_cast<double>(S.ppda_pass[0]) / std::max(1L, S.ppda_act[1])}, {"counterpress_pct", 100.0 * S.cpress / std::max(1L, S.press)},
                {"tackles_tm", tk / tm}, {"fouls_tm", S.fouls / tm}, {"aerial_duels_m", S.aer_d / nm}, {"headed_clearances_tm", S.aer_c / tm},
                {"throwins_tm", S.dead_n[2] / tm}, {"goalkicks_tm", S.dead_n[3] / tm}, {"corners_tm", S.dead_n[4] / tm},
                {"freekicks_tm", (S.dead_n[12] + S.dead_n[10]) / tm}, {"offsides_tm", S.dead_n[10] / tm},
                {"ball_in_play_pct", 100.0 * S.tick_live / std::max(1L, S.tick_n)},
            };
            const int n = static_cast<int>(sizeof(kv) / sizeof(kv[0]));
            for (int i = 0; i < n; ++i) std::fprintf(f, "    \"%s\": %.4f%s\n", kv[i].first, kv[i].second, i + 1 < n ? "," : "");
            std::fprintf(f, "  }\n}\n");
            std::fclose(f);
        }
    }
    // 12/03 (game-brains.md §10c slice 1): how often each engine behaviour fired in these matches — FH_BEHAVIOUR
    // markers' counts, zeros included. scripts/taxonomy/load_hits.py stores them for the taxonomy map.
    if (const char* hp = std::getenv("GAME_HITS_OUT")) {
        if (tax::writeHitsJson(hp, ticks * matches, matches)) std::printf("behaviour hits: %s\n", hp);
        else std::fprintf(stderr, "behaviour hits: could not write %s\n", hp);
    }
    return 0;
}
