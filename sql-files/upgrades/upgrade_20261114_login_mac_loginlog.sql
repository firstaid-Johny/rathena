-- Login MAC audit. Run in the log database. Existing rows are preserved.

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='loginlog' AND column_name='account_id'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD COLUMN `account_id` int unsigned NOT NULL DEFAULT 0');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='loginlog' AND column_name='mac'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD COLUMN `mac` varchar(64) NOT NULL DEFAULT ''''');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='loginlog' AND column_name='mac_status'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD COLUMN `mac_status` tinyint unsigned NOT NULL DEFAULT 0');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='loginlog' AND column_name='login_packet'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD COLUMN `login_packet` smallint unsigned NOT NULL DEFAULT 0');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='loginlog' AND index_name='loginlog_account_time'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD INDEX `loginlog_account_time` (`account_id`,`time`)');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;

SET @mac_ddl = IF(EXISTS(SELECT 1 FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='loginlog' AND index_name='loginlog_mac_time'), 'SELECT 1', 'ALTER TABLE `loginlog` ADD INDEX `loginlog_mac_time` (`mac`,`time`)');
PREPARE mac_stmt FROM @mac_ddl;
EXECUTE mac_stmt;
DEALLOCATE PREPARE mac_stmt;
