-- Run in the loginlog database after the original 20261114 MAC audit migration.
ALTER TABLE `loginlog` MODIFY COLUMN `mac` varchar(64) NOT NULL DEFAULT '';
