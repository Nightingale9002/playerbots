-- tbccharacters. Requires 20261130_priority_heal_aura.sql.
-- Track the carrier's aura, not the triggered area damage (38281).
INSERT IGNORE INTO ai_playerbot_priority_heal_aura (spell_id,enabled,comment)
VALUES (38280,1,'Lady Vashj: Static Charge; heal carrier to full');
