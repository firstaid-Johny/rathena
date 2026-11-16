-- Login MAC audit. Run in the account database. Existing rows are preserved.

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='login' AND column_name='last_mac'), 'SELECT 1', 'ALTER TABLE `login` ADD COLUMN `last_mac` varchar(64) NOT NULL DEFAULT ''''');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='login' AND column_name='last_mac_status'), 'SELECT 1', 'ALTER TABLE `login` ADD COLUMN `last_mac_status` tinyint unsigned NOT NULL DEFAULT 0');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='login' AND column_name='last_mac_packet'), 'SELECT 1', 'ALTER TABLE `login` ADD COLUMN `last_mac_packet` smallint unsigned NOT NULL DEFAULT 0');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;
