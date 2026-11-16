-- Run in the login database after the original 20261114 MAC audit migration.
ALTER TABLE `login` MODIFY COLUMN `last_mac` varchar(64) NOT NULL DEFAULT '';
