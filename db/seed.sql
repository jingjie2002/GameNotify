-- Demonstration players. Safe to rerun; it does not delete existing data.
SET time_zone = '+00:00';
INSERT INTO players (id, display_name) VALUES
  (1001, '测试玩家一'),
  (1002, '测试玩家二'),
  (1003, '测试玩家三')
ON DUPLICATE KEY UPDATE display_name = VALUES(display_name);
