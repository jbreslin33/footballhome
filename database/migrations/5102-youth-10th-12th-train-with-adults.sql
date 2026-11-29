-- 5102: 10th–12th graders train with the adults (owner 11/28: "we do allow up to 12th grade" · "so 10th 11th 12th go
-- with women and men"). The youth schedule's top band was "10th grade (U16) — trains with our Men's Club, 7:00–8:45pm";
-- now through 12th grade, with the Men's and Women's Clubs, at the adult sessions' times (program_schedule adult).
UPDATE message_templates
   SET body = replace(body, '  - 10th grade (U16) — trains with our Men''s Club, 7:00–8:45pm',
                      '  - 10th through 12th grade (U16–U19) — train with our Men''s & Women''s Clubs: Tuesday–Friday 7:00–8:30pm, Saturday 11:00am–12:30pm')
 WHERE kind = 'program_schedule' AND tier = 'youth' AND body LIKE '%10th grade (U16)%';
