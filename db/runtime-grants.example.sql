-- Run as the database administrator after creating gamenotify_app@127.0.0.1.
-- Change both schema and account identifiers if your installation names differ.
GRANT SELECT, INSERT ON gamenotify.players TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE ON gamenotify.app_accounts TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE ON gamenotify.notices TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT ON gamenotify.notice_targets TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT ON gamenotify.inbox_messages TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT ON gamenotify.notice_events TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT, INSERT ON gamenotify.notice_creation_receipts TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT ON gamenotify.creation_recovery_key TO 'gamenotify_app'@'127.0.0.1';
GRANT SELECT ON gamenotify.schema_migrations TO 'gamenotify_app'@'127.0.0.1';
