-- Run with an administrator account against a dedicated gamenotify database.
-- Runtime connections set their session time zone to UTC.
SET time_zone = '+00:00';

CREATE TABLE IF NOT EXISTS players (
    id BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    display_name VARCHAR(80) NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE IF NOT EXISTS notices (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
    request_id CHAR(36) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    request_hash CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    title VARCHAR(120) NOT NULL,
    body TEXT NOT NULL,
    execute_at DATETIME(6) NOT NULL,
    status ENUM('scheduled', 'executing', 'succeeded', 'failed', 'canceled') NOT NULL,
    attempts TINYINT UNSIGNED NOT NULL DEFAULT 0,
    execution_version BIGINT UNSIGNED NOT NULL DEFAULT 0,
    lease_until DATETIME(6) NULL,
    last_error VARCHAR(255) NULL,
    created_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
    updated_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6) ON UPDATE CURRENT_TIMESTAMP(6),
    UNIQUE KEY uq_notices_request_id (request_id),
    KEY ix_notices_due (status, execute_at, id),
    KEY ix_notices_expired_lease (status, lease_until, id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE IF NOT EXISTS notice_targets (
    notice_id BIGINT UNSIGNED NOT NULL,
    player_id BIGINT UNSIGNED NOT NULL,
    PRIMARY KEY (notice_id, player_id),
    KEY ix_notice_targets_player (player_id),
    CONSTRAINT fk_notice_targets_notice FOREIGN KEY (notice_id) REFERENCES notices(id),
    CONSTRAINT fk_notice_targets_player FOREIGN KEY (player_id) REFERENCES players(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE IF NOT EXISTS inbox_messages (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
    notice_id BIGINT UNSIGNED NOT NULL,
    player_id BIGINT UNSIGNED NOT NULL,
    title VARCHAR(120) NOT NULL,
    body TEXT NOT NULL,
    created_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
    UNIQUE KEY uq_inbox_notice_player (notice_id, player_id),
    KEY ix_inbox_player_time (player_id, created_at, id),
    CONSTRAINT fk_inbox_notice FOREIGN KEY (notice_id) REFERENCES notices(id),
    CONSTRAINT fk_inbox_player FOREIGN KEY (player_id) REFERENCES players(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE IF NOT EXISTS notice_events (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
    notice_id BIGINT UNSIGNED NOT NULL,
    event_type VARCHAR(32) NOT NULL,
    execution_version BIGINT UNSIGNED NOT NULL,
    detail VARCHAR(255) NULL,
    created_at DATETIME(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6),
    KEY ix_notice_events_notice (notice_id, id),
    CONSTRAINT fk_notice_events_notice FOREIGN KEY (notice_id) REFERENCES notices(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;
