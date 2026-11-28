-- 5080: plan variable block_height → line_of_engagement (owner 11/28: "rename it as lineOfEngagement as that is what
-- coaches call it"). It is the coach's choice of WHERE we start defending; the block itself still slides with the
-- ball every tick (engine) and its live state is the Block machine. Values are pitch lines, not high/mid/low.
BEGIN;
UPDATE game_class_vars SET var = 'line_of_engagement',
       value = CASE value #>> '{}' WHEN 'high' THEN '"their box"' WHEN 'mid' THEN '"halfway"' WHEN 'low' THEN '"our half"' ELSE value END,
       note  = 'we start pressing here — the block itself moves with the ball'
 WHERE var = 'block_height';
UPDATE game_class_member_types SET name = 'line_of_engagement', type = 'Line',
       doc = 'where we start pressing: their box, their half, halfway or our half — the block still moves with the ball'
 WHERE kind = 'var' AND name = 'block_height';
UPDATE message_templates SET tier = 'cls_var_line_of_engagement', body = 'Line of engagement',
       label = 'Taxonomy — classes: var line of engagement'
 WHERE kind = 'taxonomy' AND tier = 'cls_var_block_height';
COMMIT;
