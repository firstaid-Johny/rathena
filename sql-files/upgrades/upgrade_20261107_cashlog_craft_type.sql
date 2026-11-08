-- Run in the LOG database (normally ragnalog), not the character database.
-- O = LOG_TYPE_PRODUCE: crafting/ingredients. Append without reordering values.
-- Existing custom enum values, collation, nullability, default and comment survive.
-- Re-running this migration is safe.

SET @craft_cashlog_type = NULL;
SELECT COLUMN_TYPE, IS_NULLABLE, COLUMN_DEFAULT, CHARACTER_SET_NAME,
       COLLATION_NAME, COLUMN_COMMENT
  INTO @craft_cashlog_type, @craft_cashlog_nullable, @craft_cashlog_default,
       @craft_cashlog_charset, @craft_cashlog_collation, @craft_cashlog_comment
  FROM information_schema.COLUMNS
 WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'cashlog' AND COLUMN_NAME = 'type';

SET @craft_cashlog_sql = IF(
    @craft_cashlog_type IS NULL OR LEFT(@craft_cashlog_type, 5) <> 'enum(',
    'SELECT ''cashlog.type is absent or not ENUM; inspect the selected database'' AS migration_status',
    IF(LOCATE(BINARY CONCAT(CHAR(39), 'O', CHAR(39)), BINARY @craft_cashlog_type) > 0,
       'SELECT ''cashlog.type already supports O'' AS migration_status',
       CONCAT('ALTER TABLE `cashlog` MODIFY COLUMN `type` ',
              LEFT(@craft_cashlog_type, LENGTH(@craft_cashlog_type) - 1), CONCAT(',', CHAR(39), 'O', CHAR(39), ')'),
              ' CHARACTER SET ', @craft_cashlog_charset,
              ' COLLATE ', @craft_cashlog_collation,
              IF(@craft_cashlog_nullable = 'YES', ' NULL', ' NOT NULL'),
              IF(@craft_cashlog_default IS NULL,
                 IF(@craft_cashlog_nullable = 'YES', ' DEFAULT NULL', ''),
                 CONCAT(' DEFAULT ',
                     IF(LEFT(@craft_cashlog_default, 1) = CHAR(39),
                        @craft_cashlog_default, QUOTE(@craft_cashlog_default)))),
              ' COMMENT ', QUOTE(@craft_cashlog_comment))));
PREPARE craft_cashlog_update FROM @craft_cashlog_sql;
EXECUTE craft_cashlog_update;
DEALLOCATE PREPARE craft_cashlog_update;
