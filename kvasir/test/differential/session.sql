# Kvasir - The Distributed Relational Database
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#
# The differential gate's first list: statements a session runs, one per
# line, in one session: with no table, then over databases and empty tables. tools/record_mysql.sh runs them on the
# reference MySQL 8.4 server and writes session.expected; differential_test
# replays them through a Kvasir session and compares columns, rows and
# errors.
#
# Allowed differences, left out of the list:
# - Kvasir's own version strings: @@version, @@version_comment, and the
#   server's build (@@version_compile_os, @@version_compile_machine).
# - @@performance_schema: Kvasir has none, and says 0.
# - VERSION(), USER(), CURRENT_USER() and CONNECTION_ID()'s values: the
#   server's and the account's own (Kvasir's accounts have no host part, so
#   CURRENT_USER() is user@%).
# - Arithmetic on a bare NULL literal (NULL+1): Kvasir types it DOUBLE with
#   length 23 and 31 decimals, MySQL with smaller lengths; the value is NULL.
# - Warnings are not compared yet (SHOW WARNINGS is not built).
# - Values the recorder cannot read back from mysql's table output (space at
#   either end, "|", the string 'NULL', control bytes).
# - Tables with what Kvasir does not yet hold: the temporal, BIT, ENUM, SET,
#   JSON and spatial types, character sets besides utf8mb4, utf8mb3 and
#   binary, engines besides InnoDB (MySQL makes a MyISAM or MEMORY table;
#   Kvasir refuses it as unknown under NO_ENGINE_SUBSTITUTION), CHECK,
#   FOREIGN KEY, generated columns, DEFAULT (expression), and CREATE TABLE
#   ... LIKE and ... SELECT.

SELECT 1, -1, 2147483648, 9223372036854775807, 9223372036854775808, -9223372036854775808, 18446744073709551615, 18446744073709551616, 007, TRUE, FALSE
SELECT 1.5, -1.5, .5, 5., 1.50, 0.0, 123456789012345678901234567890.5
SELECT 1e3, 1.5e-3, 0.1e1, -1e308, 1e14, 1e15, 1e-15, 1e-16, 1.7976931348623157e308
SELECT 'abc', '', _latin1'x', N'n', 0x41, X'4142', 0b1000001, NULL
SELECT 'a' 'b'
SELECT 1+1, 1-2, 2*3, 7 DIV 2, 7 % 3, -7 % 3, 9223372036854775807+0, 18446744073709551615-1
SELECT 1.5+2.25, 1.5-2.25, 1.5*2.25, 1+1.5, 1.5/2.25, 1/3, 10/4, 1/3/3/3, 7.5 % 2, 7 % 2.5
SELECT 99999999999999999999999999999999999999999999999999999999999999999 + 1
SELECT 1.000000000000000000000000000001 * 1.5
SELECT 1+1e0, 7e0 % 2, 1/3e0, 0.1+0.2e0
SELECT 5 DIV 2.5, 7.5 DIV 2, 1e0 DIV 2
SELECT -18446744073709551615, - 9223372036854775808, -(-9223372036854775808), - -1, -0, -0.0, -1e0
SELECT ~0, 1|2, 6&3, 1<<3, 5^3, ~1.5, 1.5 | 0
SELECT 1=1, 1<2, 1<=>NULL, 1=NULL, NOT 1, NOT NULL, 1 AND 0, 1 AND NULL, 0 AND NULL, 1 OR NULL, NULL OR 0, 1 XOR 1
SELECT 1 IS NULL, NULL IS NULL, 1 IS TRUE, 0 IS FALSE, NULL IS UNKNOWN, 1 IS NOT NULL, 2 IN (1,2), 3 NOT IN (1,2), 2 BETWEEN 1 AND 3, 5 NOT BETWEEN 1 AND 3
SELECT '1'+1, '1.5x'+0, 'abc'*2
SELECT 1/0, 1.5/0, 1 DIV 0, 1 % 0, 1/0e0
SELECT 9223372036854775807+1
SELECT -9223372036854775808 - 1
SELECT 18446744073709551615 + 1
SELECT 0 - 18446744073709551615
SELECT 1e308*10
SELECT 1 LIMIT 0
SELECT 1 WHERE 0
SELECT 1 FROM DUAL WHERE 1
SELECT 1, 2 LIMIT 1 OFFSET 1
SELECT 1, 2 LIMIT 1, 1
SELECT 1 AS one, 2 two, 3 'three', 1+1
SELECT *
SELECT a FROM t
SELECT * FROM nope.t
SELECT 1 ORDER BY nope
SELEC 1
SELECT select
USE nope
SELECT DATABASE()
SELECT @@session.auto_increment_increment AS auto_increment_increment, @@character_set_client AS character_set_client, @@character_set_connection AS character_set_connection, @@character_set_results AS character_set_results, @@collation_connection AS collation_connection
SELECT @@max_allowed_packet AS max_allowed_packet, @@sql_mode AS sql_mode, @@time_zone AS time_zone, @@transaction_isolation AS transaction_isolation, @@wait_timeout AS wait_timeout, @@net_write_timeout AS net_write_timeout
SELECT @@lower_case_table_names, @@autocommit, @@interactive_timeout, @@net_buffer_length, @@license, @@init_connect, @@div_precision_increment, @@transaction_read_only, @@system_time_zone
SELECT @@global.autocommit, @@local.sql_mode
SELECT @@session.version_comment
SELECT @@nope
SET @i = 1, @d = 1.5, @r = 1e0, @s = 'abc', @n = NULL, @u = 18446744073709551615
SELECT @i, @d, @r, @s, @n, @u, @i + 1, @s + 0, @d + 1, @d * 2, @nope
SET @a = 1, @b = @a + 1
SELECT @b
SET @b = @a + 1
SELECT @b, @A
SET autocommit = 0
SELECT @@autocommit
SET autocommit = ON
SELECT @@autocommit
SET autocommit = OFF
SELECT @@autocommit
SET @@session.autocommit = DEFAULT
SELECT @@autocommit
SET autocommit = 2
SET autocommit = 'x'
SET autocommit = 1.5
SET version_comment = 'x'
SET max_allowed_packet = 1024
SET nope = 1
SET sql_mode = 'ansi_quotes,real_as_float'
SELECT @@sql_mode
SET sql_mode = 'ANSI'
SELECT @@sql_mode
SET sql_mode = 'TRADITIONAL'
SELECT @@sql_mode
SET sql_mode = ''
SELECT @@sql_mode
SET sql_mode = 3
SELECT @@sql_mode
SET sql_mode = 'NOPE'
SET sql_mode = DEFAULT
SELECT @@sql_mode
SET wait_timeout = 0
SELECT @@wait_timeout
SET wait_timeout = DEFAULT
SELECT @@wait_timeout
SET transaction_isolation = 'read-committed'
SELECT @@transaction_isolation
SET transaction_isolation = 'nope'
SET NAMES nope
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT @@character_set_client, @@collation_connection, 'a'
SET NAMES DEFAULT
SELECT @@collation_connection
SET CHARACTER SET utf8mb4
SELECT @@character_set_client, @@character_set_connection, @@collation_connection
BEGIN
SELECT 1
COMMIT
START TRANSACTION
ROLLBACK
SELECT 1/0, '1.5x'+0
SHOW WARNINGS
SHOW WARNINGS LIMIT 1
SHOW COUNT(*) WARNINGS
SELECT @@warning_count, @@error_count
SELECT nope
SHOW ERRORS
SHOW COUNT(*) ERRORS
SELECT 1
SHOW WARNINGS
SELEC 1
SHOW WARNINGS
SELECT CONNECTION_ID() > 0, LAST_INSERT_ID(), ROW_COUNT(), FOUND_ROWS(), DATABASE(), SCHEMA()
SET @x = 1
SELECT ROW_COUNT()
SELECT 'a' = 'A', 'a' < 'b', 'B' > 'a', 'a' != 'á', 'a' <=> 'A', 'a' = 'a ', 'ß' = 'ss', 'Æ' = 'AE', 'abc' < 'abd'
SELECT 'a' IN ('A', 'b'), 'b' BETWEEN 'A' AND 'C', 'a' IN ('b', NULL), NULL = 'a', 'z' NOT IN ('a', 'b')
SELECT X'61' = 'a', X'41' = 'a', _binary'a' = 'A', _utf8mb4'a' = 'A', 'a' = 1, '1' = 1
SET @cmp = 'x'
SELECT @cmp = 'X', @cmp < 'y', @never = 'x'
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT 'a' = 'A', 'a' = 'a ', 'a' < 'B', @cmp = 'X'
SET NAMES utf8mb4 COLLATE utf8mb4_0900_as_cs
SELECT 'a' = 'A', 'a' < 'B', 'A' < 'a', 'á' > 'a', @cmp = 'X'
SET NAMES binary
SELECT 'a' = 'A', 'a' = 'a ', 'b' > 'a'
SET NAMES DEFAULT
SELECT @@character_set_client = 'UTF8MB4', @@character_set_client = 'utf8mb4 ', @@sql_mode = 'x', USER() = 'x', DATABASE() = 'x'
SELECT @@character_set_client = 'ütf8mb4', @@character_set_client < 'v', @cmp = @@character_set_client
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT 'a\t' < 'a', 'a' < 'a\t', 'a' = 'a  ', 'é' > 'f'
SET NAMES utf8mb4 COLLATE utf8mb4_general_ci
SELECT 'a' = 'A', 'ß' = 's', 'ß' = 'ss', 'a' = 'a  ', 'a\t' < 'a', 'é' = 'E', 'й' = 'и', 'ё' = 'Е'
SELECT 'a' LIKE 'A', 'ß' LIKE 's', 'a ' LIKE 'a', 'é' LIKE 'E'
SET NAMES DEFAULT
SELECT 'a' LIKE 'A', 'á' LIKE 'a', 'ß' LIKE 'ss', 'ss' LIKE 'ß', 'ß' LIKE '_', 'ss' LIKE '_', 'a ' LIKE 'a', 'a' LIKE 'a '
SELECT 'abc' LIKE 'a%', 'abc' LIKE '%c', 'abc' LIKE 'a_c', 'abc' LIKE 'a__c', '' LIKE '%', '' LIKE '_', 'a%c' LIKE 'a\%c', 'abc' LIKE 'a\%c', 'a_c' LIKE 'a|_c' ESCAPE '|', 'abc' NOT LIKE 'a%'
SELECT NULL LIKE 'a', 'a' LIKE NULL, 10 LIKE '1%', 1.5 LIKE '1.%', 'Æ' LIKE 'AE', 'Æ' LIKE 'Æ', 'x' LIKE '%%%x', 'a\\b' LIKE 'a\\\\b', 'ab' LIKE 'a\\'
SELECT 'ǆ' LIKE 'dž', 'ǆ' LIKE '_', 'ǆ' LIKE '__', 'ǅ' LIKE 'ǆ', '😀' LIKE '_', 'a' LIKE 'a%%', 'abc' LIKE 'A%C', 'é' LIKE 'e_', 'é' LIKE 'e'
SELECT 'a%c' LIKE 'a\\%c' ESCAPE '', 'a\\b' LIKE 'a\\_' ESCAPE '', @@character_set_client LIKE 'UTF%', X'61' LIKE 'a', X'61' LIKE 'A'
SELECT 'a' LIKE 'b' ESCAPE 'xy'
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT 'a' LIKE 'A', 'a ' LIKE 'a', 'a' LIKE 'a ', 'é' LIKE '_'
SET NAMES binary
SELECT 'a' LIKE 'A', 'é' LIKE '_', 'é' LIKE '__'
SET NAMES DEFAULT
SELECT 'a' COLLATE utf8mb4_bin, 'a' = 'A' COLLATE utf8mb4_bin, 'a' COLLATE utf8mb4_bin = 'A', 'a' COLLATE utf8mb4_0900_as_cs < 'B', 'ß' = 'ss' COLLATE utf8mb4_general_ci
SELECT 'a' COLLATE utf8mb4_general_ci, 'a' COLLATE 'utf8mb4_bin', 'a' COLLATE utf8mb4_BIN = 'A', 1 COLLATE utf8mb4_bin
SELECT X'61' = 'a' COLLATE utf8mb4_bin, X'41' = 'a' COLLATE utf8mb4_general_ci, 'a' COLLATE utf8mb4_bin LIKE 'A'
SELECT 'a' COLLATE utf8mb4_bin = 'A' COLLATE utf8mb4_general_ci
SELECT 'a' COLLATE utf8mb4_bin IN ('A', 'a' COLLATE utf8mb4_general_ci)
SELECT 'a' COLLATE latin1_swedish_ci
SELECT 'a' COLLATE nope
SELECT 'a' COLLATE binary
SELECT NULL COLLATE utf8mb4_bin
SELECT @@character_set_client COLLATE utf8mb4_bin
SELECT @@character_set_client = 'UTF8MB4' COLLATE utf8mb4_bin, @cmp COLLATE utf8mb4_bin = 'X'
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT _utf8mb4'a' = 'A'
SET @tie = 'x'
SET NAMES utf8mb4 COLLATE utf8mb4_0900_as_cs
SELECT _utf8mb4'a' = 'A'
SET NAMES DEFAULT
SELECT @tie = @cmp
SET @tie2 = 'x'
SET NAMES utf8mb4 COLLATE utf8mb4_0900_as_cs
SET @tie3 = 'x'
SET NAMES DEFAULT
SELECT @tie2 = @tie3
CREATE DATABASE kv_gate
CREATE DATABASE kv_gate
CREATE DATABASE IF NOT EXISTS kv_gate
CREATE SCHEMA kv_Gate
CREATE DATABASE kv_gate2 CHARACTER SET utf8mb4 COLLATE utf8mb4_bin
CREATE DATABASE kv_gate4 COLLATE nope
CREATE DATABASE kv_gate5 CHARACTER SET utf8mb4 COLLATE latin1_swedish_ci
CREATE DATABASE `kv gate `
CREATE DATABASE information_schema
SHOW DATABASES LIKE 'kv_gate%'
SHOW SCHEMAS LIKE 'kv\_gate_'
USE kv_gate
SELECT DATABASE()
SELECT * FROM kv_gate.t
SELECT * FROM t
SELECT * FROM kv_none.t
DROP DATABASE kv_gate
SELECT DATABASE()
DROP DATABASE kv_gate
DROP DATABASE IF EXISTS kv_gate
USE kv_gate
DROP SCHEMA kv_Gate
DROP DATABASE kv_gate2
SHOW DATABASES LIKE 'kv_gate%'
CREATE DATABASE kv_tables
USE kv_tables
CREATE TABLE t2 (a TINYINT, b SMALLINT, c MEDIUMINT, d INT, e BIGINT, f TINYINT UNSIGNED, g INT UNSIGNED ZEROFILL, h BIGINT UNSIGNED, i INT(5), j BOOL, k BOOLEAN, l INTEGER)
SELECT * FROM t2
CREATE TABLE t3 (a DECIMAL, b DECIMAL(10,2), c DECIMAL(65,30), d NUMERIC(5), e FLOAT, f DOUBLE, g FLOAT(7,3), h DOUBLE(10,4), i REAL, j DECIMAL(5,2) UNSIGNED, k FLOAT(30), l DOUBLE PRECISION, m DEC(4,1), n FIXED(3), o DECIMAL(0), p FLOAT(255,30), q FLOAT(24))
SELECT * FROM t3
CREATE TABLE t4 (a CHAR, b CHAR(10), c VARCHAR(20), d BINARY(4), e VARBINARY(8), f TEXT, g TINYTEXT, h MEDIUMTEXT, i LONGTEXT, j BLOB, k TINYBLOB, l MEDIUMBLOB, m LONGBLOB, n VARCHAR(5) CHARACTER SET utf8mb3, o VARCHAR(5) COLLATE utf8mb4_bin, p CHAR(3) BINARY, q TEXT(100), r BLOB(300), s VARCHAR(10) CHARACTER SET binary, t NATIONAL CHAR(2), u NCHAR(2), v NVARCHAR(3), w CHAR(0))
SELECT * FROM t4
CREATE TABLE t5 (a INT NOT NULL, b INT NULL, c INT DEFAULT 5, d INT NOT NULL DEFAULT 7, e INT AUTO_INCREMENT PRIMARY KEY, f VARCHAR(3) DEFAULT 'x', g INT UNIQUE, h INT COMMENT 'hi', i INT DEFAULT NULL)
SELECT * FROM t5
CREATE TABLE t6 (a INT, b INT, PRIMARY KEY (a, b), UNIQUE KEY u (b), KEY k (a), INDEX (b))
SELECT * FROM t6
SELECT a, t6.b, kv_tables.t6.a AS x, a + 1, b = 2 FROM t6
SELECT x.* FROM t6 AS x WHERE a = 1 ORDER BY b LIMIT 2
SELECT zz FROM t6
SELECT a FROM t6 WHERE zz = 1
SELECT a FROM t6 ORDER BY zz
SELECT t6.a FROM t6 AS x
CREATE TABLE u2 (a INT NOT NULL UNIQUE, b INT)
SELECT * FROM u2
CREATE TABLE u3 (a INT NOT NULL, b INT NOT NULL, UNIQUE (a, b))
SELECT * FROM u3
CREATE TABLE u4 (a INT, b INT, UNIQUE (a, b), KEY (b, a))
SELECT * FROM u4
CREATE TABLE u5 (a INT UNIQUE KEY, b INT NOT NULL UNIQUE, c INT NOT NULL PRIMARY KEY)
SELECT * FROM u5
CREATE TABLE u26 (a VARCHAR(10), KEY (a(3)))
SELECT * FROM u26
CREATE TABLE u31 (a SERIAL)
SELECT * FROM u31
CREATE TABLE u32 (a INT SERIAL DEFAULT VALUE)
SELECT * FROM u32
CREATE TABLE w29 (a INT AUTO_INCREMENT, KEY (a))
SELECT * FROM w29
CREATE TABLE w31 (a INT, b INT AUTO_INCREMENT, KEY (b, a))
SELECT * FROM w31
CREATE TABLE w26 (a INT NOT NULL NULL)
SELECT * FROM w26
CREATE TABLE w18 (a INT DEFAULT 2.5, b INT DEFAULT -2.5, c INT DEFAULT 2.5e0, d INT DEFAULT 3.5e0, e INT DEFAULT '2.5', f INT DEFAULT ' 12 ', g INT DEFAULT X'01', h CHAR(2) DEFAULT X'6162', i BINARY(3) DEFAULT 'ab', j DOUBLE DEFAULT '1e3', k INT DEFAULT TRUE)
CREATE TABLE w22 (a TINYINT UNSIGNED DEFAULT 255, b TINYINT DEFAULT -128, c BIGINT UNSIGNED DEFAULT 18446744073709551615, d BIGINT DEFAULT -9223372036854775808)
CREATE TABLE u7 (a DECIMAL(5,2) DEFAULT 1.234)
CREATE TABLE w15 (a VARCHAR(2) DEFAULT 'ab ')
CREATE TABLE w33 (a INT, b INT, KEY (a), KEY (a, b), UNIQUE (a), UNIQUE (a))
CREATE TABLE w1 (a INT(5), b INT ZEROFILL, c FLOAT(7,3), d DOUBLE(10,2), e DECIMAL(5,2) UNSIGNED, f FLOAT UNSIGNED, g TINYINT(1), h BIGINT(20), i INT(11))
CREATE TABLE t1 (a INT)
CREATE TABLE t1 (a INT)
CREATE TABLE IF NOT EXISTS t1 (a INT, a INT)
CREATE TABLE T1 (a INT)
CREATE TABLE t11 (a INT, A INT)
CREATE TABLE t13 (a INT PRIMARY KEY, b INT PRIMARY KEY)
CREATE TABLE t29 (a INT, PRIMARY KEY (a), PRIMARY KEY (a))
CREATE TABLE t14 (a INT AUTO_INCREMENT)
CREATE TABLE t15 (a INT AUTO_INCREMENT KEY, b INT AUTO_INCREMENT UNIQUE)
CREATE TABLE w30 (a INT, b INT AUTO_INCREMENT, PRIMARY KEY (a, b))
CREATE TABLE u33 (a FLOAT AUTO_INCREMENT KEY)
CREATE TABLE u34 (a VARCHAR(5) AUTO_INCREMENT KEY)
CREATE TABLE t30 (a FLOAT(54))
CREATE TABLE t16 (a VARCHAR(70000))
CREATE TABLE t17 (a CHAR(256))
CREATE TABLE w42 (a VARCHAR(70000) CHARACTER SET binary)
CREATE TABLE t18 (a DECIMAL(66))
CREATE TABLE t19 (a DECIMAL(5,6))
CREATE TABLE w3 (a DECIMAL(5,31))
CREATE TABLE w5 (a FLOAT(256,2))
CREATE TABLE t31 (a INT(300))
CREATE TABLE kv_none.t (a INT)
CREATE TABLE t26 (a INT PRIMARY KEY, KEY (zz))
CREATE TABLE `t27 ` (a INT)
CREATE TABLE t28 (`a ` INT)
CREATE TABLE abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcde (a INT)
CREATE TABLE u27 (a TEXT, PRIMARY KEY (a))
CREATE TABLE u29 (a INT NULL PRIMARY KEY)
CREATE TABLE w9 (a INT, KEY k (a), KEY k (a))
CREATE TABLE w34 (a INT UNIQUE, b INT, KEY a (b))
CREATE TABLE w32 (a INT, `PRIMARY` INT, KEY `PRIMARY` (a))
CREATE TABLE w10 (a INT, KEY (a(2)))
CREATE TABLE w11 (a VARCHAR(5), KEY (a(6)))
CREATE TABLE w12 (a VARCHAR(1000), KEY (a))
CREATE TABLE w44 (a VARBINARY(65533))
CREATE TABLE w45 (a VARCHAR(16383), b INT)
CREATE TABLE y2 (a VARBINARY(65471), b TEXT, c LONGBLOB, d DECIMAL(20,5), e CHAR(10) CHARACTER SET binary, f TINYBLOB, g MEDIUMTEXT)
CREATE TABLE y1 (a VARBINARY(65470), b TEXT, c LONGBLOB, d DECIMAL(20,5), e CHAR(10) CHARACTER SET binary, f TINYBLOB, g MEDIUMTEXT)
CREATE TABLE u11 (a VARCHAR(5) CHARACTER SET utf8mb3 COLLATE utf8mb4_bin)
CREATE TABLE u12 (a VARCHAR(5) CHARACTER SET nope)
CREATE TABLE u13 (a VARCHAR(5) COLLATE nope)
CREATE TABLE t9 (a INT) ENGINE=Nope
CREATE TABLE t7 (a INT) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci
CREATE TABLE t20 (a INT DEFAULT 'x')
CREATE TABLE t21 (a INT NOT NULL DEFAULT NULL)
CREATE TABLE t22 (a TEXT DEFAULT 'x')
CREATE TABLE t24 (a TINYINT DEFAULT 300)
CREATE TABLE t25 (a VARCHAR(2) DEFAULT 'abc')
CREATE TABLE u9 (a INT UNSIGNED DEFAULT -1)
CREATE TABLE w16 (a INT DEFAULT '12abc')
CREATE TABLE w19 (a DECIMAL(3,1) DEFAULT 99.95)
CREATE TABLE w21 (a FLOAT DEFAULT 1e40)
CREATE TABLE u35 (a INT AUTO_INCREMENT DEFAULT 3 KEY)
CREATE TABLE u6 (a INT DEFAULT 1, g INT DEFAULT CURRENT_TIMESTAMP)
CREATE TABLE information_schema.x (a INT)
CREATE TABLE t (a VARCHAR)
SHOW TABLES
SHOW TABLES LIKE 't1%'
SHOW FULL TABLES LIKE 'T%'
DROP TABLE t1
DROP TABLE t1
DROP TABLE IF EXISTS t1
DROP TABLE t2, nothere, t3
DROP TABLE t2, t2
DROP TABLE n1, t2, n2
DROP TABLE kv_none.t
DROP TABLES t2, t3
SHOW TABLES FROM kv_tables LIKE 't%'
SHOW TABLES FROM kv_none
DROP DATABASE kv_tables
CREATE TABLE t (a INT)
SHOW TABLES
DROP TABLE t
CREATE DATABASE kv_rows
USE kv_rows
CREATE TABLE t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) DEFAULT 'x', c DECIMAL(5,2), d INT NOT NULL)
INSERT INTO t (a, d) VALUES (1, 10)
SELECT LAST_INSERT_ID(), ROW_COUNT()
INSERT INTO t (a, d) VALUES (2, 20), (3, 30)
SELECT LAST_INSERT_ID(), ROW_COUNT()
INSERT INTO t VALUES (10, 4, 'abc', 1.5, 40)
INSERT INTO t VALUES (NULL, 5, 'y', 2, 50)
INSERT t SET a = 6, d = 60
INSERT INTO t (d) VALUES (DEFAULT)
INSERT INTO t (a) VALUES (7)
INSERT INTO t () VALUES ()
INSERT INTO t (a, d) VALUES (8)
INSERT INTO t VALUES (1)
INSERT INTO t (zz) VALUES (1)
INSERT INTO t (a, a, d) VALUES (1, 1, 1)
INSERT INTO t (id, d) VALUES (1, 1)
INSERT INTO t (b, d) VALUES ('abcd', 1)
INSERT INTO t (a, d) VALUES (99999999999, 1)
INSERT INTO t (a, d) VALUES ('x', 1)
INSERT INTO t (a, d) VALUES ('12x', 1)
INSERT INTO t (c, d) VALUES (1.234, 1)
INSERT INTO t (b, d) VALUES ('abc  ', 1)
INSERT INTO t (d) VALUES (NULL)
INSERT INTO t (a, d) VALUES (1, 2), (2, NULL)
INSERT INTO t (a, d) VALUES (100, 1), (101, 'q')
INSERT INTO t (id, d) VALUES (0, 1)
INSERT INTO kv_none.t VALUES (1)
INSERT INTO nothere VALUES (1)
SELECT * FROM t
SELECT * FROM t WHERE a > 3 ORDER BY id DESC LIMIT 2
SELECT id, a + 1, b, c * 2 FROM t WHERE b = 'X' AND id < 14
SELECT b AS x, id FROM t ORDER BY x DESC, 2 LIMIT 3
SELECT id FROM t WHERE a IS NULL ORDER BY c DESC, id
CREATE TABLE u (a INT, b CHAR(3), c VARBINARY(4), d FLOAT, e DOUBLE, f BIGINT UNSIGNED, g TEXT)
INSERT INTO u VALUES (1, 'ab ', 'x', 1.1, 1.1, 18446744073709551615, 'long text')
INSERT INTO u (a, d) VALUES (3.5e0, 3.4e38), (-2.5, 1e-10), (2.5, NULL)
SELECT * FROM u
SELECT d * 1, e + 1, b = 'ab', b LIKE 'a%' FROM u WHERE a = 1
CREATE TABLE z (a INT(5) ZEROFILL, b DECIMAL(6,2) ZEROFILL, c DOUBLE, e INT UNIQUE)
INSERT INTO z VALUES (42, 3.5, -0.0, 1)
SELECT *, a + 0 FROM z
INSERT INTO z (e) VALUES (1)
INSERT INTO z (e) VALUES (NULL), (NULL)
SELECT e FROM z ORDER BY e
INSERT INTO z (b) VALUES ('x')
INSERT INTO z (b) VALUES ('1.5x')
INSERT INTO z (c) VALUES ('x')
INSERT INTO z (b) VALUES (99999)
CREATE TABLE m (b VARCHAR(5) CHARACTER SET utf8mb3)
INSERT INTO m VALUES (X'F09F9880')
CREATE TABLE n (a INT, b VARCHAR(5))
INSERT INTO n VALUES (3, 'c'), (1, 'a'), (NULL, 'n'), (2, 'b')
SELECT * FROM n
SELECT * FROM n ORDER BY a
SELECT * FROM n ORDER BY a DESC
SELECT b FROM n ORDER BY b DESC LIMIT 1, 2
SELECT a, b FROM n WHERE b LIKE 'a%' OR a IS NULL
SELECT * FROM n AS x WHERE x.a = 1
INSERT INTO n VALUES (1, 'a'), (2)
INSERT INTO n SET a = 10, b = DEFAULT
SELECT * FROM n WHERE a >= 9
CREATE TABLE k (s VARCHAR(5) PRIMARY KEY, v INT)
INSERT INTO k VALUES ('b', 1), ('a', 2), ('C', 3)
SELECT * FROM k
INSERT INTO k VALUES ('A', 4)
INSERT INTO k VALUES ('a ', 4)
SELECT s, v FROM k WHERE s = 'a'
CREATE TABLE p (s VARCHAR(5) COLLATE utf8mb4_bin PRIMARY KEY)
INSERT INTO p VALUES ('a'), ('B'), ('a ')
SELECT * FROM p
BEGIN
INSERT INTO n VALUES (50, 'tx')
SELECT * FROM n WHERE a = 50
ROLLBACK
SELECT * FROM n WHERE a = 50
CREATE TABLE c (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) DEFAULT 'x', d INT NOT NULL, u INT UNIQUE)
INSERT INTO c (a, d, u) VALUES (1, 10, 1), (2, 20, 2), (3, 30, 3), (4, 40, NULL)
UPDATE c SET a = a + 10 WHERE id <= 2
SELECT ROW_COUNT()
UPDATE c SET a = a WHERE id = 1
SELECT ROW_COUNT()
UPDATE c SET b = 'abcd' WHERE id = 1
UPDATE c SET d = NULL WHERE id = 1
UPDATE c SET u = 2 WHERE id = 1
UPDATE c SET id = 2 WHERE id = 1
UPDATE c SET zz = 1
UPDATE c SET a = 'x' WHERE id = 1
UPDATE c SET b = DEFAULT WHERE id = 3
UPDATE c SET a = 5, b = 'yy' WHERE a > 100
UPDATE c SET a = a + 1 ORDER BY id DESC LIMIT 2
UPDATE c SET id = id + 10 WHERE id = 4
UPDATE c SET a = NULL, b = NULL WHERE id = 3
UPDATE kv_none.c SET a = 1
UPDATE nothere SET a = 1
UPDATE c AS x SET x.a = 7 WHERE x.id = 2
UPDATE c SET a = 1 WHERE zz = 1
UPDATE c SET d = DEFAULT WHERE id = 2
SELECT * FROM c
DELETE FROM c WHERE id = 2
SELECT ROW_COUNT()
DELETE FROM c WHERE a > 1000
DELETE FROM c ORDER BY id DESC LIMIT 1
DELETE FROM nothere
DELETE FROM c WHERE zz = 1
SELECT * FROM c
INSERT INTO c (id, a, d, u) VALUES (2, 9, 9, 2)
SELECT * FROM c
DELETE FROM c
SELECT ROW_COUNT()
INSERT INTO c (a, d) VALUES (1, 1)
SELECT LAST_INSERT_ID()
CREATE TABLE q (a INT, b INT)
INSERT INTO q VALUES (1, 1), (2, 2), (1, 3)
UPDATE q SET b = b * 10 WHERE a = 1
DELETE FROM q WHERE b = 2
SELECT * FROM q
UPDATE q SET a = 1, a = 2
SELECT * FROM q
UPDATE q SET b = a, a = b
SELECT * FROM q
BEGIN
UPDATE q SET b = 99
DELETE FROM q WHERE a = 2 LIMIT 1
SELECT * FROM q
ROLLBACK
SELECT * FROM q
DROP DATABASE kv_rows
CREATE DATABASE kv_groups
USE kv_groups
CREATE TABLE t (id INT PRIMARY KEY, g VARCHAR(10), i INT, u INT UNSIGNED, b BIGINT, d DECIMAL(6,2), f DOUBLE, s VARCHAR(20), ti TINYINT)
INSERT INTO t VALUES (1,'a',10,1,100,1.50,1.5,'x',1),(2,'a',20,2,200,2.25,2.5,'y',2),(3,'b',NULL,3,NULL,NULL,NULL,NULL,NULL),(4,'b',5,4,5,0.10,0.1,'z',3),(5,NULL,7,5,7,7.00,7,'w',4)
CREATE TABLE v (id INT PRIMARY KEY, k INT NOT NULL, n INT, d DECIMAL(6,2), f DOUBLE, c CHAR(3), s VARCHAR(5) NOT NULL DEFAULT '', z INT(4) ZEROFILL, bs VARBINARY(4), tx TEXT)
INSERT INTO v VALUES (1,1,1,1.00,1,'a','x',1,'p','t'),(2,1,2,2.00,2,'a','y',2,'q','u'),(3,2,3,3.00,3,'b','z',3,'r','v')
CREATE TABLE w (id INT PRIMARY KEY, a CHAR(2) NOT NULL, b VARCHAR(3), c VARCHAR(3) NOT NULL, e TEXT, i INT, d DECIMAL(4,1) NOT NULL, x DOUBLE)
INSERT INTO w VALUES (1,'p','q','r','s',1,1.0,1),(2,'p','q','r','s',2,2.0,2)
SELECT COUNT(*), COUNT(i), COUNT(DISTINCT g), SUM(i), SUM(u), SUM(b), SUM(d), SUM(f), SUM(ti) FROM t
SELECT AVG(i), AVG(u), AVG(b), AVG(d), AVG(f), AVG(ti) FROM t
SELECT MIN(i), MAX(i), MIN(u), MAX(d), MIN(f), MAX(s), MIN(g), MAX(ti), MIN(b) FROM t
SELECT MIN(z), MAX(c), MIN(bs), MIN(tx), MAX(f), MIN(n) FROM v
SELECT COUNT(*), SUM(i), AVG(i), MIN(i), MAX(s) FROM t WHERE id > 100
SELECT 1 + COUNT(*), SUM(i) / COUNT(i), SUM(i) * 2 FROM t
SELECT SUM(DISTINCT i), AVG(DISTINCT u), COUNT(DISTINCT g, s) FROM t
SELECT COUNT(DISTINCT k), COUNT(DISTINCT c) FROM v
SELECT SUM(k > 1), COUNT(n = 2), SUM(-n), AVG(n * 1.5) FROM v
SELECT SUM(9223372036854775807), SUM(18446744073709551615) FROM v
SELECT SUM(c), SUM(s) FROM v
SHOW WARNINGS
SELECT SUM('1x') FROM v
SHOW WARNINGS
SELECT BIT_AND(i), BIT_OR(i), BIT_XOR(i), STD(i), VARIANCE(i) FROM t
SELECT STDDEV_SAMP(i), VAR_SAMP(i), STDDEV_POP(i), VAR_POP(i), STDDEV(i) FROM t
SELECT BIT_AND(i), BIT_OR(i), STD(i), VAR_SAMP(i) FROM t WHERE id > 100
SELECT COUNT(*)
SELECT SUM(1), MIN(2), AVG(3)
SELECT COUNT(*) FROM v HAVING COUNT(*) > 5
SELECT COUNT(*), k FROM v WHERE k = 1
SELECT g, COUNT(*), SUM(i) FROM t GROUP BY g
SELECT g, COUNT(*) AS n FROM t GROUP BY g ORDER BY n DESC, g
SELECT g, SUM(i) FROM t GROUP BY g HAVING SUM(i) > 10
SELECT g, SUM(i) s FROM t GROUP BY g HAVING s > 10
SELECT COUNT(*) FROM t GROUP BY g
SELECT g FROM t GROUP BY 1
SELECT g AS k, COUNT(*) FROM t GROUP BY k
SELECT SUM(id) FROM t GROUP BY g ORDER BY g
SELECT k FROM v GROUP BY k HAVING COUNT(*) > 1
SELECT k AS x FROM v GROUP BY k HAVING x > 1
SELECT k FROM v GROUP BY k HAVING k > 1
SELECT COUNT(*) AS cnt FROM v GROUP BY k HAVING cnt > 1
SELECT k FROM v GROUP BY k ORDER BY SUM(n) DESC
SELECT COUNT(*) FROM v GROUP BY k HAVING SUM(n) > 0 ORDER BY k DESC LIMIT 1
SELECT k, COUNT(*) FROM v GROUP BY k ORDER BY COUNT(*) DESC, k LIMIT 1 OFFSET 1
SELECT k + 1 FROM v GROUP BY k + 1
SELECT k * 2 FROM v GROUP BY k
SELECT 1 FROM v GROUP BY k
SELECT k FROM v GROUP BY K
SELECT v.k FROM v GROUP BY k
SELECT MAX(n), MIN(n) FROM v GROUP BY k ORDER BY MAX(n)
SELECT MIN(c), MAX(c) FROM v WHERE id > 99 GROUP BY k
SELECT k, c FROM v GROUP BY id
SELECT n, COUNT(*) FROM v WHERE n = 2 GROUP BY k
SELECT DISTINCT k FROM v
SELECT DISTINCT c, k FROM v
SELECT DISTINCT c FROM v ORDER BY c DESC
SELECT DISTINCT k + 1 FROM v
SELECT DISTINCT * FROM w
SELECT k, n, d, f, c, s, z, bs, id FROM v GROUP BY id
SELECT k, k + 1, 'lit', 5, 2.5, NULL, COUNT(*), SUM(n), MIN(c), MAX(s), MIN(z), MAX(bs), AVG(d) FROM v GROUP BY k
SELECT k AS kk, MIN(tx), COUNT(n) FROM v GROUP BY kk
SELECT a, b, c FROM w GROUP BY a, b, c
SELECT e FROM w GROUP BY e
SELECT b AS bb, a FROM w GROUP BY bb, a
SELECT MIN(id), MAX(a), MIN(c), MIN(e), MIN(i + 1), MAX(d), MIN(x) FROM w GROUP BY b
SELECT COUNT(*) + 0.5, -COUNT(*), COUNT(*) * k FROM v GROUP BY k
SELECT 1 + 1, a, 'x' FROM w GROUP BY a
SELECT MIN(1), MAX('s'), SUM(2), COUNT(3) FROM w GROUP BY a
SELECT a, COUNT(*) FROM w WHERE a = 'p' GROUP BY a
SELECT b, COUNT(*) FROM w WHERE b = 'q' GROUP BY b
SELECT a, COUNT(*) FROM w WHERE a = 'p' AND id > 0 GROUP BY a, b
SELECT a, b, i + 1, COUNT(DISTINCT i), SUM(i), MIN(i), MAX(b) FROM w GROUP BY a, b, i + 1
SELECT g, i FROM t GROUP BY g
SELECT k FROM v GROUP BY k ORDER BY n
SELECT id, COUNT(*) FROM t
SELECT COUNT(*) FROM t WHERE COUNT(*) > 1
SELECT COUNT(COUNT(*)) FROM v
SELECT MAX(n) FROM v GROUP BY MAX(n)
SELECT k FROM v GROUP BY k HAVING n > 1
SELECT SUM(n) FROM v GROUP BY 2
SELECT k FROM v GROUP BY nope
SET SESSION sql_mode = ''
SELECT k, n FROM v GROUP BY k ORDER BY k
SELECT k, COUNT(*) + 1 AS y, 'z' AS w FROM v GROUP BY k ORDER BY y, k
SELECT id, COUNT(*) FROM v
SET SESSION sql_mode = DEFAULT
DROP DATABASE kv_groups
SELECT IFNULL(1,2), IFNULL(NULL,2), IFNULL(1,2.5), IFNULL(1,'ab'), IFNULL('abc',1), IFNULL(NULL,NULL), IFNULL(1.5e0,2)
SELECT IFNULL(-12,3), IFNULL(18446744073709551615,1), IFNULL(18446744073709551615,0x01), IFNULL(2.5,'a'), IFNULL(1.5e0,'a'), IFNULL(2.5,1.5e0)
SELECT IFNULL(12.345,123.4), IFNULL(0x41,'a'), IFNULL(0x41,1), IFNULL(_binary'ab','a'), IFNULL(TRUE,5), IFNULL(1.5,2.25)
SELECT COALESCE(NULL,1), COALESCE(NULL,NULL,'x'), COALESCE(1,2.25), COALESCE(NULL), COALESCE(1,NULL)
SELECT NULLIF(1,1), NULLIF(1,2), NULLIF('a','A'), NULLIF(2.5,1), NULLIF(NULL,1), NULLIF(1,2.5)
SELECT IF(1,2,3), IF(0,'a','bc'), IF(NULL,1,2.5), IF(1,NULL,2), IF('x',1,2), IF(1,1,2.5), IF(1,1.5,2.25)
SHOW WARNINGS
SELECT CASE 1 WHEN 1 THEN 'a' ELSE 'bcd' END, CASE WHEN 0 THEN 1 END, CASE WHEN 1 THEN 1 ELSE 2.5 END, CASE 'a' WHEN 'A' THEN 1 ELSE 0 END
SELECT CASE 1 WHEN 1.0 THEN 'x' WHEN '1' THEN 'y' END, CASE '1a' WHEN 1 THEN 'num' ELSE 'no' END, CASE 1 WHEN NULL THEN 'x' ELSE 'y' END
SHOW WARNINGS
SELECT IFNULL(1, 1/0), COALESCE(NULL, 1, 1/0), IF(1, 2, 1/0), CASE WHEN 1 THEN 2 ELSE 1/0 END
SELECT IFNULL('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)
SELECT COALESCE('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs, 'c')
SELECT CASE 'a' COLLATE utf8mb4_bin WHEN 'b' COLLATE utf8mb4_0900_as_cs THEN 1 END
SELECT NULLIF(1)
SELECT IF(1,2)
SELECT COALESCE()
SELECT _binary'ab', _binary'12' + 1
CREATE DATABASE kv_flow
USE kv_flow
CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, b BIGINT, d DECIMAL(6,2), v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, t TINYINT, x TEXT, db DOUBLE, vb VARBINARY(5))
INSERT INTO f VALUES (1, 2, 3, 4.5, 'abc', 'x', 7, 'tt', 1.25, 'zz'), (NULL, 3, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL)
SELECT IFNULL(i,u), IFNULL(u,u), IFNULL(t,t), IFNULL(t,i), IFNULL(i,b), IFNULL(d,i), IFNULL(v,c), IFNULL(v,x), IFNULL(v,i), COALESCE(i,v,d), IFNULL(db,d), IFNULL(vb,v), IFNULL(u,-1), IFNULL(c,c) FROM f
SELECT IFNULL(db,'a'), IFNULL(c,'a'), IFNULL(x,x), IFNULL(i,'a'), IFNULL(d,'a'), IFNULL(c,v), IFNULL(v,_binary'a'), IFNULL(t,1), IFNULL(i,1.5), IFNULL(u,1.5), IFNULL(b,1.5), IFNULL(t,2.5), IFNULL(i,1e0), IFNULL(c,1) FROM f
SELECT NULLIF(i,1), NULLIF(v,'x'), NULLIF(u,2), NULLIF(t,1), NULLIF(c,1), NULLIF(x,1), NULLIF(db,1) FROM f
SELECT IF(i,v,c), IF(1,t,t), CASE i WHEN 1 THEN u ELSE t END, CASE WHEN i THEN x END, IF(1, i, d), COALESCE(i, d), IFNULL(d, 1.123) FROM f
SELECT u, CASE WHEN i IS NULL THEN 'none' WHEN i > 0 THEN 'some' END AS k FROM f WHERE IFNULL(i, 0) = 0 OR COALESCE(v, '') = 'abc' ORDER BY IFNULL(i, 99)
DROP DATABASE kv_flow
SELECT CONCAT('a','bc'), CONCAT('a',1), CONCAT('a',NULL), CONCAT(1,2.5), CONCAT(0x41,'b'), CONCAT('a' COLLATE utf8mb4_bin,'b'), CONCAT(1.5e0), CONCAT(NULL), CONCAT(-12)
SELECT CONCAT_WS(',','a','b'), CONCAT_WS(',','a',NULL,'b'), CONCAT_WS(NULL,'a'), CONCAT_WS(',',1,2), CONCAT_WS('--','a')
SELECT LENGTH('abc'), LENGTH('é'), LENGTH(NULL), LENGTH(123), OCTET_LENGTH('é'), CHAR_LENGTH('é'), CHARACTER_LENGTH('abc'), CHAR_LENGTH(0x4142), LENGTH(1.5e0)
SELECT CONCAT('a' COLLATE utf8mb4_bin, 'b' COLLATE utf8mb4_0900_as_cs)
SELECT CONCAT()
SELECT CONCAT_WS(',')
SELECT LENGTH(1,2)
CREATE DATABASE kv_strings
USE kv_strings
CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, d DECIMAL(6,2), v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, x TEXT, db DOUBLE, vb VARBINARY(5))
INSERT INTO f VALUES (1, 2, 4.5, 'abc', 'x', 'tt', 1.25, 'zz'), (NULL, 3, NULL, NULL, NULL, NULL, NULL, NULL)
SELECT CONCAT(v,c), CONCAT(i,v), CONCAT(u), CONCAT(x,'a'), CONCAT(vb,v), CONCAT(c), CONCAT(d), CONCAT(db), CONCAT_WS(v,c,i), LENGTH(v), CHAR_LENGTH(x), LENGTH(u), CONCAT(v, v, v, v) FROM f
CREATE TABLE g (a VARCHAR(100), m VARCHAR(8000), t TINYTEXT, bl BLOB, vb VARBINARY(300), mt MEDIUMTEXT, x TEXT)
SELECT CONCAT(a,a), CONCAT(m,m), CONCAT(m,m,m,m,m), CONCAT(t), CONCAT(bl), CONCAT(x), CONCAT(vb, vb), CONCAT(mt), CONCAT(x,x,x,x,x) FROM g
SELECT SUBSTRING(v,2), SUBSTRING(v,i), SUBSTRING(v,1,i), LEFT(v,2), RIGHT(c,1), LEFT(x,3), SUBSTRING(i,1,1), LEFT(vb,1), SUBSTRING(v,-1), LEFT(d, 2), MID(v FROM 2 FOR 1) FROM f
DROP DATABASE kv_strings
SELECT SUBSTRING('abcdef',2), SUBSTRING('abcdef',2,3), SUBSTRING('abcdef',-2), SUBSTRING('abcdef',0), SUBSTRING('abcdef',2,-1), SUBSTRING('abcdef',-10), SUBSTRING('abcdef',7), SUBSTRING('abcdef',3,100)
SELECT SUBSTRING('abcdef',2.5), SUBSTRING('abcdef',1.5e0), SUBSTR('héllo',2,2), MID('abc',2,1), SUBSTRING('abcdef' FROM 3), SUBSTRING('abcdef' FROM 2 FOR 2), SUBSTRING(12345,2,2), SUBSTRING(NULL,1)
SELECT SUBSTRING('abc',NULL), SUBSTRING('abc',1,NULL), SUBSTRING(_binary'héllo',2,2), LEFT('abcdef',2), RIGHT('abcdef',2), LEFT('abc',-1), RIGHT('abc',-1), LEFT('abc',10), LEFT(NULL,1)
SELECT LEFT('abc',NULL), LEFT(12345,2), RIGHT('héllo',3), LEFT('abc',1.5), RIGHT(_binary'héllo',2), LEFT(_binary'ab',1)
SELECT SUBSTRING('a')
SELECT LEFT('a')
SELECT TRIM('  ab  '), LTRIM('  ab  '), RTRIM('  ab  '), TRIM(LEADING 'x' FROM 'xxabxx'), TRIM(TRAILING 'x' FROM 'xxabxx'), TRIM(BOTH 'xy' FROM 'xyxyabxy'), TRIM('x' FROM 'xabx'), TRIM(NULL), TRIM(12), TRIM(_binary' a ')
SELECT TRIM('a' FROM NULL), TRIM(NULL FROM 'a'), TRIM(LEADING FROM '  a'), TRIM(TRAILING '' FROM 'a'), TRIM(BOTH 'ab' FROM 'ababa')
SELECT REPLACE('abcabc','b','XY'), REPLACE('abc','','x'), REPLACE('aAa','a','b'), REPLACE(NULL,'a','b'), REPLACE('abc','b',NULL), REPLACE(123,2,9), REPLACE('ab','b','xyz')
SELECT LOCATE('b','abcb'), LOCATE('b','abcb',3), LOCATE('B','abc'), LOCATE('','abc'), LOCATE('','abc',4), LOCATE('','abc',5), LOCATE('x','abc'), LOCATE(NULL,'a'), LOCATE('b','abc',0), LOCATE('b','abc',NULL)
SELECT INSTR('abcb','c'), POSITION('c' IN 'abc'), LOCATE('é','aéb')
SELECT LPAD('ab',5,'xy'), RPAD('ab',5,'xy'), LPAD('abcdef',3,'x'), LPAD('ab',5,''), LPAD(NULL,3,'x'), LPAD('a',3,NULL), RPAD(1,3,0), LPAD('ab', 0, 'x'), RPAD('é',3,'ü'), LPAD('ab',-1,'x')
SELECT REPEAT('ab',3), REPEAT('ab',0), REPEAT('ab',-1), REPEAT(NULL,2), REPEAT(1,2), REVERSE('abc'), REVERSE('héllo'), REVERSE(NULL), REVERSE(123), REVERSE(_binary'ab')
SELECT REPEAT('ab', 40000000)
SHOW WARNINGS
SELECT LOCATE('a')
SELECT REPLACE('a','b')
SELECT TRIM()
CREATE DATABASE kv_strings2
USE kv_strings2
CREATE TABLE f (i INT, v VARCHAR(10), c CHAR(3) COLLATE utf8mb4_bin, x TEXT, vb VARBINARY(5))
INSERT INTO f VALUES (1, 'abc', 'x', 'tt', 'zz'), (NULL, NULL, NULL, NULL, NULL)
SELECT LPAD(v, i, 'x'), REPEAT(v, i), TRIM(c), REPLACE(v, 'b', c), REVERSE(x), LOCATE(c, v), RPAD(c, 4, v), TRIM(BOTH c FROM v), REPEAT(vb, 2), LPAD(v, 3, vb) FROM f
SELECT REPLACE(v,'b',v), REPLACE(v,v,'xyz'), REPLACE(v,'bc',c), REPLACE(c,'b',v), REPLACE('abc','b',c), REPLACE(v,'b',''), REPLACE(v, c, 'x') FROM f
DROP DATABASE kv_strings2
SELECT ABS(-5), ABS(-2.50), ABS(-1.5e0), ABS(NULL), ABS('-3'), ABS(18446744073709551615), ABS(0x41), ABS(-9223372036854775807)
SELECT ABS(-9223372036854775808)
SELECT SIGN(-5), SIGN(0), SIGN(2.5), SIGN(-1e0), SIGN(NULL), SIGN('x')
SHOW WARNINGS
SELECT FLOOR(1.5), FLOOR(-1.5), FLOOR(1.5e0), FLOOR(7), FLOOR(NULL), FLOOR('2.7'), FLOOR(12345678901234567.5), FLOOR(-12345678901234567.5), FLOOR(123456789012345678.5), FLOOR(18446744073709551615)
SELECT CEILING(1.2), CEIL(-1.2), CEILING(1.2e0), CEILING(5), CEILING(99.99), CEILING(0x41)
SELECT ROUND(1.5), ROUND(2.5), ROUND(-1.5), ROUND(-0.4), ROUND(1.25,1), ROUND(123.456,-1), ROUND(1.234,5), ROUND(9999999999999999.5), ROUND(1.5,NULL)
SELECT ROUND(1.5e0), ROUND(2.5e0), ROUND(1.2345e0, 2), ROUND('1.5'), ROUND(NULL), ROUND(15), ROUND(-15), ROUND(15,-1), ROUND(18446744073709551615)
SELECT TRUNCATE(1.99,1), TRUNCATE(-1.99,1), TRUNCATE(1.99e0,1), TRUNCATE(199,-2), TRUNCATE(1.5,0), TRUNCATE(1.5,3), TRUNCATE(NULL,1), TRUNCATE(1.5,NULL)
SELECT MOD(7,3), MOD(-7,3), MOD(7.5,2), MOD(7,0), MOD(7e0,2), 7 MOD 3
SELECT MOD(1)
CREATE DATABASE kv_numbers
USE kv_numbers
CREATE TABLE f (i INT, u INT UNSIGNED NOT NULL, d DECIMAL(6,2), t TINYINT, db DOUBLE)
INSERT INTO f VALUES (1, 2, 4.5, 7, 1.25), (-16, 5, -2.55, NULL, -0.5)
SELECT ABS(i), ABS(u), ABS(d), ABS(t), FLOOR(d), FLOOR(i), FLOOR(db), ROUND(d), ROUND(d, 1), ROUND(d, i), ROUND(i, i), TRUNCATE(d, 1), SIGN(d), CEILING(u), ROUND(i, -1), ROUND(u) FROM f
DROP DATABASE kv_numbers
SELECT @@character_set_database, @@collation_database, @@session.character_set_database, @@global.collation_database
select @@character_set_client, @@character_set_connection, @@character_set_server, @@character_set_database limit 1
CREATE DATABASE kv_dbcs COLLATE utf8mb4_bin
CREATE DATABASE kv_dbcs2 CHARACTER SET binary
USE kv_dbcs2
SELECT @@character_set_database, @@collation_database
USE kv_dbcs
SELECT @@character_set_database, @@collation_database
SET collation_database = 'utf8mb4_0900_as_cs'
SELECT @@character_set_database, @@collation_database
SET character_set_database = 'binary'
SELECT @@character_set_database, @@collation_database
SET collation_database = DEFAULT
SELECT @@character_set_database, @@collation_database
SET character_set_database = 'UTF8MB4'
SELECT @@character_set_database, @@collation_database
SET collation_database = 'utf8mb4_general_ci', character_set_database = 'binary'
SELECT @@character_set_database, @@collation_database
SET character_set_database = DEFAULT
SELECT @@character_set_database, @@collation_database
SET character_set_database = 'nope'
SET collation_database = 'utf8mb4_nope'
SET collation_database = NULL
SET character_set_database = NULL
SET collation_connection = NULL
DROP DATABASE kv_dbcs2
SELECT @@character_set_database, @@collation_database
DROP DATABASE kv_dbcs
SELECT @@character_set_database, @@collation_database
# What connectors send as they connect, logged on the reference server
# (2026-11-19). Connector/J 9.1.0's first query, less @@performance_schema
# (an allowed difference):
/* mysql-connector-j-9.1.0 (Revision: cf2917ea44ae2e43a4514a33771035aa99de73bf) */SELECT  @@session.auto_increment_increment AS auto_increment_increment, @@character_set_client AS character_set_client, @@character_set_connection AS character_set_connection, @@character_set_results AS character_set_results, @@character_set_server AS character_set_server, @@collation_server AS collation_server, @@collation_connection AS collation_connection, @@init_connect AS init_connect, @@interactive_timeout AS interactive_timeout, @@license AS license, @@lower_case_table_names AS lower_case_table_names, @@max_allowed_packet AS max_allowed_packet, @@net_write_timeout AS net_write_timeout, @@sql_mode AS sql_mode, @@system_time_zone AS system_time_zone, @@time_zone AS time_zone, @@transaction_isolation AS transaction_isolation, @@wait_timeout AS wait_timeout
SET character_set_results = NULL
SET autocommit=1
SELECT 1
SET autocommit=0
COMMIT
SET autocommit=1
# mysql-connector-python 26.10.0 (C and pure), and PyMySQL 1.2.4.
SET NAMES 'utf8mb4' COLLATE 'utf8mb4_0900_ai_ci'
set autocommit=0
SELECT @@autocommit, @@character_set_results, @@collation_connection
commit
SET @@session.autocommit = OFF
COMMIT
SET NAMES utf8mb4
SET AUTOCOMMIT = 0
SELECT @@autocommit
COMMIT
# go-sql-driver/mysql 1.8.1.
START TRANSACTION
COMMIT
SET autocommit = 1
SELECT @@autocommit
# Result metadata is reported in character_set_results' collation, converted
# from each column's own; nothing is converted when it is NULL.
CREATE DATABASE kv_meta
USE kv_meta
CREATE TABLE t (v VARCHAR(10), b VARCHAR(5) COLLATE utf8mb4_bin, c CHAR(3), x TEXT, vb VARBINARY(4), m VARCHAR(4) CHARACTER SET utf8mb3, i INT)
INSERT INTO t VALUES ('a', 'b', 'c', 'x', 'y', 'm', 1)
SET character_set_results = NULL
SELECT v, b, c, x, vb, m, i, CONCAT(v, m), CONCAT(v, @@sql_mode), 'é' FROM t
SELECT 'a', @@sql_mode, @@character_set_results, @@collation_connection, DATABASE(), CONCAT('a', @@sql_mode)
SELECT 1/0
SHOW WARNINGS
SHOW TABLES
SHOW DATABASES LIKE 'kv_meta'
SET character_set_results = binary
SELECT v, b, c, x, vb, m, i, CONCAT(v, m), 'é' FROM t
SELECT 'a', @@sql_mode, DATABASE(), CONCAT('a', @@sql_mode)
SELECT 1/0
SHOW WARNINGS
SHOW TABLES
SET character_set_results = utf8mb4
SELECT v, b, c, x, vb, m, i, CONCAT(v, m), 'é' FROM t
SHOW TABLES
SET collation_connection = 'utf8mb4_bin'
SELECT 'a', @@sql_mode
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SET collation_connection = 'utf8mb4_0900_ai_ci'
SELECT 'a', @@sql_mode
SET NAMES utf8mb4
DROP DATABASE kv_meta
SELECT ?
SELECT 1 LIMIT ?
SET NAMES utf8mb4 COLLATE utf8mb4_general_ci
SELECT UPPER('aé'), UPPER('ǹ'), UPPER('ƀ'), LOWER('Ⱥ'), UCASE('ı'), LCASE('İ')
SET NAMES utf8mb4
SELECT UPPER('ƀ'), UPPER('ǹ'), LOWER('Ƀ'), UPPER('aé'), UCASE('ς'), LCASE('Σ')
CREATE DATABASE kv_case
USE kv_case
CREATE TABLE c (g VARCHAR(5) COLLATE utf8mb4_general_ci, b VARCHAR(5) COLLATE utf8mb4_bin, m VARCHAR(5) CHARACTER SET utf8mb3, n VARCHAR(5), x TEXT)
INSERT INTO c VALUES ('ƀǹ', 'ƀǹ', 'ǹa', 'ƀǹ', 'ƀa')
SELECT UPPER(g), UPPER(b), UPPER(m), UPPER(n), LOWER(UPPER(n)), UPPER(x), LOWER(b) FROM c
DROP DATABASE kv_case
CREATE DATABASE kv_hv
USE kv_hv
CREATE TABLE t (a INT, b VARCHAR(5))
INSERT INTO t VALUES (1, 'x'), (2, 'y'), (3, 'x')
SELECT a, b AS kind FROM t HAVING kind = 'x' ORDER BY a
SELECT a, CASE WHEN b = 'x' THEN 'TABLE' ELSE 'VIEW' END AS t_type FROM t HAVING t_type IN ('TABLE', null, null) ORDER BY t_type, a
SELECT a FROM t HAVING a > 1
SELECT a FROM t HAVING b = 'x'
SELECT a AS x FROM t WHERE a > 0 HAVING x < 3 ORDER BY x DESC
SELECT 1 AS one HAVING one = 1
SELECT 1 AS one HAVING one = 2
SELECT a, COUNT(*) FROM t HAVING a = 1
DROP DATABASE kv_hv
# information_schema: SCHEMATA, TABLES and COLUMNS over the catalog, and
# Connector/J 9.1.0's getTables and getColumns queries as it sends them.
# TABLES' storage figures (TABLE_ROWS, AUTO_INCREMENT, the byte sizes) are
# MySQL's cached statistics, and CREATE_TIME, UPDATE_TIME and CHECK_TIME are
# refused until temporal types: both left out.
CREATE DATABASE kv_isc
USE kv_isc
CREATE TABLE t (a INT NOT NULL AUTO_INCREMENT, b TINYINT, c SMALLINT UNSIGNED, d MEDIUMINT DEFAULT 5, e BIGINT UNSIGNED ZEROFILL, f INT(5) ZEROFILL, g TINYINT(1), h DECIMAL(6,2) DEFAULT 1.50, i DECIMAL(10), j FLOAT, k DOUBLE, l FLOAT(7,3), m DOUBLE(8,2) UNSIGNED, n CHAR(3) NOT NULL DEFAULT 'x', o VARCHAR(10) COLLATE utf8mb4_bin, p VARCHAR(20) CHARACTER SET utf8mb3, q BINARY(4), r VARBINARY(8), s TINYTEXT, u TEXT, v MEDIUMTEXT, w LONGTEXT, x TINYBLOB, y BLOB, z MEDIUMBLOB, aa LONGBLOB, ab VARCHAR(5) DEFAULT '', ac INT DEFAULT NULL, PRIMARY KEY (a), UNIQUE KEY (b), KEY (c, d))
CREATE TABLE u (k1 INT, k2 INT, v INT UNIQUE, PRIMARY KEY (k1, k2), KEY (k2))
SELECT TABLE_CATALOG, TABLE_SCHEMA, TABLE_NAME, COLUMN_NAME, ORDINAL_POSITION, COLUMN_DEFAULT, IS_NULLABLE, DATA_TYPE, CHARACTER_MAXIMUM_LENGTH, CHARACTER_OCTET_LENGTH, NUMERIC_PRECISION, NUMERIC_SCALE, DATETIME_PRECISION, CHARACTER_SET_NAME, COLLATION_NAME, COLUMN_TYPE, COLUMN_KEY, EXTRA, PRIVILEGES, COLUMN_COMMENT, GENERATION_EXPRESSION, SRS_ID FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_isc' ORDER BY TABLE_NAME, ORDINAL_POSITION
SELECT TABLE_CATALOG, TABLE_SCHEMA, TABLE_NAME, TABLE_TYPE, ENGINE, VERSION, ROW_FORMAT, TABLE_COLLATION, CHECKSUM, CREATE_OPTIONS, TABLE_COMMENT FROM information_schema.TABLES WHERE TABLE_SCHEMA = 'kv_isc' ORDER BY TABLE_NAME
SELECT * FROM information_schema.SCHEMATA WHERE SCHEMA_NAME = 'kv_isc'
SELECT schema_name FROM INFORMATION_SCHEMA.schemata WHERE schema_name LIKE 'kv_is%'
SELECT TABLE_SCHEMA AS TABLE_CAT, NULL AS TABLE_SCHEM, TABLE_NAME, CASE WHEN TABLE_TYPE='BASE TABLE' THEN CASE WHEN TABLE_SCHEMA = 'mysql' OR TABLE_SCHEMA = 'performance_schema' THEN 'SYSTEM TABLE' ELSE 'TABLE' END WHEN TABLE_TYPE='TEMPORARY' THEN 'LOCAL_TEMPORARY' ELSE TABLE_TYPE END AS TABLE_TYPE, TABLE_COMMENT AS REMARKS, NULL AS TYPE_CAT, NULL AS TYPE_SCHEM, NULL AS TYPE_NAME, NULL AS SELF_REFERENCING_COL_NAME, NULL AS REF_GENERATION FROM INFORMATION_SCHEMA.TABLES WHERE TABLE_SCHEMA = 'kv_isc' AND TABLE_NAME LIKE '%' HAVING TABLE_TYPE IN ('TABLE',null,null,null,null) ORDER BY TABLE_TYPE, TABLE_SCHEMA, TABLE_NAME
SELECT TABLE_SCHEMA, NULL, TABLE_NAME, COLUMN_NAME,CASE  WHEN UPPER(DATA_TYPE)='DECIMAL' THEN 3 WHEN UPPER(DATA_TYPE)='DECIMAL UNSIGNED' THEN 3 WHEN UPPER(DATA_TYPE)='TINYINT' THEN CASE WHEN LOCATE('ZEROFILL', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('(1)', COLUMN_TYPE) != 0 THEN -7 ELSE -6 END  WHEN UPPER(DATA_TYPE)='TINYINT UNSIGNED' THEN CASE WHEN LOCATE('ZEROFILL', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('(1)', COLUMN_TYPE) != 0 THEN -7 ELSE -6 END  WHEN UPPER(DATA_TYPE)='BOOLEAN' THEN 16 WHEN UPPER(DATA_TYPE)='SMALLINT' THEN 5 WHEN UPPER(DATA_TYPE)='SMALLINT UNSIGNED' THEN 5 WHEN UPPER(DATA_TYPE)='INT' THEN 4 WHEN UPPER(DATA_TYPE)='INT UNSIGNED' THEN 4 WHEN UPPER(DATA_TYPE)='FLOAT' THEN 7 WHEN UPPER(DATA_TYPE)='FLOAT UNSIGNED' THEN 7 WHEN UPPER(DATA_TYPE)='DOUBLE' THEN 8 WHEN UPPER(DATA_TYPE)='DOUBLE UNSIGNED' THEN 8 WHEN UPPER(DATA_TYPE)='NULL' THEN 0 WHEN UPPER(DATA_TYPE)='TIMESTAMP' THEN 93 WHEN UPPER(DATA_TYPE)='BIGINT' THEN -5 WHEN UPPER(DATA_TYPE)='BIGINT UNSIGNED' THEN -5 WHEN UPPER(DATA_TYPE)='MEDIUMINT' THEN 4 WHEN UPPER(DATA_TYPE)='MEDIUMINT UNSIGNED' THEN 4 WHEN UPPER(DATA_TYPE)='DATE' THEN 91 WHEN UPPER(DATA_TYPE)='TIME' THEN 92 WHEN UPPER(DATA_TYPE)='DATETIME' THEN 93 WHEN UPPER(DATA_TYPE)='YEAR' THEN 91 WHEN UPPER(DATA_TYPE)='VARCHAR' THEN 12 WHEN UPPER(DATA_TYPE)='VARBINARY' THEN -3 WHEN UPPER(DATA_TYPE)='BIT' THEN -7 WHEN UPPER(DATA_TYPE)='JSON' THEN -1 WHEN UPPER(DATA_TYPE)='ENUM' THEN 1 WHEN UPPER(DATA_TYPE)='SET' THEN 1 WHEN UPPER(DATA_TYPE)='TINYBLOB' THEN -3 WHEN UPPER(DATA_TYPE)='TINYTEXT' THEN 12 WHEN UPPER(DATA_TYPE)='MEDIUMBLOB' THEN -4 WHEN UPPER(DATA_TYPE)='MEDIUMTEXT' THEN -1 WHEN UPPER(DATA_TYPE)='LONGBLOB' THEN -4 WHEN UPPER(DATA_TYPE)='LONGTEXT' THEN -1 WHEN UPPER(DATA_TYPE)='BLOB' THEN -4 WHEN UPPER(DATA_TYPE)='TEXT' THEN -1 WHEN UPPER(DATA_TYPE)='CHAR' THEN 1 WHEN UPPER(DATA_TYPE)='BINARY' THEN -2 WHEN UPPER(DATA_TYPE)='GEOMETRY' THEN -2 WHEN UPPER(DATA_TYPE)='VECTOR' THEN -4 WHEN UPPER(DATA_TYPE)='UNKNOWN' THEN 1111 WHEN UPPER(DATA_TYPE)='POINT' THEN -2 WHEN UPPER(DATA_TYPE)='LINESTRING' THEN -2 WHEN UPPER(DATA_TYPE)='POLYGON' THEN -2 WHEN UPPER(DATA_TYPE)='MULTIPOINT' THEN -2 WHEN UPPER(DATA_TYPE)='MULTILINESTRING' THEN -2 WHEN UPPER(DATA_TYPE)='MULTIPOLYGON' THEN -2 WHEN UPPER(DATA_TYPE)='GEOMETRYCOLLECTION' THEN -2 WHEN UPPER(DATA_TYPE)='GEOMCOLLECTION' THEN -2 ELSE 1111 END  AS DATA_TYPE, UPPER(CASE WHEN UPPER(DATA_TYPE)='TINYINT' THEN CASE WHEN LOCATE('ZEROFILL', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('(1)', COLUMN_TYPE) != 0 THEN 'BIT' WHEN LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) != 0 AND LOCATE('UNSIGNED', UPPER(DATA_TYPE)) = 0 THEN 'TINYINT UNSIGNED' ELSE DATA_TYPE END  WHEN LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) != 0 AND LOCATE('UNSIGNED', UPPER(DATA_TYPE)) = 0 AND LOCATE('SET', UPPER(DATA_TYPE)) <> 1 AND LOCATE('ENUM', UPPER(DATA_TYPE)) <> 1 THEN CONCAT(DATA_TYPE, ' UNSIGNED') WHEN UPPER(DATA_TYPE)='POINT' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='LINESTRING' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='POLYGON' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='MULTIPOINT' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='MULTILINESTRING' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='MULTIPOLYGON' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='GEOMETRYCOLLECTION' THEN 'GEOMETRY' WHEN UPPER(DATA_TYPE)='GEOMCOLLECTION' THEN 'GEOMETRY' ELSE UPPER(DATA_TYPE) END) AS TYPE_NAME,UPPER(CASE WHEN UPPER(DATA_TYPE)='DATE' THEN 10 WHEN UPPER(DATA_TYPE)='TIME'  THEN 8+(CASE WHEN DATETIME_PRECISION>0 THEN DATETIME_PRECISION+1 ELSE DATETIME_PRECISION END) WHEN UPPER(DATA_TYPE)='DATETIME' OR  UPPER(DATA_TYPE)='TIMESTAMP'  THEN 19+(CASE WHEN DATETIME_PRECISION>0 THEN DATETIME_PRECISION+1 ELSE DATETIME_PRECISION END) WHEN UPPER(DATA_TYPE)='YEAR' THEN 4 WHEN UPPER(DATA_TYPE)='TINYINT' AND LOCATE('ZEROFILL', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) = 0 AND LOCATE('(1)', COLUMN_TYPE) != 0 THEN 1 WHEN UPPER(DATA_TYPE)='MEDIUMINT' AND LOCATE('UNSIGNED', UPPER(COLUMN_TYPE)) != 0 THEN 8 WHEN UPPER(DATA_TYPE)='JSON' THEN 1073741824 WHEN UPPER(DATA_TYPE)='GEOMETRY' THEN 65535 WHEN UPPER(DATA_TYPE)='POINT' THEN 65535 WHEN UPPER(DATA_TYPE)='LINESTRING' THEN 65535 WHEN UPPER(DATA_TYPE)='POLYGON' THEN 65535 WHEN UPPER(DATA_TYPE)='MULTIPOINT' THEN 65535 WHEN UPPER(DATA_TYPE)='MULTILINESTRING' THEN 65535 WHEN UPPER(DATA_TYPE)='MULTIPOLYGON' THEN 65535 WHEN UPPER(DATA_TYPE)='GEOMETRYCOLLECTION' THEN 65535 WHEN UPPER(DATA_TYPE)='GEOMCOLLECTION' THEN 65535 WHEN CHARACTER_MAXIMUM_LENGTH IS NULL THEN NUMERIC_PRECISION WHEN CHARACTER_MAXIMUM_LENGTH > 2147483647 THEN 2147483647 ELSE CHARACTER_MAXIMUM_LENGTH END) AS COLUMN_SIZE,65535 AS BUFFER_LENGTH,UPPER(CASE WHEN UPPER(DATA_TYPE)='DECIMAL' THEN NUMERIC_SCALE WHEN UPPER(DATA_TYPE)='FLOAT' OR UPPER(DATA_TYPE)='DOUBLE' THEN CASE WHEN NUMERIC_SCALE IS NULL THEN 0 ELSE NUMERIC_SCALE END ELSE NULL END) AS DECIMAL_DIGITS,10 AS NUM_PREC_RADIX,CASE WHEN IS_NULLABLE='NO' THEN 0 ELSE CASE WHEN IS_NULLABLE='YES' THEN 1 ELSE 2 END END AS NULLABLE,COLUMN_COMMENT AS REMARKS,COLUMN_DEFAULT AS COLUMN_DEF,0 AS SQL_DATA_TYPE,0 AS SQL_DATETIME_SUB,CASE WHEN CHARACTER_OCTET_LENGTH > 2147483647 THEN 2147483647 ELSE CHARACTER_OCTET_LENGTH END AS CHAR_OCTET_LENGTH,ORDINAL_POSITION, IS_NULLABLE, NULL AS SCOPE_CATALOG, NULL AS SCOPE_SCHEMA, NULL AS SCOPE_TABLE, NULL AS SOURCE_DATA_TYPE,IF (EXTRA LIKE '%auto_increment%','YES','NO') AS IS_AUTOINCREMENT, IF (EXTRA LIKE '%GENERATED%','YES','NO') AS IS_GENERATEDCOLUMN FROM INFORMATION_SCHEMA.COLUMNS WHERE TABLE_SCHEMA = 'kv_isc' AND TABLE_NAME = 't' AND COLUMN_NAME LIKE '%' ORDER BY TABLE_SCHEMA, TABLE_NAME, ORDINAL_POSITION
SELECT * FROM information_schema.NOPE
INSERT INTO information_schema.TABLES (TABLE_NAME) VALUES ('x')
UPDATE information_schema.SCHEMATA SET SCHEMA_NAME = 'x'
DELETE FROM information_schema.COLUMNS
DROP TABLE information_schema.TABLES
INSERT INTO information_schema.NOPE VALUES (1)
USE information_schema
SELECT DATABASE()
USE kv_isc
DROP DATABASE kv_isc
CREATE DATABASE kv_keys
USE kv_keys
CREATE TABLE p (a VARCHAR(10), UNIQUE KEY (a(3)))
INSERT INTO p VALUES ('abcdef')
INSERT INTO p VALUES ('abcxyz')
INSERT INTO p VALUES ('ab')
SELECT a FROM p ORDER BY a
CREATE TABLE pm (a VARCHAR(10), UNIQUE KEY (a(2)))
INSERT INTO pm VALUES ('éxa')
INSERT INTO pm VALUES ('éxb')
CREATE TABLE pb (a VARBINARY(10), UNIQUE KEY (a(2)))
INSERT INTO pb VALUES ('abc')
INSERT INTO pb VALUES ('abd')
CREATE TABLE n (a INT, b INT, UNIQUE KEY (a, b))
INSERT INTO n VALUES (1, NULL), (1, NULL)
SELECT COUNT(*) FROM n
CREATE TABLE u (a BIGINT UNSIGNED PRIMARY KEY)
INSERT INTO u VALUES (18446744073709551615), (1), (9223372036854775808)
SELECT a FROM u
INSERT INTO u VALUES (1)
CREATE TABLE d (a DECIMAL(6,2) PRIMARY KEY)
INSERT INTO d VALUES (1.5), (-2.25), (0), (-0.5), (10)
SELECT a FROM d
INSERT INTO d VALUES (1.50)
CREATE TABLE f (a DOUBLE PRIMARY KEY)
INSERT INTO f VALUES (1.5e0), (-2e0), (0e0), (-0.5e0)
SELECT a FROM f
INSERT INTO f VALUES (-0e0)
CREATE TABLE s (a SMALLINT, g SMALLINT UNSIGNED, b DECIMAL(40,30), c DOUBLE, d FLOAT(5,2), e VARCHAR(40))
INSERT INTO s (a) VALUES (40000)
INSERT INTO s (a) VALUES (-32768)
INSERT INTO s (g) VALUES (65536)
INSERT INTO s (g) VALUES (65535)
INSERT INTO s (b) VALUES ('0.000')
INSERT INTO s (b) VALUES ('1e-40')
SHOW WARNINGS
INSERT INTO s (b) VALUES ('0.001')
INSERT INTO s (b) VALUES ('0.1234567890123456789012345678901234567')
SHOW WARNINGS
INSERT INTO s (c) VALUES (18446744073709551615)
INSERT INTO s (c) VALUES (0x41)
INSERT INTO s (c) VALUES (0x010203040506070809)
INSERT INTO s (d) VALUES (123.456)
INSERT INTO s (d) VALUES (1000)
INSERT INTO s (e) VALUES (18446744073709551615), (1.5), (1.5e0)
INSERT INTO s (e) VALUES (0xC3)
INSERT INTO s (e) VALUES (0xF880808080)
INSERT INTO s (e) VALUES (0xE282)
SELECT * FROM s
CREATE TABLE z (a TINYINT ZEROFILL, b SMALLINT ZEROFILL, c MEDIUMINT ZEROFILL, d INT ZEROFILL, e BIGINT ZEROFILL)
SELECT COLUMN_NAME, COLUMN_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_keys' AND TABLE_NAME = 'z' ORDER BY ORDINAL_POSITION
CREATE TABLE t1 (a TEXT(70000), b BLOB(70000), c TEXT(17000000), d BLOB(17000000))
CREATE TABLE t2 (a CHAR(3) CHARACTER SET binary, b VARCHAR(3) CHARACTER SET binary, c TINYTEXT CHARACTER SET binary, d TEXT CHARACTER SET binary, e MEDIUMTEXT CHARACTER SET binary, f LONGTEXT CHARACTER SET binary)
SELECT TABLE_NAME, COLUMN_NAME, COLUMN_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_keys' AND TABLE_NAME IN ('t1', 't2') ORDER BY TABLE_NAME, ORDINAL_POSITION
CREATE TABLE t3 (a VARCHAR(5) CHARACTER SET utf8mb4 COLLATE latin1_swedish_ci)
SELECT '﨎' < '㐀', '﨎' < '一', '﨩' < '㐀', '一' < '㐀'
SELECT SUM(0x41), SUM(b'101'), AVG(0x0102)
SELECT BIT_OR(18446744073709551615), BIT_OR(2.6), BIT_XOR('3'), BIT_AND(2.5e0)
SELECT BIT_OR(2.5), BIT_OR(3.5), BIT_OR(-2.5), BIT_OR(2.5e0), BIT_OR(3.5e0), BIT_OR('2.5'), BIT_OR('3.5'), BIT_OR(-1), BIT_OR(0x41)
SELECT VARIANCE(DISTINCT 1)
SELECT STD(DISTINCT 1)
SELECT BIT_AND(DISTINCT 1)
SET SESSION div_precision_increment = -1
SHOW WARNINGS
SELECT @@div_precision_increment
SET SESSION div_precision_increment = DEFAULT
SET SESSION time_zone = '+05:00'
SELECT @@time_zone
SET SESSION time_zone = 'system'
SELECT @@time_zone
SET SESSION time_zone = 'bogus'
SET SESSION time_zone = 5
SET SESSION sql_mode = 1.5
SET SESSION time_zone = DEFAULT
SELECT LEFT('abcdef', 0x02), REPEAT('a', b'11'), LPAD('a', 0x03, 'x')
SELECT LOCATE(1, 'a1b'), LOCATE('1', 213), LOCATE(2.5, 'x2.5')
SELECT ROUND(195.0, -1), ROUND(95.0, -1), ROUND(150.0, -2), ROUND(-95.0, -1)
SELECT ROUND(9223372036854775815, -1), TRUNCATE(9223372036854775815, -1), ROUND(9223372036854775814, -1)
SELECT LENGTH(LPAD('a', 40000000, 'é'))
SHOW WARNINGS
CREATE TABLE k1 (a INT, KEY (a) COMMENT 'x' USING BTREE)
CREATE TABLE k2 (a INT, KEY (a) USING HASH)
CREATE TABLE k3 (a INT, KEY (a) BOGUS)
CREATE TABLE k4 (a INT DEFAULT CURRENT_TIMESTAMP())
CREATE TABLE k5 (a INT FOO)
CREATE TABLE k6 (a INT DEFAULT +)
SHOW TABLES LIKE 'k%'
CREATE TABLE g (id INT PRIMARY KEY, a INT)
INSERT INTO g VALUES (1, 10), (2, 10), (3, 20)
SELECT * FROM g GROUP BY id
SELECT g.* FROM g GROUP BY id ORDER BY id DESC
SELECT kv_keys.g.* FROM g GROUP BY id
SELECT x.* FROM g GROUP BY id
SELECT a, COUNT(*) FROM g GROUP BY a ORDER BY 2, 1
SELECT a, COUNT(*) FROM g GROUP BY a ORDER BY 5
SELECT DISTINCT COUNT(*) FROM g GROUP BY id
SELECT id FROM g WHERE 18446744073709551615
SELECT id FROM g WHERE 0.5
SELECT id FROM g WHERE 0.0e0
SELECT id FROM g WHERE '1abc'
SHOW WARNINGS
SELECT id FROM g WHERE 'x'
SHOW WARNINGS
SELECT 9223372036854775807 + TRUE
SELECT 9223372036854775807 + (NOT 0)
SELECT ~0 + 1
SELECT 9223372036854775807 + (NULL IS NULL)
SELECT 18446744073709551615 + (1 = 1)
SELECT 9223372036854775807 + LENGTH('ab')
SELECT 9223372036854775807 + (2 > 1 AND 3 > 2)
SELECT 2.5e0 | 0, 3.5e0 | 0, 2.5 | 0, '3' | 0, '3.5' | 0, 0x41 | 0, 8 >> 2, 1 >> 64
SELECT 18446744073709551615 DIV 1, 18446744073709551615 DIV -1
SELECT 5 DIV 2.0, 18446744073709551615 DIV 2
DROP DATABASE kv_keys
CREATE DATABASE kv_parse
USE kv_parse
CREATE TABLE a1 (c CHAR(1) CHARACTER SET 1)
CREATE TABLE a4 (c LONG VARBINARY, d LONG VARCHAR, e LONG, f LONG CHARACTER SET utf8mb3)
CREATE TABLE a5 (c INT, d CHAR(1)) CHARACTER SET = utf8mb3
CREATE TABLE a6 (c INT, d CHAR(1)) DEFAULT CHARACTER SET utf8mb3 COLLATE utf8mb3_bin
CREATE TABLE a7 (c INT) 5
SELECT TABLE_NAME, COLUMN_NAME, COLUMN_TYPE, CHARACTER_SET_NAME, COLLATION_NAME FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_parse' ORDER BY TABLE_NAME, ORDINAL_POSITION
SELECT TABLE_NAME, TABLE_COLLATION FROM information_schema.TABLES WHERE TABLE_SCHEMA = 'kv_parse' ORDER BY TABLE_NAME
START TRANSACTION READ
START TRANSACTION 5
SELECT 1 LIMIT 'a'
SET SESSION div_precision_increment = 18446744073709551615
SHOW WARNINGS
SELECT @@div_precision_increment
SET SESSION div_precision_increment = DEFAULT
SET SESSION sql_select_limit = 18446744073709551615
SELECT @@sql_select_limit
CREATE TABLE g (id INT PRIMARY KEY, a INT)
INSERT INTO g VALUES (1, 10), (2, 10), (3, 20)
SELECT a, COUNT(*) FROM g WHERE '1abc' GROUP BY a
SHOW WARNINGS
SELECT a, COUNT(*) FROM g WHERE a > '1x' GROUP BY a
SHOW WARNINGS
SELECT a, COUNT(*) FROM g GROUP BY a HAVING 'x'
SHOW WARNINGS
SELECT a, COUNT(*) FROM g GROUP BY a HAVING COUNT(*) > '1x'
SHOW WARNINGS
SELECT a, COUNT(*) FROM g GROUP BY a HAVING 0.5e0
SELECT a FROM g GROUP BY a HAVING 18446744073709551615
SELECT a FROM g GROUP BY a HAVING 0.4
SELECT a, COUNT(*), SUM(a), AVG(a) FROM g WHERE 0 GROUP BY a
SELECT COUNT(*) FROM g HAVING 0
SELECT id FROM g WHERE a > '1x'
SHOW WARNINGS
SELECT id, a + '1x' FROM g
SHOW WARNINGS
UPDATE g SET a = a WHERE a > '1x'
SHOW WARNINGS
SELECT 1 WHERE '1abc'
SHOW WARNINGS
SELECT 1 WHERE 0.0
SELECT 1 FROM DUAL WHERE 18446744073709551615
SELECT 1 WHERE 0.5e0
UPDATE g SET a = a + 1 WHERE '1abc'
SHOW WARNINGS
DELETE FROM g WHERE 'x'
SHOW WARNINGS
UPDATE g SET a = 0 WHERE 0.0e0
UPDATE g SET a = a + 1 WHERE 0.5
DELETE FROM g WHERE 18446744073709551615 AND id = 3
SELECT * FROM g
SET SESSION sql_mode = ''
UPDATE g SET a = a + 1 WHERE '1abc'
SHOW WARNINGS
DELETE FROM g WHERE 'x'
SHOW WARNINGS
SET SESSION sql_mode = DEFAULT
SELECT * FROM g
CREATE TABLE n (s SMALLINT, m MEDIUMINT, us SMALLINT UNSIGNED)
INSERT INTO n VALUES (-3, 70000, 5)
SELECT s + 1, m + 1, s * m, -s, -m, s DIV 2, us + 1, s | 0 FROM n
SELECT MIN(s), MAX(m), MIN(us) FROM n
SELECT CASE WHEN 1 THEN s END, CASE WHEN 1 THEN m END, CASE WHEN 1 THEN us END FROM n
SELECT '1.5e3abc' + 0, '2e' + 0, '2e+' + 0, '2E-1' + 0, ' 3e2 ' + 0
SHOW WARNINGS
SELECT 9223372036854775807 + (NOT (1 = 1))
SELECT 9223372036854775807 + (NOT (1 = 1)) + 1
SELECT 9223372036854775807 + CASE WHEN 1 THEN 1 END
SELECT 9223372036854775807 + (1 IN (1, 2))
SELECT 9223372036854775807 + (2 BETWEEN 1 AND 3)
SELECT 9223372036854775807 + ('a' LIKE 'a')
SELECT 9223372036854775807 + (NOT (1 < 2)) + 1
SELECT 9223372036854775807 + (NOT (1 <=> 2)) + 1
SELECT 9223372036854775807 + (NOT (1 AND 2)) + 1
SELECT 9223372036854775807 + (NOT (1 > 2 OR 0)) + 1
SELECT 9223372036854775807 + CASE 1 WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 3 END
SELECT 9223372036854775807 + (1 NOT IN (1, 2)) + 1
SELECT 9223372036854775807 + (2 NOT BETWEEN 1 AND 3) + 1
SELECT 9223372036854775807 + ('a' NOT LIKE 'b')
SELECT 9223372036854775807 + ('a' LIKE 'a' ESCAPE '|')
SELECT 9223372036854775807 + (NOT (1 IN (1, 2))) + 1
SELECT 9223372036854775807 + (NOT (2 BETWEEN 1 AND 3)) + 1
SELECT 9223372036854775807 + (NOT ('a' LIKE 'b'))
DELETE FROM g
INSERT INTO g VALUES (1, 10), (2, 10), (3, 20)
SELECT * FROM g ORDER BY 1 DESC
SELECT *, id FROM g ORDER BY 3 DESC
SELECT id FROM g ORDER BY 2
SELECT 9223372036854775807 + id FROM g
SELECT a, COUNT(*) FROM g WHERE id + 9223372036854775807 > 0 GROUP BY a
SELECT a + 1 FROM g GROUP BY a + 2
SELECT a + 1 FROM g GROUP BY a + 1
UPDATE g SET a = a ORDER BY a, id DESC LIMIT 2
UPDATE g SET a = a ORDER BY a LIMIT 3
CREATE TABLE d (id INT PRIMARY KEY, x INT NOT NULL, y INT)
INSERT INTO d VALUES (1, 5, 6)
UPDATE d SET y = DEFAULT
UPDATE d SET x = DEFAULT
SELECT * FROM d
CREATE TABLE u (c VARCHAR(5))
INSERT INTO u VALUES (0xFF41)
INSERT INTO u VALUES (0x41FF42434445464748)
CREATE TABLE information_schema.t (a INT)
SET NAMES utf8mb4 COLLATE latin1_swedish_ci
SET NAMES utf8mb4 COLLATE utf8mb3_bin
SET NAMES utf8mb4 COLLATE nope_ci
CREATE DATABASE kv_c CHARACTER SET utf8mb4 COLLATE utf8mb3_bin
INSERT INTO u VALUES (0x41FF4243444546)
SELECT 9223372036854775807 + x.id FROM g x
SELECT 9223372036854775807 + kv_parse.g.id FROM g
SELECT a, COUNT(*) FROM g GROUP BY a HAVING a + 9223372036854775807 > 0
SELECT a AS x, COUNT(*) FROM g GROUP BY a HAVING x + 9223372036854775807 > 0
SELECT a + 1 AS x, COUNT(*) FROM g GROUP BY a HAVING x + 9223372036854775807 > 0
SELECT COUNT(*) AS x FROM g GROUP BY a HAVING x + 9223372036854775807 > 0
SET collation_connection = utf8mb4_bin
SET character_set_connection = utf8mb4
SELECT @@collation_connection
SET NAMES DEFAULT
DROP DATABASE kv_parse
CREATE DATABASE kv_exact
USE kv_exact
CREATE TABLE t (id INT PRIMARY KEY, d DECIMAL(30,2), b BIGINT, u BIGINT UNSIGNED, s VARCHAR(40), f DOUBLE, KEY (b), KEY (d))
INSERT INTO t VALUES (1, 9007199254740993, 9007199254740993, 18446744073709551615, '9007199254740992', 9007199254740992), (2, 12.50, 12, 12, '12.5x', 12.5), (3, NULL, NULL, NULL, NULL, NULL), (4, 9007199254740992, 9007199254740992, 18446744073709551614, '9007199254740993', 1)
SELECT id, d = '9007199254740992', d = '9007199254740993', d > '9007199254740992', '9007199254740992' < d, d <=> '9007199254740992', d = '9007199254740993.004', d != '9007199254740992' FROM t ORDER BY id
SELECT id, b = '9007199254740992', b = '9007199254740993', b > '9007199254740992', '9007199254740992' < b, b <=> '9007199254740992', b != '9007199254740992', b = '9007199254740992.9', u = '18446744073709551614', u > '18446744073709551614' FROM t ORDER BY id
SELECT id, b = '99999999999999999999', b < '99999999999999999999', b > '-99999999999999999999', u > '-1', u = '-1', u < '1e30', b < '1e30' FROM t ORDER BY id
SELECT id, b = '9007199254740992 ', b = ' 9007199254740992', b = '+9007199254740992', b = '9.007199254740992e15', b = '9007199254740992.0' FROM t ORDER BY id
SELECT id, b < '9007199254740993.5', b <= '9007199254740992.5', b > '9007199254740992.5', b >= '9007199254740992.4' FROM t ORDER BY id
SELECT id, b = 9007199254740992e0, b > 9007199254740992e0, d = 9007199254740992e0, u = 18446744073709551614e0, b = 12.5e0, b + 0 = 9007199254740992e0 FROM t ORDER BY id
SELECT id, d = s, b = s, s = d, d + 0 = s, s = 9007199254740992, s = 9007199254740993.0 FROM t WHERE id != 2 ORDER BY id
SELECT id, d + 0 = '9007199254740992', b + 0 = '9007199254740992', -d = '-9007199254740992', -b = '-9007199254740992', ABS(d) = '9007199254740992', ROUND(d) = '9007199254740992', d * 1.0 = '9007199254740992' FROM t ORDER BY id
SELECT id, IFNULL(b, 1) = '9007199254740992', COALESCE(b) = '9007199254740992', (b) = '9007199254740992', IF(1, b, b) = '9007199254740992', IFNULL(d, 1) = '9007199254740992', COALESCE(d) = '9007199254740992', IF(1, d, d) = '9007199254740992' FROM t ORDER BY id
SELECT id, d = CONCAT('900719925474099', '2'), b = CONCAT('900719925474099', '2'), b = IF(1, '9007199254740992', ''), d = NULLIF('9007199254740992', 'x'), d = '9007199254740992' COLLATE utf8mb4_bin, b = '9007199254740992' COLLATE utf8mb4_bin FROM t ORDER BY id
SELECT 9007199254740993 = '9007199254740992', 9007199254740993.0 = '9007199254740992', '9007199254740992' = 9007199254740993.0, 9007199254740993 IN ('9007199254740992', '1')
SELECT id, d = '12.5x', d = 'x', d = '', d = '  12.5  ', d = '1.25e1', d = '1.25e1x', d = '.125e2' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '12x', b = 'x', b = '', b = ' 12 ', b = '1.2e1', b = '12.0' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d IN ('9007199254740992'), d IN ('9007199254740992', '1'), b IN ('9007199254740992'), b IN ('9007199254740992', '1'), d IN (1, '9007199254740992'), d IN ('9007199254740992', 1.5) FROM t ORDER BY id
SELECT id, b IN ('9007199254740992', 1), b IN (1, '9007199254740992', 1.5), b IN ('9007199254740992', 1.5e0), b IN ('9007199254740992', NULL), b IN ('9007199254740992', s), b NOT IN ('9007199254740992', '1'), b + 0 IN ('9007199254740992', '1') FROM t WHERE id != 2 ORDER BY id
SELECT id, '9007199254740992' IN (b), '9007199254740992' IN (b, 1), '9007199254740992' IN (d), '9007199254740992' IN (d, 1), d IN ('9007199254740992', NULL), d IN ('9007199254740992', '9007199254740992') FROM t ORDER BY id
SELECT id, d BETWEEN '9007199254740992' AND '9007199254740992', b BETWEEN '9007199254740992' AND '9007199254740992', d BETWEEN '9007199254740992' AND 9007199254740992.5, d BETWEEN '9007199254740992' AND 9007199254740992, b BETWEEN '9007199254740992' AND 9007199254740992 FROM t ORDER BY id
SELECT id, b BETWEEN '9007199254740992' AND '9007199254740992.5', b + 0 BETWEEN '9007199254740992' AND '9007199254740992', d + 0 BETWEEN '9007199254740992' AND '9007199254740992', '9007199254740992' BETWEEN d AND d, '9007199254740992' BETWEEN b AND b FROM t ORDER BY id
SELECT id, b BETWEEN '9007199254740992' AND 9007199254740992.5, b BETWEEN '9007199254740992' AND 9007199254740992.0, b BETWEEN 1.5 AND '9007199254740992', b BETWEEN '1x' AND '9007199254740992', b BETWEEN '1x' AND 9007199254740992, d BETWEEN '1x' AND 9007199254740992, d NOT BETWEEN '9007199254740992' AND '9007199254740992' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '9007199254740992x', b = '9007199254740993x', b > '9007199254740992x' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '9007199254740992.4', b = '9007199254740992.5', b = '-9007199254740992.5', b = '12.5', b = '12.4', b = 12.5e0 FROM t ORDER BY id
SELECT id, u = '18446744073709551614.4', u = '18446744073709551614.5', u = '18446744073709551615.4', u = '18446744073709551615.5', u = '-0.4' FROM t ORDER BY id
SELECT id, b NOT BETWEEN '9007199254740992' AND '9007199254740992', NOT (b BETWEEN '9007199254740992' AND '9007199254740992'), NOT (d = '9007199254740992'), NOT (b = '9007199254740992') FROM t ORDER BY id
SELECT id, b NOT IN ('9007199254740992'), d NOT IN ('9007199254740992'), NOT (b IN ('9007199254740992')), NOT (d IN ('9007199254740992')) FROM t ORDER BY id
SELECT id, b BETWEEN '9007199254740992.5' AND '9007199254740993', b BETWEEN '9007199254740992.5' AND 9007199254740993, b BETWEEN '9007199254740992' AND '9007199254740992.4' FROM t ORDER BY id
SELECT id, b BETWEEN '1.5x' AND '9007199254740992', b BETWEEN '1.5' AND '9007199254740992', b BETWEEN '-99999999999999999999' AND '9007199254740992', b BETWEEN '1e0x' AND '9007199254740992', b BETWEEN 'x' AND '9007199254740992', b BETWEEN '' AND '9007199254740992' FROM t ORDER BY id
SELECT id, d BETWEEN '9007199254740992' AND 9007199254740992.00, d BETWEEN 1 AND '9007199254740992', d BETWEEN 1.0 AND '9007199254740992', d BETWEEN '1' AND '9007199254740992' FROM t ORDER BY id
SELECT id, d BETWEEN '9007199254740992' AND '9007199254740992.0', d BETWEEN 9007199254740992 AND '9007199254740992', d + 0 BETWEEN '9007199254740992' AND '9007199254740992' FROM t ORDER BY id
SELECT id, d BETWEEN '9007199254740992x' AND '9007199254740992x' FROM t ORDER BY id
SHOW WARNINGS
CREATE TABLE z (b BIGINT)
INSERT INTO z VALUES (NULL), (12), (13)
SELECT b FROM z WHERE b = '12x'
SHOW WARNINGS
DELETE FROM z WHERE b = '12x'
UPDATE z SET b = 1 WHERE b > '12.5x'
SELECT b FROM z ORDER BY b
SELECT id FROM t WHERE d NOT BETWEEN '9007199254740992' AND '9007199254740992' ORDER BY id
SELECT id FROM t WHERE b NOT BETWEEN '9007199254740992' AND '9007199254740992' ORDER BY id
SELECT id, NULLIF(d, '9007199254740992'), NULLIF(b, '9007199254740992'), NULLIF(b, '9007199254740992.5'), NULLIF('9007199254740992', d), NULLIF(b + 0, '9007199254740992') FROM t ORDER BY id
SELECT id, CASE d WHEN '9007199254740992' THEN 1 ELSE 0 END, CASE b WHEN '9007199254740992' THEN 1 ELSE 0 END, CASE WHEN d = '9007199254740992' THEN 1 ELSE 0 END, CASE WHEN b = '9007199254740992' THEN 1 ELSE 0 END FROM t ORDER BY id
SET @v = '9007199254740992', @d = 9007199254740993.0, @b = 9007199254740993
SELECT id, d = @v, b = @v, @d = '9007199254740992', @d > '9007199254740992', @b = '9007199254740992' FROM t ORDER BY id
SELECT id, d = x'39', b = x'39', b = x'0C', b = NULL, d = NULL FROM t ORDER BY id
SELECT SUM(d) = '18014398509481997.49', MAX(d) = '9007199254740992', MAX(b) = '9007199254740992', MIN(b) = '12' FROM t
SELECT b AS y FROM t HAVING y = '9007199254740992'
SELECT d AS y FROM t HAVING y = '9007199254740992'
SELECT b + 0 AS y FROM t HAVING y = '9007199254740992' ORDER BY y
SELECT MAX(b) AS y FROM t HAVING y = '9007199254740992'
SELECT b FROM t GROUP BY b HAVING b = '9007199254740992'
SELECT id FROM t WHERE b = '9007199254740992' ORDER BY id
SELECT id FROM t WHERE '9007199254740992' = d ORDER BY id
SELECT id FROM t WHERE b > '9007199254740992' ORDER BY id
SELECT id FROM t WHERE d > '9007199254740992' AND b >= '9007199254740992.5' ORDER BY id
SELECT id FROM t WHERE b BETWEEN '9007199254740992' AND '9007199254740992' ORDER BY id
SELECT id FROM t WHERE b IN ('9007199254740992', '12') ORDER BY id
SELECT id FROM t WHERE u = '18446744073709551614' ORDER BY id
SELECT id FROM t WHERE d < 'abc' ORDER BY id
SHOW WARNINGS
SELECT id FROM t WHERE d = '12.5x' ORDER BY id
SHOW WARNINGS
UPDATE t SET f = 7 WHERE b = '9007199254740992'
SELECT id, f FROM t ORDER BY id
UPDATE t SET f = 8 WHERE d = '9007199254740992'
SELECT id, f FROM t ORDER BY id
UPDATE t SET f = 9 WHERE u = '18446744073709551614'
SELECT id, f FROM t ORDER BY id
UPDATE t SET f = 1 WHERE d = '12.5x'
UPDATE t SET f = 1 WHERE b = '12x'
DELETE FROM t WHERE d = '12.5x'
DELETE FROM t WHERE b = '12x'
DELETE FROM t WHERE b = '9007199254740992'
SELECT id FROM t ORDER BY id
DELETE FROM t WHERE d = '9007199254740992'
SELECT id FROM t ORDER BY id
DELETE FROM t WHERE d IN ('9007199254740993')
SELECT id FROM t ORDER BY id
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SHOW WARNINGS
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 9999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 + 1
SELECT -999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007
SELECT 0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007.5
SELECT 0.999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 0.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666
SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666
SELECT 1222222222.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333
SELECT 122222222.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333
SELECT 444444444444444444444444444444444444444444444444444444444444.5555555555555555555555555555555555555555
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 = 555555555555555555555555555555555555555555555555555555555555555555555555555555555555555555, 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 IS NULL
SELECT ROUND(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1)
SELECT ROUND(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -80), ROUND(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -81), ROUND(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -82)
SELECT TRUNCATE(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1)
SELECT ROUND(444444444444444444444444444444444444444444444444444444444444444444444444444444444, -1)
SELECT ROUND(-999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1)
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999 + 999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT id FROM t WHERE b < 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 ORDER BY id
SHOW WARNINGS
SELECT id FROM t WHERE b > -999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 ORDER BY id
SELECT id FROM t WHERE d = 0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333 ORDER BY id
SELECT id FROM t WHERE d IN (1.000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000, 2) ORDER BY id
SELECT id FROM t WHERE d BETWEEN 0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333 AND 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 ORDER BY id
SELECT id, 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 FROM t ORDER BY id LIMIT 2
INSERT INTO t (id, d) VALUES (90, 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999)
INSERT INTO t (id, b) VALUES (90, 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999)
INSERT INTO t (id, d) VALUES (90, 0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333)
SELECT d FROM t WHERE id = 90
UPDATE t SET d = 0.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666 WHERE id = 90
SELECT d FROM t WHERE id = 90
DELETE FROM t WHERE id = 90 AND d < 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SHOW WARNINGS
SELECT COUNT(*) FROM t WHERE id = 90
SELECT 0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333
SELECT 007.5, 07.5, 00.5, .5
SELECT -999999999999999999999999999999999999999999999999999999999999999999999999999999999
CREATE TABLE h (id INT PRIMARY KEY, a DECIMAL(65,0), c DECIMAL(65,30), b BIGINT, f DOUBLE)
INSERT INTO h (id, a) VALUES (0, '0.333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, c) VALUES (1, '0.333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, b) VALUES (2, '0.333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, f) VALUES (3, '0.333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, a) VALUES (10, '0.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, c) VALUES (11, '0.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, b) VALUES (12, '0.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, f) VALUES (13, '0.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, a) VALUES (20, '.333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, c) VALUES (21, '.333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, b) VALUES (22, '.333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, f) VALUES (23, '.333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, a) VALUES (30, '.3333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, c) VALUES (31, '.3333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, b) VALUES (32, '.3333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, f) VALUES (33, '.3333333333333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, a) VALUES (40, '00000000000000000000.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, c) VALUES (41, '00000000000000000000.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, b) VALUES (42, '00000000000000000000.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, f) VALUES (43, '00000000000000000000.3333333333333333333333333333333333333333333333333333333333333333333333333')
INSERT INTO h (id, a) VALUES (50, '1.5000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000')
INSERT INTO h (id, c) VALUES (51, '1.5000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000')
INSERT INTO h (id, b) VALUES (52, '1.5000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000')
INSERT INTO h (id, f) VALUES (53, '1.5000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000')
INSERT INTO h (id, a) VALUES (60, '-1.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666')
INSERT INTO h (id, c) VALUES (61, '-1.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666')
INSERT INTO h (id, b) VALUES (62, '-1.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666')
INSERT INTO h (id, f) VALUES (63, '-1.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666')
INSERT INTO h (id, a) VALUES (70, '1.5e-75')
INSERT INTO h (id, c) VALUES (71, '1.5e-75')
INSERT INTO h (id, b) VALUES (72, '1.5e-75')
INSERT INTO h (id, f) VALUES (73, '1.5e-75')
INSERT INTO h (id, a) VALUES (80, '444444444444444444444444444444.555555555555555555555555555555555555555555555555555555555555e-10')
INSERT INTO h (id, c) VALUES (81, '444444444444444444444444444444.555555555555555555555555555555555555555555555555555555555555e-10')
INSERT INTO h (id, b) VALUES (82, '444444444444444444444444444444.555555555555555555555555555555555555555555555555555555555555e-10')
INSERT INTO h (id, f) VALUES (83, '444444444444444444444444444444.555555555555555555555555555555555555555555555555555555555555e-10')
INSERT INTO h (id, a) VALUES (90, '444444444444444444444444444444444444444444444444444444444444.555555555555555555')
INSERT INTO h (id, c) VALUES (91, '444444444444444444444444444444444444444444444444444444444444.555555555555555555')
INSERT INTO h (id, b) VALUES (92, '444444444444444444444444444444444444444444444444444444444444.555555555555555555')
INSERT INTO h (id, f) VALUES (93, '444444444444444444444444444444444444444444444444444444444444.555555555555555555')
INSERT INTO h (id, a) VALUES (100, '444444444444444444444444444444444444444444444444444444444444.555555555555555555e-5')
INSERT INTO h (id, c) VALUES (101, '444444444444444444444444444444444444444444444444444444444444.555555555555555555e-5')
INSERT INTO h (id, b) VALUES (102, '444444444444444444444444444444444444444444444444444444444444.555555555555555555e-5')
INSERT INTO h (id, f) VALUES (103, '444444444444444444444444444444444444444444444444444444444444.555555555555555555e-5')
INSERT INTO h (id, a) VALUES (110, '444444444444444444444444444444444444444444444444444444444444.5555555555555555555555')
INSERT INTO h (id, c) VALUES (111, '444444444444444444444444444444444444444444444444444444444444.5555555555555555555555')
INSERT INTO h (id, b) VALUES (112, '444444444444444444444444444444444444444444444444444444444444.5555555555555555555555')
INSERT INTO h (id, f) VALUES (113, '444444444444444444444444444444444444444444444444444444444444.5555555555555555555555')
INSERT INTO h (id, a) VALUES (120, '444444444444444444444444444444444444444444444444444444.555555555555555555555555555')
INSERT INTO h (id, c) VALUES (121, '444444444444444444444444444444444444444444444444444444.555555555555555555555555555')
INSERT INTO h (id, b) VALUES (122, '444444444444444444444444444444444444444444444444444444.555555555555555555555555555')
INSERT INTO h (id, f) VALUES (123, '444444444444444444444444444444444444444444444444444444.555555555555555555555555555')
INSERT INTO h (id, a) VALUES (130, '444444444444444444444444444444444444444444444444444444.5555555555555555555555555555')
INSERT INTO h (id, c) VALUES (131, '444444444444444444444444444444444444444444444444444444.5555555555555555555555555555')
INSERT INTO h (id, b) VALUES (132, '444444444444444444444444444444444444444444444444444444.5555555555555555555555555555')
INSERT INTO h (id, f) VALUES (133, '444444444444444444444444444444444444444444444444444444.5555555555555555555555555555')
INSERT INTO h (id, a) VALUES (140, '44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666')
INSERT INTO h (id, c) VALUES (141, '44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666')
INSERT INTO h (id, b) VALUES (142, '44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666')
INSERT INTO h (id, f) VALUES (143, '44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666')
INSERT INTO h (id, a) VALUES (150, '444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, c) VALUES (151, '444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, b) VALUES (152, '444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, f) VALUES (153, '444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, a) VALUES (160, '4444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, c) VALUES (161, '4444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, b) VALUES (162, '4444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, f) VALUES (163, '4444444444444444444444444444444444444444444444444444444444444444444444444444444444')
INSERT INTO h (id, a) VALUES (170, '444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5')
INSERT INTO h (id, c) VALUES (171, '444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5')
INSERT INTO h (id, b) VALUES (172, '444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5')
INSERT INTO h (id, f) VALUES (173, '444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5')
INSERT INTO h (id, a) VALUES (500, 444444444444444444444444444444444444444444444444444444444444.5555555555555555555555)
INSERT INTO h (id, c) VALUES (501, 444444444444444444444444444444444444444444444444444444444444.5555555555555555555555)
INSERT INTO h (id, b) VALUES (502, 444444444444444444444444444444444444444444444444444444444444.5555555555555555555555)
INSERT INTO h (id, a) VALUES (510, 44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666)
INSERT INTO h (id, c) VALUES (511, 44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666)
INSERT INTO h (id, b) VALUES (512, 44444444444444444444444444444444444444444444444444444444444444444.6666666666666666666666666666666)
SELECT * FROM h ORDER BY id
UPDATE h SET a = '444444444444444444444444444444444444444444444444444444444444.5555555555555555555555' WHERE id = 0
SELECT a FROM h WHERE id = 0
DELETE FROM h
INSERT INTO h (id, a, c, b, f) VALUES (1, 15, 2.5, 15, 1.5), (2, 25, 3.5, 25, 2.5)
SELECT ROUND(a, -1), TRUNCATE(a, -1), ROUND(a), ROUND(-a, -1), ROUND(c), ROUND(c, 29), ROUND(c, 30), TRUNCATE(c, 1) FROM h ORDER BY id
SELECT TRUNCATE(-999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1), ROUND(ABS(-999999999999999999999999999999999999999999999999999999999999999999999999999999999), -1), ROUND(4444444444444444444444444444444444444444444444444444444444444444444444, -1), ROUND(44444444444444444444444444444444444444444444444444444444444444444, -1), ROUND(4444444444444444444444444444444444444444.55555555555555555555555555555555555, 3), ROUND(-4444444444444444444444444444444444444444.55555555555555555555555555555555555, 3)
SELECT ROUND(a, 0), ROUND(a, 1), ROUND(a, NULL), TRUNCATE(a, 0), TRUNCATE(a, 1), ROUND(99999999999999999999), ROUND(99999999999999999999, 1), ROUND(1.0), ROUND(1.0, 1) FROM h ORDER BY id
UPDATE h SET b = 7 WHERE a < 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SHOW WARNINGS
SELECT id, b FROM h ORDER BY id
UPDATE h SET b = 8 WHERE a < 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 AND '1x' = 1
SELECT id, b FROM h ORDER BY id
DELETE FROM h WHERE '1x' = 1 AND a < 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
DELETE FROM h WHERE 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 > 1
SHOW WARNINGS
SELECT COUNT(*) FROM h
DROP TABLE h
DROP DATABASE kv_exact
