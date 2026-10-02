-- Additive migration: existing players, notices, inbox and scheduler data are preserved.
-- Run once with a database schema administrator; rerunning is safe.
SET time_zone = '+00:00';
CREATE TABLE IF NOT EXISTS app_accounts (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
    username VARCHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    display_name VARCHAR(80) NOT NULL,
    role ENUM('admin', 'player') NOT NULL,
    player_id BIGINT UNSIGNED NULL,
    password_hash VARCHAR(200) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    enabled BOOLEAN NOT NULL DEFAULT TRUE,
    auth_version BIGINT UNSIGNED NOT NULL DEFAULT 1,
    created_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
    updated_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6) ON UPDATE CURRENT_TIMESTAMP(6),
    UNIQUE KEY uq_accounts_username (username),
    UNIQUE KEY uq_accounts_player (player_id),
    CONSTRAINT fk_accounts_player FOREIGN KEY (player_id) REFERENCES players(id),
    CONSTRAINT ck_accounts_role CHECK (
        (role = 'admin' AND player_id IS NULL) OR (role = 'player' AND player_id IS NOT NULL)
    )
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE IF NOT EXISTS schema_migrations (
    version VARCHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    applied_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6)
) ENGINE=InnoDB;
INSERT IGNORE INTO schema_migrations(version) VALUES ('005-accounts');
