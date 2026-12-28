-- Local characters DB. Requires SMALLINT UNSIGNED ignore_mode (20261208_ignore_cc.sql)
-- and a PlayerBots build supporting Burst=1024. Apply after existing encounter seeds.
-- Preserve all previous flags, priority and provenance. One-time migration, not a startup job.
-- Do not replay on cloud against existing GM flags without explicit entry/bit authorization.
INSERT INTO ai_playerbot_priority_target (entry, priority, ignore_mode, source, reason)
VALUES
    (17256, 0, 1024, 'magtheridon', 'Hellfire Channeler'),
    (18832, 0, 1024, 'maulgar', 'Krosh Firehand'),
    (18834, 0, 1024, 'maulgar', 'Olm the Summoner'),
    (18835, 0, 1024, 'maulgar', 'Kiggler the Crazed'),
    (20060, 0, 1024, 'the_eye', 'Lord Sanguinar'),
    (20062, 0, 1024, 'the_eye', 'Grand Astromancer Capernian'),
    (20063, 0, 1024, 'the_eye', 'Master Engineer Telonicus'),
    (20064, 0, 1024, 'the_eye', 'Thaladred the Darkener'),
    (21964, 0, 1024, 'karathress', 'Fathom-Guard Caribdis'),
    (21965, 0, 1024, 'karathress', 'Fathom-Guard Tidalvess'),
    (21966, 0, 1024, 'karathress', 'Fathom-Guard Sharkkis')
ON DUPLICATE KEY UPDATE ignore_mode = ignore_mode | 1024;
