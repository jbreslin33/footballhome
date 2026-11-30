-- 5176: R3 (11/30) — a technique rating WITHIN HIS POSITION. Finding: with no ratings on, the engine already reproduces most
-- of the real between-player spread from where a man plays and what he gets (8 matches, Arsenal v Leicester + Spurs v WBA,
-- outfielders with 15+ attempts: receiving engine sd 14.2 v real 15.0, r 0.90 with his R4 rating; driven medium pass r 0.50,
-- short push r 0.53). R4's percentile is mostly position (a keeper's 99 receiving is his situation), so applying it would
-- count the position twice. What is left inside a position (StatsBomb PL 2015/16, 30+ attempts, binomial noise removed):
-- short push 3.0 pts, driven medium 3.8, chip 4.8, long lofted 8.8, switch 9.1, receiving 10.8. role_rating = his success
-- shrunk toward HIS POSITION GROUP's mean by 20 attempts, then his percentile (1-99) within that group (10+ attempts, a
-- group of 8+); game_technique_effects acts on it (GameServer::applyTechniqueEffects), centred on 50 = his position's norm.
-- Groups as the harness: CB · FB (LB RB LWB RWB) · DM/CM (CDM CM) · AM (CAM LAM RAM) · WIDE (LM RM LW RW) · ST · GK; SUB = all
-- outfielders.
ALTER TABLE game_demo_player_techniques ADD COLUMN IF NOT EXISTS role_rating smallint;

WITH x AS (
    SELECT r.team_id, r.shirt, r.technique_id, r.n, r.success_pct,
           CASE WHEN p.position = 'CB' THEN 'CB'
                WHEN p.position IN ('LB','RB','LWB','RWB') THEN 'FB'
                WHEN p.position IN ('CDM','CM') THEN 'CM'
                WHEN p.position IN ('CAM','LAM','RAM') THEN 'AM'
                WHEN p.position IN ('LM','RM','LW','RW') THEN 'WIDE'
                WHEN p.position = 'ST' THEN 'ST'
                WHEN p.position = 'GK' THEN 'GK'
                ELSE 'OUT' END AS grp
      FROM game_demo_player_techniques r
      JOIN game_demo_players p ON p.team_id = r.team_id AND p.shirt = r.shirt
     WHERE r.n >= 10 AND r.success_pct IS NOT NULL
), g AS (   -- each group's mean, attempt-weighted; SUB ('OUT') men measured against every outfielder
    SELECT technique_id, grp, sum(success_pct * n) / sum(n) AS m, count(*) AS k FROM x WHERE grp <> 'OUT' GROUP BY 1, 2
    UNION ALL
    SELECT technique_id, 'OUT', sum(success_pct * n) / sum(n), count(*) FROM x WHERE grp <> 'GK' GROUP BY 1
), s AS (
    SELECT x.*, (x.success_pct * x.n + g.m * 20) / (x.n + 20) AS shrunk
      FROM x JOIN g ON g.technique_id = x.technique_id AND g.grp = x.grp AND g.k >= 8
), pr AS (
    SELECT team_id, shirt, technique_id,
           greatest(1, least(99, round(100 * percent_rank() OVER (PARTITION BY technique_id, grp ORDER BY shrunk))))::smallint AS rr
      FROM s
)
UPDATE game_demo_player_techniques r SET role_rating = pr.rr
  FROM pr WHERE pr.team_id = r.team_id AND pr.shirt = r.shirt AND pr.technique_id = r.technique_id;

COMMENT ON COLUMN game_demo_player_techniques.role_rating IS
  'R3 (mig 5176): his technique success shrunk toward his position group''s mean (20 attempts), percentile 1-99 within the group; what game_technique_effects acts on (50 = his position''s norm)';
