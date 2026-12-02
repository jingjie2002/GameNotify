-- Apply with a schema administrator. Existing notices keep their original IDs and data.
SET time_zone = '+00:00';

CREATE TABLE IF NOT EXISTS notice_creation_receipts (
    notice_id BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    owner_tag CHAR(64) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    CONSTRAINT fk_creation_receipt_notice FOREIGN KEY (notice_id) REFERENCES notices(id) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE IF NOT EXISTS creation_recovery_key (
    id TINYINT UNSIGNED NOT NULL PRIMARY KEY,
    secret BINARY(32) NOT NULL
) ENGINE=InnoDB;

INSERT IGNORE INTO creation_recovery_key(id,secret) VALUES (1,RANDOM_BYTES(32));
INSERT IGNORE INTO schema_migrations(version) VALUES ('006-creation-recovery');
