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
SELECT STRCMP('text', 'text2'), STRCMP('text2', 'text'), STRCMP('text', 'text'), STRCMP(NULL, 'a'), STRCMP('a', NULL), STRCMP(1, 2), STRCMP(10, 9), STRCMP('B', 'a'), STRCMP(_binary'B', 'a')
SET @s1 = _utf8mb4 'x' COLLATE utf8mb4_0900_ai_ci, @s2 = _utf8mb4 'X' COLLATE utf8mb4_0900_ai_ci, @s3 = _utf8mb4 'x' COLLATE utf8mb4_0900_as_cs, @s4 = _utf8mb4 'X' COLLATE utf8mb4_0900_as_cs
SELECT STRCMP(@s1, @s2), STRCMP(@s3, @s4), STRCMP(@s1, @s3 COLLATE utf8mb4_0900_ai_ci)
SELECT STRCMP(@s1, @s3)
SELECT STRCMP('a')
SELECT LENGTH('aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'), 'éééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééé'
SELECT 1 AS '  x', '  y', 2 AS ' '
SHOW WARNINGS
SELECT 1 AS bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
SHOW WARNINGS
CREATE DATABASE kv_strcmp
CREATE TABLE kv_strcmp.t (a INT)
SELECT TABLE_NAME, IF(STRCMP(TABLE_TYPE,'BASE TABLE'), IF(STRCMP(TABLE_TYPE,'SYSTEM VIEW'), TABLE_TYPE, 'VIEW'), 'TABLE') AS TABLE_TYPE FROM INFORMATION_SCHEMA.TABLES WHERE TABLE_SCHEMA = 'kv_strcmp'
DROP DATABASE kv_strcmp
CREATE DATABASE kv_distinct
CREATE TABLE kv_distinct.t (a INT PRIMARY KEY, b INT, c INT)
INSERT INTO kv_distinct.t VALUES (1, 2, 3), (2, 2, 1), (3, 4, 2)
SELECT DISTINCT b FROM kv_distinct.t ORDER BY c
SELECT DISTINCT b FROM kv_distinct.t ORDER BY b, c
SELECT DISTINCT b FROM kv_distinct.t AS u ORDER BY ABS(c) DESC
SELECT DISTINCT b + c FROM kv_distinct.t ORDER BY c
SELECT DISTINCT b FROM kv_distinct.t ORDER BY b + 1 DESC
SELECT DISTINCT b AS x FROM kv_distinct.t ORDER BY x DESC
SELECT DISTINCT b + c FROM kv_distinct.t ORDER BY b + c
SELECT DISTINCT b, c FROM kv_distinct.t ORDER BY c
SELECT DISTINCT * FROM kv_distinct.t ORDER BY c
DROP DATABASE kv_distinct
CREATE DATABASE kv_ignore
CREATE TABLE kv_ignore.t (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, n INT NOT NULL, d TINYINT, e TINYINT UNSIGNED, m DECIMAL(4,1), f FLOAT, g DOUBLE NOT NULL, c CHAR(2), b BINARY(2), vb VARBINARY(2), tx TINYTEXT NOT NULL)
INSERT INTO kv_ignore.t (id, u, n, g, tx) VALUES (1, 'a', 1, 1, 'x')
INSERT IGNORE INTO kv_ignore.t (id, u, n, g, tx) VALUES (1, 'b', 2, 2, 'x'), (2, 'a', 3, 3, 'x'), (3, 'c', 4, 4, 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (id, u, n, g, tx) VALUES (1, 'z', 1, 1, 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, n, d, e, g, tx) VALUES ('dddd', NULL, 300, -1, NULL, NULL)
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, d, e, g, tx) VALUES ('e', -300, 256, '1e400', REPEAT('y', 300))
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, n, m, f, g, tx) VALUES ('f', 'x', 12345, 'abc', '7z', 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, n, d, m, g, tx) VALUES ('h', '12x', ' 5 ', -99999.99, 1e308 * 10, 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, n, m, g, c, b, vb, tx) VALUES ('i', 1, '1.25', 2, 'abc', 'xyz', 0x616263, 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore.t (u, n, m, g, tx) VALUES ('j', 1, '12.3x', 1, 'x'), ('c', 1, 1, 1, 'x'), ('k', 1, 1, 1, 'x')
SHOW WARNINGS
SELECT * FROM kv_ignore.t ORDER BY id
SELECT LAST_INSERT_ID()
INSERT IGNORE INTO kv_ignore.t (nope) VALUES (1)
INSERT IGNORE INTO kv_ignore.t VALUES (1)
DROP DATABASE kv_ignore
CREATE DATABASE kv_ignore2
CREATE TABLE kv_ignore2.t (k INT AUTO_INCREMENT PRIMARY KEY, i INT, m DECIMAL(4,1), mu DECIMAL(4,1) UNSIGNED, v VARCHAR(4), b BINARY(2) NOT NULL, dd DOUBLE)
INSERT IGNORE INTO kv_ignore2.t (i, m) VALUES ('12.7x', 'x')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore2.t (i, m, mu) VALUES ('1e3', '1e400', -5)
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore2.t (i, m) VALUES ('99999999999999999999999', '-1e400')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore2.t (v, dd) VALUES (0x61ff62, '-1e400')
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore2.t (i, b) VALUES (' -7.5 ', NULL)
SHOW WARNINGS
INSERT IGNORE INTO kv_ignore2.t (i, m, dd) VALUES ('-12.5x', '  ', '')
SHOW WARNINGS
SELECT k, i, m, mu, v, LENGTH(b), b = 0x0000, dd FROM kv_ignore2.t ORDER BY k
DROP DATABASE kv_ignore2
CREATE DATABASE kv_replace
CREATE TABLE kv_replace.t (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, v INT UNIQUE, n INT NOT NULL DEFAULT 7)
INSERT INTO kv_replace.t VALUES (1, 'a', 1, 1), (2, 'b', 2, 2), (3, 'c', 3, 3)
REPLACE INTO kv_replace.t VALUES (4, 'd', 4, 4)
REPLACE INTO kv_replace.t VALUES (1, 'a', 10, 10)
REPLACE INTO kv_replace.t VALUES (2, 'c', 4, 20)
SELECT * FROM kv_replace.t ORDER BY id
REPLACE INTO kv_replace.t (u, n) VALUES ('d', 40), ('e', 50), ('e', 51)
REPLACE kv_replace.t SET id = 9, u = 'z'
REPLACE INTO kv_replace.t (u, v) VALUES ('a', NULL), ('y', NULL)
SELECT * FROM kv_replace.t ORDER BY id
SELECT LAST_INSERT_ID()
REPLACE INTO kv_replace.t (u, n) VALUES ('q', NULL)
REPLACE INTO kv_replace.t (u, n) VALUES ('q', 300000000000)
REPLACE INTO kv_replace.t (nope) VALUES (1)
REPLACE IGNORE INTO kv_replace.t VALUES (1)
REPLACE INTO kv_replace.t VALUES (1) ON DUPLICATE KEY UPDATE n = 1
SELECT * FROM kv_replace.t ORDER BY id
DROP DATABASE kv_replace
CREATE DATABASE kv_upsert
CREATE TABLE kv_upsert.t (id INT AUTO_INCREMENT PRIMARY KEY, u VARCHAR(3) UNIQUE, n INT NOT NULL DEFAULT 0, s VARCHAR(5))
INSERT INTO kv_upsert.t (id, u, n) VALUES (1, 'a', 1), (2, 'b', 2)
INSERT INTO kv_upsert.t (u, n) VALUES ('c', 3) ON DUPLICATE KEY UPDATE n = n + 100
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 5) ON DUPLICATE KEY UPDATE n = n + 100, s = CONCAT(u, '!')
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 5) ON DUPLICATE KEY UPDATE n = n
INSERT INTO kv_upsert.t (u, n) VALUES ('b', 7) ON DUPLICATE KEY UPDATE n = VALUES(n)
SHOW WARNINGS
INSERT INTO kv_upsert.t (u, n) VALUES ('b', 8) AS new ON DUPLICATE KEY UPDATE n = new.n + t.n
INSERT INTO kv_upsert.t (u, n) VALUES ('b', 9) AS new (x, y) ON DUPLICATE KEY UPDATE n = y + new.y, s = x
INSERT INTO kv_upsert.t (id, u, n) VALUES (1, 'b', 0) ON DUPLICATE KEY UPDATE n = 42
SELECT * FROM kv_upsert.t ORDER BY id
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 1), ('d', 4), ('a', 2) ON DUPLICATE KEY UPDATE n = n + VALUES(n), s = DEFAULT
SHOW WARNINGS
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE u = 'b'
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE id = id + 10, n = id
INSERT INTO kv_upsert.t (u, n) VALUES ('z', 1) ON DUPLICATE KEY UPDATE nope = 1
INSERT INTO kv_upsert.t (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE n = NULL
INSERT IGNORE INTO kv_upsert.t (u, n) VALUES ('a', 1) ON DUPLICATE KEY UPDATE n = NULL, s = 'toolong'
SHOW WARNINGS
INSERT INTO kv_upsert.t (u, n) VALUES ('d', 1) ON DUPLICATE KEY UPDATE s = 'toolong'
SELECT * FROM kv_upsert.t ORDER BY id
SELECT LAST_INSERT_ID()
DROP DATABASE kv_upsert
CREATE DATABASE kv_locking
CREATE TABLE kv_locking.t (id INT PRIMARY KEY, n INT)
INSERT INTO kv_locking.t VALUES (1, 10), (2, 20), (3, 30)
SELECT * FROM kv_locking.t WHERE id > 1 FOR UPDATE
SELECT n FROM kv_locking.t WHERE id = 2 FOR SHARE
SELECT * FROM kv_locking.t ORDER BY n DESC LIMIT 2 LOCK IN SHARE MODE
SELECT * FROM kv_locking.t FOR UPDATE NOWAIT
SELECT * FROM kv_locking.t FOR SHARE SKIP LOCKED
SELECT COUNT(*), MAX(n) FROM kv_locking.t FOR UPDATE
SELECT id FROM kv_locking.t AS x WHERE id = 3 FOR UPDATE OF x
SELECT * FROM kv_locking.t FOR UPDATE OF u
SELECT * FROM kv_locking.t FOR SHARE FOR UPDATE
SELECT * FROM kv_locking.t LOCK IN SHARE MODE NOWAIT
SELECT * FROM kv_locking.t FOR UPDATE NOWAIT SKIP LOCKED
SELECT 1 FOR UPDATE
DROP DATABASE kv_locking
CREATE DATABASE kv_insert_select
CREATE TABLE kv_insert_select.s (a INT, b VARCHAR(5), c DECIMAL(5,2))
CREATE TABLE kv_insert_select.t (id INT AUTO_INCREMENT PRIMARY KEY, a INT, b VARCHAR(3) UNIQUE, c DECIMAL(4,1))
INSERT INTO kv_insert_select.s VALUES (1, 'x', 1.25), (2, 'y', 2.5), (3, 'zzzz', 3), (4, 'x', 999.99)
INSERT INTO kv_insert_select.t (a, b, c) SELECT a, b, c FROM kv_insert_select.s WHERE a <= 2
SHOW WARNINGS
INSERT INTO kv_insert_select.t (a, b) SELECT a, b FROM kv_insert_select.s WHERE a = 3
INSERT IGNORE INTO kv_insert_select.t (a, b, c) SELECT a, b, c FROM kv_insert_select.s
SHOW WARNINGS
INSERT INTO kv_insert_select.t (a) SELECT a, b FROM kv_insert_select.s
INSERT INTO kv_insert_select.t SELECT NULL, a + 10, CONCAT(b, a), c * 2 FROM kv_insert_select.s WHERE a <= 2 ORDER BY a DESC LIMIT 1
INSERT INTO kv_insert_select.t (a, b) SELECT a, b FROM kv_insert_select.s WHERE a = 1 ON DUPLICATE KEY UPDATE a = t.a + 100
INSERT INTO kv_insert_select.t (a, b) SELECT a, b FROM kv_insert_select.s WHERE a = 2 ON DUPLICATE KEY UPDATE a = VALUES(a) + 200
SHOW WARNINGS
REPLACE INTO kv_insert_select.t (a, b) SELECT a, b FROM kv_insert_select.s WHERE a = 2
INSERT INTO kv_insert_select.t (a, b) SELECT COUNT(*), MAX(b) FROM kv_insert_select.s
INSERT INTO kv_insert_select.t (a, b) SELECT a, b FROM kv_insert_select.t WHERE id = 1
INSERT INTO kv_insert_select.t (a, b) SELECT a + 1000, CONCAT('q', id) FROM kv_insert_select.t
INSERT INTO kv_insert_select.t (a, b) SELECT 'nine', 'n'
INSERT INTO kv_insert_select.t (a, b) (SELECT 5, 'p')
SELECT * FROM kv_insert_select.t ORDER BY id
SELECT LAST_INSERT_ID()
DROP DATABASE kv_insert_select
CREATE DATABASE kv_upsert2
CREATE TABLE kv_upsert2.u (id INT PRIMARY KEY, k INT UNIQUE, d INT DEFAULT 5, m INT NOT NULL)
INSERT INTO kv_upsert2.u VALUES (1, 1, 1, 1), (2, 2, 2, 2)
INSERT INTO kv_upsert2.u VALUES (1, 9, 9, 9) ON DUPLICATE KEY UPDATE d = DEFAULT
INSERT INTO kv_upsert2.u VALUES (1, 9, 9, 9) ON DUPLICATE KEY UPDATE m = DEFAULT
INSERT IGNORE INTO kv_upsert2.u VALUES (1, 9, 9, 9) ON DUPLICATE KEY UPDATE m = DEFAULT
SHOW WARNINGS
INSERT IGNORE INTO kv_upsert2.u VALUES (1, 9, 9, 9) ON DUPLICATE KEY UPDATE k = 2
SHOW WARNINGS
INSERT IGNORE INTO kv_upsert2.u (id, k, m) VALUES (3, 3, '1e2x'), (4, 4, '99999999999999999999999999999999999999999999999999999999999999999999999')
SHOW WARNINGS
SELECT * FROM kv_upsert2.u ORDER BY id
DROP DATABASE kv_upsert2
CREATE DATABASE kv_float
CREATE TABLE kv_float.t (k INT PRIMARY KEY, f FLOAT, g FLOAT(7,3))
INSERT INTO kv_float.t (k, f) VALUES (1, 1e7), (2, 1e10), (3, 1e14), (4, 1e15), (5, 0.0001), (6, 1e-5), (7, 1.5e-10), (8, 123456789), (9, -0.000123456789), (10, 999999.5), (11, 1e-15), (12, 1e-16), (13, 0), (14, -1.5), (15, 1.2345678), (16, 3.4028234e38)
INSERT INTO kv_float.t (k, g) VALUES (17, 1.2345678), (18, -1234.5678)
SELECT k, f, g, f + 0, f = 1.2345678 FROM kv_float.t ORDER BY k
SELECT MIN(f), MAX(f), MIN(g) FROM kv_float.t
SELECT * FROM kv_float.t WHERE k = 15
INSERT IGNORE INTO kv_float.t (k, f) VALUES (19, 1e39), (20, -1e39)
SHOW WARNINGS
SELECT f FROM kv_float.t WHERE k >= 19 ORDER BY k
SELECT k, f, MIN(f), f + 0, f = 1.2345678 FROM kv_float.t GROUP BY k ORDER BY k
DROP DATABASE kv_float
CREATE DATABASE kv_grouped
CREATE TABLE kv_grouped.t (k INT PRIMARY KEY, i INT, u INT UNIQUE, c INT, KEY (i))
INSERT INTO kv_grouped.t VALUES (1, 1, 1, 1), (2, 1, 2, 1), (3, 2, NULL, 2)
SELECT k + 0 AS e1, c + 0 AS e2, MIN(c) AS e3 FROM kv_grouped.t GROUP BY k
SELECT i, i + 0 AS e1, MIN(c) + 0 AS e2, MIN(c) AS e3 FROM kv_grouped.t GROUP BY i
SELECT c, c + 0 AS e1, MIN(c) + 0 AS e2, MIN(k) AS e3 FROM kv_grouped.t GROUP BY c
SELECT u, u + 0 AS e1, COUNT(*) AS n FROM kv_grouped.t GROUP BY u ORDER BY u
SELECT c + 0 AS e1, MIN(i) AS e2 FROM kv_grouped.t GROUP BY c, k
SELECT i + 0 AS e1, COUNT(*) AS n FROM kv_grouped.t GROUP BY i, c
SELECT c + 0 AS e1 FROM kv_grouped.t GROUP BY c, i
DROP DATABASE kv_grouped
CREATE DATABASE kv_serial
CREATE TABLE kv_serial.t (id INT PRIMARY KEY, n INT)
INSERT INTO kv_serial.t VALUES (1, 10), (2, 20)
SET @kept_isolation = @@transaction_isolation
SET SESSION transaction_isolation = 'SERIALIZABLE'
SELECT @@transaction_isolation
SELECT * FROM kv_serial.t WHERE id = 1
BEGIN
SELECT COUNT(*), SUM(n) FROM kv_serial.t
UPDATE kv_serial.t SET n = n + 1 WHERE id = 2
SELECT * FROM kv_serial.t ORDER BY id
COMMIT
SET SESSION transaction_isolation = @kept_isolation
DROP DATABASE kv_serial
SELECT CAST('12abc' AS SIGNED), CAST(-1 AS UNSIGNED), CAST(1.5 AS SIGNED), CAST(2.5 AS SIGNED), CAST('-2.5' AS SIGNED), CAST(18446744073709551615 AS SIGNED)
SHOW WARNINGS
SELECT CAST('-1' AS UNSIGNED), CAST('99999999999999999999' AS SIGNED), CAST('-99999999999999999999' AS SIGNED), CAST(1e30 AS SIGNED), CAST(-1.5 AS SIGNED), CAST(X'41' AS UNSIGNED)
SHOW WARNINGS
SELECT CAST(123 AS CHAR), CAST(123 AS CHAR(2)), CAST('abc' AS BINARY), CAST('abc' AS BINARY(5)), CAST(1.5 AS CHAR), CAST(1e3 AS CHAR), CAST(NULL AS CHAR)
SHOW WARNINGS
SELECT CAST(1.23456 AS DECIMAL), CAST(1.23456 AS DECIMAL(5,2)), CAST('9999' AS DECIMAL(3,1)), CAST(1 AS DOUBLE), CAST(1 AS FLOAT), CAST(1 AS FLOAT(30)), CAST(1 AS REAL)
SHOW WARNINGS
SELECT CAST('1.5e2' AS DECIMAL(10,2)), CAST(1.005 AS DECIMAL(5,2)), CAST(-9999 AS DECIMAL(3,1)), CAST(2.5e0 AS DECIMAL), CAST('abc' AS DECIMAL)
SHOW WARNINGS
SELECT CAST(1.5 AS DOUBLE), CAST('1.5x' AS DOUBLE), CAST(NULL AS SIGNED), CAST(1 AS UNSIGNED INTEGER), CONVERT('5', SIGNED INTEGER), CONVERT(123, CHAR)
SHOW WARNINGS
SELECT CONVERT('abc' USING utf8mb4), CONVERT('abc' USING binary), CAST('abc' AS CHAR CHARACTER SET binary), CAST(1 AS CHAR(3) CHARSET utf8mb4)
SELECT CAST(1 AS CHAR(0)), CAST('' AS SIGNED), CAST(' 7 ' AS UNSIGNED)
SHOW WARNINGS
SELECT CAST(1 AS UNSIGNED) + 1, CAST(CAST(-1 AS UNSIGNED) AS SIGNED), CAST('7' AS SIGNED) * 2, CAST(1.25 AS DECIMAL(4,1)) + 0
SELECT CAST(1 AS INT)
SELECT CAST(1 AS DECIMAL(66,0))
SELECT CAST(1 AS DECIMAL(10,11))
SELECT CAST(1 AS DECIMAL(40,31))
SELECT CAST(1 AS FLOAT(54))
SELECT DATE '2024-02-29', TIME '12:34:56', TIMESTAMP '2024-02-29 12:34:56', TIME '12:34:56.789', TIMESTAMP '2024-02-29 12:34:56.5'
SELECT TIME '838:59:59', TIME '-1 02:00:00', DATE '24-2-3', TIMESTAMP '2024-02-03T04:05'
SELECT DATE '2024-02-30'
SELECT TIME '25:61:00'
SELECT TIMESTAMP '2024-02-30 00:00:00'
SELECT TIME '839:00:00'
SELECT CAST('2024-02-29' AS DATE), CAST('2024-02-29 01:02:03.456' AS DATETIME), CAST('2024-02-29 01:02:03.456' AS DATETIME(2)), CAST('25:00:01' AS TIME), CAST('12:00' AS TIME(3))
SELECT CAST(20240229 AS DATE), CAST(20240229123456 AS DATETIME), CAST(123456 AS TIME), CAST('2024-13-01' AS DATE)
SHOW WARNINGS
SELECT CAST('2024-2-3' AS DATE), CAST('2024/02/03' AS DATE), CAST('20240203' AS DATE), CAST('240203' AS DATE), CAST('70-01-01' AS DATE), CAST('69-12-31' AS DATE)
SELECT CAST('2024-02-03T04:05:06' AS DATETIME), CAST('20240203040506' AS DATETIME), CAST('2024-02-03 4:5:6' AS DATETIME), CAST('2024-02-03' AS DATETIME), CAST('2024-02-03 04:05' AS DATETIME)
SELECT CAST('0000-00-00' AS DATE), CAST('2024-00-01' AS DATE), CAST('2024-01-00' AS DATE), CAST('2024-02-29 23:59:59.9999999' AS DATETIME(6)), CAST('2024-12-31 23:59:59.5' AS DATETIME)
SHOW WARNINGS
SELECT CAST('838:59:59' AS TIME), CAST('839:00:00' AS TIME), CAST('-12:00' AS TIME), CAST('1 02:03:04' AS TIME), CAST('0203' AS TIME), CAST('3' AS TIME), CAST('12:60:00' AS TIME)
SHOW WARNINGS
SELECT CAST(20240203 AS DATE), CAST(240203 AS DATE), CAST(20240203040506 AS DATETIME), CAST(203 AS TIME), CAST(-10000 AS TIME), CAST(12.5 AS TIME), CAST(20240203.5 AS DATETIME), CAST(1 AS DATE)
SHOW WARNINGS
SELECT CAST(8390000 AS TIME), CAST(1261 AS TIME), CAST(' 12:00' AS TIME)
SHOW WARNINGS
SELECT CAST(DATE '2024-02-03' AS DATETIME), CAST(TIMESTAMP '2024-02-03 04:05:06.7' AS DATE), CAST(TIMESTAMP '2024-02-03 04:05:06.7' AS TIME), CAST(TIMESTAMP '2024-01-01 10:00:00.25' AS TIME(1))
SELECT CAST('2024-02-03 04:05:06 xyz' AS DATETIME), CAST(' 2024-02-03' AS DATE), CAST('2024-02-03 ' AS DATE)
SHOW WARNINGS
SELECT CAST('abc' AS DATE), CAST('' AS DATETIME), CAST(NULL AS TIME)
SHOW WARNINGS
SELECT DATE '2024-01-01' < DATE '2024-01-02', DATE '2024-01-01' = '2024-01-01', TIMESTAMP '2024-01-01 00:00:00' = DATE '2024-01-01', TIME '10:00:00' > '9:00:00'
SELECT DATE '2024-01-01' < '2024-1-2', DATE '2024-01-01' = 20240101, TIME '10:00:00' = 100000, TIMESTAMP '2024-01-01 10:00:00' > DATE '2024-01-01'
SELECT DATE '2024-01-01' = 'abc'
SHOW WARNINGS
SELECT DATE '2024-01-01' + 0, TIME '10:00:00' + 0, TIMESTAMP '2024-01-01 10:00:00' + 0, TIMESTAMP '2024-01-01 10:00:00.5' + 0
SELECT DATE '2024-01-01' + 1, TIME '10:00:00' * 2, -DATE '2024-01-01', DATE '2024-01-01' AND 1
SELECT CONCAT(DATE '2024-01-01'), LENGTH(TIME '01:02:03'), DATE '2024-01-01' IS NULL
SELECT CAST(1 AS DATETIME(7))
SELECT NOW(), NOW(3), CURRENT_TIMESTAMP, CURRENT_TIMESTAMP(6), LOCALTIME(), LOCALTIMESTAMP, SYSDATE(), SYSDATE(2) FROM DUAL WHERE FALSE
SELECT CURDATE(), CURRENT_DATE, CURRENT_DATE(), CURTIME(), CURTIME(1), CURRENT_TIME, UTC_DATE(), UTC_TIME(), UTC_TIMESTAMP(), UTC_TIMESTAMP(4) FROM DUAL WHERE FALSE
SELECT NOW(7)
SELECT YEAR('2024-02-29 12:34:56.789'), MONTH('2024-02-29'), DAY('2024-02-29'), DAYOFMONTH(DATE '2024-02-29'), HOUR('12:34:56'), MINUTE(TIME '12:34:56'), SECOND('2024-02-29 12:34:56'), MICROSECOND('12:34:56.789')
SELECT DAYOFWEEK('2024-02-29'), WEEKDAY('2024-02-29'), DAYOFYEAR('2024-02-29'), QUARTER('2024-02-29'), DAYNAME('2024-02-29'), MONTHNAME('2024-02-29'), LAST_DAY('2024-02-10'), TO_DAYS('2024-02-29')
SELECT DATE('2024-02-29 12:34:56'), TIME('2024-02-29 12:34:56.5'), DATEDIFF('2024-03-01', '2024-02-28 23:59:59'), HOUR('838:00:00'), YEAR(NULL), MONTH('abc'), YEAR(20240229), HOUR(-1)
SHOW WARNINGS
SELECT YEAR(TIME '10:00:00') IS NOT NULL, DATE(TIME '10:00:00') IS NOT NULL, TIME(DATE '2024-01-01'), DAYNAME('0000-00-00'), LAST_DAY('2024-13-01')
SHOW WARNINGS
SELECT DAYOFWEEK('1970-01-01'), WEEKDAY('2024-03-03'), DAYOFYEAR('2023-12-31'), QUARTER(20241231), LAST_DAY('2024-12-05 10:00'), TO_DAYS(DATE '0001-01-01'), DATEDIFF('2024-01-01', '2024-03-01')
SELECT MONTHNAME(TIMESTAMP '2024-12-01 00:00:00'), DAYNAME(20240303), TIME(123456.25), MICROSECOND(TIME '01:02:03.004005'), SECOND(-10203)
SELECT DATE_ADD(DATE '2024-01-31', INTERVAL 1 MONTH) a, DATE_ADD(DATE '2024-01-01', INTERVAL 1 HOUR) b, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00.5', INTERVAL 1 DAY) c, DATE_ADD(TIME '23:00:00', INTERVAL 2 HOUR) d, DATE_ADD(DATE '2024-01-01', INTERVAL 1 MICROSECOND) g, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 1.5 SECOND) h, DATE_ADD(DATE '2024-01-01', INTERVAL 1.25 SECOND) i
SELECT DATE_ADD(20240101, INTERVAL 1 DAY) a, DATE_ADD(NULL, INTERVAL 1 DAY) b, DATE_ADD('2024-01-01', INTERVAL 1 DAY) c, DATE_ADD(DATE '2024-01-01', INTERVAL NULL DAY) d, DATE_ADD(CAST('2024-01-01 10:00:00.123' AS DATETIME(3)), INTERVAL 1 DAY) e, DATE_ADD(TIME '10:00:00', INTERVAL '1.5' SECOND_MICROSECOND) f, DATE_SUB(TIME '01:00:00', INTERVAL 2 HOUR) g, DATE_ADD(TIME '838:00:00', INTERVAL 1 HOUR) h
SHOW WARNINGS
SELECT DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1.5' SECOND) a, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1.5' DAY) b, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 1.5 DAY) c, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 1.4 DAY) d, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL -1.5 DAY) e, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1x' DAY) g, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 'x' DAY) h
SHOW WARNINGS
SELECT DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1 2' DAY_HOUR) a, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '-1 2' DAY_HOUR) b, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '5' HOUR_MINUTE) c, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1-2' YEAR_MONTH) d, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 1 DAY_HOUR) e, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1:2:3:4' DAY_SECOND) f, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1 2:3:4.5' DAY_MICROSECOND) g
SELECT DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1 2 3' DAY_HOUR) i, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1:70' MINUTE_SECOND) k, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 1.5 HOUR_MINUTE) l, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '1.000005' SECOND_MICROSECOND) m, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL ' -1:2' HOUR_MINUTE) n, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL 'a:b' HOUR_MINUTE) o, DATE_ADD(TIMESTAMP '2024-01-01 00:00:00', INTERVAL '5' SECOND_MICROSECOND) p
SHOW WARNINGS
SELECT DATE_ADD(TIME '10:00:00', INTERVAL '1:2' HOUR_MINUTE) b, DATE_ADD('10:00:00', INTERVAL 1 HOUR) c, DATE_ADD(DATE '0001-01-01', INTERVAL -1 DAY) d, DATE_ADD(DATE '9999-12-31', INTERVAL 1 DAY) e, DATE_ADD(DATE '2024-01-01', INTERVAL 1 QUARTER) f, DATE_ADD(DATE '2024-01-01', INTERVAL 2 WEEK) g, DATE '2024-02-29' + INTERVAL 1 YEAR, DATE '0001-01-01' + INTERVAL -1 YEAR
SHOW WARNINGS
SELECT DATE '2024-01-01' + INTERVAL 1 DAY a, INTERVAL 1 DAY + DATE '2024-01-01' b, DATE '2024-01-01' - INTERVAL 1 DAY c, ADDDATE(DATE '2024-01-01', 3) d, SUBDATE(DATE '2024-01-01', 3) e, ADDDATE(DATE '2024-01-01', INTERVAL 1 MONTH) f, TIMESTAMPADD(MONTH, 1, DATE '2024-01-31') g, TIMESTAMPADD(SQL_TSI_DAY, 1, '2024-01-01') h, TIMESTAMPADD(SECOND, 1.5, DATE '2024-01-01') i, DATE_SUB('2024-01-01', INTERVAL '1 1' DAY_HOUR) j, ADDDATE('2024-01-01', 1.5) k
SELECT INTERVAL 1 + 1 MONTH + DATE '2024-01-31', DATE '2024-01-31' - INTERVAL '1:2' HOUR_MINUTE + 1, '2024-01-01 00:00:00.5' + INTERVAL 1 DAY, '2024-01-01 10:00' - INTERVAL 1 YEAR, DATE '2024-03-31' - INTERVAL 1 MONTH, DATE '2024-01-01' + INTERVAL 1 MONTH - INTERVAL 1 DAY
SELECT TIMESTAMPDIFF(YEAR, '2020-02-29', '2024-02-28') a, TIMESTAMPDIFF(MONTH, '2024-03-31', '2024-01-31') b, TIMESTAMPDIFF(DAY, '2024-01-02', '2024-01-01 23:00') c, TIMESTAMPDIFF(MICROSECOND, '2024-01-01', '2024-01-01 00:00:01.5') d, TIMESTAMPDIFF(QUARTER, '2024-01-01', '2024-12-31') e, TIMESTAMPDIFF(WEEK, '2024-01-01', '2024-01-15') f
SELECT TIMESTAMPDIFF(SECOND, 'x', '2024-01-01') h, TIMESTAMPDIFF(SQL_TSI_MINUTE, NULL, '2024-01-01') i, TIMESTAMPDIFF(MONTH, '2024-01-31 10:00', '2024-02-29 10:00') j, TIMESTAMPDIFF(MONTH, '2024-01-31 10:00', '2024-03-31 09:00') k, TIMESTAMPDIFF(SECOND, 20240101, 20240102) l, TIMESTAMPDIFF(MONTH, '2024-02-29', '2024-01-31') m, TIMESTAMPDIFF(HOUR, DATE '2024-01-01', TIMESTAMP '2023-12-31 01:00:00') n
SHOW WARNINGS
SELECT EXTRACT(YEAR FROM '2024-02-29'), EXTRACT(QUARTER FROM '2024-02-29'), EXTRACT(WEEK FROM '2024-02-29'), EXTRACT(DAY_HOUR FROM '2024-02-29 10:00'), EXTRACT(DAY_MICROSECOND FROM '2024-02-29 10:00'), EXTRACT(HOUR_MICROSECOND FROM '10:00'), EXTRACT(MINUTE_SECOND FROM '10:00'), EXTRACT(MICROSECOND FROM '10:00'), EXTRACT(YEAR_MONTH FROM '2024-02-29')
SELECT EXTRACT(DAY_SECOND FROM '2024-02-29 10:11:12'), EXTRACT(MINUTE_MICROSECOND FROM TIME '-01:02:03.5'), EXTRACT(WEEK FROM '2024-01-01'), EXTRACT(HOUR FROM TIME '-838:00:00'), EXTRACT(DAY_HOUR FROM TIME '30:00:00'), EXTRACT(HOUR_SECOND FROM TIME '-30:01:02'), EXTRACT(WEEK FROM '2023-12-31'), EXTRACT(WEEK FROM '2022-01-01')
SELECT EXTRACT(MONTH FROM '2024-02-29'), EXTRACT(MINUTE FROM '10:00'), EXTRACT(SECOND FROM '10:00'), EXTRACT(HOUR_MINUTE FROM '10:00'), EXTRACT(HOUR_SECOND FROM '10:00'), EXTRACT(DAY_MINUTE FROM '2024-02-29 10:00'), EXTRACT(SECOND_MICROSECOND FROM '10:00:01.25'), EXTRACT(DAY FROM DATE '2024-02-29'), EXTRACT(HOUR FROM '2024-02-29 10:00')
SELECT DATE_FORMAT('2024-02-29 13:04:05.123456', '%a %b %c %D %d %e %f %H %h %I %i %j %k %l %M %m %p %r %S %s %T %U %u %V %v %W %w %X %x %Y %y %% %q') a
SELECT DATE_FORMAT(DATE '2024-02-29', '%Y-%m-%d %H') a, DATE_FORMAT(NULL, '%Y') c, DATE_FORMAT('2024-02-29', NULL) d, DATE_FORMAT('x', '%Y') e, DATE_FORMAT(20240229, '%D') f, DATE_FORMAT('2024-01-01', '%U %u %V %v %X %x') g, DATE_FORMAT('0000-00-00', '%Y') h
SHOW WARNINGS
SELECT DATE_FORMAT('2024-02-29 00:04:05', '%h %I %l %k %p %r') a, DATE_FORMAT('2024-02-29 12:04:05', '%h %p %r') b, DATE_FORMAT('2024-03-01', '%D %D') c, DATE_FORMAT('2024-03-02', '%D') d, DATE_FORMAT('2024-03-03', '%D') e, DATE_FORMAT('2024-03-11', '%D') f, DATE_FORMAT('2024-03-22', '%D') g, DATE_FORMAT('2024-03-23', '%D %j %w') h, DATE_FORMAT('2024-02-29', 'abc%') i, DATE_FORMAT('2024-02-29', '') j
SELECT DATE_FORMAT('2024-02-29', '%M %W %a %b'), DATE_FORMAT('2021-01-03 23:59:59', '%U %u %V %v %X %x %j'), DATE_FORMAT('2026-12-31', '%U %u %V %v %X %x %j'), DATE_FORMAT('1999-01-01', '%V %X %v %x')
SELECT TIME_FORMAT('100:04:05.5', '%H %k %h %I %l %i %S %s %f %p %r %T %%') a, TIME_FORMAT('10:00', '%Y %m %d %a') b, TIME_FORMAT(TIME '-01:02:03', '%H %T') c, TIME_FORMAT('2024-02-29 10:00:00', '%H') d
SELECT TIME_FORMAT('10:00', '%Y %y %m %c %d %e') a, TIME_FORMAT('10:00', '%M') b, TIME_FORMAT('10:00', '%j') c, TIME_FORMAT('10:00', '%U') d, TIME_FORMAT('10:00', '%w') e, TIME_FORMAT(NULL, '%H') f, TIME_FORMAT('x', '%H') g, TIME_FORMAT(DATE '2024-02-29', '%H %d') h, TIME_FORMAT('10:00', '%q%') i
SHOW WARNINGS
SELECT WEEK('2024-01-01') a, WEEK('2024-01-01', 1) b, WEEK('2024-12-31', 2) c, WEEK('2024-12-31', 3) d, WEEK('2021-01-01', 4) e, WEEK('2021-01-01', 5) f, WEEK('2021-01-01', 6) g, WEEK('2021-01-01', 7) h, WEEK('2021-01-01', 8) i, WEEK(NULL) j, WEEK('2024-01-01', NULL) k
SELECT YEARWEEK('2021-01-01') a, YEARWEEK('2021-01-01', 1) b, YEARWEEK('2024-12-31', 3) c, WEEKOFYEAR('2021-01-01') d, WEEKOFYEAR('2024-12-30') e, WEEK('2024-02-29', -1) f, WEEK('x') g, YEARWEEK('2027-01-01', 2), WEEK('2027-01-01', 2), YEARWEEK('2020-12-31', 6)
SHOW WARNINGS
SELECT WEEK('2024-01-01', 0, 1)
SELECT STR_TO_DATE('29/02/2024', '%d/%m/%Y') a, STR_TO_DATE('2024-02-29 13:04:05', '%Y-%m-%d %H:%i:%s') b, STR_TO_DATE('13:04:05', '%H:%i:%s') c, STR_TO_DATE('2024-02-29 13:04:05.5', '%Y-%m-%d %H:%i:%s.%f') d, STR_TO_DATE('Feb 29 2024', '%b %d %Y') e, STR_TO_DATE('x', '%Y') f, STR_TO_DATE(NULL, '%Y') g, STR_TO_DATE('2024', NULL) h, STR_TO_DATE('2024', '%Y') i, STR_TO_DATE('1:04 PM', '%h:%i %p') j
SHOW WARNINGS
SELECT STR_TO_DATE('2024-02-30', '%Y-%m-%d') a, STR_TO_DATE('2024-02-29xyz', '%Y-%m-%d') b, STR_TO_DATE('24-2-9', '%y-%c-%e') c, STR_TO_DATE('Thursday 29th February 2024', '%W %D %M %Y') d, STR_TO_DATE('2024 9 1', '%X %V %w') e, STR_TO_DATE('2024 060', '%Y %j') f, STR_TO_DATE('  2024-02-29', '%Y-%m-%d') g, STR_TO_DATE('2024-02-29', '%Y-%m-%d %H') h, STR_TO_DATE('12:00:00 AM', '%r') i, STR_TO_DATE('2024-02-29', CONCAT('%Y-', '%m-%d')) k
SHOW WARNINGS
SELECT STR_TO_DATE('13:04:05 z', '%H:%i:%s') a, STR_TO_DATE('2024-02-29 13:04 z', '%Y-%m-%d %H:%i') b, STR_TO_DATE('13 PM', '%H %p') c, STR_TO_DATE('2024/02/29', '%Y-%m-%d') d, STR_TO_DATE('2024 9 1', '%Y %V %w') e, STR_TO_DATE('2024 9 1', '%Y %U %w') f, STR_TO_DATE('2024 9 0', '%x %v %w') g, STR_TO_DATE('abc', 'abc') h, STR_TO_DATE('2024.02,29', '%Y%.%m%.%d') i, STR_TO_DATE('25:00', '%H:%i') j
SHOW WARNINGS
SELECT STR_TO_DATE('2024 jan 5 MONDAY', '%Y %b %e %W') a, STR_TO_DATE('99-12-31 11:59:59 pm', '%y-%m-%d %r') b, STR_TO_DATE('2024-02-29 13:04:05.1234567', '%Y-%m-%d %T.%f') c, STR_TO_DATE('29', '%d') d, STR_TO_DATE('2024-02-29', '%Y-%m-%d%%') e, STR_TO_DATE(20240229, '%Y%m%d') f, STR_TO_DATE('2024-02-29', 5) g, STR_TO_DATE('0:30', '%l:%i') k
SHOW WARNINGS
SELECT UNIX_TIMESTAMP('2024-02-29 12:34:56') a, UNIX_TIMESTAMP('2024-02-29 12:34:56.5') b, UNIX_TIMESTAMP(DATE '2024-02-29') c, UNIX_TIMESTAMP('1969-12-31') d, UNIX_TIMESTAMP('x') e, UNIX_TIMESTAMP(NULL) f, UNIX_TIMESTAMP(20240229) g, UNIX_TIMESTAMP(CAST('2024-01-01 00:00:00.123' AS DATETIME(3))) h, UNIX_TIMESTAMP('3001-01-19 03:14:08') i, UNIX_TIMESTAMP('3001-01-19 03:14:07') k
SHOW WARNINGS
SELECT FROM_UNIXTIME(1709210096) a, FROM_UNIXTIME(1709210096.5) b, FROM_UNIXTIME(1709210096, '%Y %D') c, FROM_UNIXTIME(-1) d, FROM_UNIXTIME(NULL) e, FROM_UNIXTIME('1709210096') f, FROM_UNIXTIME(1709210096.123456789) g, FROM_UNIXTIME(32536771199) h, FROM_UNIXTIME(32536771200) i, FROM_UNIXTIME(1e9) j, FROM_UNIXTIME(0)
SHOW WARNINGS
SELECT ADDTIME('2024-02-29 23:00:00', '01:30:00') a, ADDTIME(TIME '10:00:00', '1:00:00.5') b, ADDTIME(TIMESTAMP '2024-02-29 23:00:00', TIME '02:00:00') c, SUBTIME('10:00:00', '11:00:00') d, ADDTIME('x', '1:00') e, ADDTIME('10:00', NULL) f, ADDTIME('838:00:00', '1:00:00') g, ADDTIME('2024-02-29 23:00:00', '1 01:00:00') i
SHOW WARNINGS
SELECT ADDTIME(DATE '2024-02-29', '01:00:00') a, ADDTIME('10:00', DATE '2024-02-29') b, ADDTIME('10:00', TIMESTAMP '2024-02-29 00:00:00') c, SUBTIME(TIME '-01:00:00', '00:30') d, ADDTIME('10:00:00', '00:00:00.25') e, ADDTIME('2024-02-29 23:59:59', '0:0:0.5') f
SELECT TIMEDIFF('2024-02-29 12:00:00', '2024-02-28 10:00:00') a, TIMEDIFF('10:00:00', '12:30:00.5') b, TIMEDIFF(TIME '10:00:00', TIME '01:00:00') e, TIMEDIFF(NULL, '1:00') f, TIMEDIFF('2024-03-31 00:00:00', '2024-01-01 00:00:00') g, TIMEDIFF('2024-02-29 10:00', '09:00') h, TIMEDIFF(TIMESTAMP '2024-03-31 00:00:00', TIME '01:00:00') i, TIMEDIFF(DATE '2024-03-31', DATE '2024-03-30') j
SHOW WARNINGS
SELECT MAKEDATE(2024, 60) a, MAKEDATE(2024, 0) b, MAKEDATE(24, 1) c, MAKEDATE(2024, 400) d, MAKETIME(10, 30, 15.5) e, MAKETIME(900, 0, 0) f, MAKETIME(-1, 2, 3) g, MAKETIME(1, 60, 0) h, SEC_TO_TIME(3661) i, SEC_TO_TIME(-3661.25) j, SEC_TO_TIME(99999999) k, TIME_TO_SEC('01:01:01') l, TIME_TO_SEC('-01:00:00.5') m, FROM_DAYS(739310) n, FROM_DAYS(365) o, TO_SECONDS('2024-02-29 00:00:01') p
SHOW WARNINGS
SELECT MAKEDATE(NULL, 1), MAKETIME(1, 2, NULL), SEC_TO_TIME('3661'), SEC_TO_TIME(NULL), TIME_TO_SEC(NULL), FROM_DAYS(NULL), TO_SECONDS(NULL), MAKETIME(1, 2, 60), MAKETIME(0, 0, 59.999999), TO_SECONDS(DATE '0001-01-01')
SELECT EXTRACT(HOUR FROM 'abc'), EXTRACT(YEAR FROM 'abc'), EXTRACT(YEAR FROM NULL), EXTRACT(YEAR FROM 20240229), EXTRACT(HOUR FROM 101112), EXTRACT(DAY_HOUR FROM DATE '2024-02-29'), EXTRACT(DAY_SECOND FROM TIMESTAMP '2024-02-29 01:02:03')
SHOW WARNINGS
CREATE DATABASE kv_temporal
CREATE TABLE kv_temporal.t (id INT PRIMARY KEY, d DATE, t TIME(3), dt DATETIME(6), ts TIMESTAMP NULL, y YEAR, dn DATE NOT NULL DEFAULT '2000-01-01')
INSERT INTO kv_temporal.t (id, d, t, dt, ts, y) VALUES (1, '2024-02-29', '12:34:56.7891', '2024-02-29 12:34:56.1234567', '2024-02-29 12:34:56', 2024)
INSERT INTO kv_temporal.t (id, d, t, dt, ts, y) VALUES (2, 20240301, 123456, 20240301123456, NULL, 24)
SELECT d + INTERVAL 1 YEAR, d + INTERVAL 1 HOUR, t + INTERVAL 1 SECOND, t + INTERVAL 1 MICROSECOND, dt - INTERVAL 1 MICROSECOND, ts + INTERVAL 1 DAY, y + INTERVAL 1 DAY, EXTRACT(HOUR_MICROSECOND FROM dt), TIMESTAMPDIFF(SECOND, d, dt) FROM kv_temporal.t ORDER BY id
SELECT WEEK(d), WEEK(dt, 5), DATE_FORMAT(dt, '%W %e %M %Y %r'), TIME_FORMAT(t, '%l:%i %p'), YEARWEEK(d, 1), DATE_FORMAT(d, CONCAT('%', 'Y')) FROM kv_temporal.t ORDER BY id
SELECT UNIX_TIMESTAMP(dt), UNIX_TIMESTAMP(ts), FROM_UNIXTIME(UNIX_TIMESTAMP(d)), ADDTIME(dt, t), ADDTIME(t, '1:00'), TIMEDIFF(dt, d), TIME_TO_SEC(t), SEC_TO_TIME(id * 3600), TO_SECONDS(d), MAKEDATE(YEAR(d), id) FROM kv_temporal.t ORDER BY id
SELECT STR_TO_DATE(DATE_FORMAT(dt, '%d.%m.%Y %T'), '%d.%m.%Y %T'), STR_TO_DATE(CONCAT(d), CONCAT('%Y-%m-', 'X', IF(id = 1, '%d', '%e'))) FROM kv_temporal.t ORDER BY id
INSERT INTO kv_temporal.t (id, d, t, dt, ts, y) VALUES (3, '24-3-2', '-1 02:00', '2024-03-02T01:02:03', '2024-03-02 01:02:03', '1999')
SELECT * FROM kv_temporal.t ORDER BY id
INSERT INTO kv_temporal.t (id, d) VALUES (4, '2024-02-30')
INSERT INTO kv_temporal.t (id, d) VALUES (5, '0000-00-00')
INSERT INTO kv_temporal.t (id, t) VALUES (6, '839:00:00')
INSERT INTO kv_temporal.t (id, y) VALUES (7, 1900)
INSERT INTO kv_temporal.t (id, ts) VALUES (8, '1969-12-31 23:59:59')
INSERT INTO kv_temporal.t (id, d) VALUES (9, '2024-02-03 04:05:06')
SHOW WARNINGS
SELECT d + 0, t + 0, dt + 0, y + 0, d = '2024-02-29', y = 2024 FROM kv_temporal.t WHERE id = 1
SELECT id, d FROM kv_temporal.t WHERE d > '2024-03-01' ORDER BY d
SELECT id FROM kv_temporal.t WHERE dt BETWEEN '2024-03-01' AND '2024-03-02 23:00' ORDER BY id
UPDATE kv_temporal.t SET d = '2025-01-01', y = '0' WHERE id = 2
SELECT d, y FROM kv_temporal.t WHERE id = 2
INSERT INTO kv_temporal.t (id, y) VALUES (10, 'abc')
INSERT IGNORE INTO kv_temporal.t (id, d, t, y) VALUES (11, '2024-02-30', '839:00:00', 1900)
SHOW WARNINGS
SELECT id, d, t, y FROM kv_temporal.t WHERE id = 11
SELECT DATA_TYPE, COLUMN_TYPE, DATETIME_PRECISION, COLUMN_DEFAULT FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_temporal' ORDER BY ORDINAL_POSITION
INSERT INTO kv_temporal.t (id, d, t, dt, y) VALUES (12, TIMESTAMP '2024-05-06 07:08:09', TIMESTAMP '2024-05-06 07:08:09.5', DATE '2024-05-06', 2024.4)
SHOW WARNINGS
INSERT INTO kv_temporal.t (id, t, dt, y) VALUES (13, TIME '01:02:03', CAST('2024-05-06 07:08:09.1234567' AS DATETIME(6)), 99e0)
SELECT id, d, t, dt, y FROM kv_temporal.t WHERE id IN (12, 13) ORDER BY id
CREATE TABLE kv_temporal.c (id INT PRIMARY KEY, a DATETIME DEFAULT CURRENT_TIMESTAMP, b TIMESTAMP(3) NOT NULL DEFAULT CURRENT_TIMESTAMP(3) ON UPDATE CURRENT_TIMESTAMP(3), c DATETIME ON UPDATE NOW(), e TIMESTAMP NULL DEFAULT CURRENT_TIMESTAMP, n INT)
SELECT * FROM kv_temporal.c WHERE FALSE
SELECT COLUMN_NAME, COLUMN_DEFAULT, EXTRA FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_temporal' AND TABLE_NAME = 'c' ORDER BY ORDINAL_POSITION
INSERT INTO kv_temporal.c (id, n) VALUES (1, 1)
SELECT a IS NOT NULL, b IS NOT NULL, c IS NULL, e IS NOT NULL, LENGTH(b) FROM kv_temporal.c
UPDATE kv_temporal.c SET n = 2
SELECT c IS NOT NULL FROM kv_temporal.c
UPDATE kv_temporal.c SET n = 2
SELECT ROW_COUNT()
CREATE TABLE kv_temporal.bad3 (a DATETIME(3) DEFAULT CURRENT_TIMESTAMP)
CREATE TABLE kv_temporal.bad4 (a DATE DEFAULT CURRENT_TIMESTAMP)
CREATE TABLE kv_temporal.bad5 (a INT ON UPDATE CURRENT_TIMESTAMP)
CREATE TABLE kv_temporal.bad6 (a DATETIME ON UPDATE CURRENT_TIMESTAMP(2))
CREATE TABLE kv_temporal.z (id INT PRIMARY KEY, ts TIMESTAMP NULL, dt DATETIME)
SET time_zone = '+10:00'
INSERT INTO kv_temporal.z VALUES (1, '2024-01-01 10:00:00', '2024-01-01 10:00:00')
INSERT INTO kv_temporal.z VALUES (2, '1970-01-01 10:00:01', NULL)
INSERT INTO kv_temporal.z VALUES (3, '1970-01-01 10:00:00', NULL)
SELECT id, ts, dt FROM kv_temporal.z ORDER BY id
SET time_zone = '+00:00'
SELECT id, ts, dt, ts = '2024-01-01 00:00:00', ts + 0 FROM kv_temporal.z ORDER BY id
SET time_zone = '-05:30'
SELECT id, ts FROM kv_temporal.z WHERE ts > '2023-12-31 18:00:00' ORDER BY id
SET time_zone = '+14:00'
SELECT ts FROM kv_temporal.z WHERE id = 1
SET time_zone = '+14:01'
SET time_zone = '-13:59'
SET time_zone = '-14:00'
SET time_zone = '+5:30'
SELECT @@time_zone
SET time_zone = 'SYSTEM'
CREATE TABLE kv_temporal.bad1 (a TIME(7))
CREATE TABLE kv_temporal.bad2 (a YEAR(2))
CREATE TABLE kv_temporal.k (t TIME PRIMARY KEY)
INSERT INTO kv_temporal.k VALUES ('-01:00:00'), ('100:00:00'), ('09:00:00'), ('-100:00:00')
SELECT t FROM kv_temporal.k
DROP DATABASE kv_temporal
SELECT CURTIME(7)
SELECT NOW() = SYSDATE() OR NOW() < SYSDATE(), CAST(NOW() AS DATE) = CURDATE(), NOW() = CURRENT_TIMESTAMP, LENGTH(NOW(3)), NOW() + 0 > 20240101000000
CREATE DATABASE kv_join
CREATE TABLE kv_join.a (id INT PRIMARY KEY, x VARCHAR(10) NOT NULL, n INT)
CREATE TABLE kv_join.b (id INT PRIMARY KEY, a_id INT NOT NULL, y VARCHAR(5))
INSERT INTO kv_join.a VALUES (1, 'one', 10), (2, 'two', NULL), (3, 'three', 30)
INSERT INTO kv_join.b VALUES (10, 1, 'p'), (11, 1, 'q'), (12, 3, NULL), (13, 9, 'z')
SELECT * FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY b.id
SELECT * FROM kv_join.b, kv_join.a WHERE a.id = b.a_id ORDER BY b.id DESC
SELECT a.x, b.y FROM kv_join.b INNER JOIN kv_join.a ON a.id = b.a_id AND b.y IS NOT NULL ORDER BY b.y
SELECT a.id, b.id FROM kv_join.a CROSS JOIN kv_join.b WHERE b.id = 13 ORDER BY a.id
SELECT p.x, q.x FROM kv_join.a p JOIN kv_join.a q ON q.id = p.id + 1 ORDER BY p.id
SELECT a.id + 1, b.a_id * 2, CONCAT(x, y) FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY b.id
SELECT kv_join.a.id, a.x FROM kv_join.a, kv_join.b ORDER BY 1, b.id LIMIT 3
SELECT a.id, b.id, c.n FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id JOIN kv_join.a AS c ON c.n = a.n ORDER BY b.id
SELECT a.id FROM kv_join.a JOIN (kv_join.b JOIN kv_join.a AS c ON c.id = b.a_id) ON a.id = b.a_id ORDER BY b.id
SELECT DISTINCT a.x FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id ORDER BY a.x
SELECT id FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id
SELECT 1 FROM kv_join.a JOIN kv_join.b ON 1 WHERE id = 1
SELECT 1 FROM kv_join.a JOIN kv_join.b ON id = 1
SELECT x FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id ORDER BY id
SELECT 1 FROM kv_join.a, kv_join.b JOIN kv_join.a AS c ON a.id = c.id
SELECT 1 FROM kv_join.a JOIN kv_join.a
SELECT zz.* FROM kv_join.a JOIN kv_join.b ON 1
CREATE TABLE kv_join.c (k INT, m INT)
INSERT INTO kv_join.c VALUES (1, 2)
SELECT a.id, b.id, a.id + 1, b.id + 1 FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id ORDER BY a.id, b.id
SELECT a.id, b.id FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id ORDER BY a.x, b.id
SELECT a.id, b.id FROM kv_join.b RIGHT JOIN kv_join.a ON a.id = b.a_id ORDER BY a.id, b.id
SELECT a.id, b.id FROM kv_join.a RIGHT JOIN kv_join.b ON a.id = b.a_id ORDER BY b.id
SELECT a.x, b.y FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id AND b.y = 'q' ORDER BY a.id
SELECT * FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id WHERE b.id IS NULL ORDER BY a.id
SELECT a.x, COALESCE(b.y, '-') FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id AND b.y = 'q' ORDER BY a.id
SELECT * FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id LEFT JOIN kv_join.c ON c.k = b.a_id ORDER BY a.id, b.id
SELECT * FROM kv_join.a LEFT JOIN kv_join.b USING (id) ORDER BY id
SELECT * FROM kv_join.b RIGHT JOIN kv_join.a USING (id) ORDER BY id
SELECT id, a.id, b.id FROM kv_join.a LEFT JOIN kv_join.b USING (id) ORDER BY 1
SELECT * FROM kv_join.a NATURAL JOIN kv_join.a AS d ORDER BY id
SELECT * FROM kv_join.a NATURAL JOIN kv_join.c ORDER BY id
SELECT * FROM kv_join.a NATURAL LEFT JOIN kv_join.b ORDER BY id
SELECT * FROM kv_join.a JOIN kv_join.b USING (zz)
SELECT * FROM kv_join.a JOIN kv_join.b USING (a_id)
SELECT * FROM kv_join.a, kv_join.b JOIN kv_join.c USING (id)
SELECT a.id, COUNT(b.id), COUNT(*), MAX(b.y), SUM(b.id) FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id GROUP BY a.id ORDER BY a.id
SELECT a.x, COUNT(*) FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id GROUP BY a.x ORDER BY a.x
SELECT COUNT(*), COUNT(b.y), MIN(a.x) FROM kv_join.a, kv_join.b
SELECT a.id, COUNT(*) FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id GROUP BY a.id HAVING COUNT(*) > 1
SELECT b.a_id, a.x FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id GROUP BY b.a_id ORDER BY 1
SELECT b.id, a.x, COUNT(*) FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id GROUP BY b.id ORDER BY 1
SELECT id, COUNT(*) FROM kv_join.a JOIN kv_join.b USING (id) GROUP BY id
SELECT DISTINCT a.x FROM kv_join.a JOIN kv_join.b ON 1 GROUP BY a.x, b.y ORDER BY a.x
SELECT b.a_id, b.y FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id GROUP BY b.a_id
SELECT a.x, b.y FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id GROUP BY a.x
SELECT id, COUNT(*) FROM kv_join.a JOIN kv_join.b ON 1 GROUP BY id
SELECT a.id, b.id FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY b.id FOR UPDATE
SELECT a.id, b.id FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id FOR UPDATE OF zz
SELECT a.id, b.id FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id FOR UPDATE OF a FOR SHARE OF a
SELECT a.id, b.id FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY b.id FOR UPDATE OF a FOR SHARE OF b
SELECT t.id FROM kv_join.a AS t JOIN kv_join.b ON t.id = b.a_id FOR UPDATE OF a
SELECT a.id, COUNT(*) FROM kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id GROUP BY a.id ORDER BY a.id FOR SHARE
SELECT a.n * 9223372036854775807 FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id
SELECT a.id, a.n * 9223372036854775807 FROM kv_join.a AS a JOIN kv_join.b ON a.id = b.a_id GROUP BY a.id
SELECT DISTINCT a.x FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id ORDER BY b.y
SELECT a.x AS w FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY w
SELECT a.x FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY 7
SELECT a.x FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY nope
SELECT b.*, COUNT(*) FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id GROUP BY b.id ORDER BY b.id
SELECT kv_join.b.*, a.x FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY 1
SELECT zz.*, COUNT(*) FROM kv_join.b JOIN kv_join.a ON 1 GROUP BY b.id
SELECT * FROM kv_join.b JOIN kv_nodb.a ON 1
SELECT DISTINCT a.x, a.n + 1 FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id ORDER BY a.x
SELECT a.x FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id ORDER BY 99999999999999999999
SELECT x FROM kv_join.a ORDER BY 99999999999999999999
SELECT 18446744073709551615, 18446744073709551616, 99999999999999999999
SELECT *, COUNT(*) FROM kv_join.b JOIN kv_join.a ON a.id = b.a_id GROUP BY b.id ORDER BY b.id
SELECT DISTINCT a.x FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id ORDER BY CONCAT(a.x, b.y)
SELECT COUNT(*) FROM kv_join.a JOIN kv_join.b ON 1 WHERE id = 1
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET a.n = 1 WHERE a.x = 0
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET a.n = a.n + 1, b.y = 'u'
SELECT ROW_COUNT()
SELECT * FROM kv_join.a ORDER BY id
SELECT * FROM kv_join.b ORDER BY id
UPDATE kv_join.a, kv_join.b SET a.n = b.id WHERE a.id = b.a_id AND b.id = 12
SELECT ROW_COUNT()
UPDATE kv_join.a LEFT JOIN kv_join.b ON a.id = b.a_id SET a.x = CONCAT(a.x, '!') WHERE b.id IS NULL
SELECT ROW_COUNT()
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET n = 1, a.x = CONCAT(n, '')
SELECT * FROM kv_join.a ORDER BY id
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET id = 1
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET a.n = 1 ORDER BY a.id
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET a.n = 1 LIMIT 1
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET zz.n = 1
UPDATE kv_join.a JOIN kv_join.b ON a.id = b.a_id SET b.id = 13
SELECT * FROM kv_join.b ORDER BY id
DELETE kv_join.a, kv_join.b FROM kv_join.a JOIN kv_join.b ON a.id = b.a_id WHERE a.id = 3
SELECT ROW_COUNT()
DELETE FROM kv_join.b USING kv_join.a JOIN kv_join.b ON a.id = b.a_id WHERE a.id = 1
SELECT ROW_COUNT()
DELETE kv_join.b.* FROM kv_join.b LEFT JOIN kv_join.a ON a.id = b.a_id WHERE a.id IS NULL
SELECT ROW_COUNT()
DELETE kv_join.zz FROM kv_join.a JOIN kv_join.b ON 1
DELETE a FROM kv_join.a JOIN kv_join.b ON 1 ORDER BY a.id
SELECT * FROM kv_join.a ORDER BY id
SELECT * FROM kv_join.b ORDER BY id
DROP DATABASE kv_join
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
SELECT TABLE_SCHEMA AS TABLE_CAT, NULL AS TABLE_SCHEM, TABLE_NAME, CASE WHEN TABLE_TYPE='BASE TABLE' THEN CASE WHEN TABLE_SCHEMA = 'mysql' OR TABLE_SCHEMA = 'performance_schema' THEN 'SYSTEM TABLE' ELSE 'TABLE' END WHEN TABLE_TYPE='TEMPORARY' THEN 'LOCAL_TEMPORARY' ELSE TABLE_TYPE END AS TABLE_TYPE, TABLE_COMMENT AS REMARKS, NULL AS TYPE_CAT, NULL AS TYPE_SCHEM, NULL AS TYPE_NAME, NULL AS SELF_REFERENCING_COL_NAME, NULL AS REF_GENERATION FROM INFORMATION_SCHEMA.TABLES WHERE TABLE_SCHEMA = 'kv_isc' AND TABLE_NAME LIKE '%' ORDER BY TABLE_TYPE, TABLE_SCHEMA, TABLE_NAME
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
CREATE DATABASE kv_c CHARACTER SET utf8mb3 COLLATE utf8mb4_bin
CREATE DATABASE kv_c CHARACTER SET utf8 COLLATE utf8mb4_bin
CREATE DATABASE kv_c CHARACTER SET utf8mb4 COLLATE binary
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
CREATE DATABASE kv_union
CREATE TABLE kv_union.t (id INT PRIMARY KEY, ti TINYINT, si SMALLINT, i INT NOT NULL, bi BIGINT, ub BIGINT UNSIGNED, dc DECIMAL(10,3), dbl DOUBLE, fl FLOAT, vc VARCHAR(10), ch CHAR(5), tx TEXT, vb VARBINARY(8), d DATE, t TIME(2), dt DATETIME(3), ts TIMESTAMP NULL, y YEAR)
INSERT INTO kv_union.t VALUES (1, 1, 2, 3, 4, 5, 6.5, 7.5e0, 8.5, 'nine', 'ten', 'eleven', X'0c', '2024-02-29', NULL, '2024-02-29 12:34:56.789', '2024-02-29 12:34:56', 2024), (2, -1, NULL, 0, NULL, 18446744073709551615, -0.125, NULL, NULL, 'Nine', 'ten ', NULL, NULL, NULL, NULL, '2024-02-29 00:00:00', NULL, NULL)
SELECT ti AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT ti FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT si FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT i FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT bi FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT ub FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT dc FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT dbl FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT fl FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT vc FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT ch FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT tx FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT vb FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT d FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT t FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT dt FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT ts FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT y FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT ti AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT si AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT i AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT bi AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT ub AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT dc AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT dbl AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT fl AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT vc AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT ch AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT tx AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT vb AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT d AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT t AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT dt AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT ts AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT y AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT 1 AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT 1 AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT 1 AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT 1 AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT 1 AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT 2.5 AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT 2.5 AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT 2.5 AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT 2.5 AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT 2.5 AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT 'xy' AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT 'xy' AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT 'xy' AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT 'xy' AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT 'xy' AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT NULL AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT NULL AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT NULL AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT NULL AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT NULL AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT 1e0 AS x FROM kv_union.t UNION SELECT 1 FROM kv_union.t
SELECT 1e0 AS x FROM kv_union.t UNION SELECT 2.5 FROM kv_union.t
SELECT 1e0 AS x FROM kv_union.t UNION SELECT 'xy' FROM kv_union.t
SELECT 1e0 AS x FROM kv_union.t UNION SELECT NULL FROM kv_union.t
SELECT 1e0 AS x FROM kv_union.t UNION SELECT 1e0 FROM kv_union.t
SELECT 1 AS a UNION SELECT 2 UNION SELECT 1
SELECT 1 AS a UNION ALL SELECT 2 UNION ALL SELECT 1
SELECT 1 a, 'x' b UNION SELECT 2.5, 'yy'
SELECT NULL UNION SELECT NULL
SELECT DATE '2024-01-01' UNION SELECT TIMESTAMP '2024-01-01 10:00:00'
SELECT TIME '10:00:00' a UNION SELECT TIME '-01:00:00.5' UNION SELECT TIME '100:00:00'
SELECT 1 INTERSECT SELECT 1
SELECT 1 EXCEPT SELECT 2
(SELECT 3 a) UNION (SELECT 1) ORDER BY a DESC LIMIT 2
SELECT 1 UNION SELECT 1, 2
SELECT 3 a UNION SELECT 1 ORDER BY 1
SELECT 3 a UNION SELECT 1 ORDER BY b
SELECT 3 a UNION SELECT 1 ORDER BY 2
SELECT 1 a UNION SELECT 2 INTERSECT SELECT 3
SELECT 1 a UNION ALL SELECT 1 UNION SELECT 1
SELECT 1 a UNION SELECT 1 UNION ALL SELECT 1
SELECT 1 a UNION ALL SELECT 1 INTERSECT ALL SELECT 1
SELECT 1 a UNION ALL SELECT 1 EXCEPT ALL SELECT 1
SELECT 1 a UNION ALL SELECT 1 EXCEPT SELECT 2
(SELECT 3 a ORDER BY a LIMIT 1) UNION ALL (SELECT 1 UNION SELECT 2 ORDER BY 1 DESC LIMIT 1)
SELECT 3 a LIMIT 1 UNION SELECT 1
SELECT 3 a ORDER BY a UNION SELECT 1
SELECT 3 a UNION SELECT 1 ORDER BY a + 1
SELECT 3 a UNION SELECT 1 LIMIT 1, 1
SELECT 3 a UNION SELECT 1 LIMIT 1 OFFSET 1
((SELECT 1 a)) UNION ((SELECT 2))
(SELECT 2 a) ORDER BY a
(SELECT 2 a UNION SELECT 1) ORDER BY a LIMIT 1
SELECT 1 a UNION DISTINCT SELECT 1
SELECT 'a' a UNION SELECT 'A'
SELECT 'a ' a UNION SELECT 'a'
SELECT 'a' COLLATE utf8mb4_bin a UNION SELECT 'A' COLLATE utf8mb4_0900_ai_ci
SELECT 'a' COLLATE utf8mb4_bin a UNION SELECT 'A'
SELECT 1 a FROM DUAL WHERE FALSE UNION SELECT 2
SELECT 1 AS x UNION SELECT 2.5 UNION SELECT 1e0
SELECT 1 AS x UNION SELECT 2.25
SELECT 0.1e0 + 0.2e0 AS x UNION SELECT 'x'
SELECT DATE '2024-01-01' AS x UNION SELECT CAST('2024-01-01 10:00:00.5' AS DATETIME(1))
SELECT CAST('a' AS CHAR(3)) AS x UNION SELECT 'b'
SELECT 1 + 1 AS x UNION SELECT 2
SELECT CONCAT('a', 'b') AS x UNION SELECT 1
SELECT 18446744073709551615 AS x UNION SELECT -1
SELECT 1 x UNION SELECT 2 INTERSECT SELECT 2 EXCEPT SELECT 1
SELECT 1 x UNION ALL SELECT 1 UNION ALL SELECT 2 INTERSECT ALL SELECT 2 INTERSECT ALL SELECT 2
SELECT vc FROM kv_union.t UNION SELECT ch FROM kv_union.t ORDER BY vc DESC
SELECT vc, ch FROM kv_union.t UNION ALL SELECT ch, vc FROM kv_union.t ORDER BY 2, 1
SELECT id, vc FROM kv_union.t INTERSECT SELECT id, vc FROM kv_union.t WHERE id = 2
SELECT id FROM kv_union.t EXCEPT SELECT 2
SELECT i FROM kv_union.t UNION SELECT i + 1 FROM kv_union.t ORDER BY i DESC LIMIT 2
SELECT COUNT(*) FROM kv_union.t UNION SELECT SUM(i) FROM kv_union.t
SELECT 1 UNION SELECT * FROM kv_union.t
CREATE TABLE kv_union.u (a INT PRIMARY KEY)
INSERT INTO kv_union.u SELECT 1 UNION SELECT 2
INSERT INTO kv_union.u (SELECT 3 UNION SELECT 4 ORDER BY 1 DESC LIMIT 1)
SELECT a FROM kv_union.u ORDER BY a
DROP DATABASE kv_union
CREATE DATABASE kv_derived
CREATE TABLE kv_derived.t (id INT PRIMARY KEY, ti TINYINT, si SMALLINT, i INT NOT NULL, bi BIGINT, ub BIGINT UNSIGNED, dc DECIMAL(10,3), dbl DOUBLE, fl FLOAT, vc VARCHAR(10), ch CHAR(5), tx TEXT, vb VARBINARY(8), d DATE, t TIME(2), dt DATETIME(3), ts TIMESTAMP NULL, y YEAR)
SELECT x FROM (SELECT 1 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT -1 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 123456789 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 1234567890 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 12345678901 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 2.5 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 1e0 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 'xy' AS x FROM kv_derived.t) q
SELECT x FROM (SELECT NULL AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 1+1 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT ti AS x FROM kv_derived.t) q
SELECT x FROM (SELECT si AS x FROM kv_derived.t) q
SELECT x FROM (SELECT i AS x FROM kv_derived.t) q
SELECT x FROM (SELECT bi AS x FROM kv_derived.t) q
SELECT x FROM (SELECT ub AS x FROM kv_derived.t) q
SELECT x FROM (SELECT dc AS x FROM kv_derived.t) q
SELECT x FROM (SELECT dbl AS x FROM kv_derived.t) q
SELECT x FROM (SELECT fl AS x FROM kv_derived.t) q
SELECT x FROM (SELECT vc AS x FROM kv_derived.t) q
SELECT x FROM (SELECT ch AS x FROM kv_derived.t) q
SELECT x FROM (SELECT tx AS x FROM kv_derived.t) q
SELECT x FROM (SELECT vb AS x FROM kv_derived.t) q
SELECT x FROM (SELECT d AS x FROM kv_derived.t) q
SELECT x FROM (SELECT t AS x FROM kv_derived.t) q
SELECT x FROM (SELECT dt AS x FROM kv_derived.t) q
SELECT x FROM (SELECT ts AS x FROM kv_derived.t) q
SELECT x FROM (SELECT y AS x FROM kv_derived.t) q
SELECT x FROM (SELECT i+1 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT dc*2 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT CONCAT(vc,'a') AS x FROM kv_derived.t) q
SELECT x FROM (SELECT COUNT(*) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT SUM(i) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT MAX(vc) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT AVG(i) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT DATE '2024-01-01' AS x FROM kv_derived.t) q
SELECT x FROM (SELECT NOW() AS x FROM kv_derived.t) q
SELECT x FROM (SELECT CAST(1 AS UNSIGNED) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT CAST(1 AS DECIMAL(5,2)) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT 18446744073709551615 AS x FROM kv_derived.t) q
SELECT x FROM (SELECT TRUE AS x FROM kv_derived.t) q
SELECT x FROM (SELECT X'41' AS x FROM kv_derived.t) q
SELECT x FROM (SELECT IF(1,1,2) AS x FROM kv_derived.t) q
SELECT x FROM (SELECT COALESCE(i,ti) AS x FROM kv_derived.t) q
CREATE TABLE kv_derived.s (id INT PRIMARY KEY, a INT, b VARCHAR(5))
INSERT INTO kv_derived.s VALUES (1, 10, 'x'), (2, 20, 'y'), (3, NULL, 'x')
SELECT x, y FROM (SELECT 1 x, 'a' y UNION SELECT 2, 'b') q ORDER BY x
SELECT * FROM (SELECT 1) q
SELECT x FROM (SELECT 1 x)
SELECT q.a FROM (SELECT a, b FROM kv_derived.s WHERE a > 5) AS q ORDER BY 1
SELECT b, COUNT(*), SUM(a) FROM (SELECT * FROM kv_derived.s) q GROUP BY b ORDER BY b
SELECT * FROM (SELECT id, a * 2 AS twice FROM kv_derived.s ORDER BY id DESC LIMIT 2) AS q ORDER BY id
SELECT twice FROM (SELECT id, a * 2 AS twice FROM kv_derived.s) q WHERE twice > 25
SELECT DISTINCT b FROM (SELECT b FROM kv_derived.s) q ORDER BY b
SELECT c FROM (SELECT COUNT(*) c FROM kv_derived.s) q
SELECT y FROM (SELECT DATE '2024-02-29' + INTERVAL id DAY y FROM kv_derived.s) q ORDER BY y
SELECT x FROM ((SELECT 3 x) UNION (SELECT 4)) q ORDER BY x DESC
SELECT z.n FROM (SELECT n FROM (SELECT 7 n) inner_q) z
SELECT nope FROM (SELECT 1 x) q
SELECT q.x FROM (SELECT 1 x) AS q WHERE q.x = 1
DROP DATABASE kv_derived
CREATE DATABASE kv_sub
CREATE TABLE kv_sub.t (id INT PRIMARY KEY, a INT, b VARCHAR(5))
INSERT INTO kv_sub.t VALUES (1, 10, 'x'), (2, 20, 'y'), (3, NULL, 'x')
CREATE TABLE kv_sub.u (id INT PRIMARY KEY, t_id INT, v DECIMAL(5,2))
INSERT INTO kv_sub.u VALUES (1, 1, 1.5), (2, 1, 2.5), (3, 2, 4.25)
SELECT (SELECT 1) a, (SELECT 'x') b, (SELECT NULL) c, (SELECT 1 FROM DUAL WHERE FALSE) d, (SELECT a FROM kv_sub.t WHERE id = 1) e, (SELECT MAX(a) FROM kv_sub.t) f
SELECT (SELECT a FROM kv_sub.t)
SELECT (SELECT 1, 2)
SELECT id, (SELECT b FROM kv_sub.t u WHERE u.id = t.id + 1) nxt FROM kv_sub.t t ORDER BY id
SELECT a, b FROM kv_sub.t WHERE a IN (SELECT a FROM kv_sub.t WHERE b = 'x') ORDER BY id
SELECT id FROM kv_sub.t WHERE a NOT IN (SELECT a FROM kv_sub.t WHERE b = 'x') ORDER BY id
SELECT 1 IN (SELECT a FROM kv_sub.t), 10 IN (SELECT a FROM kv_sub.t), NULL IN (SELECT a FROM kv_sub.t), 1 NOT IN (SELECT a FROM kv_sub.t), 1 IN (SELECT a FROM kv_sub.t WHERE FALSE)
SELECT EXISTS (SELECT 1), EXISTS (SELECT 1 FROM DUAL WHERE FALSE), NOT EXISTS (SELECT * FROM kv_sub.t)
SELECT 15 > ANY (SELECT a FROM kv_sub.t), 15 > ALL (SELECT a FROM kv_sub.t), 5 < ALL (SELECT a FROM kv_sub.t WHERE a IS NOT NULL), 15 = SOME (SELECT a FROM kv_sub.t), 1 > ALL (SELECT 1 FROM DUAL WHERE FALSE), 1 > ANY (SELECT 1 FROM DUAL WHERE FALSE)
SELECT (SELECT SUM(v) FROM kv_sub.u WHERE u.t_id = t.id) total FROM kv_sub.t t ORDER BY id
SELECT a, b FROM kv_sub.t t WHERE EXISTS (SELECT 1 FROM kv_sub.u WHERE u.t_id = t.id) ORDER BY id
SELECT a, b FROM kv_sub.t t WHERE NOT EXISTS (SELECT 1 FROM kv_sub.u WHERE u.t_id = t.id) ORDER BY id
SELECT id FROM kv_sub.t WHERE id = (SELECT MAX(t_id) FROM kv_sub.u)
SELECT id FROM kv_sub.t WHERE a > (SELECT AVG(a) FROM kv_sub.t)
SELECT (SELECT COUNT(*) FROM kv_sub.u WHERE t_id = t.id) + 1 AS n FROM kv_sub.t t ORDER BY id
SELECT b, (SELECT MIN(id) FROM kv_sub.t u WHERE u.b = t.b) FROM kv_sub.t t ORDER BY id
SELECT id FROM kv_sub.t WHERE id IN (SELECT t_id FROM kv_sub.u) AND b = 'x'
SELECT (SELECT (SELECT 7))
SELECT id FROM kv_sub.t t WHERE a = (SELECT a FROM kv_sub.t u WHERE u.id = t.id) ORDER BY id
SELECT (SELECT v FROM kv_sub.u WHERE id = 3) * 2, (SELECT b FROM kv_sub.t WHERE id = 2) = 'y'
SELECT x FROM (SELECT (SELECT 5) x) q
UPDATE kv_sub.t SET a = (SELECT MAX(id) FROM kv_sub.u) WHERE id = 3
SELECT a FROM kv_sub.t WHERE id = 3
DELETE FROM kv_sub.u WHERE t_id IN (SELECT id FROM kv_sub.t WHERE b = 'y')
SELECT COUNT(*) FROM kv_sub.u
DROP DATABASE kv_sub
CREATE DATABASE kv_dj
CREATE TABLE kv_dj.t (id INT PRIMARY KEY, a INT, b VARCHAR(5))
INSERT INTO kv_dj.t VALUES (1, 10, 'x'), (2, 20, 'y'), (3, NULL, 'x')
CREATE TABLE kv_dj.u (id INT PRIMARY KEY, t_id INT, v DECIMAL(5,2))
INSERT INTO kv_dj.u VALUES (1, 1, 1.5), (2, 1, 2.5), (3, 2, 4.25)
SELECT t.b, q.total FROM kv_dj.t t JOIN (SELECT t_id, SUM(v) total FROM kv_dj.u GROUP BY t_id) q ON q.t_id = t.id ORDER BY t.b, q.total
SELECT t.b, q.total FROM kv_dj.t t LEFT JOIN (SELECT t_id, SUM(v) total FROM kv_dj.u GROUP BY t_id) q ON q.t_id = t.id ORDER BY t.a
SELECT q.x, r.y FROM (SELECT 1 x UNION SELECT 2) q, (SELECT 'a' y UNION SELECT 'b') r ORDER BY q.x, r.y
SELECT q.n, u.v FROM (SELECT id n FROM kv_dj.t WHERE a > 5) q JOIN kv_dj.u u ON u.t_id = q.n ORDER BY u.v
SELECT COUNT(*) FROM kv_dj.t t JOIN (SELECT DISTINCT b FROM kv_dj.t) q USING (b)
SELECT q.b, COUNT(*) FROM (SELECT b FROM kv_dj.t) q JOIN kv_dj.u ON TRUE GROUP BY q.b ORDER BY q.b
SELECT t.a FROM kv_dj.t t JOIN (SELECT 1) AS q1 JOIN (SELECT 1) AS q1 ON TRUE
DROP DATABASE kv_dj
SELECT (1, 2) = (1, 2) a, (1, 2) = (1, 3) b, (1, NULL) = (1, 2) c, (1, NULL) = (2, 2) d, (1, 2) <> (1, 3) e, (1, 2) < (1, 3) f, (2, 1) > (1, 9) g, (1, 2) <=> (1, NULL) h, (NULL, 1) <=> (NULL, 1) i
SELECT ROW(1, 2) = (1, 2), (1, 2) IN ((1, 2), (3, 4)), (1, 2) IN ((3, 4)), (1, NULL) IN ((1, 2)), (1, 2) NOT IN ((3, 4), (1, NULL))
SELECT (1, 2) = (1, 2, 3)
SELECT (1, 2) = 1
SELECT (1, 2)
SELECT (1, 2) = (SELECT 1, 2) a, (1, 2) IN (SELECT 1, 2 UNION SELECT 3, 4) b, (1, 2) = (SELECT 1, 2 FROM DUAL WHERE FALSE) c, (1, 2) <> (SELECT 1, 3) d, (1, 2) NOT IN (SELECT 1, 2) e
SELECT (1, 2) > ALL (SELECT 0, 5)
SELECT (1, 2) = (SELECT 1)
SELECT ((1, 2), 3) = ((1, 2), 3), ((1, 2), 3) < ((1, 3), 0)
SELECT (1, 'a') = (1, 'A'), (1, 2) < (SELECT 1, 3), (2, 'b') >= (2, 'B'), (1, 2, 3) <= (1, 2, 3)
SELECT (1, 2) = (SELECT 1, 2 UNION SELECT 1, 2 UNION ALL SELECT 1, 2)
SELECT (1, 2) IN ((1, 2), 3)
CREATE DATABASE kv_rows
CREATE TABLE kv_rows.t (id INT PRIMARY KEY, a INT, b VARCHAR(5))
INSERT INTO kv_rows.t VALUES (1, 10, 'x'), (2, 20, 'y'), (3, NULL, 'x')
SELECT a, b FROM kv_rows.t WHERE (a, b) = (10, 'x')
SELECT a, b FROM kv_rows.t WHERE (a, b) IN ((10, 'x'), (20, 'y')) ORDER BY id
SELECT a, b FROM kv_rows.t WHERE (a, b) = (SELECT a, b FROM kv_rows.t WHERE id = 2)
SELECT a, b FROM kv_rows.t t WHERE (id, b) IN (SELECT id, b FROM kv_rows.t u WHERE u.a IS NULL)
SELECT a, b FROM kv_rows.t WHERE (a, b) > (10, 'x') ORDER BY id
DROP DATABASE kv_rows
CREATE DATABASE kv_ud
USE kv_ud
CREATE TABLE t (id INT PRIMARY KEY, a INT)
INSERT INTO t VALUES (1, 10), (2, 20), (3, 30), (4, 40)
UPDATE t JOIN (SELECT 1 id, 100 x UNION SELECT 2, 200) q ON q.id = t.id SET t.a = q.x
SELECT * FROM t ORDER BY id
UPDATE t JOIN (SELECT 1 id) q ON q.id = t.id SET q.id = 5
DELETE t FROM t JOIN (SELECT 3 id) q USING (id)
SELECT ROW_COUNT()
DELETE q FROM t JOIN (SELECT 1 id) q USING (id)
DELETE FROM t USING t, (SELECT 2 id) q WHERE t.id = q.id
SELECT * FROM t ORDER BY id
UPDATE t, (SELECT MAX(a) m FROM t) q SET t.a = q.m WHERE t.id = 1
SELECT * FROM t ORDER BY id
DROP DATABASE kv_ud
SELECT LOCATE('A', 'bá'), LOCATE('á', 'baa'), LOCATE('á', 'bÁ'), LOCATE('ß', 'ass'), LOCATE('ss', 'aß'), LOCATE('á', 'xaẞ'), LOCATE('é', 'e')
SELECT LOCATE('á', 'xaẞ' COLLATE utf8mb4_general_ci), LOCATE('á', 'xaÁ' COLLATE utf8mb4_general_ci), LOCATE('ß', 'ass' COLLATE utf8mb4_general_ci), LOCATE('ab ', 'abá' COLLATE utf8mb4_general_ci), LOCATE('😀', 'x😁' COLLATE utf8mb4_general_ci) e
SELECT LOCATE('á', 'xaẞ' COLLATE utf8mb4_unicode_ci), LOCATE('ß', 'ass' COLLATE utf8mb4_unicode_ci), LOCATE('ss', 'aß' COLLATE utf8mb4_unicode_ci), LOCATE('æ', 'xae' COLLATE utf8mb4_unicode_ci), LOCATE('😀', 'x😁' COLLATE utf8mb4_unicode_ci) e, LOCATE('a ', 'xá' COLLATE utf8mb4_unicode_ci)
SELECT INSTR('aß' COLLATE utf8mb4_unicode_ci, 'ss'), POSITION('ß' IN 'ass' COLLATE utf8mb4_unicode_ci), LOCATE('ß', 'ssass' COLLATE utf8mb4_unicode_ci, 2), LOCATE('A', 'bá' COLLATE utf8mb4_bin), LOCATE('A', 'bá' COLLATE utf8mb4_0900_as_cs)
CREATE DATABASE kv_uni3 CHARACTER SET utf8mb3 COLLATE utf8mb3_unicode_ci
USE kv_uni3
CREATE TABLE t (id INT PRIMARY KEY, c VARCHAR(10), KEY (c))
SELECT COLUMN_NAME, CHARACTER_SET_NAME, COLLATION_NAME, CHARACTER_OCTET_LENGTH FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_uni3' ORDER BY ORDINAL_POSITION
INSERT INTO t VALUES (1, 'ss'), (2, 'ß'), (3, 's'), (4, 'SS'), (5, 'a b'), (6, 'ab'), (7, 'á'), (8, 'a'), (9, '中'), (10, ''), (11, NULL), (12, 'a ')
INSERT INTO t VALUES (13, '😀')
SELECT id, c FROM t ORDER BY c, id
SELECT id FROM t WHERE c = 'ss' ORDER BY id
SELECT id FROM t WHERE c LIKE 'A%' ORDER BY id
SELECT id, LOCATE('ß', c), INSTR(c, 'S') FROM t WHERE id < 5 ORDER BY id
SELECT COUNT(DISTINCT c) FROM t
SELECT id, UPPER(c), LOWER(c), CONCAT(c, 'x') FROM t WHERE id IN (2, 4, 7) ORDER BY id
CREATE TABLE u (id INT, c VARCHAR(10) COLLATE utf8mb3_unicode_ci, UNIQUE KEY (c))
INSERT INTO u VALUES (1, 'ss')
INSERT INTO u VALUES (2, 'ß')
CREATE TABLE v (id INT, g VARCHAR(5) CHARACTER SET utf8mb3, b VARCHAR(5) CHARACTER SET utf8mb3 COLLATE utf8mb3_bin, n VARCHAR(5) CHARACTER SET utf8mb3 COLLATE utf8mb3_unicode_ci, m VARCHAR(5) CHARACTER SET utf8mb4)
INSERT INTO v VALUES (1, 'ß', 'ß', 'ß', 'ß'), (2, 'ss', 'ss', 'ss', 'ss')
SELECT id, n = m, b = n, n = 'SS', b = 'SS' FROM v ORDER BY id
SELECT g = n FROM v
SELECT id, g COLLATE utf8mb3_unicode_ci = 'ss' a, b COLLATE utf8mb3_unicode_ci = 'SS' b, n COLLATE utf8mb3_bin = 'SS' c, n COLLATE utf8mb3_general_ci = 's' d FROM v ORDER BY id
SELECT m COLLATE utf8mb3_unicode_ci FROM v
SELECT n COLLATE utf8mb4_unicode_ci FROM v
SELECT 'a' COLLATE utf8mb3_unicode_ci
SELECT @@version_comment COLLATE utf8mb3_unicode_ci = 'x' e
CREATE TABLE w (c VARCHAR(5) CHARACTER SET utf8mb4 COLLATE utf8mb3_unicode_ci)
DROP DATABASE kv_uni3
SET NAMES utf8mb4 COLLATE utf8mb4_unicode_ci
SELECT 'a' = 'A', 'a' = 'á', 'a' = 'a  ', 'ß' = 'ss', 'ß' = 's', 'a' < 'b', 'ab' < 'a b', '' = ' ', 'ĳ' = 'ij', '😀' = '😁' e, '😀' = 'z' f, '中' < '国'
SELECT 'ß' LIKE 'ss', 'ß' LIKE '_', 'ß' LIKE 'ẞ', 'á' LIKE 'A', 'a ' LIKE 'a', '😀' LIKE '😁' e, '😀' LIKE '😀' f, '😀' LIKE '_' g, 'x😀y' LIKE '%😀%' h, '😀' LIKE '😁' COLLATE utf8mb4_general_ci i
SELECT UPPER('ßá'), LOWER('ÁẞÉ'), STRCMP('ß', 'SS'), STRCMP('a', 'b'), 'b' BETWEEN 'A' AND 'C', 'SS' IN ('x', 'ß')
SELECT @@collation_connection
CREATE DATABASE kv_uni
USE kv_uni
CREATE TABLE t (id INT PRIMARY KEY, c VARCHAR(10) COLLATE utf8mb4_unicode_ci, KEY (c))
INSERT INTO t VALUES (1, 'ss'), (2, 'ß'), (3, 's'), (4, 'SS'), (5, 'a b'), (6, 'ab'), (7, 'a  b'), (8, 'á'), (9, 'a'), (10, '😀'), (11, '😁'), (12, '中'), (13, ''), (14, NULL), (15, 'st'), (16, 's s'), (17, 'ßa'), (18, 'ssb')
SELECT id, c FROM t ORDER BY c, id
SELECT id, c FROM t ORDER BY c DESC, id
SELECT id FROM t WHERE c = 'ss' ORDER BY id
SELECT id FROM t WHERE c = 'ß ' ORDER BY id
SELECT id FROM t WHERE c > 's' AND c < 'st' ORDER BY id
SELECT id FROM t WHERE c IN ('A', '😀') ORDER BY id
SELECT id FROM t WHERE c LIKE 's%' ORDER BY id
SELECT id FROM t WHERE c LIKE '😀' ORDER BY id
SELECT MIN(id), COUNT(*) FROM t GROUP BY c ORDER BY c
SELECT COUNT(DISTINCT c) FROM t
SELECT COUNT(*) FROM (SELECT DISTINCT c FROM t) q
SELECT a.id, b.id FROM t a JOIN t b ON a.c = b.c WHERE a.id < b.id ORDER BY a.id, b.id
SELECT COUNT(*) FROM (SELECT 'ß' x UNION SELECT 'ss' UNION SELECT 's') q
CREATE TABLE u (id INT PRIMARY KEY, c CHAR(4) COLLATE utf8mb4_unicode_ci, UNIQUE KEY (c))
INSERT INTO u VALUES (1, 'ss')
INSERT INTO u VALUES (2, 'ß')
INSERT INTO u VALUES (3, 'S')
INSERT INTO u VALUES (4, '😀')
INSERT INTO u VALUES (5, 'ßß'), (6, 'ssss')
INSERT INTO u VALUES (5, 'ßß')
INSERT INTO u VALUES (6, 'ssss')
UPDATE u SET c = 'ẞ' WHERE id = 3
SELECT id, c FROM u ORDER BY c
CREATE TABLE p (id INT PRIMARY KEY, c VARCHAR(10) COLLATE utf8mb4_unicode_ci, UNIQUE KEY (c(1)))
INSERT INTO p VALUES (1, 'ßa')
INSERT INTO p VALUES (2, 'ss')
INSERT INTO p VALUES (3, 'ßb')
SELECT id, c FROM p ORDER BY c
CREATE TABLE k (c VARCHAR(10) COLLATE utf8mb4_unicode_ci PRIMARY KEY, n INT)
INSERT INTO k VALUES ('straße', 1), ('a', 2)
INSERT INTO k VALUES ('STRASSE', 3) ON DUPLICATE KEY UPDATE n = n + 10
SELECT n FROM k WHERE c = 'strasse'
DROP DATABASE kv_uni
SET NAMES utf8mb4
CREATE DATABASE kv_l1 CHARACTER SET latin1
USE kv_l1
SELECT SCHEMA_NAME, DEFAULT_CHARACTER_SET_NAME, DEFAULT_COLLATION_NAME FROM information_schema.SCHEMATA WHERE SCHEMA_NAME = 'kv_l1'
SELECT @@character_set_database, @@collation_database
CREATE TABLE t (id INT PRIMARY KEY, c VARCHAR(10), d VARCHAR(10) COLLATE latin1_bin, a VARCHAR(10) CHARACTER SET ascii, k CHAR(5) CHARACTER SET ascii COLLATE ascii_bin, u VARCHAR(10) CHARACTER SET utf8mb4, b VARBINARY(10), x TEXT, KEY (c))
SELECT COLUMN_NAME, CHARACTER_SET_NAME, COLLATION_NAME, CHARACTER_MAXIMUM_LENGTH, CHARACTER_OCTET_LENGTH, COLUMN_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_l1' ORDER BY ORDINAL_POSITION
INSERT INTO t VALUES (1, 'éxé', 'éxé', 'exe', 'exe', 'éxé', x'E978E9', 'é'), (2, 'EXE', 'EXE', 'EXE', 'EXE', 'EXE', 'EXE', 'E'), (3, 'ä', 'ä', 'a', 'a', '中', x'E4', 'ä'), (4, '€', '€', 'a b', 'ab ', '€', x'80', '€'), (5, 'ß', 'ß', 'ss', 'ss', 'ss', 'ss', 'ß'), (6, 'z', 'z', 'z', 'z', 'z', 'z', 'z'), (7, NULL, NULL, NULL, NULL, NULL, NULL, NULL)
SELECT id, c, d, a, k, u, x FROM t ORDER BY id
SELECT id, c FROM t ORDER BY c, id
SELECT id, d FROM t ORDER BY d, id
SELECT id, a, k FROM t ORDER BY a, id
SELECT id FROM t ORDER BY k, id
SELECT id FROM t WHERE c = 'exe' ORDER BY id
SELECT id FROM t WHERE d = 'exe' ORDER BY id
SELECT id FROM t WHERE a = 'ExE ' ORDER BY id
SELECT id FROM t WHERE k = 'EXE  ' ORDER BY id
SELECT id FROM t WHERE c LIKE 'e%' ORDER BY id
SELECT id FROM t WHERE c LIKE 'É_e' ORDER BY id
SELECT id FROM t WHERE d LIKE 'é%' ORDER BY id
SELECT id FROM t WHERE c IN ('Z', 'SS', 'Ä') ORDER BY id
SELECT id FROM t WHERE c BETWEEN 'e' AND 'f' ORDER BY id
SELECT MIN(id), COUNT(*) FROM t GROUP BY c ORDER BY MIN(id)
SELECT COUNT(DISTINCT c), COUNT(DISTINCT d), COUNT(DISTINCT a), MIN(c), MAX(c) FROM t
SELECT id, LENGTH(c), LENGTH(d), LENGTH(a), LENGTH(u), LENGTH(x), CHAR_LENGTH(c), OCTET_LENGTH(x) FROM t ORDER BY id
SELECT id, UPPER(c), LOWER(d), UPPER(a), CONCAT(c, 'x'), CONCAT(c, 1), CONCAT(a, d), CONCAT(c, u) FROM t ORDER BY id
SELECT LENGTH(CONCAT(c, 'é')), LENGTH(CONCAT(c, u)), LENGTH(UPPER(c)), LENGTH(LEFT(c, 1)), LENGTH(IFNULL(c, 'e')), LENGTH(REPLACE(c, 'x', 'y')), LENGTH(CAST(c AS CHAR)), LENGTH(CAST(c AS BINARY)) FROM t WHERE id = 1
SELECT id, c = u, c = a, d = c, c = k, a = u, u = c FROM t ORDER BY id
SELECT id, c = b, b = c, u = CAST(c AS BINARY), c = CAST(c AS BINARY), b LIKE c FROM t WHERE id <> 3 ORDER BY id
SELECT c = x'E978E9', c = CAST('éxé' AS BINARY), c LIKE x'E978E9', LENGTH(CONCAT(c, b)), LENGTH(CONCAT(b, u)), CONCAT(c, b) = x'E978E9E978E9' FROM t WHERE id = 1
SELECT u = x'E9' FROM t WHERE id = 1
SELECT STRCMP(c, 'exe'), STRCMP(c, u), NULLIF(c, 'EXE'), CASE c WHEN 'EXE' THEN 1 ELSE 2 END, IF(id = 1, c, 'ä') FROM t WHERE id = 1
SELECT LOCATE('É', c, 2), INSTR(c, 'X'), POSITION('e' IN c), LOCATE(c, u), LOCATE(x'E9', c), LOCATE(c, b) FROM t WHERE id = 1
SELECT LPAD(c, 5, 'ä'), RPAD(c, 5, 'ä'), LENGTH(LPAD(c, 5, 'ä')), TRIM('é' FROM c), REVERSE(c), REPEAT(c, 2), SUBSTRING(c, 2), RIGHT(c, 1) FROM t WHERE id = 1
SELECT LENGTH(REPLACE('é', c, c)), LENGTH(TRIM(c FROM 'äa')), LENGTH(REPLACE(u, u, c)) FROM t WHERE id = 3
SELECT c = '中' FROM t
SELECT a = 'é' FROM t
SELECT c < '中' FROM t
SELECT c LIKE 'é中' FROM t
SELECT c IN ('a', '中') FROM t
SELECT c IN ('a', '中', 'b') FROM t
SELECT c BETWEEN 'a' AND '中' FROM t
SELECT CONCAT(c, '中') FROM t
SELECT CONCAT(c, 'a', '中') FROM t
SELECT CONCAT(c, 'a', 'b', '中') FROM t
SELECT CONCAT_WS('中', c, 'a') FROM t
SELECT IFNULL(c, '中') FROM t
SELECT COALESCE(c, '中') FROM t
SELECT IF(id = 1, c, '中') FROM t
SELECT NULLIF(c, '中') FROM t
SELECT CASE WHEN id = 1 THEN c ELSE '中' END FROM t
SELECT CASE c WHEN '中' THEN 1 END FROM t
SELECT CASE c WHEN 'a' THEN 1 WHEN 'b' THEN 2 WHEN '中' THEN 3 END FROM t
SELECT STRCMP(c, '中') FROM t
SELECT c = CONCAT('中') FROM t
SELECT c = CONCAT('é') FROM t WHERE id = 1
SELECT c = (SELECT '中') FROM t
SELECT c = (SELECT 'EXE') FROM t WHERE id = 1
SELECT (c, 1) = ('中', 1) FROM t
SELECT c COLLATE latin1_bin = u FROM t
SELECT c COLLATE latin1_bin = a FROM t WHERE id = 2
SELECT c COLLATE latin1_bin = 'EXE' FROM t WHERE id = 2
SELECT c COLLATE utf8mb4_bin FROM t
SELECT a COLLATE latin1_bin FROM t
SELECT u COLLATE latin1_swedish_ci FROM t
SELECT id, c COLLATE latin1_bin = 'éxé', a COLLATE ascii_bin = 'exe', k COLLATE ascii_general_ci = 'exe' FROM t ORDER BY id
SELECT CONCAT(c, IF(id = 1, 'é', 'a')) FROM t
SELECT CONCAT(c, IF(id = 1, 'e', 'a')) FROM t WHERE id = 1
SELECT IFNULL(c, IF(id = 1, 'é', 'a')) FROM t
SELECT c = IF(id = 1, 'éxé', 'a') FROM t WHERE id = 1
SELECT c = IF(id = 1, '中', 'a') FROM t WHERE id = 1
SELECT c LIKE IF(id = 1, '中', 'a') FROM t WHERE id = 1
SELECT STRCMP(c, IF(id = 1, '中', 'a')) FROM t WHERE id = 1
SELECT c IN (IF(id = 1, '中', 'a'), 'b') FROM t WHERE id = 1
SELECT c = IF(id = 1, '中bcdefghi', 'a') FROM t WHERE id = 1
SELECT LOCATE('中', c) FROM t
SELECT LOCATE(u, c) FROM t WHERE id = 3
SELECT INSTR(c, '中') FROM t
SELECT REPLACE(c, 'a', '中') FROM t
SELECT REPLACE(c, u, 'a') FROM t WHERE id = 3
SELECT LPAD(c, 5, '中') FROM t
SELECT RPAD(c, 5, u) FROM t WHERE id = 3
SELECT TRIM('中' FROM c) FROM t
SELECT c FROM t WHERE id = 1 UNION SELECT 'é'
SELECT c FROM t WHERE id = 1 UNION SELECT '中'
SELECT c FROM t WHERE id = 3 UNION SELECT u FROM t WHERE id = 3
SELECT LENGTH(q.c) FROM (SELECT c FROM t WHERE id = 1 UNION ALL SELECT a FROM t WHERE id = 1) q
SELECT LENGTH(q.c) FROM (SELECT c FROM t WHERE id = 1 UNION ALL SELECT u FROM t WHERE id = 1) q
SELECT LENGTH(q.c), q.c = 'EXE' FROM (SELECT c FROM t WHERE id = 1) q
INSERT INTO t (id, c) VALUES (10, '中')
INSERT INTO t (id, c) VALUES (10, 'aé中b')
INSERT INTO t (id, a) VALUES (10, 'aéb')
INSERT INTO t (id, a) VALUES (10, x'E9')
INSERT INTO t (id, c) VALUES (10, 'abcdefghijk')
INSERT INTO t (id, c, d, u) VALUES (10, x'E9', x'80', 'a')
SELECT c, d, LENGTH(c) FROM t WHERE id = 10
INSERT INTO t (id, u) VALUES (11, x'E978E9')
INSERT IGNORE INTO t (id, c, a) VALUES (11, 'é中a', 'aéb')
SHOW WARNINGS
SELECT c, a, LENGTH(c) FROM t WHERE id = 11
UPDATE t SET c = '中' WHERE id = 11
UPDATE t SET b = c, u = c, x = c WHERE id = 1
SELECT LENGTH(b), b = x'E978E9', u, LENGTH(u), x, LENGTH(x) FROM t WHERE id = 1
UPDATE t SET c = b, d = u WHERE id = 1
SELECT c, d FROM t WHERE id = 1
UPDATE t SET c = u WHERE id = 3
CREATE TABLE s (c VARCHAR(5) CHARACTER SET latin1 DEFAULT 'é', t TINYTEXT, UNIQUE KEY (c))
INSERT INTO s (t) VALUES (REPEAT('é', 255))
SELECT c, LENGTH(t), CHAR_LENGTH(t) FROM s
INSERT INTO s VALUES ('b', REPEAT('é', 256))
INSERT INTO s VALUES ('E ', 'a')
INSERT INTO s VALUES ('ß', 'a'), ('ss', 'b')
SELECT c FROM s ORDER BY c
CREATE TABLE f (c VARCHAR(5) CHARACTER SET latin1 DEFAULT '中')
CREATE TABLE f (c VARCHAR(5) CHARACTER SET latin1 COLLATE ascii_bin)
CREATE TABLE j (c VARCHAR(10) CHARACTER SET utf8mb4 PRIMARY KEY)
INSERT INTO j VALUES ('éxé'), ('中')
SELECT t.id, j.c FROM t JOIN j ON t.c = j.c ORDER BY t.id
INSERT INTO j SELECT c FROM t WHERE id = 4
SELECT c, LENGTH(c) FROM j ORDER BY c
CREATE TABLE g (a CHAR(3) ASCII, b VARCHAR(3), c TEXT COLLATE latin1_bin) DEFAULT CHARSET = ascii
SELECT COLUMN_NAME, CHARACTER_SET_NAME, COLLATION_NAME, CHARACTER_OCTET_LENGTH, COLUMN_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_l1' AND TABLE_NAME = 'g' ORDER BY ORDINAL_POSITION
SELECT TABLE_COLLATION FROM information_schema.TABLES WHERE TABLE_SCHEMA = 'kv_l1' AND TABLE_NAME = 'g'
CREATE TABLE n (c VARCHAR(5) CHARACTER SET utf8mb3)
INSERT INTO n VALUES ('a')
SELECT c = '😀' FROM n
SELECT CONCAT(c, '😀') FROM n
SELECT LOCATE('😀', c) FROM n
DROP DATABASE kv_l1
SET NAMES utf8mb4 COLLATE utf8mb4_unicode_ci
CREATE DATABASE kv_indexed
CREATE TABLE kv_indexed.ix (id INT PRIMARY KEY, c INT, d INT, e INT, KEY (c, d))
INSERT INTO kv_indexed.ix VALUES (1, 1, 1, 1), (2, 1, 2, 1), (3, 2, 2, 2), (4, 3, 1, 2)
CREATE TABLE kv_indexed.iz (id INT PRIMARY KEY, a_id INT, v INT, KEY (a_id))
INSERT INTO kv_indexed.iz VALUES (1, 1, 5), (2, 1, 6), (3, 2, 7), (4, 3, 8), (5, 4, 9)
SELECT c, COUNT(*) AS n, SUM(e) AS s FROM kv_indexed.ix GROUP BY c ORDER BY c DESC
SELECT c, COUNT(*) AS n, SUM(e) AS s FROM kv_indexed.ix GROUP BY c ORDER BY SUM(e), c
SELECT c, COUNT(*) AS n, SUM(e) AS s FROM kv_indexed.ix GROUP BY c ORDER BY 5+1, c
SELECT c, COUNT(*) AS n, SUM(e) AS s FROM kv_indexed.ix GROUP BY c ORDER BY c + 0
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d ORDER BY c DESC, d DESC
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d ORDER BY c, d DESC
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d ORDER BY d, c
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY d, c ORDER BY c, d
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d, id ORDER BY c, d, id
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, id ORDER BY c, id
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix WHERE c = 1 GROUP BY d ORDER BY d DESC
SELECT COUNT(*) AS n, MIN(e) AS m FROM kv_indexed.ix WHERE d = 1 GROUP BY c ORDER BY d, c
SELECT COUNT(DISTINCT d) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY e ORDER BY e DESC
SELECT COUNT(DISTINCT d) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY e ORDER BY MAX(id)
SELECT COUNT(DISTINCT d) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d ORDER BY c, d DESC
SELECT COUNT(DISTINCT d) AS n, MIN(e) AS m FROM kv_indexed.ix GROUP BY c, d ORDER BY d, c
SELECT COUNT(*) AS n, MAX(b.v) AS m FROM kv_indexed.ix a LEFT JOIN kv_indexed.iz b ON b.a_id = a.id GROUP BY a.c ORDER BY a.c DESC
SELECT COUNT(*) AS n, MAX(b.v) AS m FROM kv_indexed.ix a LEFT JOIN kv_indexed.iz b ON b.a_id = a.id GROUP BY a.c ORDER BY MAX(b.v)
SELECT COUNT(*) AS n, MAX(b.v) AS m FROM kv_indexed.ix a LEFT JOIN kv_indexed.iz b ON b.a_id = a.id GROUP BY a.c, a.d ORDER BY a.d, a.c
CREATE TABLE kv_indexed.iv (id INT PRIMARY KEY, s VARCHAR(5), x VARCHAR(5), d INT, u INT NOT NULL, UNIQUE KEY (u), KEY (s))
INSERT INTO kv_indexed.iv VALUES (1, 'a', 'p', 1, 1), (2, 'a', 'q', 2, 2), (3, 'b', 'p', 2, 3), (4, 'c', 'q', 1, 4)
SELECT id, s, u, d FROM kv_indexed.iv GROUP BY id ORDER BY COUNT(*), id
SELECT u, id, s FROM kv_indexed.iv GROUP BY u ORDER BY COUNT(*), u
SELECT s, COUNT(*) AS n FROM kv_indexed.iv GROUP BY s ORDER BY COUNT(*), s
SELECT x, COUNT(*) AS n FROM kv_indexed.iv GROUP BY x ORDER BY COUNT(*), x
SELECT x, COUNT(DISTINCT d) AS n FROM kv_indexed.iv GROUP BY x ORDER BY COUNT(*), x
SELECT s, x, COUNT(*) AS n FROM kv_indexed.iv GROUP BY s, x ORDER BY s, x
SELECT DISTINCT s, COUNT(*) AS n FROM kv_indexed.iv GROUP BY s ORDER BY s
SELECT DISTINCT s, COUNT(*) AS n FROM kv_indexed.iv GROUP BY s, id ORDER BY s
SELECT DISTINCT s, id, COUNT(*) AS n FROM kv_indexed.iv GROUP BY s, id ORDER BY s, id
SELECT DISTINCT COUNT(*) AS n FROM kv_indexed.iv GROUP BY s ORDER BY n
SELECT DISTINCT x, COUNT(DISTINCT s) AS n FROM kv_indexed.iv GROUP BY x, d ORDER BY x
SELECT DISTINCT s, COUNT(*) AS n FROM kv_indexed.iv WHERE x = 'p' GROUP BY s, x ORDER BY s
SELECT DISTINCT s, d + 1 AS e, COUNT(DISTINCT x) AS n FROM kv_indexed.iv GROUP BY s, d + 1 ORDER BY s, d + 1
DROP DATABASE kv_indexed

# Sessions that speak latin1, ascii and utf8mb3. The client sends UTF-8 bytes
# whatever set it names, so under latin1 each is a character of its own.
SET NAMES latin1
SHOW WARNINGS
SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection
SELECT 'é', LENGTH('é'), CHAR_LENGTH('é'), HEX('é')
SELECT HEX(_utf8mb4'é'), HEX(_binary'é'), HEX(_latin1'é'), CHAR_LENGTH(_utf8mb4'é'), CHAR_LENGTH(_latin1'é')
SELECT HEX(_latin1 x'E9'), HEX(x'E9'), HEX(_utf8mb4 x'C3A9')
SELECT _utf8mb4'中' AS c, HEX(_utf8mb4'中') AS h
SELECT _utf8mb4 x'E9'
SELECT 'a' = 'A', 'a' = 'a ', 'a' < 'B', 'a' LIKE 'A'
SELECT CONCAT('é', 1), CONCAT(1), CAST(1 AS CHAR), USER() = USER(), DATE_FORMAT('2026-01-02', '%Y')
SELECT UPPER('é'), LOWER('ABC'), REPEAT('é', 2), LEFT('é', 2), CHAR_LENGTH(REPEAT('é', 2))
SELECT HEX(CONVERT('é' USING utf8mb4)), HEX(CAST('é' AS CHAR CHARACTER SET utf8mb4))
SELECT HEX(CONVERT('é' USING latin1)), HEX(CAST('é' AS CHAR CHARACTER SET latin1)), CONVERT('a' USING latin1)
SELECT 1 AS `é`
SET @l = 'é'
SELECT @l, HEX(@l), @l = 'é'
SELECT 1 +
CREATE DATABASE kv_sl
USE kv_sl
CREATE TABLE t (id INT, `é` INT, c VARCHAR(10) CHARACTER SET utf8mb4, l VARCHAR(10) CHARACTER SET latin1, a VARCHAR(10) CHARACTER SET ascii)
INSERT INTO t VALUES (1, 2, 'é', 'é', 'e')
INSERT INTO t (id, c) VALUES (2, _utf8mb4'中')
INSERT INTO t (id, a) VALUES (3, 'é')
SELECT id, `é`, c, l, a, HEX(c), HEX(l) FROM t ORDER BY id
SELECT id FROM t WHERE c = 'é'
SELECT id FROM t WHERE l = 'é'
SELECT id FROM t WHERE c LIKE '%é%'
SELECT CONCAT(c, 'é'), HEX(CONCAT(c, 'é')) FROM t WHERE id = 1
SELECT COLUMN_NAME, HEX(COLUMN_NAME) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_sl' ORDER BY ORDINAL_POSITION
SET NAMES utf8mb4
SELECT HEX(COLUMN_NAME) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_sl' AND ORDINAL_POSITION = 2
SELECT c, HEX(c), l, HEX(l) FROM t ORDER BY id
SET NAMES latin1 COLLATE latin1_bin
SELECT 'a' = 'A', 'a' = 'a ', @@collation_connection, 'a'
SET NAMES latin1 COLLATE utf8mb4_bin
SET NAMES latin1 COLLATE ascii_bin
SET NAMES latin1 COLLATE latin1_nope
SELECT @@character_set_client, @@collation_connection
SET NAMES DEFAULT
SET CHARACTER SET latin1
SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection
SELECT HEX('é'), 'é', CHAR_LENGTH('é')
# The connection's set apart from the client's.
SET NAMES latin1
SET character_set_connection = utf8mb4
SELECT HEX('é'), 'é', CHAR_LENGTH('é'), HEX(_latin1'é'), HEX(_utf8mb4'é')
SET NAMES utf8mb4
SET character_set_connection = latin1
SELECT @@collation_connection, HEX('é'), CHAR_LENGTH('é'), 'é'
SHOW WARNINGS
SELECT HEX('中'), '中'
SHOW WARNINGS
SELECT '中', '中a'
SHOW WARNINGS
SELECT id FROM t WHERE c = '中'
SET collation_connection = latin1_bin
SELECT @@character_set_connection, @@collation_connection, 'a' = 'A'
SET collation_connection = ascii_bin
SELECT @@character_set_connection, @@collation_connection, 'a' = 'A'
SET collation_connection = utf8mb3_unicode_ci
SELECT @@character_set_connection, @@collation_connection, 'a' = 'A'
# ascii keeps the bytes it has no character for.
SET NAMES ascii
SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection
SELECT 'é', LENGTH('é'), CHAR_LENGTH('é'), HEX('é')
SHOW WARNINGS
SELECT 'é' = 'é', HEX(UPPER('é')), HEX(CONCAT('é', 'a')), HEX(LEFT('é', 1)), 'a' = 'A'
SELECT HEX(_utf8mb4'é'), HEX(_latin1'é'), HEX(_ascii'é'), HEX(_binary'é')
SELECT HEX(CONVERT('é' USING utf8mb4))
SHOW WARNINGS
SELECT HEX(CONVERT('é' USING latin1)), HEX(CONVERT('é' USING ascii)), HEX(CONVERT('é' USING binary))
SHOW WARNINGS
SELECT _utf8mb4'中a' AS c
INSERT INTO t (id, c) VALUES (4, 'é')
INSERT INTO t (id, l) VALUES (4, 'é')
INSERT INTO t (id, a) VALUES (4, 'é')
SELECT id, HEX(c), HEX(l), HEX(a) FROM t WHERE id >= 4
SELECT id FROM t WHERE c = 'é'
SELECT id FROM t WHERE c = 'e'
SELECT c, l FROM t ORDER BY id
SELECT 1 AS `é`
# What ascii has no character for cannot join another set's string.
SELECT c = CONCAT('é', 'a') FROM t
SELECT id FROM t WHERE c LIKE 'é'
SELECT id FROM t WHERE c IN ('a', 'é')
SELECT id FROM t WHERE l = 'é'
SELECT CONCAT(c, 'é') FROM t
SELECT IF(id = 1, c, 'é') FROM t
SELECT c FROM t UNION SELECT 'é'
SELECT _utf8mb4'a' = 'é'
SELECT CONCAT(c, 'e') FROM t ORDER BY id
SELECT LOCATE('é', c) FROM t WHERE id = 1
SET character_set_connection = utf8mb4
SELECT HEX('é')
SHOW WARNINGS
SET NAMES ascii COLLATE ascii_bin
SELECT 'a' = 'A', 'a' = 'a ', 'a'
# utf8mb3.
SET NAMES utf8mb3
SHOW WARNINGS
SELECT @@character_set_client, @@character_set_connection, @@character_set_results, @@collation_connection
SELECT 'é', LENGTH('é'), CHAR_LENGTH('é'), HEX('é'), 'é' = 'E', 'a' = 'a '
SELECT HEX('a😀b'), LENGTH('a😀b')
SHOW WARNINGS
SELECT 'a😀b'
SELECT HEX(_utf8mb4'a😀b') AS h, _utf8mb4'a😀b' AS v
SELECT 1 AS `a😀`
SELECT c, l, `Ã©` FROM t WHERE c = 'Ã©'
SELECT id FROM t WHERE c = 'a😀b'
SELECT CONCAT(c, 'a😀b') FROM t
SET character_set_connection = utf8mb4
SELECT HEX('a😀b')
SHOW WARNINGS
SET NAMES utf8mb4
SET character_set_connection = utf8mb3
SELECT HEX('a😀b')
SHOW WARNINGS
SET NAMES utf8
SHOW WARNINGS
SELECT @@character_set_client, @@collation_connection, 'a'
SET NAMES utf8 COLLATE utf8mb3_unicode_ci
SELECT @@character_set_client, @@collation_connection, 'ß' = 'ss'
SET NAMES utf8 COLLATE utf8_bin
SET NAMES utf8mb3 COLLATE utf8mb3_bin
SELECT 'a' = 'A', 'a' = 'a ', 'a'
SET character_set_client = 'utf8'
SHOW WARNINGS
# Results unconverted, and in a set of their own.
SET NAMES utf8mb4
SET character_set_results = NULL
SELECT id, c, HEX(l), 'a' FROM t WHERE id = 1
SET character_set_results = ascii
SELECT c, l, 'é' AS e FROM t WHERE id = 1
SET character_set_results = latin1
SELECT '中' AS z, 'a' AS a, 1 AS n, c, HEX(c) FROM t WHERE id = 2
SET NAMES DEFAULT
DROP DATABASE kv_sl
SELECT @@character_set_client, @@collation_connection, @@character_set_results
# HEX: a string's own bytes, a number's 64 bits.
CREATE DATABASE kv_hex
USE kv_hex
CREATE TABLE h (id INT PRIMARY KEY, i INT, u BIGINT UNSIGNED, y YEAR, n DECIMAL(30,1), d DOUBLE, s VARCHAR(10), l VARCHAR(10) CHARACTER SET latin1, b VARBINARY(10), x TEXT, o BLOB, w DATE, t TIME, m DATETIME(3))
INSERT INTO h VALUES (1, -1, 18446744073709551615, 2024, 2.5, 2.5, 'é', 'é', x'00FF', 'é', x'0A', '2024-01-02', '10:11:12', '2024-01-02 03:04:05.678')
INSERT INTO h VALUES (2, 0, 0, 1901, 99999999999999999999, 1e30, '', '', '', '', '', NULL, NULL, NULL)
INSERT INTO h VALUES (3, 255, 10, 2155, -99999999999999999999, -1e30, 'a', 'a', 'a', 'a', 'a', NULL, NULL, NULL)
SELECT HEX(i), HEX(u), HEX(y), HEX(s), HEX(l), HEX(b), HEX(x), HEX(o), HEX(w), HEX(t), HEX(m) FROM h ORDER BY id
SELECT HEX(n) FROM h WHERE id = 1
SELECT HEX(d) FROM h WHERE id = 1
SELECT HEX(n) FROM h WHERE id = 2
SHOW WARNINGS
SELECT HEX(n) FROM h WHERE id = 3
SHOW WARNINGS
SELECT HEX(d) FROM h WHERE id = 2
SHOW WARNINGS
SELECT HEX(d) FROM h WHERE id = 3
SHOW WARNINGS
SELECT HEX(''), HEX(NULL), HEX(255), HEX(0), HEX(-1), HEX(18446744073709551615), HEX(TRUE), HEX(x'0F'), HEX(1.5), HEX(-1.5), HEX(-0.4), HEX(2.5e0)
SELECT HEX(1e30)
SHOW WARNINGS
SELECT HEX(HEX('a')), HEX(CONCAT('a', 1)), HEX(DATE '2024-01-02'), HEX('a' COLLATE utf8mb4_bin), CONCAT(HEX(s), l) FROM h WHERE id = 1
SELECT id FROM h WHERE HEX(s) = 'c3a9'
SELECT HEX()
SELECT HEX(1, 2)
DROP DATABASE kv_hex
# The BINARY operator: CAST(... AS BINARY), each use deprecated.
CREATE DATABASE kv_binary
USE kv_binary
CREATE TABLE t (a VARCHAR(5), n INT)
INSERT INTO t VALUES ('b', 1), ('B', 2), ('a', 3)
SELECT BINARY 'a' = 'A', BINARY 'a', BINARY 5, BINARY NULL, BINARY 'ab' 'c'
SHOW WARNINGS
SELECT BINARY('a'), BINARY ('a'), BINARY -1, BINARY -'1'
SELECT BINARY 'a' COLLATE utf8mb4_bin
SELECT BINARY 1 + 1, BINARY BINARY 'x'
SHOW WARNINGS
SELECT a, BINARY a FROM t ORDER BY BINARY a
SHOW WARNINGS
SELECT n FROM t WHERE a = BINARY 'b'
SHOW WARNINGS
SELECT n FROM t WHERE a LIKE BINARY 'B'
SELECT BINARY a, COUNT(*) FROM t GROUP BY BINARY a ORDER BY 1
SELECT BINARY _latin1'a', BINARY N'a', BINARY DATE '2024-01-01'
SHOW WARNINGS
UPDATE t SET n = 9 WHERE BINARY a = 'B'
SHOW WARNINGS
SELECT n FROM t ORDER BY BINARY a
SELECT BINARY nope FROM t
SHOW WARNINGS
SELECT BINARY
DROP DATABASE kv_binary
# SHOW CREATE DATABASE and SHOW CREATE TABLE.
CREATE DATABASE kv_show
USE kv_show
SHOW CREATE DATABASE kv_show
SHOW CREATE SCHEMA kv_show
SHOW CREATE DATABASE IF NOT EXISTS kv_show
CREATE DATABASE `kv ``show` CHARACTER SET latin1
SHOW CREATE DATABASE `kv ``show`
DROP DATABASE `kv ``show`
CREATE DATABASE kv_show2 COLLATE utf8mb4_bin
SHOW CREATE DATABASE kv_show2
CREATE TABLE kv_show2.b (a VARCHAR(3), b VARCHAR(3) COLLATE utf8mb4_0900_ai_ci, c VARCHAR(3) CHARACTER SET latin1)
SHOW CREATE TABLE kv_show2.b
DROP DATABASE kv_show2
CREATE DATABASE kv_show2 COLLATE latin1_bin
SHOW CREATE DATABASE kv_show2
DROP DATABASE kv_show2
CREATE DATABASE kv_show2 CHARACTER SET utf8mb3
SHOW CREATE DATABASE kv_show2
DROP DATABASE kv_show2
SHOW CREATE DATABASE nope
SHOW CREATE DATABASE KV_SHOW
SHOW CREATE DATABASE
SHOW CREATE TABLE
SHOW CREATE TABLE nope
SHOW CREATE TABLE nope.t
SHOW CREATE DATABASE information_schema
CREATE TABLE n (a TINYINT, b TINYINT(1), c SMALLINT UNSIGNED, d MEDIUMINT ZEROFILL, e INT(5), f BIGINT UNSIGNED NOT NULL DEFAULT 7, g DECIMAL(10,2) DEFAULT 1.5, h DECIMAL, i FLOAT DEFAULT 1.5, j DOUBLE, k FLOAT(7,3), l BOOL DEFAULT TRUE, m INT DEFAULT -3, n DECIMAL(5,1) UNSIGNED)
SHOW CREATE TABLE n
CREATE TABLE s (a CHAR, b CHAR(3) CHARACTER SET latin1 COLLATE latin1_bin, c VARCHAR(20) NOT NULL DEFAULT 'x''y', d VARCHAR(9) COLLATE utf8mb4_bin COMMENT 'it''s', e BINARY(4), f VARBINARY(5) DEFAULT 'ab', g TEXT, h TINYTEXT NOT NULL, i LONGTEXT CHARACTER SET latin1, j BLOB, k MEDIUMBLOB, l VARCHAR(9) DEFAULT '', m VARCHAR(9) CHARACTER SET utf8mb3, n VARCHAR(20) DEFAULT 'a\\b\nc"d')
SHOW CREATE TABLE s
CREATE TABLE d (a DATE, b TIME, c TIME(3) DEFAULT '01:02:03', d DATETIME(3) DEFAULT CURRENT_TIMESTAMP(3) ON UPDATE CURRENT_TIMESTAMP(3), e DATETIME DEFAULT '2024-01-02 03:04:05', f TIMESTAMP NULL, g TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP, h YEAR DEFAULT 2024, i TIMESTAMP NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP, j DATETIME ON UPDATE CURRENT_TIMESTAMP, k DATE NOT NULL DEFAULT '2024-01-02')
SHOW CREATE TABLE d
CREATE TABLE k (a INT, b INT NOT NULL, c VARCHAR(20), d INT, KEY (a), KEY k2 (a, d DESC) COMMENT 'it''s', UNIQUE (d), KEY p (c(5)), UNIQUE u (b), PRIMARY KEY (b, a))
SHOW CREATE TABLE k
CREATE TABLE q (a INT UNIQUE, b INT NOT NULL UNIQUE, c INT, KEY (c), UNIQUE (c, a))
SHOW CREATE TABLE q
CREATE TABLE `a ``b` (`c ``d` INT COMMENT '', `select` INT, KEY `k ``e` (`c ``d`)) COMMENT='it''s'
SHOW CREATE TABLE `a ``b`
CREATE TABLE l (a INT, b VARCHAR(3)) DEFAULT CHARSET=latin1
SHOW CREATE TABLE l
CREATE TABLE l2 (a VARCHAR(3), b VARCHAR(3) CHARACTER SET latin1) COLLATE=latin1_bin
SHOW CREATE TABLE l2
CREATE TABLE ai (id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT, v INT, PRIMARY KEY (id))
SHOW CREATE TABLE ai
INSERT INTO ai (v) VALUES (1), (2)
SHOW CREATE TABLE ai
DELETE FROM ai
SHOW CREATE TABLE kv_show.ai
CREATE TABLE ai2 (id INT AUTO_INCREMENT PRIMARY KEY) AUTO_INCREMENT=10
SHOW CREATE TABLE ai2
CREATE TABLE ai3 (id INT) AUTO_INCREMENT=10
SHOW CREATE TABLE ai3
CREATE TABLE esc (a VARCHAR(9) DEFAULT 'a\rb\0c\Zd\te', c INT COMMENT 'x\ny\\z"w\0', e VARCHAR(5) CHARACTER SET latin1 DEFAULT 'é', KEY (a) COMMENT 'p\\q\nr') COMMENT='m\nn\\o'
SHOW CREATE TABLE esc
CREATE TABLE bytes (a VARBINARY(5) DEFAULT x'c3a9', b VARBINARY(5) DEFAULT x'ff', c VARBINARY(5) DEFAULT '', d BINARY(4) DEFAULT x'ff', e BINARY(3) DEFAULT 'a', f VARBINARY(6) DEFAULT 0xf09f9880)
SHOW CREATE TABLE bytes
CREATE TABLE ranks (a INT NOT NULL, b VARCHAR(9) NOT NULL, c INT, UNIQUE (c), UNIQUE p (b(3)), UNIQUE w (a))
SHOW CREATE TABLE ranks
SHOW CREATE TABLE information_schema.nope
SHOW CREATE DATABASE INFORMATION_SCHEMA
DROP DATABASE kv_show
CREATE DATABASE kv_group
USE kv_group
CREATE TABLE t (a VARCHAR(5), d DATE, b VARBINARY(5), m VARCHAR(5) NOT NULL, n INT, f DOUBLE, PRIMARY KEY (n))
INSERT INTO t VALUES ('b','2024-01-01','x','m',1,1.5),('c','2024-01-02','y','m',2,-2.5)
SELECT a, d, UPPER(a), b FROM t GROUP BY a, d, UPPER(a), b ORDER BY a
SELECT UPPER(a), UPPER(m), COUNT(*) FROM t GROUP BY UPPER(a), UPPER(m) ORDER BY UPPER(a)
SELECT b, CAST(a AS BINARY) FROM t GROUP BY b, a ORDER BY b
SELECT UPPER(a), COUNT(DISTINCT b) FROM t GROUP BY UPPER(a)
SELECT DISTINCT UPPER(a), UPPER(m), CAST(n AS CHAR), 'lit' FROM t ORDER BY UPPER(a)
SELECT DISTINCT CAST(a AS BINARY), b FROM t ORDER BY b
SELECT DISTINCT UPPER(a), n FROM t ORDER BY n
SELECT DISTINCT t.a, UPPER(t.a) FROM t JOIN t AS u ON t.b = u.b ORDER BY t.a
SELECT DISTINCT t.a, u.d FROM t JOIN t AS u ON t.n = u.n ORDER BY t.a
SELECT UPPER(t.a), COUNT(*) FROM t JOIN t AS u ON t.b = u.b GROUP BY UPPER(t.a) ORDER BY UPPER(t.a)
SELECT CAST(f AS BINARY), CAST(-f AS BINARY), CAST(-f AS CHAR), CAST(1e0 AS BINARY), CAST(1e0 AS CHAR), CAST('1'+0 AS BINARY), CAST(-n AS BINARY), CAST(-1.5 AS BINARY) FROM t ORDER BY n
DROP DATABASE kv_group
# ALTER DATABASE, and the options CREATE DATABASE shares with it.
CREATE DATABASE kv_alter
ALTER DATABASE kv_alter COLLATE utf8mb4_bin
SHOW CREATE DATABASE kv_alter
ALTER SCHEMA kv_alter DEFAULT CHARACTER SET = latin1
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter CHARACTER SET utf8mb3
SHOW WARNINGS
ALTER DATABASE kv_alter CHARSET utf8 COLLATE utf8_bin
SHOW WARNINGS
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter COLLATE latin1_bin CHARACTER SET latin1
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter CHARACTER SET binary
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter CHAR SET latin1
ALTER DATABASE kv_alter COLLATE utf8mb4_bin CHARACTER SET LATIN1
ALTER DATABASE kv_alter CHARACTER SET LATIN1 CHARACTER SET utf8mb4
ALTER DATABASE kv_alter CHARACTER SET utf8 CHARACTER SET latin1
ALTER DATABASE kv_alter CHARACTER SET utf8 CHARACTER SET utf8mb3
SHOW WARNINGS
ALTER DATABASE kv_alter COLLATE latin1_bin COLLATE UTF8MB4_BIN
ALTER DATABASE kv_alter CHARACTER SET utf8mb4 COLLATE utf8_bin
SHOW WARNINGS
ALTER DATABASE kv_alter COLLATE latin1_bin COLLATE latin1_swedish_ci
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter ENCRYPTION 'N'
ALTER DATABASE kv_alter DEFAULT ENCRYPTION = "n" READ ONLY 0 COLLATE latin1_bin
SHOW CREATE DATABASE kv_alter
ALTER DATABASE kv_alter ENCRYPTION 'X'
ALTER DATABASE kv_alter ENCRYPTION ''
ALTER DATABASE kv_alter ENCRYPTION N
ALTER DATABASE kv_alter ENCRYPTION 'x' COLLATE nope
ALTER DATABASE kv_alter READ ONLY = DEFAULT READ ONLY = 00
ALTER DATABASE kv_alter READ ONLY = 1 READ ONLY = 0
ALTER DATABASE kv_alter READ ONLY = 2
ALTER DATABASE kv_alter DEFAULT READ ONLY = 0
ALTER DATABASE kv_alter COLLATE nope
ALTER DATABASE kv_alter CHARACTER SET nope
ALTER DATABASE kv_alter CHARACTER SET DEFAULT
ALTER DATABASE kv_alter
ALTER DATABASE kv_nope COLLATE utf8mb4_bin
ALTER DATABASE kv_nope COLLATE nope
ALTER DATABASE kv_nope ENCRYPTION 'N'
ALTER DATABASE `` COLLATE utf8mb4_bin
ALTER DATABASE `` COLLATE nope
ALTER DATABASE information_schema COLLATE utf8mb4_bin
ALTER DATABASE charset latin1
ALTER DATABASE charset charset latin1
USE kv_alter
CREATE TABLE t (a CHAR(1))
ALTER DATABASE CHARACTER SET utf8mb4
SELECT @@character_set_database, @@collation_database
ALTER DATABASE kv_alter COLLATE utf8mb4_bin
SELECT @@character_set_database, @@collation_database
SHOW CREATE TABLE t
CREATE TABLE u (a CHAR(1))
SHOW CREATE TABLE u
START TRANSACTION
INSERT INTO t VALUES ('a')
ALTER DATABASE kv_alter COLLATE nope
CREATE DATABASE kv_alter2 COLLATE nope
ROLLBACK
SELECT COUNT(*) FROM t
START TRANSACTION
INSERT INTO t VALUES ('b')
ALTER DATABASE COLLATE utf8mb4_0900_ai_ci
ROLLBACK
SELECT a FROM t
USE information_schema
ALTER DATABASE COLLATE utf8mb4_bin
USE kv_alter
DROP DATABASE kv_alter
ALTER DATABASE COLLATE utf8mb4_bin
ALTER DATABASE COLLATE nope
CREATE DATABASE /*!32312 IF NOT EXISTS*/ `kv_alter` /*!40100 DEFAULT CHARACTER SET latin1 */ /*!80016 DEFAULT ENCRYPTION='N' */
SHOW CREATE DATABASE kv_alter
CREATE DATABASE IF NOT EXISTS kv_alter CHARACTER SET utf8 COLLATE utf8_bin
SHOW WARNINGS
DROP DATABASE kv_alter
CREATE DATABASE kv_alter COLLATE utf8mb4_bin CHARACTER SET latin1
CREATE DATABASE kv_alter CHARACTER SET latin1 CHARACTER SET utf8mb4
CREATE DATABASE kv_alter COLLATE latin1_bin COLLATE utf8mb4_bin
CREATE DATABASE kv_alter ENCRYPTION 'x'
CREATE DATABASE kv_alter READ ONLY = 0
CREATE DATABASE `` COLLATE nope
CREATE DATABASE information_schema ENCRYPTION 'x'
# CHAR SET is CHARACTER SET wherever one is named.
CREATE DATABASE kv_charset CHAR SET latin1
USE kv_charset
CREATE TABLE t (a CHAR(1) CHAR SET ascii, b VARCHAR(2) CHARSET binary, c CHAR(1)) DEFAULT CHAR SET = utf8mb4
SHOW CREATE TABLE t
SELECT CAST('a' AS CHAR CHAR SET latin1), CAST('é' AS CHAR(1) CHAR SET ascii)
SELECT CAST('a' AS CHAR CHAR)
SELECT CAST('a' AS CHAR CHARACTER)
SET CHAR SET latin1
SELECT @@character_set_client, @@character_set_connection, @@character_set_results
SET CHAR SET DEFAULT
SET CHAR latin1
SET CHARACTER latin1
SET CHARACTER = latin1
SET CHAR = latin1
# SET CHARACTER SET gives the connection the database's pair.
ALTER DATABASE kv_charset COLLATE latin1_bin
SET CHARACTER SET utf8mb4
SELECT @@character_set_connection, @@collation_connection
SET character_set_database = ascii
SET CHARACTER SET utf8mb4
SELECT @@character_set_connection, @@collation_connection, @@character_set_database
SET collation_database = utf8mb4_bin, CHARACTER SET latin1
SELECT @@character_set_connection, @@collation_connection, @@collation_database
USE information_schema
SET CHARACTER SET DEFAULT
SELECT @@character_set_connection, @@collation_connection
USE kv_charset
SET NAMES utf8mb4
DROP DATABASE kv_charset
# PREPARE, EXECUTE and DEALLOCATE PREPARE as SQL.
CREATE DATABASE kv_prepare
USE kv_prepare
CREATE TABLE t (a INT PRIMARY KEY, b VARCHAR(5))
PREPARE p FROM 'SELECT ? AS x, ? + 1, a = ? FROM t'
SET @i = 7, @s = 'abc', @d = 1.50, @f = 1e0, @n = NULL, @one = 1
PREPARE ins FROM 'INSERT INTO t VALUES (?, ?)'
EXECUTE ins USING @one, @s
SELECT ROW_COUNT()
EXECUTE ins USING @one, @s
SHOW WARNINGS
EXECUTE p USING @i, @i, @i
EXECUTE P USING @one, @one, @one
EXECUTE `p` USING @s, @i, @one
EXECUTE p USING @n, @n, @n
EXECUTE p USING @i, @i
EXECUTE p
EXECUTE p USING 1, 2, 3
EXECUTE p USING @i, @i, @i, @i
PREPARE one FROM 'SELECT ?'
EXECUTE one USING @d
EXECUTE one USING @f
EXECUTE one USING @s
EXECUTE one USING @never_set
EXECUTE one USING @'i'
PREPARE none FROM 'SELECT 1;'
EXECUTE none
EXECUTE none USING @i
# What PREPARE reads.
PREPARE p FROM 'SELECT nope FROM t'
SHOW WARNINGS
EXECUTE p
PREPARE p FROM 'SELECT * FROM nope'
PREPARE p FROM 'SELECT 1; SELECT 2'
PREPARE p FROM 'SELECT 1 FROM FROM t'
PREPARE p FROM ''
PREPARE p FROM @never_set
PREPARE p FROM @i
PREPARE p FROM CONCAT('SELECT', ' 1')
PREPARE p FROM
PREPARE p 'SELECT 1'
PREPARE FROM 'SELECT 1'
EXECUTE
DEALLOCATE p
SET @text = 'SELECT a, b FROM t WHERE a = ?'
PREPARE p FROM @text
SET @text = 'changed'
EXECUTE p USING @one
PREPARE p FROM X'53454c4543542032'
PREPARE p FROM 'SELECT ''a'' || ''b'''
SELECT @@warning_count
EXECUTE p
# What cannot be prepared.
PREPARE p FROM 'PREPARE q FROM ''SELECT 1'''
PREPARE p FROM 'EXECUTE p'
PREPARE p FROM 'DEALLOCATE PREPARE p'
PREPARE p FROM 'START TRANSACTION'
PREPARE p FROM 'BEGIN'
PREPARE p FROM 'USE kv_prepare'
PREPARE p FROM 'SHOW WARNINGS'
PREPARE p FROM 'SHOW COUNT(*) ERRORS'
PREPARE p FROM 'ALTER DATABASE kv_prepare COLLATE utf8mb4_bin'
SHOW WARNINGS
# What can.
PREPARE p FROM 'SET @z = ?'
EXECUTE p USING @s
SELECT @z
PREPARE p FROM 'SHOW TABLES'
EXECUTE p
PREPARE p FROM 'SHOW DATABASES LIKE ''kv_prepare'''
EXECUTE p
PREPARE p FROM 'CREATE TABLE u (a INT)'
EXECUTE p
EXECUTE p
PREPARE p FROM 'DROP TABLE u'
EXECUTE p
EXECUTE p
PREPARE p FROM 'UPDATE t SET b = ? WHERE a = ?'
SET @two = 'two'
EXECUTE p USING @two, @one
SELECT ROW_COUNT()
SELECT * FROM t
PREPARE p FROM 'DELETE FROM t WHERE a = ?'
START TRANSACTION
EXECUTE p USING @one
SELECT COUNT(*) FROM t
PREPARE q FROM 'ROLLBACK'
EXECUTE q
SELECT COUNT(*) FROM t
PREPARE q FROM 'COMMIT'
EXECUTE q
# LIMIT's values.
PREPARE l FROM 'SELECT a FROM t LIMIT ?'
EXECUTE l USING @one
EXECUTE l USING @s
SET @neg = -1
EXECUTE l USING @neg
# The text is read under PREPARE's sql_mode; values are stored under
# EXECUTE's.
PREPARE r FROM 'SELECT "t"'
SET sql_mode = 'ANSI_QUOTES'
EXECUTE r
PREPARE p FROM 'INSERT INTO t VALUES (2, ''too long'')'
SET sql_mode = DEFAULT
EXECUTE p
# The names are those of the database current at PREPARE.
PREPARE here FROM 'SELECT DATABASE(), COUNT(*) FROM t'
USE information_schema
EXECUTE here
SELECT DATABASE()
USE kv_prepare
DEALLOCATE PREPARE r
DEALLOCATE PREPARE r
DROP PREPARE HERE
DROP PREPARE here
EXECUTE here
SHOW WARNINGS
DROP TABLE t
EXECUTE l USING @one
DROP DATABASE kv_prepare
EXECUTE none
DEALLOCATE PREPARE none
# A parameter keeps the type an earlier EXECUTE gave it; a string meets it.
CREATE DATABASE kv_kept
USE kv_kept
CREATE TABLE t (a INT, b VARCHAR(9))
SET @i = 7, @u = CAST(9 AS UNSIGNED), @neg = -1, @d = 1.50, @f = 2.5e0, @n = NULL, @t = '2.7', @e = '1e3', @x = ' 12x', @w = ' 12 ', @m = '-5', @mx = '-5x', @abc = 'abc', @empty = ''
PREPARE k FROM 'SELECT ? AS x'
EXECUTE k USING @i
EXECUTE k USING @w
EXECUTE k USING @x
SHOW WARNINGS
EXECUTE k USING @mx
SHOW WARNINGS
EXECUTE k USING @empty
SHOW WARNINGS
EXECUTE k USING @u
EXECUTE k USING @w
EXECUTE k USING @neg
EXECUTE k USING @m
EXECUTE k USING @i
EXECUTE k USING @x
SHOW WARNINGS
EXECUTE k USING @e
EXECUTE k USING @n
EXECUTE k USING @f
EXECUTE k USING @w
EXECUTE k USING @x
SHOW WARNINGS
EXECUTE k USING @empty
SHOW WARNINGS
EXECUTE k USING @d
PREPARE k FROM 'SELECT ? AS x'
EXECUTE k USING @i
EXECUTE k USING @t
PREPARE k FROM 'SELECT ? AS x, ? AS y, ? AS z'
EXECUTE k USING @i, @i, @i
EXECUTE k USING @t, @abc, @n
EXECUTE k USING @n, @f, @abc
PREPARE k FROM 'SELECT CONCAT(?, 1), LENGTH(?), ? = 12'
EXECUTE k USING @i, @i, @i
EXECUTE k USING @x, @x, @x
SHOW WARNINGS
EXECUTE k USING @d, @d, @d
EXECUTE k USING @x, @x, @x
SHOW WARNINGS
EXECUTE k USING @f, @f, @f
EXECUTE k USING @x, @x, @x
SHOW WARNINGS
PREPARE k FROM 'INSERT INTO t (a, b) VALUES (?, ?)'
EXECUTE k USING @abc, @abc
EXECUTE k USING @x, @abc
EXECUTE k USING @m, @i
EXECUTE k USING @i, @x
EXECUTE k USING @i, @d
EXECUTE k USING @i, @x
SELECT * FROM t
PREPARE k FROM 'SELECT 1 LIMIT ?'
EXECUTE k USING @d
EXECUTE k USING @n
EXECUTE k USING @u
PREPARE k FROM 'SELECT' ' 1'
PREPARE k FROM _utf8mb4'SELECT 1'
PREPARE prepare FROM 'SELECT 1'
EXECUTE prepare USING @@sql_mode
EXECUTE prepare USING @n,
DEALLOCATE PREPARE `No Pe`
DROP DATABASE kv_kept
PREPARE k FROM 'SELECT DATABASE()'
USE information_schema
EXECUTE k

# The synonyms MySQL has deprecated, warned of as they are read, in the order
# written with the names of character sets; what was read before a syntax
# error too. (A value with a "|" cannot be recorded, so OR's is counted.)
SELECT 1 && 0, _utf8'a', !1
SHOW WARNINGS
SELECT !_utf8'1' && _utf8mb3'1'
SHOW WARNINGS
SELECT BINARY '1' && BINARY '2'
SHOW WARNINGS
SELECT ! ! 1
SHOW WARNINGS
SELECT 1 || 0 || 1
SELECT @@warning_count
SELECT 1 && 0 FROM FROM
SHOW WARNINGS
SELECT _utf8'a' FROM FROM
SHOW WARNINGS
SELECT 1 && nosuch
SHOW WARNINGS
PREPARE k FROM 'SELECT 1 && 2 FROM FROM'
SHOW WARNINGS
PREPARE k FROM 'SELECT 1 && ?'
SHOW WARNINGS
SET @i = 1
EXECUTE k USING @i
SHOW WARNINGS
# A LIMIT's parameter leaves the types of the others as they are, whether it
# is taken or refused, a derived table's and a UNION's as the statement's own.
# (Once another's type has changed MySQL takes a string, 1.5 or -1 there too;
# Kvasir goes on refusing them, so none is recorded after that.)
SET @s = '12x', @i = 5, @d = 1.5, @m = -1, @t = '3', @n = NULL
PREPARE k FROM 'SELECT x + ? AS y FROM (SELECT 1 AS x LIMIT ?) AS q LIMIT ?'
EXECUTE k USING @s, @i, @i
SHOW WARNINGS
EXECUTE k USING @d, @t, @i
EXECUTE k USING @d, @i, @d
EXECUTE k USING @d, @m, @i
EXECUTE k USING @s, @i, @i
SHOW WARNINGS
EXECUTE k USING @d, @i, @i
EXECUTE k USING @s, @i, @i
EXECUTE k USING @d, @i, @n
PREPARE k FROM 'SELECT 1 AS a UNION ALL SELECT ? LIMIT ?'
EXECUTE k USING @i, @t
EXECUTE k USING @i, @i
# A parameter beside an integer column is an integer whichever table of a join,
# or derived table, the column is of.
CREATE DATABASE kv_inf
USE kv_inf
CREATE TABLE inf_a (i INT, s VARCHAR(9))
CREATE TABLE inf_b (j BIGINT, w VARCHAR(9))
INSERT INTO inf_a VALUES (1, '1')
INSERT INTO inf_b VALUES (1, '1')
PREPARE k FROM 'SELECT inf_a.i + ? AS y FROM inf_a JOIN inf_b'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT j + ? AS y FROM inf_a, inf_b'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT w + ? AS y FROM inf_a, inf_b'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT y + ? AS y FROM (SELECT i + 1 AS y FROM inf_a) q'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT q.i + ? AS y FROM (SELECT * FROM inf_a) q'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT y + ? AS y FROM (SELECT s AS y FROM inf_a) q'
EXECUTE k USING @s
SHOW WARNINGS
PREPARE k FROM 'SELECT y + ? AS y FROM (SELECT 1 AS y UNION SELECT 2) q'
EXECUTE k USING @s
SHOW WARNINGS
USE information_schema
DROP DATABASE kv_inf
PREPARE k FROM @@x
EXECUTE k USING @i, @@global.x
DEALLOCATE PREPARE k
# A parameter takes the type of the first known operand beside it.
CREATE DATABASE kv_param
USE kv_param
CREATE TABLE t (i INT PRIMARY KEY, bu BIGINT UNSIGNED, d DECIMAL(10,2), r DOUBLE, s VARCHAR(20), b VARBINARY(20), dt DATE, dm DATETIME, tm TIME)
INSERT INTO t VALUES (1, 5, 1.50, 1.5, '1.5x', '1.5x', '2026-01-02', '2026-01-02 03:04:05', '03:04:05'), (2, 7, 2.25, 2.25, 'abc', 'abc', '2026-02-03', '2026-02-03 00:00:00', '10:00:00')
SET @t = '1.5x', @one = 1, @five = 5, @dec = 1.5, @x = 'x', @day = '2026-01-02', @moment = '2026-01-02 03:04:05', @clock = '03:04:05.5', @none = NULL
PREPARE p FROM 'SELECT i, d + ? FROM t ORDER BY i'
EXECUTE p USING @t
SHOW WARNINGS
EXECUTE p USING @one
EXECUTE p USING @none
PREPARE p FROM 'SELECT i FROM t WHERE i = 1 AND d = ?'
EXECUTE p USING @t
SHOW WARNINGS
EXECUTE p USING @dec
PREPARE p FROM 'SELECT i, r + ? FROM t ORDER BY i'
EXECUTE p USING @t
SHOW WARNINGS
PREPARE p FROM 'SELECT i FROM t WHERE s = ?'
EXECUTE p USING @t
EXECUTE p USING @dec
PREPARE p FROM 'SELECT i FROM t WHERE (? + ?) = d'
EXECUTE p USING @one, @t
PREPARE p FROM 'SELECT i FROM t WHERE ? IN (i, d) ORDER BY i'
EXECUTE p USING @t
SHOW WARNINGS
PREPARE p FROM 'SELECT i FROM t WHERE ? BETWEEN d AND i + 1 ORDER BY i'
EXECUTE p USING @t
PREPARE p FROM 'SELECT i, COALESCE(?, d), IFNULL(?, i) FROM t ORDER BY i'
EXECUTE p USING @t, @one
SHOW WARNINGS
EXECUTE p USING @none, @none
PREPARE p FROM 'SELECT i FROM t WHERE dt = ?'
EXECUTE p USING @day
EXECUTE p USING @moment
EXECUTE p USING @none
PREPARE p FROM 'SELECT i FROM t WHERE dm = ?'
EXECUTE p USING @moment
EXECUTE p USING @day
PREPARE p FROM 'SELECT i FROM t WHERE tm < ? ORDER BY i'
EXECUTE p USING @clock
PREPARE p FROM 'SELECT i FROM t WHERE bu = ?'
EXECUTE p USING @five
PREPARE p FROM 'SELECT COUNT(*) FROM t WHERE i IN (SELECT i FROM t WHERE d > ?)'
EXECUTE p USING @t
PREPARE p FROM 'SELECT i FROM t WHERE ? = (SELECT MIN(d) FROM t) ORDER BY i'
EXECUTE p USING @t
PREPARE p FROM 'SELECT x.i FROM t x JOIN t y ON x.i = y.i AND y.d = ?'
EXECUTE p USING @t
PREPARE p FROM 'SELECT i, SUM(d) FROM t GROUP BY i HAVING SUM(d) > ? ORDER BY i'
EXECUTE p USING @t
PREPARE p FROM 'SELECT i FROM t WHERE ? ORDER BY i'
EXECUTE p USING @t
SHOW WARNINGS
PREPARE p FROM 'SELECT i FROM t WHERE bu > ? ORDER BY i LIMIT ?'
EXECUTE p USING @one, @one
PREPARE p FROM 'UPDATE t SET d = ? WHERE d = ?'
EXECUTE p USING @five, @dec
SELECT ROW_COUNT()
SELECT i, d FROM t ORDER BY i
PREPARE p FROM 'INSERT INTO t (i, d, dt) VALUES (?, ? + 1, ?) ON DUPLICATE KEY UPDATE d = d + ?'
EXECUTE p USING @five, @one, @day, @one
EXECUTE p USING @five, @one, @day, @dec
SELECT i, d, dt FROM t ORDER BY i
PREPARE p FROM 'DELETE FROM t WHERE dt = ? AND i > ?'
EXECUTE p USING @day, @one
SELECT i FROM t ORDER BY i
PREPARE p FROM 'UPDATE t SET nope = ?'
PREPARE p FROM 'DELETE FROM nope WHERE i = ?'
DEALLOCATE PREPARE p
DROP DATABASE kv_param
CREATE DATABASE kv_flow;
USE kv_flow;
CREATE TABLE n (i INT, d DECIMAL(10,2), r DOUBLE, s VARCHAR(5), dt DATE, dm DATETIME(3), ts TIMESTAMP NULL, tm TIME(1), y YEAR);
INSERT INTO n VALUES (7, 1.5, 1.5, 'x', '2026-01-02', '2026-01-02 03:04:05.5', '2026-01-02 03:04:05', '03:04:05.5', 2026);
SELECT IFNULL(dt, dt) a, IFNULL(dt, dm) b, IFNULL(dm, dt) c, IFNULL(dm, ts) d, IFNULL(ts, ts) e, IFNULL(tm, tm) f FROM n;
SELECT IFNULL(dt, ts) a, IFNULL(ts, dt) b, IFNULL(dt, NULL) c, IFNULL(dt, i) d, IFNULL(dt, d) e, IFNULL(dm, r) f, IFNULL(dt, s) g FROM n;
SELECT IFNULL(tm, i) a, IF(0, dt, dm) b, CASE WHEN 0 THEN dt ELSE dm END c, COALESCE(NULL, dt, dm) d, IFNULL(i, dt) e FROM n;
SELECT IFNULL(dt, dt) + 0 a, CASE i WHEN 7 THEN dt END b, IF(1, tm, NULL) c FROM n;
INSERT INTO n (i, d, r) VALUES (1, 9, 9), (3, 1, 2);
SET @t = '1.5';
PREPARE p FROM 'SELECT i, ? IN (i, d) a, ? IN (d, i) b, ? IN (i, r) c, ? NOT IN (i, d) e, ? BETWEEN i AND d f, ? BETWEEN d AND i g FROM n ORDER BY i';
EXECUTE p USING @t, @t, @t, @t, @t, @t;
PREPARE p FROM 'SELECT i, CASE ? WHEN i THEN 1 WHEN d THEN 2 END a, i = ? b, d IN (i, ?) c FROM n ORDER BY i';
EXECUTE p USING @t, @t, @t;
PREPARE p FROM 'SELECT i, ? BETWEEN i AND 1.2 a, ? BETWEEN i AND r b, ? BETWEEN 1.2 AND i c FROM n ORDER BY i';
EXECUTE p USING @t, @t, @t;
DROP DATABASE kv_flow;
DEALLOCATE PREPARE p;
CREATE DATABASE kv_told;
USE kv_told;
CREATE TABLE m (i INT, dt DATE, dm DATETIME(3), e DATE NOT NULL);
INSERT INTO m VALUES (7, '2026-01-02', '2026-01-02 03:04:05.5', '2026-01-05'), (8, '2026-01-03', NULL, '2026-01-05');
SELECT NULLIF(dt, e) a, NULLIF(dm, dt) b, IFNULL(dt, e) c FROM m ORDER BY i;
SELECT IFNULL(DATE '2026-01-02', DATE '2026-01-03') a, IF(1, TIME '01:02:03', NULL) b;
SELECT DISTINCT IFNULL(dt, e) a, NULLIF(dt, e) b FROM m;
SELECT IFNULL(dt, e) a, NULLIF(dt, e) b FROM m GROUP BY dt, e ORDER BY dt;
SELECT IFNULL(MAX(dt), MAX(e)) a, MAX(IFNULL(dt, e)) b FROM m;
SELECT IFNULL(x.dt, y.e) a FROM m x JOIN m y ON x.i = y.i ORDER BY x.i;
SELECT (SELECT IFNULL(dt, e) FROM m WHERE i = 7) a, (SELECT dt FROM m WHERE i = 8) b, (SELECT MAX(dm) FROM m) c;
SELECT (SELECT dt FROM m WHERE i = 7) + 0 a, CONCAT((SELECT dt FROM m WHERE i = 7), 'a') b;
SELECT a, b FROM (SELECT IFNULL(dt, e) a, NULLIF(dt, e) b FROM m) q ORDER BY a;
SELECT a FROM (SELECT DISTINCT IFNULL(dt, e) a FROM m) q ORDER BY a;
SELECT CONCAT(a, 'x') a, IFNULL(a, a) b, a + 0 c FROM (SELECT dt a FROM m) q ORDER BY c;
SELECT CONCAT(IFNULL(dt, e), 'a') a, CAST(IFNULL(dt, e) AS CHAR) b, IFNULL(dt, e) = dt c FROM m ORDER BY i;
SET character_set_results = latin1;
SELECT IFNULL(dt, e) a, NULLIF(dt, e) b FROM m ORDER BY i;
SELECT a FROM (SELECT dt a FROM m) q ORDER BY a;
SET character_set_results = utf8mb4;
SELECT i = 9 AND 1/(i - i) a, i > 1 OR 1/(i - i) b, 0 AND 1/0 c, 1 OR 1/0 d FROM m ORDER BY i;
SHOW WARNINGS;
SELECT NULL AND 1/0 a, NULL OR 1/0 b;
SHOW WARNINGS;
SELECT i FROM m WHERE i = 9 AND (SELECT 1 FROM m n WHERE n.i <> m.i + 50) = 1;
SELECT MAX(dt + INTERVAL 1 DAY) a, MAX(DATE(dm)) b, MIN(dm) c, MAX(CAST(dm AS TIME)) d FROM m;
SELECT MAX(dt) a, MAX(DATE(dm)) b FROM m GROUP BY i ORDER BY a;
SELECT a, b, a + 0 c FROM (SELECT MAX(dt) a, MAX(DATE(dm)) b FROM m) q;
SELECT MAX(a) a, MAX(DATE(b)) b FROM (SELECT dt a, dm b FROM m) q;
SELECT MAX(dt) + 0 a, CONCAT(MAX(dt), 'x') b, NULLIF(MAX(dt), 1) c FROM m;
SELECT CONCAT(a, 'x') a, a + 0 c FROM (SELECT DISTINCT dt a FROM m) q ORDER BY c;
SELECT CONCAT(a, 'x') a, a + 0 c FROM (SELECT i a FROM m) q ORDER BY c;
SELECT DISTINCT CONCAT(a, 'x') a, a + 0 c FROM (SELECT i a FROM m) q;
DROP DATABASE kv_told;

# INSERT ... SELECT prepared: a parameter is of its column's type, and the
# columns, the count and what is read are checked at the prepare.
CREATE DATABASE kv_insel;
USE kv_insel;
CREATE TABLE n (i INT, d DECIMAL(5,2), s VARCHAR(5), dt DATE, k INT UNIQUE);
CREATE TABLE m (i INT, d DECIMAL(5,2), s VARCHAR(5), dt DATE);
INSERT INTO m VALUES (1, 1.5, 'a', '2026-01-02'), (2, 2.5, 'b', '2026-01-03');
SET @one = 1, @t = '1', @h = '1.5', @x = '7x', @w = '2026-01-02 03:04:05', @null = NULL, @long = 'abcdefg', @r = 2.5e0, @day = 20260506;
PREPARE p FROM 'INSERT INTO n (i, d, s, dt) SELECT ?, ?, ?, ?';
EXECUTE p USING @one, @h, @one, @w;
SHOW WARNINGS;
EXECUTE p USING @h, @one, @r, @day;
SHOW WARNINGS;
EXECUTE p USING @null, @null, @null, @null;
EXECUTE p USING @x, @one, @one, @w;
SHOW WARNINGS;
EXECUTE p USING @one, @x, @one, @w;
EXECUTE p USING @one, @one, @long, @w;
EXECUTE p USING @one, @one, @one, @x;
SELECT * FROM n;
DELETE FROM n;
PREPARE p FROM 'INSERT INTO n (i, s) SELECT i + ?, ? FROM m WHERE d > ? LIMIT ?';
EXECUTE p USING @one, @one, @h, @one;
SELECT ROW_COUNT();
EXECUTE p USING @t, @h, @one, @one;
EXECUTE p USING @one, @long, @h, @one;
PREPARE p FROM 'INSERT INTO n (i, d) SELECT ?, -? UNION SELECT ?, ? + ?';
EXECUTE p USING @h, @h, @one, @h, @one;
SHOW WARNINGS;
PREPARE p FROM 'INSERT IGNORE INTO n (i) SELECT ? FROM m WHERE i IN (?, ?)';
EXECUTE p USING @x, @one, @t;
SHOW WARNINGS;
PREPARE p FROM 'INSERT INTO n SELECT ?, ?, ?, ?, ? UNION ALL SELECT m.*, i + ? FROM m';
SET @d = '2026-05-06', @hundred = 100;
EXECUTE p USING @one, @one, @one, @d, @hundred, @hundred;
SELECT ROW_COUNT();
PREPARE p FROM 'INSERT INTO n (k, s) SELECT i + ?, ? FROM m ON DUPLICATE KEY UPDATE s = CONCAT(n.s, ?)';
EXECUTE p USING @hundred, @one, @t;
SELECT ROW_COUNT();
PREPARE p FROM 'REPLACE INTO n (k, dt) SELECT ?, ?';
EXECUTE p USING @hundred, @w;
SHOW WARNINGS;
SELECT * FROM n ORDER BY k, i, d;
# Text in a parameter its numeric type cannot take whole: the column's to take
# or refuse, a set operation's as a DECIMAL.
CREATE TABLE w (i INT, b VARCHAR(9));
SET @a = '1.0', @b = '1.6', @e = 'é';
PREPARE p FROM 'INSERT INTO w (b) SELECT ? FROM m ORDER BY 1';
EXECUTE p USING @r;
EXECUTE p USING @a;
PREPARE p FROM 'INSERT INTO w (i) SELECT ? FROM m JOIN (SELECT 1) j';
EXECUTE p USING @b;
EXECUTE p USING @x;
EXECUTE p USING @e;
PREPARE p FROM 'INSERT INTO w (i) SELECT ? FROM m GROUP BY i';
EXECUTE p USING @b;
EXECUTE p USING @x;
PREPARE p FROM 'INSERT INTO w (i) SELECT DISTINCT ? FROM m';
EXECUTE p USING @b;
EXECUTE p USING @x;
PREPARE p FROM 'INSERT INTO w (i) SELECT ? UNION SELECT 1';
EXECUTE p USING @a;
EXECUTE p USING @b;
EXECUTE p USING @x;
PREPARE p FROM 'INSERT INTO w (b) SELECT ? UNION SELECT ?';
EXECUTE p USING @one, @one;
EXECUTE p USING @a, @one;
SELECT * FROM w ORDER BY i, b;
DELETE FROM w;
SET @h = 1.5, @g = 'abc é\tz';
PREPARE p FROM 'INSERT INTO w (i) VALUES (?)';
EXECUTE p USING @e;
EXECUTE p USING @g;
PREPARE p FROM 'INSERT IGNORE INTO w (i) VALUES (?)';
EXECUTE p USING @g;
SHOW WARNINGS;
PREPARE p FROM 'UPDATE w SET i = ?';
EXECUTE p USING @g;
INSERT INTO w (i) VALUES ('é');
INSERT INTO w (i) VALUES (@e);
PREPARE p FROM 'INSERT INTO w (b) SELECT ? UNION SELECT 1 FROM m WHERE i < 0';
EXECUTE p USING @one;
EXECUTE p USING @a;
SELECT * FROM w ORDER BY i, b;
PREPARE p FROM 'SELECT ? UNION SELECT ?';
EXECUTE p USING @one, @one;
EXECUTE p USING @a, @one;
EXECUTE p USING @h, @one;
SELECT @h UNION ALL SELECT 1;
SELECT @h UNION ALL SELECT @h;
SELECT u.x FROM (SELECT @h x UNION SELECT 2) u;
DROP TABLE w;
INSERT INTO n (dt) SELECT CAST(@w AS DATETIME(6));
SHOW WARNINGS;
INSERT INTO n (dt) VALUES (TIMESTAMP'2026-01-02 03:04:05.5');
SHOW WARNINGS;
INSERT INTO n (dt) VALUES ('2026-01-02 03:04:05.5');
SHOW WARNINGS;
PREPARE p FROM 'INSERT INTO n (i, d) SELECT ?';
PREPARE p FROM 'INSERT INTO n (i, nope) SELECT ?, ?';
PREPARE p FROM 'INSERT INTO n (i, i) SELECT ?, ?';
PREPARE p FROM 'INSERT INTO n (i) SELECT nope FROM m WHERE i = ?';
PREPARE p FROM 'INSERT INTO n (i) SELECT i FROM nope WHERE i = ?';
PREPARE p FROM 'INSERT INTO nope (i) SELECT i FROM m WHERE i = ?';
PREPARE p FROM 'INSERT INTO n (i) SELECT i, COUNT(*) FROM m WHERE i = ?';
PREPARE p FROM 'INSERT INTO n (i) SELECT i FROM m ON DUPLICATE KEY UPDATE nope = ?';
PREPARE p FROM 'INSERT INTO n (i) SELECT i FROM m ON DUPLICATE KEY UPDATE i = nope + ?';
PREPARE p FROM 'INSERT INTO n (i, d) VALUES (?)';
PREPARE p FROM 'INSERT INTO n (i, nope) VALUES (?, ?)';
PREPARE p FROM 'INSERT INTO n (i, i) VALUES (?, ?)';
PREPARE p FROM 'INSERT INTO n (i) VALUES (?) ON DUPLICATE KEY UPDATE nope = ?';
DROP DATABASE kv_insel;
CREATE DATABASE kv_float;
USE kv_float;
CREATE TABLE f (i INT PRIMARY KEY, f FLOAT, z FLOAT ZEROFILL, m FLOAT(10,2));
INSERT INTO f VALUES (1,0.1,0.1,0.1),(2,16777217,16777217,123.456),(3,1234567.8,1234567.8,1234.5),(4,NULL,NULL,NULL);
SELECT * FROM f;
CREATE TABLE g (i INT PRIMARY KEY, v VARCHAR(30), d DOUBLE, n DECIMAL(20,10), b BIGINT, f FLOAT);
INSERT INTO g SELECT i, f, f, f, f, f FROM f;
INSERT INTO g SELECT i + 10, m, m, m, m, m FROM f;
INSERT INTO g SELECT i + 20, z, z, z, z, z FROM f;
INSERT INTO g SELECT i + 30, e, e, e, e, e FROM (SELECT DISTINCT i, f AS e FROM f) AS a;
INSERT INTO g SELECT i + 40, COALESCE(f, 1), MAX(f), MAX(f), MAX(f), MAX(f) FROM f GROUP BY i, f;
INSERT INTO g SELECT a.i + 50, a.f, b.f, b.m, a.f, b.f FROM f AS a JOIN f AS b ON a.i = b.i;
INSERT INTO g SELECT i + 60, f, f, f, f, f FROM f WHERE i < 3 UNION ALL SELECT i + 60, f, f, f, f, f FROM f WHERE i = 3;
SELECT * FROM g ORDER BY i;
SELECT i, f + 0e0 FROM g ORDER BY i;
SELECT m FROM f UNION ALL SELECT f FROM f;
SELECT f, z FROM f UNION SELECT 2, 3;
SELECT f FROM f UNION ALL SELECT 'x';
SELECT f FROM f WHERE i = 2 UNION ALL SELECT 16777216e0;
SELECT COUNT(*) FROM (SELECT f FROM f WHERE i < 4 UNION SELECT 16777216 UNION SELECT 16777200) AS u;
SELECT f, z, m FROM (SELECT DISTINCT f, z, m FROM f) AS a;
SELECT i FROM f WHERE f IN (SELECT f FROM f WHERE i > 1);
SELECT i FROM f WHERE f = (SELECT f FROM f WHERE i = 2);
SELECT (SELECT f FROM f WHERE i = 2), (SELECT f FROM f WHERE i = 2) + 0, (SELECT MAX(f) FROM f);
PREPARE p FROM 'SELECT f, z, m FROM f WHERE i < ?';
SET @three = 3;
EXECUTE p USING @three;
DROP DATABASE kv_float;
CREATE DATABASE kv_upsel;
USE kv_upsel;
CREATE TABLE n (i INT PRIMARY KEY, v INT, s VARCHAR(20));
CREATE TABLE m (k INT, w INT, s VARCHAR(20), g INT, fl FLOAT);
CREATE TABLE o (k INT, x VARCHAR(20), w INT);
INSERT INTO m VALUES (1,10,'a',1,0.1),(2,11,'b',1,0.2),(3,12,'c',2,0.3);
INSERT INTO o VALUES (1,'x1',100),(3,'x3',300);
INSERT INTO n VALUES (1,0,'n1'),(2,0,'n2');
INSERT INTO n (i, v) SELECT k, 5 FROM m ON DUPLICATE KEY UPDATE v = n.v + w, s = m.s;
SELECT ROW_COUNT();
SELECT * FROM n ORDER BY i;
INSERT INTO n (i, v) SELECT k, 5 FROM m ON DUPLICATE KEY UPDATE v = kv_upsel.m.w * 2, s = CONCAT(n.s, '-', m.s);
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m ORDER BY w DESC LIMIT 2 ON DUPLICATE KEY UPDATE v = w + 1000;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m ON DUPLICATE KEY UPDATE s = s;
INSERT INTO n (i) SELECT DISTINCT k FROM m ON DUPLICATE KEY UPDATE s = s;
INSERT INTO n (i) SELECT k FROM m ON DUPLICATE KEY UPDATE w = 5;
INSERT INTO n (i) SELECT k FROM m ON DUPLICATE KEY UPDATE m.s = 5;
INSERT INTO n (i) SELECT k AS q FROM m ON DUPLICATE KEY UPDATE v = q;
INSERT INTO n (i) SELECT k FROM m ON DUPLICATE KEY UPDATE v = nope;
INSERT INTO n (i) SELECT k FROM m WHERE nada = 1 ON DUPLICATE KEY UPDATE v = nope;
INSERT INTO n (i) SELECT k, w FROM m ON DUPLICATE KEY UPDATE v = nope;
INSERT INTO n (i) SELECT m.k FROM m JOIN o ON m.k = o.k ON DUPLICATE KEY UPDATE v = o.w, s = x;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT m.k FROM m JOIN o ON m.k = o.k ON DUPLICATE KEY UPDATE v = w;
INSERT INTO n (i) SELECT m.k FROM m LEFT JOIN o ON m.k = o.k ON DUPLICATE KEY UPDATE v = o.w, s = IFNULL(x, 'none');
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m JOIN o USING (k) ON DUPLICATE KEY UPDATE v = k;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT d.k FROM (SELECT k, SUM(w) AS t FROM m GROUP BY k) AS d ON DUPLICATE KEY UPDATE v = t + 1;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m ON DUPLICATE KEY UPDATE v = (SELECT MAX(o.w) FROM o WHERE o.k = m.k);
SELECT * FROM n ORDER BY i;
INSERT INTO n (i, v) SELECT i, v FROM n AS b ON DUPLICATE KEY UPDATE v = b.i + n.i;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i, v) SELECT k, 7 FROM m ON DUPLICATE KEY UPDATE v = VALUES(v) + m.w;
SHOW WARNINGS;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT DISTINCT g FROM m ON DUPLICATE KEY UPDATE v = w;
SELECT ROW_COUNT();
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m HAVING k > 1 ON DUPLICATE KEY UPDATE v = w + 1;
SELECT * FROM n ORDER BY i;
INSERT INTO n (i) SELECT k FROM m GROUP BY k ON DUPLICATE KEY UPDATE v = w;
INSERT INTO n (i) SELECT k FROM m GROUP BY k ON DUPLICATE KEY UPDATE v = m.k;
INSERT INTO n (i) SELECT k FROM m GROUP BY k ON DUPLICATE KEY UPDATE s = s;
INSERT INTO n (i) SELECT MAX(k) FROM m ON DUPLICATE KEY UPDATE v = w;
INSERT INTO n (i) SELECT k FROM m UNION SELECT 1 ON DUPLICATE KEY UPDATE v = w;
INSERT INTO n (i) SELECT k FROM m UNION ALL SELECT 1 ON DUPLICATE KEY UPDATE s = s;
INSERT INTO n (i) SELECT 1 ON DUPLICATE KEY UPDATE v = v + 1;
SELECT * FROM n ORDER BY i;
CREATE TABLE r (i INT PRIMARY KEY, d DOUBLE);
INSERT INTO r VALUES (1, 0);
INSERT INTO r (i) SELECT k FROM m WHERE k = 1 ON DUPLICATE KEY UPDATE d = fl;
SELECT * FROM r;
INSERT INTO r (i) SELECT k FROM m WHERE k = 1 ON DUPLICATE KEY UPDATE d = s;
INSERT IGNORE INTO r (i) SELECT k FROM m WHERE k = 1 ON DUPLICATE KEY UPDATE d = s;
SHOW WARNINGS;
PREPARE p FROM 'INSERT INTO n (i) SELECT k FROM m WHERE k < ? ON DUPLICATE KEY UPDATE v = w + ?';
SET @a = 3, @b = 500;
EXECUTE p USING @a, @b;
SELECT * FROM n ORDER BY i;
PREPARE p FROM 'INSERT INTO n (i) SELECT k FROM m WHERE k < ? ON DUPLICATE KEY UPDATE s = s';
PREPARE p FROM 'INSERT INTO n (i) SELECT k FROM m WHERE k < ? ON DUPLICATE KEY UPDATE v = nope';
CREATE TABLE bs (a INT, b INT);
INSERT INTO bs VALUES (1,10),(2,20),(3,30);
CREATE TABLE bd (id INT PRIMARY KEY, v INT);
INSERT INTO bd VALUES (1,0),(2,0),(3,0);
INSERT INTO bd (id) (SELECT a FROM bs) ORDER BY a DESC LIMIT 1 ON DUPLICATE KEY UPDATE v = b;
SELECT * FROM bd ORDER BY id;
UPDATE bd SET v = 0;
INSERT INTO bd (id) ((SELECT a FROM bs ORDER BY a DESC LIMIT 2) ORDER BY a LIMIT 1) ON DUPLICATE KEY UPDATE v = b;
SELECT * FROM bd ORDER BY id;
UPDATE bd SET v = 0;
INSERT INTO bd (id) (SELECT a FROM bs) ON DUPLICATE KEY UPDATE v = b;
SELECT * FROM bd ORDER BY id;
DROP DATABASE kv_upsel;
CREATE DATABASE kv_settx
CREATE TABLE kv_settx.t (a INT PRIMARY KEY)
INSERT INTO kv_settx.t VALUES (1), (2)
SET TRANSACTION
SET TRANSACTION READ
SET TRANSACTION READ ONLY, READ WRITE
SET TRANSACTION ISOLATION LEVEL SERIALIZABLE, ISOLATION LEVEL SERIALIZABLE
SET TRANSACTION READ ONLY, ISOLATION LEVEL SERIALIZABLE, READ ONLY
SET TRANSACTION ISOLATION LEVEL READ
SET TRANSACTION ISOLATION LEVEL REPEATABLE
SET TRANSACTION ISOLATION SERIALIZABLE
SET TRANSACTION ISOLATION LEVEL SNAPSHOT
SET TRANSACTION READ ONLY, @a = 1
SET TRANSACTION WITH CONSISTENT SNAPSHOT
SET @a = 1, TRANSACTION READ ONLY
SET transaction = 1
START TRANSACTION READ ONLY, READ WRITE
SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED, READ ONLY
SELECT @@transaction_isolation, @@transaction_read_only
INSERT INTO kv_settx.t VALUES (3)
INSERT INTO kv_settx.nosuch VALUES (3, 4)
CREATE TABLE kv_settx.u (a INT)
DROP TABLE kv_settx.nosuch
CREATE DATABASE kv_settx
DROP DATABASE kv_settx_nosuch
START TRANSACTION READ WRITE
INSERT INTO kv_settx.t VALUES (3)
CREATE TABLE kv_settx.u (a INT)
ROLLBACK
SELECT COUNT(*) FROM kv_settx.t
SET LOCAL TRANSACTION READ WRITE, ISOLATION LEVEL REPEATABLE READ
SELECT @@transaction_isolation, @@transaction_read_only
SET @@session.transaction_isolation = 2
SET transaction_isolation = 3
SELECT @@transaction_isolation
SET transaction_isolation = 4
SET transaction_isolation = -1
SET transaction_isolation = 1.5
SET transaction_isolation = NULL
SET transaction_isolation = DEFAULT
SET TRANSACTION READ ONLY
SELECT @@transaction_read_only
INSERT INTO kv_settx.t VALUES (4)
UPDATE kv_settx.t SET a = 9
DELETE FROM kv_settx.t
SELECT COUNT(*) FROM kv_settx.t FOR UPDATE
SELECT 1 FOR UPDATE
SELECT COUNT(*) FROM kv_settx.t FOR SHARE
INSERT INTO kv_settx.t VALUES (4)
SET @@transaction_read_only = 1
SELECT (SELECT COUNT(*) FROM kv_settx.t)
INSERT INTO kv_settx.t VALUES (5)
SET @@transaction_read_only = 1
SET @x = (SELECT COUNT(*) FROM kv_settx.t)
INSERT INTO kv_settx.t VALUES (6)
SET TRANSACTION READ ONLY
SET SESSION transaction_read_only = 0
INSERT INTO kv_settx.t VALUES (7)
SET TRANSACTION READ ONLY
COMMIT
INSERT INTO kv_settx.t VALUES (8)
BEGIN
SET TRANSACTION READ ONLY
SET @@transaction_isolation = 'SERIALIZABLE'
SET @@transaction_isolation = 'nope'
SET @settx = 5, @@transaction_read_only = 1
SELECT @settx
SET SESSION TRANSACTION READ ONLY
INSERT INTO kv_settx.t VALUES (10)
COMMIT
INSERT INTO kv_settx.t VALUES (11)
SET SESSION TRANSACTION READ WRITE
START TRANSACTION READ ONLY
INSERT INTO kv_settx.t SELECT 12
REPLACE INTO kv_settx.t VALUES (1)
DELETE t FROM kv_settx.t JOIN kv_settx.nosuch
UPDATE kv_settx.t, kv_settx.nosuch SET t.a = 1
SELECT * FROM kv_settx.nosuch FOR UPDATE
SELECT (SELECT a FROM kv_settx.t WHERE a = 1 FOR UPDATE)
SELECT * FROM (SELECT * FROM kv_settx.t FOR UPDATE) AS d
PREPARE settx FROM 'INSERT INTO kv_settx.t VALUES (?)'
PREPARE settx FROM 'CREATE TABLE kv_settx.v (a INT)'
EXECUTE settx
INSERT INTO kv_settx.t VALUES (13)
DEALLOCATE PREPARE settx
SELECT * FROM kv_settx.t ORDER BY a
DROP DATABASE kv_settx
SET @left_a = 1, @left_b = (SELECT 1 UNION SELECT 2)
SELECT @left_a, @left_b
SET @@sql_mode = 'nope', @left_c = 1
SELECT @left_c
SET @left_d = 1, @@nosuch_variable = 1
SELECT @left_d
SET @left_e = nosuch
SELECT @left_e
SET @left_f = 5
SET @left_f = 'x', @@sql_mode = 'nope'
SELECT @left_f
SET @left_g = _latin1'x', @left_h = NULL, @left_i = x'41', @left_j = 1.5, @@sql_mode = 'nope'
SELECT @left_g, @left_h, @left_i, @left_j
SET @left_k = (SELECT 1 UNION SELECT 2), @left_l = nosuch
SELECT @left_k
CREATE DATABASE kv_zf
CREATE TABLE kv_zf.z (k INT, i INT(6) ZEROFILL, d DECIMAL(8,2) ZEROFILL, f FLOAT ZEROFILL, g DOUBLE ZEROFILL, b BIGINT ZEROFILL, p FLOAT, m FLOAT(7,3) ZEROFILL, y YEAR, q DOUBLE)
INSERT INTO kv_zf.z VALUES (1, 42, 1.5, 0.1, 0.1, 7, 0.1, 1.5, 2001, 0.1), (1, 43, 2.5, 0.2, 0.2, 8, 0.2, 2.5, 2002, 0.2)
SELECT CONCAT(i), CONCAT(d), CONCAT(f), CONCAT(g), CONCAT(b) FROM kv_zf.z
SELECT CONCAT(p), CONCAT(m), CONCAT(y), CONCAT(q) FROM kv_zf.z
SELECT CAST(i AS CHAR), CAST(f AS CHAR), CAST(p AS CHAR), CAST(m AS CHAR), CAST(q AS CHAR), CONVERT(d, CHAR) FROM kv_zf.z
SELECT CAST(i AS CHAR(3)), CAST(i AS BINARY), CAST(f AS BINARY), CAST(p AS BINARY) FROM kv_zf.z
SELECT CONCAT_WS('-', i, f), REVERSE(f), UPPER(f), LENGTH(f), LEFT(f, 3), REPLACE(f, '0', 'x'), LPAD(f, 3, 'x'), TRIM(f), CHAR_LENGTH(g) FROM kv_zf.z
SELECT INSTR(i, '4'), LOCATE('42', i) FROM kv_zf.z
SELECT HEX(i), HEX(f), STRCMP(i, '000042') FROM kv_zf.z
SELECT i LIKE '0000%', i LIKE '42', d LIKE '1.50', i LIKE 42, f LIKE '0000%' FROM kv_zf.z
SELECT i = '000042', i = '42', i IN ('000042'), CONCAT(i) = i, CONCAT(i) = '42' FROM kv_zf.z
SELECT i FROM kv_zf.z WHERE i LIKE '0%2'
SELECT CONCAT(i + 0), CONCAT(-i), CONCAT(ABS(i)), CONCAT(ROUND(d, 1)), CONCAT(IFNULL(i, 1)), CONCAT(COALESCE(i)) FROM kv_zf.z
SELECT CONCAT(IF(1, i, i)), CONCAT(IF(1, f, f)), CONCAT(IF(1, d, d)), CONCAT(CASE WHEN 1 THEN i END), CONCAT(NULLIF(i, 1)), CONCAT(NULLIF(f, 1)) FROM kv_zf.z
SELECT CONCAT(IF(1, i, 1.5)), CONCAT(IF(0, i, 1.5)), CONCAT(CASE i WHEN 42 THEN i ELSE d END) FROM kv_zf.z
SELECT CONCAT(IF(1, 1, 1.5)), CONCAT(CASE WHEN 1 THEN 1 ELSE 1e0 END), CONCAT(IFNULL(1, 1.5))
SELECT IFNULL(i, 'a'), COALESCE(i, 'a'), IF(1, i, 'a'), CASE WHEN 1 THEN i ELSE 'a' END, NULLIF(i, 'a'), IFNULL(f, 'a') FROM kv_zf.z
SELECT IF(1, i, i), CASE WHEN 1 THEN i END, NULLIF(i, 1), IFNULL(i, 1) FROM kv_zf.z
CREATE TABLE kv_zf.n (t TINYINT, s SMALLINT, e MEDIUMINT, i INT, b BIGINT UNSIGNED, p FLOAT, m FLOAT(7,3), n FLOAT(9,2), x DECIMAL(6,4), q DOUBLE, y YEAR)
INSERT INTO kv_zf.n VALUES (1, 2, 3, 4, 5, 0.1, 1.5, 2.25, 0.5, 0.1, 0), (NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL)
SELECT IF(1, p, 1), IFNULL(p, 1), COALESCE(p, NULL), CASE WHEN 1 THEN p ELSE 1 END, NULLIF(p, 1) FROM kv_zf.n
SELECT IF(1, p, t), IF(1, p, s), IF(1, p, e), IF(1, p, b), IF(1, p, p), IF(1, p, y) FROM kv_zf.n
SELECT IF(1, p, i), IF(1, p, x), IF(1, p, 1.5), IF(1, p, q), IF(1, p, 1e0) FROM kv_zf.n
SELECT IF(1, m, m), IF(1, m, 1), IF(1, m, t), IF(1, m, b), IF(1, m, n), IF(0, m, n), IF(1, m, p) FROM kv_zf.n
SELECT IF(0, p, 16777217), IF(0, p, b), IFNULL(p, 1) + 0, IF(1, p, 1) + 0, IFNULL(p, 1) = p FROM kv_zf.n
SELECT CONCAT(IFNULL(p, 1)), CONCAT(IF(1, p, 1)), CONCAT(IF(1, q, q)), CONCAT(COALESCE(p, p)), CONCAT(NULLIF(p, 1)) FROM kv_zf.n
SELECT IFNULL(y, 1), CONCAT(IFNULL(y, 1)), CONCAT(NULLIF(y, 1)), CONCAT(y), y FROM kv_zf.n
SELECT IFNULL(y, y), IFNULL(y, t), IFNULL(y, i), IFNULL(y, b), IFNULL(y, x), COALESCE(y, NULL), IF(1, y, 1) FROM kv_zf.n
SELECT ABS(i), (SELECT i FROM kv_zf.z WHERE i = 42) FROM kv_zf.z
SELECT ABS(y), SIGN(y), FLOOR(y), CEILING(y), ROUND(y), ROUND(y, 1), ROUND(y, -1), TRUNCATE(y, 1), TRUNCATE(y, -2), -y, y + 1 FROM kv_zf.z
SELECT i COLLATE utf8mb4_bin, IF(1, i, i) COLLATE utf8mb4_bin, IF(1, i, 1) LIKE '000042', p COLLATE utf8mb4_bin FROM kv_zf.z
SELECT CONCAT(MAX(i)), CONCAT(MIN(d)), CONCAT(MAX(f)), CONCAT(MAX(g)), CONCAT(MAX(b)) FROM kv_zf.z
SELECT CONCAT(MAX(i)), CONCAT(MIN(d)), CONCAT(MAX(f)), CONCAT(MAX(g)), CONCAT(MAX(b)) FROM kv_zf.z GROUP BY k
SELECT CONCAT(SUM(i)), CONCAT(AVG(i)) FROM kv_zf.z
SELECT CONCAT(f), COUNT(*) FROM kv_zf.z GROUP BY f ORDER BY f
SELECT MAX(i), MAX(d), MAX(f) FROM kv_zf.z
SELECT CONCAT(x.i), CONCAT(x.f) FROM (SELECT i, f FROM kv_zf.z) AS x
SELECT CONCAT((SELECT i FROM kv_zf.z WHERE i = 42)), CONCAT((SELECT f FROM kv_zf.z WHERE i = 42))
SET @zf = (SELECT i FROM kv_zf.z WHERE i = 42), @zk = (SELECT k FROM kv_zf.z WHERE i = 42), @zp = (SELECT p FROM kv_zf.z WHERE i = 42), @zy = (SELECT y FROM kv_zf.z WHERE i = 42)
SELECT @zf, CONCAT(@zf), @zk, @zp, @zy
CREATE TABLE kv_zf.c (k INT AUTO_INCREMENT PRIMARY KEY, v VARCHAR(30), c CHAR(30), t TEXT, b VARBINARY(30), l BLOB)
INSERT INTO kv_zf.c (v, c, t, b, l) SELECT i, i, i, i, i FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, c, t, b, l) SELECT d, d, d, d, d FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, c, t, b, l) SELECT f, f, f, f, f FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, c, t, b, l) SELECT m, m, m, m, m FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, c, t, b, l) SELECT b, b, b, b, b FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, t) SELECT p, p FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, t) SELECT MAX(i), MAX(i) FROM kv_zf.z
INSERT INTO kv_zf.c (v, t) SELECT IF(1, i, i), IF(1, i, i) FROM kv_zf.z WHERE i = 42
INSERT INTO kv_zf.c (v, t) SELECT x.i, x.i FROM (SELECT i FROM kv_zf.z) AS x WHERE x.i = 42
SELECT * FROM kv_zf.c ORDER BY k
CREATE TABLE kv_zf.w (i INT(6) ZEROFILL, v VARCHAR(30), t TEXT)
INSERT INTO kv_zf.w (i) VALUES (42)
UPDATE kv_zf.w SET t = i, v = CONCAT(i)
SELECT * FROM kv_zf.w
DROP DATABASE kv_zf
CREATE DATABASE kv_tt
CREATE TABLE kv_tt.n (k INT AUTO_INCREMENT PRIMARY KEY, i INT, UNIQUE KEY (i)) AUTO_INCREMENT = 50 COMMENT 'kept'
INSERT INTO kv_tt.n (i) VALUES (1), (2)
TRUNCATE TABLE kv_tt.n
SELECT ROW_COUNT()
SELECT COUNT(*) FROM kv_tt.n
SHOW CREATE TABLE kv_tt.n
INSERT INTO kv_tt.n (i) VALUES (2)
SELECT * FROM kv_tt.n
truncate kv_tt.n
SELECT * FROM kv_tt.n
TRUNCATE kv_tt.nope
TRUNCATE kv_nodb.n
TRUNCATE kv_tt.n, kv_tt.n
TRUNCATE kv_tt.n WHERE i = 1
TRUNCATE TABLE IF EXISTS kv_tt.n
TRUNCATE
TRUNCATE TABLE
SELECT 1 AS truncate
CREATE TABLE kv_tt.truncate (truncate INT)
INSERT INTO kv_tt.truncate VALUES (1)
TRUNCATE kv_tt.truncate
SELECT truncate FROM kv_tt.truncate
START TRANSACTION
INSERT INTO kv_tt.truncate VALUES (5)
TRUNCATE kv_tt.n
ROLLBACK
SELECT * FROM kv_tt.truncate
START TRANSACTION READ ONLY
TRUNCATE kv_tt.truncate
ROLLBACK
SELECT * FROM kv_tt.truncate
PREPARE kv_tt_p FROM 'TRUNCATE TABLE kv_tt.truncate'
EXECUTE kv_tt_p
DEALLOCATE PREPARE kv_tt_p
SELECT COUNT(*) FROM kv_tt.truncate
DROP DATABASE kv_tt
CREATE DATABASE kv_u8
CREATE TABLE kv_u8.a (c VARCHAR(5)) CHARSET utf8
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.a
CREATE TABLE kv_u8.b (c VARCHAR(5) CHARACTER SET UTF8, i INT(5), d CHAR(3) CHARSET utf8 COLLATE utf8_bin, e TEXT, n NATIONAL VARCHAR(5), p VARCHAR(5) BINARY) DEFAULT CHARACTER SET = 'utf8' COLLATE = utf8_general_ci
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.b
SELECT COLUMN_NAME, CHARACTER_SET_NAME, COLLATION_NAME, COLUMN_TYPE FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = 'kv_u8' ORDER BY TABLE_NAME, ORDINAL_POSITION
INSERT INTO kv_u8.b (c, d) VALUES ('é', 'É')
SELECT c, d, HEX(c) FROM kv_u8.b
CREATE TABLE IF NOT EXISTS kv_u8.a (c VARCHAR(5) CHARSET utf8) CHARSET utf8mb3
SHOW WARNINGS
CREATE TABLE kv_u8.a (c VARCHAR(5) CHARSET utf8) CHARSET utf8mb3
SHOW WARNINGS
CREATE TABLE kv_u8.a (c VARCHAR(5) CHARSET nope)
CREATE TABLE kv_u8.c (c VARCHAR(5) CHARSET utf8mb3 COLLATE utf8mb3_bin NOT NULL)
SHOW WARNINGS
CREATE TABLE kv_u8.d (c VARCHAR(5) CHARSET utf8 BINARY, d NCHAR(3) BINARY)
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.d
CREATE TABLE kv_u8.e (c VARCHAR(5) CHARSET utf8) CHARSET nope
SHOW WARNINGS
CREATE TABLE kv_u8.e (c VARCHAR(5) CHARSET utf8 COLLATE utf8mb4_bin) CHARSET utf8mb3
SHOW WARNINGS
CREATE TABLE kv_u8.e (c VARCHAR(5)) CHARSET utf8 COLLATE utf8mb4_bin
SHOW WARNINGS
CREATE TABLE kv_u8.e (c VARCHAR(5)) COLLATE utf8_bin CHARSET utf8
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.e
CREATE TABLE kv_u8.f (c VARCHAR(5)) CHARSET utf8 CHARSET utf8mb3
SHOW WARNINGS
CREATE TABLE kv_u8.g (c VARCHAR(5)) CHARSET utf8 CHARSET latin1
SHOW WARNINGS
CREATE TABLE kv_u8.g (c VARCHAR(5) COLLATE utf8_nope)
CREATE TABLE kv_u8.g (c VARCHAR(5)) COLLATE utf8_nope
CREATE TABLE kv_u8.g (c VARCHAR(5) COLLATE utf8_bin COLLATE utf8_general_ci)
CREATE TABLE kv_u8.g (c VARCHAR(5) CHARSET utf8, KEY (nope))
SHOW WARNINGS
CREATE TABLE kv_u8.g (c VARCHAR(5) CHARSET latin1 COLLATE utf8_bin)
CREATE TABLE kv_u8.g (i INT COLLATE utf8_bin)
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.g
CREATE TABLE kv_u8.h (i INT COLLATE utf8_nope)
CREATE TABLE kv_u8.h (c VARCHAR(5) BINARY ASCII, d VARCHAR(5) ASCII BINARY, e VARCHAR(5) BINARY CHARSET utf8, f CHAR(3) ASCII COLLATE latin1_bin)
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.h
CREATE TABLE kv_u8.i (c VARCHAR(5) BINARY COLLATE utf8_general_ci, d NCHAR(5) COLLATE utf8_bin, e VARCHAR(5) COLLATE utf8_bin) CHARSET utf8mb4
SHOW WARNINGS
SHOW CREATE TABLE kv_u8.i
CREATE TABLE kv_u8.j (c VARCHAR(5) BINARY BINARY)
CREATE TABLE kv_u8.j (c VARCHAR(5) BINARY CHARSET utf8 BINARY)
CREATE TABLE kv_u8.j (c VARCHAR(5) COLLATE utf8_bin CHARSET utf8)
CREATE TABLE kv_u8.j (c VARCHAR(5) CHARSET utf8 CHARSET utf8)
CREATE TABLE kv_u8.j (c NCHAR(5) CHARSET latin1)
CREATE TABLE kv_u8.k (a VARCHAR(5), b VARCHAR(5) CHARSET utf8mb4, c VARCHAR(5) COLLATE utf8mb4_bin, d VARCHAR(5) BINARY, e VARCHAR(5) CHARSET utf8mb4 BINARY) CHARSET utf8mb4 COLLATE utf8mb4_bin
SHOW CREATE TABLE kv_u8.k
CREATE TABLE kv_u8.l (a VARCHAR(5), b TEXT CHARSET latin1, c VARCHAR(5) COLLATE latin1_swedish_ci, d VARCHAR(5) BINARY, e VARCHAR(5) ASCII, f NCHAR(5), g VARBINARY(5)) CHARSET latin1
SHOW CREATE TABLE kv_u8.l
SELECT _utf8mb3'a' COLLATE utf8_bin AS x, _utf8mb3'ß' COLLATE utf8_unicode_ci = 'ss' AS y, _utf8mb3'a' COLLATE UTF8_General_CI = 'A' AS z
SHOW WARNINGS
SELECT c COLLATE utf8_bin = 'É' AS x, c COLLATE utf8_general_ci = 'É' AS y, 'É' = c COLLATE utf8_bin AS z FROM kv_u8.b
SHOW WARNINGS
SELECT 'a' COLLATE utf8_bin
SELECT 'a' COLLATE UTF8_General_CI
SELECT 'a' COLLATE utf8_nosuch
DROP DATABASE kv_u8
# ROW_COUNT() and FOUND_ROWS() after a failure
CREATE DATABASE kv_rc
USE kv_rc
CREATE TABLE t (id INT PRIMARY KEY)
INSERT INTO t VALUES (1), (2), (3)
SELECT id FROM t ORDER BY id
INSERT INTO t VALUES (4), (1)
SELECT ROW_COUNT(), FOUND_ROWS()
DELETE FROM t WHERE id = 3
SELEC 1
SELECT ROW_COUNT(), FOUND_ROWS()
DELETE FROM t WHERE id = 2
PREPARE p FROM 'SELECT nope FROM t'
SELECT ROW_COUNT()
DROP DATABASE kv_rc
# Savepoints, WITH CONSISTENT SNAPSHOT, and SET autocommit inside a transaction.
CREATE DATABASE kv_sp
USE kv_sp
CREATE TABLE t (id INT PRIMARY KEY AUTO_INCREMENT, v INT, UNIQUE KEY (v))
BEGIN
INSERT INTO t (v) VALUES (1)
SET autocommit = 1
ROLLBACK
SELECT COUNT(*) FROM t
SET autocommit = 0
INSERT INTO t (v) VALUES (1)
SET autocommit = 0
ROLLBACK
SELECT COUNT(*) FROM t
SET autocommit = 1
START TRANSACTION WITH CONSISTENT SNAPSHOT
SHOW WARNINGS
ROLLBACK
SET TRANSACTION ISOLATION LEVEL READ COMMITTED
START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY
SHOW WARNINGS
INSERT INTO t (v) VALUES (1)
ROLLBACK
SET TRANSACTION ISOLATION LEVEL SERIALIZABLE
START TRANSACTION READ WRITE, WITH CONSISTENT SNAPSHOT
SHOW WARNINGS
ROLLBACK
SET TRANSACTION ISOLATION LEVEL READ UNCOMMITTED
START TRANSACTION WITH CONSISTENT SNAPSHOT
SHOW WARNINGS
ROLLBACK
TRUNCATE TABLE t
SAVEPOINT a
ROLLBACK TO a
SHOW WARNINGS
RELEASE SAVEPOINT a
BEGIN
INSERT INTO t (v) VALUES (1)
SAVEPOINT a
INSERT INTO t (v) VALUES (2)
SAVEPOINT b
UPDATE t SET v = 10 WHERE v = 1
DELETE FROM t WHERE v = 2
SELECT * FROM t ORDER BY id
ROLLBACK TO SAVEPOINT b
SELECT * FROM t ORDER BY id
ROLLBACK WORK TO A
SELECT * FROM t ORDER BY id
ROLLBACK TO b
INSERT INTO t (v) VALUES (3)
SELECT * FROM t ORDER BY id
SAVEPOINT a
INSERT INTO t (v) VALUES (4)
INSERT INTO t (v) VALUES (5), (4)
SELECT * FROM t ORDER BY id
ROLLBACK TO a
SELECT * FROM t ORDER BY id
RELEASE SAVEPOINT a
ROLLBACK TO a
SAVEPOINT x
SAVEPOINT y
SAVEPOINT z
RELEASE SAVEPOINT y
ROLLBACK TO z
SELECT ROW_COUNT()
ROLLBACK TO x
SELECT ROW_COUNT()
COMMIT
ROLLBACK TO x
SELECT * FROM t ORDER BY id
BEGIN
SAVEPOINT a
INSERT INTO t (v) VALUES (6)
UPDATE t SET id = id + 100 WHERE v = 1
REPLACE INTO t VALUES (3, 6)
ROLLBACK TO a
SELECT * FROM t ORDER BY id
INSERT INTO t VALUES (50, 6)
ROLLBACK TO a
ROLLBACK TO a
COMMIT
SELECT * FROM t ORDER BY id
BEGIN
SAVEPOINT `é`
ROLLBACK TO e
ROLLBACK TO É
ROLLBACK TO `é `
SAVEPOINT `x `
ROLLBACK TO x
SAVEPOINT ``
ROLLBACK TO ``
SAVEPOINT savepoint
ROLLBACK TO SAVEPOINT savepoint
ROLLBACK TO savepoint
SAVEPOINT release
SAVEPOINT a.b
SAVEPOINT 'a'
SAVEPOINT
ROLLBACK TO
RELEASE a
ROLLBACK TO e AND CHAIN
BEGIN
ROLLBACK TO e
SAVEPOINT d
CREATE TABLE u (a INT)
ROLLBACK TO d
START TRANSACTION READ ONLY
SAVEPOINT r
SELECT COUNT(*) FROM t
ROLLBACK TO r
INSERT INTO t (v) VALUES (9)
RELEASE SAVEPOINT r
COMMIT
SET autocommit = 0
SAVEPOINT a
SET TRANSACTION ISOLATION LEVEL READ COMMITTED
SET autocommit = 0
INSERT INTO t (v) VALUES (7)
ROLLBACK TO a
SET TRANSACTION READ ONLY
SELECT COUNT(*) FROM t
ROLLBACK TO a
COMMIT
ROLLBACK TO a
SAVEPOINT a
SET autocommit = 1
SET autocommit = 0
ROLLBACK TO a
SET autocommit = 1
SELECT 1 AS savepoint
PREPARE p FROM 'SAVEPOINT a'
PREPARE p FROM 'ROLLBACK TO a'
PREPARE p FROM 'RELEASE SAVEPOINT a'
DROP DATABASE kv_sp
# COLLATION(), CHARSET() and COERCIBILITY()
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, c VARCHAR(5) CHARACTER SET latin1, d VARBINARY(5), i INT, n DECIMAL(5,2), dt DATETIME, bl BLOB, tx TEXT)
INSERT INTO t VALUES ('a', 'b', 'c', 'd', 1, 2, '2026-01-01', 'x', 'y')
SELECT COLLATION('a'), CHARSET('a'), COERCIBILITY('a')
SELECT COLLATION(a), CHARSET(a), COERCIBILITY(a), COLLATION(b), COERCIBILITY(b), COLLATION(c), CHARSET(c), COLLATION(d), CHARSET(d), COERCIBILITY(d) FROM t
SELECT COLLATION(i), CHARSET(i), COERCIBILITY(i), COLLATION(n), COERCIBILITY(n), COLLATION(dt), CHARSET(dt), COERCIBILITY(dt), COLLATION(bl), CHARSET(tx) FROM t
SELECT COLLATION(NULL), CHARSET(NULL), COERCIBILITY(NULL)
SELECT COLLATION(1), CHARSET(1), COERCIBILITY(1), COERCIBILITY(1.5), COERCIBILITY(1e0)
SELECT COLLATION('a' COLLATE utf8mb4_bin), COERCIBILITY('a' COLLATE utf8mb4_bin), COERCIBILITY(a COLLATE utf8mb4_bin) FROM t
SELECT COLLATION(USER()), CHARSET(USER()), COERCIBILITY(USER()), COERCIBILITY(VERSION()), COERCIBILITY(DATABASE())
SELECT COLLATION(CONCAT(a, 'x')), COERCIBILITY(CONCAT(a, 'x')), COLLATION(CONCAT(a, b)), COERCIBILITY(CONCAT(a, b)), COERCIBILITY(CONCAT('a', 'b')) FROM t
SELECT COLLATION(CONCAT(i, 1)), COERCIBILITY(CONCAT(i, 1)), COLLATION(CAST(i AS CHAR)), COERCIBILITY(CAST(i AS CHAR)), COLLATION(CONVERT(a USING latin1)), COERCIBILITY(CONVERT(a USING latin1)) FROM t
SELECT COLLATION(_latin1'a'), CHARSET(_latin1'a'), COERCIBILITY(_latin1'a'), COLLATION(X'41'), COERCIBILITY(X'41'), COLLATION(N'a')
SELECT COLLATION(@@version), COERCIBILITY(@@version), COLLATION(@@sql_mode), COERCIBILITY(@@autocommit)
SET @s = 'a', @n = 1
SELECT COLLATION(@s), COERCIBILITY(@s), COLLATION(@n), COERCIBILITY(@n), COLLATION(@unset), COERCIBILITY(@unset)
SELECT COLLATION(NOW()), COERCIBILITY(NOW()), COLLATION(a = 'a'), COERCIBILITY(a = 'a'), COLLATION(COUNT(*)), COLLATION(MAX(a)), COERCIBILITY(MAX(a)) FROM t GROUP BY a
SELECT COLLATION(COLLATION('a')), COERCIBILITY(COLLATION('a')), COLLATION(CHARSET('a'))
SELECT COLLATION((SELECT a FROM t)), COERCIBILITY((SELECT a FROM t)), COLLATION(IF(1, a, 'x')), COERCIBILITY(IF(1, a, 'x')), COERCIBILITY(IFNULL(a, 'x')) FROM t
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'a' x) q
SELECT COLLATION(), CHARSET('a', 'b')
SELECT COERCIBILITY()
SELECT COLLATION(nope)
SELECT COLLATION(a) FROM t WHERE 0
SELECT 'a' = 'A' AND COLLATION('a') = 'UTF8MB4_0900_AI_CI'
SELECT charset FROM (SELECT 1 charset) q
SELECT collation, coercibility FROM (SELECT 1 collation, 2 coercibility) q
SELECT COLLATION ('a'), CHARSET ('a'), COERCIBILITY ('a')
PREPARE p FROM 'SELECT COLLATION(?), CHARSET(?), COERCIBILITY(?)'
SET @x = 1
EXECUTE p USING @s, @x, @s
DROP DATABASE kv_cf
# Their arguments are typed and never evaluated
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, i INT)
INSERT INTO t VALUES ('a', 'b', 1), ('c', 'd', 2)
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT a x FROM t LIMIT 1) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'a' x FROM t LIMIT 1) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT DISTINCT 'a' x FROM t) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'a' x UNION SELECT 'b') q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'a' x FROM t) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT y x FROM (SELECT 'a' y) p) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'a' COLLATE utf8mb4_bin x) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT USER() x) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 1 x) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT NULL x) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT CONCAT(a, 'z') x FROM t) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT MAX(a) x FROM t) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT MAX('a') x FROM t) q
SELECT COERCIBILITY(x) FROM (SELECT 'a' x) q WHERE x = 'a' COLLATE utf8mb4_bin
SELECT COERCIBILITY((SELECT 'a')), COERCIBILITY((SELECT 1)), COERCIBILITY((SELECT NULL)), COLLATION((SELECT 1)), COLLATION((SELECT 'a' UNION SELECT 'b')), COERCIBILITY((SELECT 'a' UNION SELECT 'a'))
SELECT COERCIBILITY((SELECT x)) FROM (SELECT 'a' x) q
SELECT COLLATION(table_name), COERCIBILITY(table_name) FROM information_schema.tables WHERE table_schema = 'kv_cf'
SELECT COLLATION(CAST('x' AS SIGNED)), COERCIBILITY(CAST('x' AS SIGNED))
SHOW WARNINGS
SELECT COLLATION(1/0), CHARSET(DATE('nope'))
SHOW WARNINGS
SELECT COLLATION(CAST(i + 'x' AS CHAR)) FROM t LIMIT 1
SHOW WARNINGS
SELECT COLLATION((SELECT a FROM t))
SELECT COLLATION((1, 2))
SELECT CHARSET((1, 2))
SELECT COERCIBILITY((1, 2))
SELECT COERCIBILITY('a', 'b')
SELECT COERCIBILITY(*)
SELECT COLLATION(*)
SELECT COLLATION('a', 'b')
SELECT COLLATION(DISTINCT a) FROM t
SELECT CHARSET()
SELECT COERCIBILITY(a = b COLLATE utf8mb4_bin), COLLATION(a IN ('x')), COERCIBILITY(CONCAT(a, b COLLATE utf8mb4_bin)) FROM t LIMIT 1
SELECT COLLATION(CONCAT(a COLLATE utf8mb4_0900_ai_ci, b COLLATE utf8mb4_bin)) FROM t
SELECT a FROM t WHERE COLLATION(a) = 'utf8mb4_0900_ai_ci' ORDER BY COERCIBILITY(a), a
SELECT COLLATION(a) c, COUNT(*) FROM t GROUP BY c
SELECT COLLATION(a), COUNT(*) FROM t GROUP BY COLLATION(a)
SELECT COLLATION(a), COUNT(*) FROM t
SELECT COERCIBILITY(CASE WHEN 1 THEN a ELSE 'x' END), COERCIBILITY(NULLIF(a, 'x')), COERCIBILITY(COALESCE(NULL, 'x')), COERCIBILITY(IF(1, 1, 'x')), COLLATION(IF(1, 1, 'x')), COERCIBILITY(IF(1, 1, 2)), COERCIBILITY(IF(1, NULL, NULL)) FROM t LIMIT 1
SELECT COERCIBILITY(HEX('a')), COERCIBILITY(DATE_FORMAT(NOW(), '%Y')), COERCIBILITY(MONTHNAME('2026-01-01')), COERCIBILITY(UPPER(a)), COERCIBILITY(LENGTH(a)), COERCIBILITY(REPEAT('a', 2)), COERCIBILITY(TRIM(a)) FROM t LIMIT 1
SELECT COERCIBILITY(CONCAT_WS(',', a, 1)), COERCIBILITY(REPLACE(a, 'a', b)), COERCIBILITY(CONCAT(1, 2)), COERCIBILITY(CONCAT(NULL, NULL)), COLLATION(CONCAT(NULL, NULL)), COERCIBILITY(DATE_ADD('2026-01-01', INTERVAL 1 DAY)), COLLATION(DATE_ADD('2026-01-01', INTERVAL 1 DAY)) FROM t LIMIT 1
SELECT COERCIBILITY(BINARY 'a'), COLLATION(BINARY a), COERCIBILITY(TRUE), COERCIBILITY(-'a'), COERCIBILITY(b'01'), COLLATION(b'01'), COERCIBILITY(DATE'2026-01-01'), COERCIBILITY(CURRENT_USER()), COLLATION(CURRENT_USER) FROM t LIMIT 1
SELECT COERCIBILITY(CHARSET('a')), CHARSET(COERCIBILITY('a')), COERCIBILITY(COERCIBILITY('a')), CONCAT(COLLATION(a), '!') FROM t LIMIT 1
SELECT COLLATION(CONCAT(COLLATION('a'), 'x')), COLLATION(CONCAT(COLLATION('a'), a)) FROM t LIMIT 1
SELECT collation('a') = charset('a'), collation('a') LIKE 'utf8%', LENGTH(COLLATION('a')), UPPER(CHARSET('a'))
SET @d = NULL, @f = 1.5
SELECT COERCIBILITY(@d), COLLATION(@d), COERCIBILITY(@f)
PREPARE p FROM 'SELECT COLLATION(?), COERCIBILITY(?)'
SET @x = 1
EXECUTE p USING @x, @x
EXECUTE p USING @d, @d
SET @c = COLLATION('a'), @k = COERCIBILITY('a')
SELECT @c, @k, COLLATION(@c)
INSERT INTO t VALUES (CHARSET('a'), 'x', COERCIBILITY('a'))
INSERT INTO t VALUES ('q', CHARSET(1), COERCIBILITY(1))
SELECT * FROM t ORDER BY i, a
UPDATE t SET i = COERCIBILITY(a) + 10
SELECT i FROM t
SELECT COLLATION('a') UNION SELECT 'x'
SELECT COERCIBILITY('a') UNION SELECT 'x'
SELECT COLLATION(x) FROM (SELECT COLLATION('a') x) q
SELECT COERCIBILITY(x) FROM (SELECT COLLATION('a') x) q
SET NAMES latin1
SELECT COLLATION('a'), CHARSET('a'), COERCIBILITY('a'), COLLATION(CAST(1 AS CHAR)), COLLATION(CONCAT(1, 2))
SET NAMES binary
SELECT COLLATION('a'), CHARSET('a'), COERCIBILITY('a')
SET NAMES utf8mb3
SELECT COLLATION('a'), CHARSET('a')
SET NAMES utf8mb4 COLLATE utf8mb4_bin
SELECT COLLATION('a'), COLLATION(NULL), COLLATION(CONCAT(1))
SET NAMES utf8mb4
SELECT COUNT(*) charset, 1 coercibility, 2 collation FROM t
DROP DATABASE kv_cf
# A derived table's column is as coercible as what it selects
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, l VARCHAR(5) CHARACTER SET latin1, i INT)
INSERT INTO t VALUES ('a', 'A', 'a', 1)
SELECT COERCIBILITY(MAX('a')), COERCIBILITY(MIN(a)), COERCIBILITY(MAX(1)), COERCIBILITY(MAX('a' COLLATE utf8mb4_bin)), COLLATION(MAX(i)) FROM t
SELECT COERCIBILITY(x) FROM (SELECT MAX('a' COLLATE utf8mb4_bin) x FROM t) q
SELECT COERCIBILITY(x) FROM (SELECT MAX(1) x FROM t) q
SELECT COERCIBILITY(x) FROM (SELECT 'a' x FROM t GROUP BY a) q
SELECT COERCIBILITY(x) FROM (SELECT CONCAT('a', 'b') x FROM t GROUP BY x) q
SELECT COERCIBILITY(x) FROM (SELECT CONCAT(MAX('a'), 'b') x FROM t) q
SELECT COERCIBILITY(x) FROM (SELECT a x FROM t UNION SELECT 'b') q
SELECT COERCIBILITY(x) FROM (SELECT 'b' x UNION SELECT a FROM t) q
SELECT COERCIBILITY(x) FROM (SELECT 'b' x UNION ALL SELECT 'a' COLLATE utf8mb4_bin) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 'b' x UNION SELECT 1) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT 2 x UNION SELECT 1) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT NULL x UNION SELECT 'a') q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT NULL x UNION SELECT NULL) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT NULL x UNION SELECT 1) q
SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT USER() x UNION SELECT 'a') q
SELECT COERCIBILITY(x) FROM (SELECT 'a' x INTERSECT SELECT 'a') q
SELECT COERCIBILITY(x) FROM (SELECT 'a' x EXCEPT SELECT 'b') q
SELECT COERCIBILITY(x) FROM ((SELECT 'a' x) UNION (SELECT 'b') LIMIT 1) q
SELECT COERCIBILITY((SELECT a FROM t UNION SELECT 'a'))
SELECT COERCIBILITY((SELECT MAX('a') FROM t))
SELECT COLLATION(CONCAT(x, b)), CONCAT(x, b) FROM (SELECT 'a' x) q, t
SELECT COLLATION(CONCAT(x, a)), COLLATION(CONCAT(x, l)) FROM (SELECT 'a' COLLATE utf8mb4_bin x) q, t
SELECT x = b, b = x FROM (SELECT 'a' x) q, t
SELECT x = b FROM (SELECT a x FROM t) q, t
SELECT x = b FROM (SELECT 'a' x UNION SELECT 'b') q, t
SELECT x = b FROM (SELECT MAX('a') x FROM t) q, t
SELECT x = 'A' COLLATE utf8mb4_0900_ai_ci FROM (SELECT 'a' COLLATE utf8mb4_bin x) q
SELECT x = y FROM (SELECT 'a' COLLATE utf8mb4_bin x) q, (SELECT 'A' COLLATE utf8mb4_0900_ai_ci y) r
SELECT COERCIBILITY(x) FROM t LEFT JOIN (SELECT 'a' x) q ON 0
SELECT (SELECT COERCIBILITY(x)) FROM (SELECT 'a' x) q
SELECT COERCIBILITY(x) FROM (SELECT 'a' x) q GROUP BY x
SELECT COERCIBILITY(MAX(x)) FROM (SELECT 'a' x) q
SELECT COERCIBILITY(x) FROM (SELECT (SELECT 'a') x) q
SELECT COERCIBILITY(x), COERCIBILITY(y) FROM (SELECT IF(1, 'a', 'b') x, IFNULL(a, 'b') y FROM t) q
SELECT COERCIBILITY(x), COERCIBILITY(y), COLLATION(y) FROM (SELECT NOW() x, 1.5 y) q
SET @s = 'a', @n = NULL
SELECT COERCIBILITY(x) FROM (SELECT @s x) q
PREPARE p FROM 'SELECT COLLATION(?), COERCIBILITY(?), CHARSET(?)'
EXECUTE p USING @n, @n, @n
EXECUTE p USING @s, @s, @s
PREPARE p FROM 'SELECT COERCIBILITY(x), COLLATION(x) FROM (SELECT ? x) q'
EXECUTE p USING @s
SELECT COERCIBILITY(x) c FROM (SELECT 'a' x) q ORDER BY COERCIBILITY(x)
SELECT COERCIBILITY(VALUES(a)) FROM t
INSERT INTO t (a, i) SELECT x, COERCIBILITY(x) FROM (SELECT 'z' x) q
SELECT a, i FROM t ORDER BY i
DROP DATABASE kv_cf
# A derived literal beside a narrower character set
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, l VARCHAR(5) CHARACTER SET latin1, i INT)
INSERT INTO t VALUES ('a', 'A', 'a', 1)
SELECT CONCAT(x, l), COLLATION(CONCAT(x, l)), x = l FROM (SELECT 'a' x) q, t
SELECT CONCAT(x, l) FROM (SELECT _utf8mb4 0xE6B189 x) q, t
SELECT x = l FROM (SELECT _utf8mb4 0xE6B189 x) q, t
SELECT CONCAT(_utf8mb4 0xE6B189, l) FROM t
SELECT CONCAT(x, l) FROM (SELECT 'a' x LIMIT 1) q, t
SELECT CONCAT(x, l) FROM (SELECT 'a' x UNION SELECT 'b') q, t
SELECT x = l FROM (SELECT 'a' x UNION SELECT 'b') q, t
SELECT CONCAT(x, l) FROM (SELECT 'a' x FROM t) q, t
SELECT x = l FROM (SELECT 'a' x FROM t) q, t
SELECT CONCAT(x, l), COLLATION(CONCAT(x, l)) FROM (SELECT a x FROM t) q, t
SELECT CONCAT(x, l), COLLATION(CONCAT(x, l)) FROM (SELECT MAX('a') x FROM t) q, t
SELECT CONCAT(x, l), COLLATION(CONCAT(x, l)) FROM (SELECT USER() x) q, t
SELECT CONCAT(x, a), COLLATION(CONCAT(x, a)) FROM (SELECT _latin1 0xE9 x) q, t
SELECT CONCAT(x, 'a'), COLLATION(CONCAT(x, 'a')) FROM (SELECT _latin1 0xE9 x) q
SELECT x = 'a' COLLATE utf8mb4_bin FROM (SELECT _latin1 'A' x) q
SELECT COLLATION(CONCAT(x, y)) FROM (SELECT 'a' x, _utf8mb4'b' COLLATE utf8mb4_general_ci y) q
SELECT CONCAT(x, y) FROM (SELECT _utf8mb4'a' x) q, (SELECT CAST('b' AS CHAR) COLLATE utf8mb4_bin y) r
SELECT x FROM (SELECT 'a' x) q UNION SELECT l FROM t
SELECT x = 'A' FROM (SELECT 'a' COLLATE utf8mb4_bin x) q
SELECT x IN ('A', 'b') FROM (SELECT 'a' COLLATE utf8mb4_bin x) q
SELECT x LIKE 'A' FROM (SELECT 'a' COLLATE utf8mb4_bin x) q
SELECT COUNT(DISTINCT x) FROM (SELECT 'a' COLLATE utf8mb4_bin x UNION ALL SELECT 'A') q
DROP DATABASE kv_cf
# A HAVING alias is as coercible as its item
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, l VARCHAR(5) CHARACTER SET latin1, i INT)
INSERT INTO t VALUES ('a', 'A', 'a', 1)
SELECT 'a' x UNION SELECT 'b' ORDER BY COERCIBILITY(x), x
SELECT COERCIBILITY('a') c, 'a' x HAVING COERCIBILITY(x) = 4
SELECT 'a' COLLATE utf8mb4_bin x FROM t HAVING COERCIBILITY(x) = 0
SELECT a x FROM t HAVING COERCIBILITY(x) = 2
SELECT MAX('a') x FROM t HAVING COERCIBILITY(x) = 4
SELECT MAX('a') x FROM t HAVING COERCIBILITY(x) = 2
SELECT 'a' x, COUNT(*) FROM t GROUP BY x HAVING COERCIBILITY(x) = 4
SELECT 'a' COLLATE utf8mb4_bin x FROM t HAVING x = 'A'
SELECT 'a' COLLATE utf8mb4_bin x FROM t HAVING x = 'A' COLLATE utf8mb4_0900_ai_ci
SELECT COERCIBILITY(x) FROM (SELECT MAX('a') x UNION SELECT 'b') q
SELECT COERCIBILITY(x) FROM (SELECT MAX(y) x FROM (SELECT 'a' y) p) q
SELECT COERCIBILITY(x) FROM (SELECT (SELECT MAX('a')) x) q
DROP DATABASE kv_cf
# An aggregate in a derived table
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(5), b VARCHAR(5) COLLATE utf8mb4_bin, l VARCHAR(5) CHARACTER SET latin1, i INT)
INSERT INTO t VALUES ('a', 'A', 'a', 1)
SELECT COERCIBILITY(x) FROM (SELECT MAX('a') x) q
SELECT COERCIBILITY(x) FROM (SELECT MIN(y) x FROM (SELECT 'a' COLLATE utf8mb4_bin y FROM t) p) q
SELECT COERCIBILITY(x) FROM (SELECT MAX(y) x FROM (SELECT 'a' y FROM t) p) q
SELECT COERCIBILITY(x) FROM (SELECT MAX(y) x FROM (SELECT 'a' y LIMIT 1) p, t) q
SELECT COERCIBILITY(x) FROM (SELECT MAX(UPPER(y)) x FROM (SELECT 'a' y LIMIT 1) p) q
DROP DATABASE kv_cf
# An expression's own collation groups and orders
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (i INT, a VARCHAR(10), l VARCHAR(10) CHARACTER SET latin1)
INSERT INTO t VALUES (1, 'a', 'a'), (2, 'A', 'A'), (3, 'b', 'b'), (4, 'B', 'B')
SELECT a COLLATE utf8mb4_bin x, COUNT(*) FROM t GROUP BY x ORDER BY x
SELECT a COLLATE utf8mb4_bin x, COUNT(*) FROM t GROUP BY a COLLATE utf8mb4_bin ORDER BY a COLLATE utf8mb4_bin
SELECT DISTINCT a COLLATE utf8mb4_bin x FROM t ORDER BY x
SELECT DISTINCT a COLLATE utf8mb4_bin x FROM t ORDER BY i
SELECT i FROM t ORDER BY a COLLATE utf8mb4_bin
SELECT i FROM t ORDER BY CONCAT(a COLLATE utf8mb4_bin, ''), i
SELECT i FROM t ORDER BY a COLLATE utf8mb4_bin DESC LIMIT 2
SELECT COUNT(DISTINCT a COLLATE utf8mb4_bin), COUNT(DISTINCT a) FROM t
SELECT MIN(a COLLATE utf8mb4_bin), MAX(a COLLATE utf8mb4_bin) FROM t
SELECT a COLLATE utf8mb4_bin x FROM t UNION SELECT 'a' ORDER BY x
SELECT COUNT(*) FROM (SELECT a COLLATE utf8mb4_bin x FROM t) q GROUP BY x
SELECT COUNT(DISTINCT x) FROM (SELECT a COLLATE utf8mb4_bin x FROM t LIMIT 4) q
SELECT COUNT(*) FROM (SELECT a COLLATE utf8mb4_bin x FROM t) q WHERE x = 'A'
SELECT a COLLATE utf8mb4_bin x, COUNT(*) c FROM t GROUP BY x HAVING x = 'A'
SELECT a COLLATE utf8mb4_bin x FROM t HAVING x > 'B' ORDER BY x
SELECT UPPER(a COLLATE utf8mb4_bin) x, COUNT(*) FROM t GROUP BY x ORDER BY x
SELECT COUNT(*) FROM t GROUP BY CONCAT(l, '') ORDER BY 1
SELECT COERCIBILITY(UPPER(1)), COERCIBILITY(LEFT(12, 1)), COERCIBILITY(REPEAT(1, 2)), COERCIBILITY(TRIM(1)), COERCIBILITY(REPLACE(1, 1, 2)), COERCIBILITY(LOWER(NULL)), COERCIBILITY(UPPER(NOW()))
SELECT COERCIBILITY(CONCAT(i, NULL)), COERCIBILITY(CONCAT_WS(1, 2, 3)), COLLATION(UPPER(1)), COLLATION(CONCAT(i, NULL)), COERCIBILITY(IF(1, 1, NOW())), COLLATION(IF(1, 1, NOW())) FROM t LIMIT 1
SELECT COERCIBILITY(DATE_SUB('2026-01-01', INTERVAL 1 DAY)), COERCIBILITY('2026-01-01' + INTERVAL 1 DAY), COLLATION(ADDDATE('2026-01-01', 1)), COERCIBILITY(DATE_ADD(NOW(), INTERVAL 1 DAY)), COERCIBILITY(DATE_ADD(a, INTERVAL 1 DAY)) FROM t LIMIT 1
SET @n1 = NULL
SELECT COLLATION(@n1), COLLATION(@nosuch), @n1
SET @n2 = 'a'
SET @n2 = NULL
SELECT COLLATION(@n2), @n2
SET @n3 = 5
SET @n3 = NULL
SELECT COLLATION(@n3), @n3
SET @n4 = _latin1'a'
SET @n4 = NULL
SELECT COLLATION(@n4), @n4
SET @n5 = 'a'
SET @n5 = NULL, @n6 = NULL
SELECT COLLATION(@n5), COLLATION(@n6)
SET @n5 = 5
SET @n5 = NULL
SELECT COLLATION(@n5)
SET @u1 = USER(), @u2 = 'a' COLLATE utf8mb4_bin, @u3 = CONCAT(USER(), ''), @u4 = VERSION()
SELECT COLLATION(@u1), COLLATION(@u2), COLLATION(@u3), @u4 IS NULL, COLLATION(@u4)
SELECT @u1, @u2
SELECT VALUES(a) FROM t LIMIT 1
SELECT VALUES(i), COERCIBILITY(VALUES(i)), COLLATION(VALUES(i)) FROM t LIMIT 1
SELECT VALUES(a) IS NULL, CONCAT(VALUES(a), 'b') FROM t LIMIT 1
SELECT i FROM t WHERE VALUES(a) IS NULL LIMIT 1
SELECT VALUES(nosuch) FROM t
SELECT VALUES(a)
SELECT 'a' x, COUNT(*) FROM t GROUP BY x
SELECT 1 x, COUNT(*) FROM t GROUP BY x
SELECT 1 x, COUNT(*), i FROM t GROUP BY x, i
SELECT 1 x, COUNT(*) FROM t GROUP BY x ORDER BY COUNT(*)
SELECT 1 + 1 x, SUM(i) FROM t GROUP BY 1
SELECT DISTINCT 1 + 1 FROM t
SELECT COUNT(*) FROM t WHERE i = 1 GROUP BY i
SELECT COUNT(*), LENGTH(x) FROM (SELECT 'a' x) q GROUP BY x
SELECT COUNT(*), LENGTH(x) FROM (SELECT 'a' x UNION SELECT 'b') q GROUP BY x
SELECT COUNT(*), LENGTH(x) FROM (SELECT a x FROM t LIMIT 1) q GROUP BY x
SELECT COUNT(*), LENGTH(x) FROM (SELECT a x FROM t LIMIT 2) q GROUP BY x
SELECT COLLATION(x) FROM (SELECT USER() x) q
SELECT COLLATION(x) FROM (SELECT COLLATION(a) x FROM t) q LIMIT 1
SELECT COLLATION(x) FROM (SELECT 'a' COLLATE utf8mb4_bin x LIMIT 1) q
SELECT COLLATION(x) FROM (SELECT COLLATION('a') x UNION SELECT USER()) q LIMIT 1
SELECT COLLATION(x) FROM (SELECT USER() x UNION SELECT 'a') q LIMIT 1
DROP DATABASE kv_cf
# Time arithmetic, one-row derived tables and ordering under a collation
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (i INT, a VARCHAR(10), b TIME, l VARCHAR(10) CHARACTER SET latin1)
INSERT INTO t VALUES (1, 'a', '-02:00:00', 'a'), (2, 'A', '-01:00:00', 'A'), (3, 'b', '100:00:00', 'b'), (4, 'B', '99:00:00', 'B')
SELECT COERCIBILITY(ADDTIME('01:00:00', '01:00:00')), COLLATION(ADDTIME('01:00:00', '01:00:00')), COERCIBILITY(SUBTIME('01:00:00', '01:00:00')), COERCIBILITY(ADDTIME(a, '01:00:00')), COERCIBILITY(TIMEDIFF('01:00:00', '01:00:00')), COERCIBILITY(FROM_UNIXTIME(1)), COERCIBILITY(FROM_UNIXTIME(1, '%Y')) FROM t LIMIT 1
SELECT COERCIBILITY(STR_TO_DATE('2026', '%Y')), COERCIBILITY(DATABASE()), COLLATION(DATABASE()), COERCIBILITY(@@version), COERCIBILITY(HEX(1)), COERCIBILITY(LPAD(1, 2, 3)), COERCIBILITY(COALESCE(1, NOW())), COERCIBILITY(CASE WHEN 1 THEN 1 ELSE CURDATE() END)
SELECT b FROM t ORDER BY b
SELECT b FROM t ORDER BY CAST(b AS CHAR)
SELECT MIN(b), MAX(b) FROM t
SELECT COUNT(*), x FROM (SELECT COUNT(*) x FROM t) q GROUP BY x
SELECT COUNT(*), x FROM (SELECT 1 x UNION SELECT 1) q GROUP BY x
SELECT COUNT(*), x FROM (SELECT 1 x UNION SELECT 2 LIMIT 1) q GROUP BY x
SELECT COUNT(*), x FROM (SELECT a x FROM t LIMIT 0) q GROUP BY x
SELECT COUNT(*), LENGTH(x) FROM (SELECT 'a' x) q GROUP BY LENGTH(x)
SELECT COUNT(*), x, y FROM (SELECT 1 x, 2 y) q GROUP BY x
SELECT DISTINCT LENGTH(x) FROM (SELECT 'a' x) q
SELECT COUNT(*) FROM (SELECT a x FROM t LIMIT 1) q GROUP BY x ORDER BY COUNT(*)
SELECT a COLLATE utf8mb4_bin x, COUNT(*) FROM t GROUP BY UPPER(a) COLLATE utf8mb4_bin, x ORDER BY x
SELECT i + 1, COUNT(*) FROM t GROUP BY i + 1
SELECT i + 1 x, COUNT(*) FROM t GROUP BY x
SET @v8 = 'a' COLLATE utf8mb4_bin
SELECT DISTINCT @v8, a FROM t WHERE a = @v8
UPDATE t SET i = i + 10 ORDER BY a COLLATE utf8mb4_bin LIMIT 2
SELECT i, a FROM t ORDER BY i
DROP DATABASE kv_cf
# What a derived table fixes for GROUP BY
CREATE DATABASE kv_cf
USE kv_cf
CREATE TABLE t (a VARCHAR(8), n INT)
INSERT INTO t VALUES ('a', 1), ('b', 2)
SELECT x, COUNT(*) FROM (SELECT 1 x, 2 y) q
SELECT x, y, COUNT(*) FROM (SELECT a x, n y FROM t ORDER BY a LIMIT 1) q GROUP BY x
SELECT x, COUNT(*) FROM (SELECT a x, n y FROM t ORDER BY a LIMIT 1) q
SELECT x, y, COUNT(*) FROM (SELECT COUNT(*) x, MAX(n) y FROM t) q GROUP BY x
SELECT x, COUNT(*) FROM (SELECT COUNT(*) x, MAX(n) y FROM t) q
SELECT x, y, COUNT(*) FROM (SELECT a x, 2 y FROM t) q GROUP BY x ORDER BY x
SELECT x, y, COUNT(*) FROM (SELECT a x, 2 y FROM t LIMIT 5) q GROUP BY x ORDER BY x
SELECT x, y, COUNT(*) FROM (SELECT 1 x, 2 y UNION SELECT 1, 2) q GROUP BY x
SELECT a, COUNT(*) FROM t GROUP BY a, 1 + 1 ORDER BY a
SELECT LENGTH('ab') l, COUNT(*) c FROM t GROUP BY l
SELECT a + 1 x, COUNT(*) FROM t GROUP BY a + 1
SELECT n + 1 x, COUNT(*) FROM t GROUP BY n + 1
SELECT n + 1 x, COUNT(*) FROM t GROUP BY x
DROP DATABASE kv_cf
# What the last of the collation work turned on
CREATE DATABASE kv_ut
USE kv_ut
CREATE TABLE t (a VARCHAR(5), n INT, b TIME(1), v VARBINARY(9))
INSERT INTO t VALUES ('b', 1, '-01:00:00', '-02'), ('B', 2, '-02:00:00', '-1'), ('a', 3, '100:00:00.5', '9'), ('a', 4, '99:00:00', '10')
SELECT b FROM t ORDER BY b DESC
SELECT v FROM t ORDER BY v
SELECT MIN(v), MAX(v) FROM t
SELECT m FROM (SELECT n, MAX(b) m FROM t GROUP BY n) q ORDER BY m
SELECT TIMEDIFF(b, '0:0:0') x FROM t ORDER BY x
SELECT b FROM t UNION SELECT TIME'-03:00:00' ORDER BY b
SELECT DISTINCT b FROM t ORDER BY b
SELECT b, COUNT(*) FROM t GROUP BY b ORDER BY b
SELECT MAX(x) FROM (SELECT b x FROM t) q
SELECT MAX(IF(n, b, b)) FROM t
SELECT DISTINCT x, LENGTH(x), x + 1 FROM (SELECT NULL x) q
SELECT DISTINCT x, x + 1 FROM (SELECT n x FROM t LIMIT 1) q
SELECT DISTINCT x, x + 1 FROM (SELECT n x FROM t LIMIT 2) q
SELECT DISTINCT x, x + 1 FROM (SELECT MAX(n) x FROM t) q
SELECT DISTINCT x, x + 1 FROM (SELECT n x FROM t) q
SELECT a COLLATE utf8mb4_bin FROM t GROUP BY a COLLATE utf8mb4_bin
SELECT a COLLATE utf8mb4_bin x FROM t GROUP BY x
SELECT a COLLATE utf8mb4_bin x FROM t GROUP BY 1
SELECT UPPER(a) x FROM t GROUP BY UPPER(a)
SELECT UPPER(a) x FROM t GROUP BY x
SELECT CONCAT(a, 'x') x FROM t GROUP BY CONCAT(a, 'x')
SELECT CONCAT(a, 'x') x FROM t GROUP BY x
SELECT n + 1 x FROM t GROUP BY x
SET @b = 'a' COLLATE utf8mb4_bin, @c = 'a' COLLATE utf8mb4_0900_bin, @d = _latin1'a' COLLATE latin1_bin, @e = _ascii'a' COLLATE ascii_bin
SELECT CONCAT(@b), 'a' COLLATE utf8mb4_bin
SELECT x, COLLATION(x) FROM (SELECT NULL x UNION ALL SELECT NULL) q
SELECT NULL x UNION SELECT NULL
SELECT COLLATION(CONCAT(x, 'a')), CONCAT(x) FROM (SELECT NULL x UNION SELECT NULL) q
SELECT COLLATION(x) FROM (SELECT NULL x) q
DROP DATABASE kv_ut
CREATE DATABASE kv_ut
USE kv_ut
CREATE TABLE t (a VARCHAR(5), n INT, b TIME(1), v VARBINARY(9))
INSERT INTO t VALUES ('b', 1, '-01:00:00', '-02'), ('B', 2, '-02:00:00', '-1'), ('a', 3, '100:00:00.5', '9'), ('a', 4, '99:00:00', '10')
SELECT DISTINCT x FROM (SELECT a x FROM t LIMIT 1) q
SELECT DISTINCT x, UPPER(x) FROM (SELECT a x FROM t LIMIT 2) q
SELECT DISTINCT x, UPPER(x) FROM (SELECT MAX(a) x FROM t) q
SELECT DISTINCT x, UPPER(x) FROM (SELECT b x FROM t LIMIT 1) q
SELECT DISTINCT x, UPPER(x) FROM (SELECT IF(1, 'a', NULL) x) q
SELECT CONCAT(a COLLATE utf8mb4_bin, 'x') x FROM t GROUP BY CONCAT(a COLLATE utf8mb4_bin, 'x')
SELECT CONCAT(a COLLATE utf8mb4_bin, 'x') x FROM t GROUP BY x
SELECT CONCAT(a COLLATE utf8mb4_bin, 'x') x FROM t GROUP BY a COLLATE utf8mb4_bin
SELECT UPPER(a COLLATE utf8mb4_bin) x FROM t GROUP BY UPPER(a COLLATE utf8mb4_bin)
SELECT CAST(a AS CHAR) x FROM t GROUP BY CAST(a AS CHAR)
SELECT CONVERT(a USING latin1) x FROM t GROUP BY CONVERT(a USING latin1)
SELECT a COLLATE utf8mb4_bin x FROM t GROUP BY a COLLATE utf8mb4_bin, x
SELECT a COLLATE utf8mb4_general_ci x FROM t GROUP BY a COLLATE utf8mb4_general_ci
DROP DATABASE kv_ut
# A derived table's NULL
SELECT x FROM (SELECT NULL x) q
SELECT DISTINCT x FROM (SELECT NULL x) q
SELECT DISTINCT NULL
SELECT DISTINCT NULL x, 1
SELECT DISTINCT x FROM (SELECT NULL x LIMIT 1) q
SELECT x FROM (SELECT NULL x LIMIT 1) q
SELECT x FROM (SELECT NULL x) q GROUP BY x
SELECT x FROM (SELECT NULL x) q ORDER BY x
SELECT DISTINCT x FROM (SELECT NULL x) q, (SELECT 1 y) r
SELECT DISTINCT x FROM (SELECT NULL x FROM (SELECT 1 UNION SELECT 2) p) q
SELECT x FROM (SELECT NULL x FROM (SELECT 1 UNION SELECT 2) p) q
SELECT IFNULL(x, 1), COALESCE(x, 'a'), x = 1, x IS NULL, SUM(x), MAX(x) FROM (SELECT NULL x) q GROUP BY x
SELECT COERCIBILITY(x), CONCAT(x, 'a'), UPPER(x), IF(1, x, 2) FROM (SELECT NULL x LIMIT 1) q
SELECT x FROM (SELECT NULL x) q UNION SELECT 1
SELECT x = 'a', x = 'a' COLLATE utf8mb4_bin FROM (SELECT NULL x) q
SELECT MAX(x), MIN(x) FROM (SELECT NULL x) q
SELECT x FROM (SELECT x FROM (SELECT NULL x) q) r
SELECT (SELECT x FROM (SELECT NULL x) q)
SELECT x FROM (SELECT (SELECT NULL) x) q
SELECT * FROM (SELECT NULL x, 1 y) q
SELECT NULLIF(x, 1), IFNULL(x, x), CASE WHEN 1 THEN x END, x + 1, -x FROM (SELECT NULL x) q GROUP BY x
SELECT x FROM (SELECT NULL x) q UNION SELECT NULL
SELECT x FROM (SELECT NULL x) q UNION SELECT 'a'
SELECT CONCAT(x), CAST(x AS SIGNED), x DIV 1 FROM (SELECT NULL x) q
SELECT MAX(NULL), UPPER(NULL), IFNULL(NULL, NULL), CONCAT(NULL), CASE WHEN 1 THEN NULL END, NULLIF(NULL, 1)
SELECT NULLIF(x, 1), (SELECT x) FROM (SELECT NULL x FROM (SELECT 1 UNION SELECT 2) p) q
SELECT MAX(x) FROM (SELECT NULL x LIMIT 1) q GROUP BY x
SELECT x, COUNT(*) FROM (SELECT NULL x FROM (SELECT 1 UNION SELECT 2) p LIMIT 2) q GROUP BY x
SELECT DISTINCT x FROM (SELECT NULL x FROM (SELECT 1 UNION SELECT 2) p LIMIT 2) q
# DIV's length
SELECT NULL DIV 1, NULL DIV 100, 1 DIV NULL, 100 DIV NULL, NULL DIV NULL
SELECT x DIV 100, 100 DIV x, x DIV x, x DIV 1.5, x DIV 'a' FROM (SELECT NULL x) q
SELECT '' DIV 1, 'a' DIV 1, 'abcdef' DIV 1, 1e0 DIV 1, 1 DIV 'abc'
SELECT 1 DIV '', 10 DIV 'ab', 'abc' DIV 'ab', 'abc' DIV 1.5, 'abc' DIV 1.25, 1.5 DIV 'ab'
SELECT 1e0 DIV 'abc', 1 DIV 1e0, 1.5 DIV 1e0, 1e0 DIV 1.5, 1e0 DIV 1e0
SELECT NULL DIV 1e0, NULL DIV 1.25, 1e0 DIV NULL, 1.5 DIV NULL, 'abc' DIV NULL, NULL DIV 'abc'
SELECT 'abcdefghijklmnopqrstuvwxyz' DIV 1, 'é' DIV 1, _binary'abc' DIV 1, CONCAT('abc') DIV 1, x'4142' DIV 1
SELECT 'abc' DIV DATE'2024-01-02', DATE'2024-01-02' DIV 'abc', 'abcdefghijklmnop' DIV 'abcdefghijklmnop'
SELECT -1 DIV 'ab', 18446744073709551615 DIV 'ab', 'ab' DIV 18446744073709551615, 18446744073709551615 DIV 1e0, 18446744073709551615 DIV NULL, NULL DIV 18446744073709551615
# DIV is worked in DECIMAL, and a hex or bit literal's digits are its largest value's
SELECT 18446744073709551615 DIV 1e0, 9223372036854775808 DIV '1', 18446744073709551615 DIV 2e0
SELECT 1e19 DIV 1, 1e19 DIV 18446744073709551615
SELECT 1e19 DIV CAST(1 AS UNSIGNED), -1e0 DIV CAST(1 AS UNSIGNED)
SELECT -1 DIV CAST(1 AS UNSIGNED)
SELECT -1e0 DIV CAST(2 AS UNSIGNED)
SELECT x'41' DIV 1, x'414243' DIV 1, b'1' DIV 1, 1 DIV x'4142', x'4142' DIV 1.5, x'4142' DIV 1e0, x'4142' DIV 'ab', 'ab' DIV x'4142', x'' DIV 1
SELECT '18446744073709551615' DIV CAST(1 AS UNSIGNED)
SELECT '18446744073709551615' DIV 1
SELECT 1e30 DIV CAST(1 AS UNSIGNED)
SELECT '9007199254740993' DIV 1, 9007199254740993 DIV '1', 9007199254740993 DIV 1e0, '-9007199254740993' DIV 1
SELECT 'abc' DIV 1, '12abc' DIV 5, '1.9e1x' DIV 2
SHOW WARNINGS
SELECT '' DIV 1, ' 7 ' DIV 2, '7' DIV ''
SHOW WARNINGS
SELECT '0.5' DIV '0.1', 0.3e0 DIV 0.1e0, 1e0 DIV 0.1, '1e20' DIV '1e19', 1e-5 DIV 1e-6, 0.7e0 DIV 0.1e0
SELECT 1e-40 DIV 1e-41
SHOW WARNINGS
SELECT 1.23456789012345678e17 DIV 1, 123456789012345678e0 DIV 1
SELECT 'abc' DIV NULL, NULL DIV 'abc'
SHOW WARNINGS
SELECT 'x' DIV 'y'
SHOW WARNINGS
SELECT 1e0 DIV 0, 1e0 DIV '0.0'
SHOW WARNINGS
SELECT x'4142' + 1, x'4142' * 2, x'4142' - 1.5, x'4142' / 2, x'4142' % 7, -x'4142', x'4142' + x'41', x'4142' * 1.5, 70000 % x'41'
SELECT b'1' + 1, b'1' * 2, b'1' - 1.5, b'1' / 2, b'1' % 7, -b'1', b'1' + b'1', b'1' * 1.5, 70000 % b'1'
SELECT b'1' - 2
SELECT x'01' - 2
SELECT b'111111111' DIV 1, -5 DIV b'1', b'1' DIV 1.5, b'1' DIV 'ab', b'1' DIV x'01', b'1' | 0
SELECT 99999999999999999999999999999999999999999999999999999999999999999 / 0.000000000000000000000000000001
SELECT 99999999999999999999999999999999999999999999999999999999999999999 / 0.000000000000000000000000000001 / 0.000000000000000000000000000001
SELECT 99999999999999999999999999999999999999999999999999999999999999999 DIV 0.000000000000000000000000000001
SELECT '1e60' DIV '1e-40'
SELECT 99999999999999999999999999999999999999999999999999999999999999999 % 0.000000000000000000000000000001
# Decimals past 81 digits
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SHOW WARNINGS
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999 + 1
SELECT 0.999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999.5 * 1
SELECT -999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT 0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007
SELECT 1222222222.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333, 122222222.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333, 444444444444444444444444444444444444444444444444444444444444.5555555555555555555555555555555555555555, 44444444444444444444444444444444444444444444444444444444444444444.555555555
SELECT 444444444444444444444444444444444444444444444444444444444444444444
SHOW WARNINGS
SELECT 44444444444444444444444444444444444444444444444444444444444444444
SHOW WARNINGS
SELECT 444444444444444444444444444444444444444444444444444444444444444444.5
SHOW WARNINGS
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444.5
SHOW WARNINGS
SELECT a, 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 FROM (SELECT 1 AS a UNION ALL SELECT 2) AS t
SHOW WARNINGS
SELECT 0.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666
SHOW WARNINGS
SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 0, 0.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666 * 1
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 = 555555555555555555555555555555555555555555555555555555555555555555555555555555555555555555, 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 IS NULL
SELECT CONCAT(444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444), -0.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444444444444 DIV 1
SELECT a FROM (SELECT 1 AS a) AS t ORDER BY 99999999999999999999
SELECT a FROM (SELECT 1 AS a) AS t GROUP BY 99999999999999999999
SELECT a FROM (SELECT 1 AS a) AS t ORDER BY 18446744073709551617
SELECT a FROM (SELECT 1 AS a) AS t ORDER BY 999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999
SELECT ROUND(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1)
SELECT ROUND(9999999999999999999999999999999999999999999999999999999999999999999999, -1), TRUNCATE(999999999999999999999999999999999999999999999999999999999999999999999999999999999, -1)
SELECT ROUND(99999999999999999999999999999999999999999999999999999999999999999, -1)
# A CAST, a hex literal and a modulus as MySQL writes and types them
SELECT -x'01', -x'414243', -x'', -x'ffffffffffffffff', -b'1', -b'0'
SELECT 0 DIV CAST(1 AS UNSIGNED), CAST(18446744073709551615 AS UNSIGNED) + CAST(1 AS SIGNED)
SELECT CAST(1 AS UNSIGNED) - CAST(2.5 AS SIGNED)
SELECT 9223372036854775807 + CAST('1' AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1.5 AS DECIMAL(10,0)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS CHAR(3)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS CHAR) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS BINARY) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS BINARY(2)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1.5 AS DECIMAL(10,2)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST('2024-01-02' AS DATE) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST('2024-01-02' AS DATETIME(2)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST('01:02:03' AS TIME) AS SIGNED)
SELECT 10.5 % 0.00001, 123456 % 0.5, 0.5 % 123456, 1.23 % 1.234, 123 % 1.5, 12345.678 % 1234567, 100.25 % 3
SELECT 18446744073709551615 % 7, 9223372036854775808 % 18446744073709551615, CAST(5 AS UNSIGNED) % 7, 7 % CAST(5 AS UNSIGNED), x'41' % 7, x'414243' % 7, x'ffffffffffffffff' % 7, x'' % 7, x'41' % 70000, x'4142' % 1.5
SELECT b'1' % 70000, b'111111111' % 7, CAST(5 AS UNSIGNED) % 18446744073709551615
SELECT NULL DIV 1, NULL DIV NULL, NULL DIV CAST(1 AS UNSIGNED), NULL DIV 1.5, NULL DIV 1.55, NULL DIV 'ab', NULL DIV 1e0
SELECT NULL DIV 18446744073709551615, NULL DIV '', '' DIV '', '' DIV 1, '' DIV 1.5
SELECT x'0A' - 200
SELECT b'1010' - 200 - x'0fF0'
SELECT CAST(1 AS UNSIGNED) - b'11'
SELECT x'' - CAST(2 AS UNSIGNED)
SELECT 9223372036854775807 + CAST('a' COLLATE utf8mb4_bin = 'a' AS SIGNED)
SELECT 9223372036854775807 + (x'41' = x'41')
SELECT 9223372036854775807 + CAST(CAST(1 AS CHAR(3) CHARACTER SET latin1) AS SIGNED)
SELECT 9223372036854775807 + CAST(CONVERT('1', SIGNED) AS SIGNED)
SELECT 9223372036854775807 + CAST(CONVERT('1' USING latin1) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS DOUBLE) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS FLOAT) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS REAL) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS DECIMAL) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS DECIMAL(5)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS FLOAT(30)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS NCHAR(3)) AS SIGNED)
SELECT 9223372036854775807 + CAST(CAST(1 AS CHAR CHARACTER SET utf8) AS SIGNED)
SELECT 9223372036854775807 + CAST(CONVERT(1, CHAR(4)) AS SIGNED)
SELECT 9223372036854775807 + CAST(N'1' AS SIGNED)
SELECT 9223372036854775807 + CAST(_latin1'1' AS SIGNED)
SET NAMES latin1
SELECT 9223372036854775807 + CAST(CAST(1 AS CHAR(3)) AS SIGNED)
SELECT 9223372036854775807 + CAST('1' AS SIGNED)
SET NAMES utf8mb4
SELECT -x'01' + 1, -x'4142' * 2, ABS(-x'01'), -(-x'01'), -(x'01' + 0)
CREATE DATABASE kv_mod
USE kv_mod
CREATE TABLE fnm (a INT UNSIGNED, b TINYINT UNSIGNED, c BIGINT UNSIGNED, d INT, e DECIMAL(10,2) UNSIGNED, y YEAR, g DECIMAL(10,2), h CHAR(5), i TINYINT)
SELECT a % 7, b % 7, c % 7, d % 7, e % 7, a % 70000000000, b % c, d % c, y % 7, 7 % a FROM fnm
SELECT a % x'41', a % 1.5, e % 0.0001, g % a, g % e, i % 7, d % i FROM fnm
SELECT i % 1.5, b % 1.5, e % g, h % 7, 7 % h, e % e, h % 1.5 FROM fnm
DROP DATABASE kv_mod
# A string as MySQL writes it in an error
SELECT 9223372036854775807 + ('a\nb\r\t\0c"\Z' = 'a\nb\r\t\0c"\Z')
SELECT 9223372036854775807 + ('a\\b' = 'a\\b')
SELECT 9223372036854775807 + CAST(_utf8mb3'1' AS SIGNED)
SELECT 9223372036854775807 + CAST(_utf8mb4'1' AS SIGNED)
SELECT 9223372036854775807 + CAST(_utf8'1' AS SIGNED)
SELECT 9223372036854775807 + CAST(_binary'1' AS SIGNED)
SELECT 9223372036854775807 + (_latin1 x'E9' = 'b')
SELECT 9223372036854775807 + (_latin1 x'31' = '1')
SELECT 9223372036854775807 + (_latin1'é1' = _latin1'é1')
SELECT 9223372036854775807 + (N'é' = N'é')
SELECT 9223372036854775807 + ('it''s' = 'it''s')
SELECT 9223372036854775807 + ('a\\nb' = 'a\\nb')
# A derived table's constant under ONLY_FULL_GROUP_BY
CREATE DATABASE kv_gb
USE kv_gb
CREATE TABLE t (a INT, b INT)
INSERT INTO t VALUES (1, 1), (2, 2)
SELECT a FROM (SELECT 1 AS a, b FROM t) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, b FROM t) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, 2 AS b) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, 2 AS b) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, b FROM t LIMIT 5) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, b FROM t LIMIT 5) AS t GROUP BY b
SELECT a FROM (SELECT DISTINCT 1 AS a, b FROM t) AS t GROUP BY 1.5
SELECT a FROM (SELECT DISTINCT 1 AS a, b FROM t) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, MAX(b) AS b FROM t) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, MAX(b) AS b FROM t) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, 2 AS b FROM DUAL WHERE 1) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, 2 AS b FROM DUAL WHERE 1) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, 2 AS b UNION SELECT 1, 3) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, 2 AS b UNION SELECT 1, 3) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a, a AS b FROM (SELECT 1 AS a) q) AS t GROUP BY 1.5
SELECT a FROM (SELECT 1 AS a, a AS b FROM (SELECT 1 AS a) q) AS t GROUP BY b
SELECT a FROM (SELECT 1 AS a) AS t GROUP BY a
SELECT a FROM (SELECT 1 AS a) AS t GROUP BY a + 1
SELECT a FROM (SELECT 1 AS a) AS t GROUP BY NULL
SELECT a FROM (SELECT 1 AS a) AS t GROUP BY 'x'
SELECT a FROM t WHERE a = 1 GROUP BY 'x'
SELECT a FROM t GROUP BY 99999999999999999999
DROP DATABASE kv_gb
# A computed DOUBLE's decimals: the widest whole part and the most decimals
SELECT -x'01', -b'0', -x'', - -x'01', -x'0102030405'
SELECT -x'01' + 1, 1 + -x'01', -x'01' + 1.5, -x'01' + 1e0, -x'01' - -x'02', -x'01' * 2, -x'01' / 2, -x'01' DIV 2, -x'01' % 2, -x'01' + '1', -x'01' + NULL
SELECT ABS(-x'01'), ABS(x'01'), ROUND(-x'01'), FLOOR(-x'01'), ROUND(-x'01', 2), -ABS(-x'01')
SELECT x'01' + 1, x'01' + x'02', ABS(x'01'), x'01' * 1e0, -(x'01' + 1)
SELECT IFNULL(-x'01', 1), IF(1, -x'01', 1.5), COALESCE(-x'01', 1e0), MAX(-x'01'), SUM(-x'01'), AVG(-x'01')
SELECT - '1', -'1' + 1, ABS('1'), ABS(-'1'), -1e0, ABS(1e0), -1e0 + 1
CREATE DATABASE kv_zd
USE kv_zd
CREATE TABLE d (d DOUBLE(10,2), f FLOAT(7,3), p DOUBLE, q FLOAT, i INT, n DECIMAL(5,1), t TIME(1))
INSERT INTO d VALUES (1.25, 1.125, 1.1, 1.1, 1, 1.5, '00:00:01.5')
SELECT d + 1, d + n, d * d, d / 2, d % 2, -d, ABS(d), d + p, d + NULL, d + t, d + '1', 1 - d FROM d
SELECT f + 1, f + d, f / 3, -f, ABS(f), q + 1, -q, ABS(q), d DIV 2, ROUND(d, 1), FLOOR(d) FROM d
SELECT IFNULL(d, 1), IF(1, d, n), COALESCE(d, f), IFNULL(f, 1), IF(1, f, 1.5), NULLIF(d, 2), CASE WHEN 1 THEN d ELSE 1 END FROM d
SELECT SUM(d), AVG(d), MAX(d), SUM(f), AVG(f), MAX(f), SUM(d + 1), AVG(-d), SUM(p) FROM d
SELECT -x'01' / 1.5, 1 / -x'01', -x'01' / -x'01', -x'01' * 1.5, -x'01' * 1.25 * 1.125, -x'01' + CAST(1 AS DECIMAL(40,30)), -x'01' / CAST(1 AS DECIMAL(40,28)), -x'01' / CAST(1 AS DECIMAL(40,26)), -TIME'10:00:00.25' + 1, -TIME'10:00:00.25' / 2, -DATE'2020-01-01' * 2
DROP DATABASE kv_zd
CREATE DATABASE kv_zd
USE kv_zd
CREATE TABLE d (d DOUBLE(10,2), f FLOAT(7,3), p DOUBLE, i INT, u INT UNSIGNED, n DECIMAL(15,1), z DOUBLE(53,30), w DOUBLE(40,28), y DOUBLE(5,0))
INSERT INTO d VALUES (1.25, 1.125, 1.1, 1, 1, 1.5, 0.5, 0.5, 3)
SELECT 1 / d, 1.5 / d, i / d, u / d, n / d, NULL / d, d / NULL, d / d, d / n, x'01' / d, d / p FROM d
SELECT 1 % d, n % d, d % n, i % d, NULL % d, d % f, d % p FROM d
SELECT d + i, d + u, d + n, n * d, d - i, d + x'01', d + x'0102', d + DATE'2020-01-01', d + TRUE, d + 99999999999 FROM d
SELECT z + 1, z / 2, w / 2, w * w, w / 2 / 2, z * d, y + 1, y / 2, y * y, d / 3 + 1, d * 1000000000000 FROM d
SELECT d + 1 = 2.25, d / 3 = 1.25 / 3, (d / 3) * 3, d / 3, CONCAT(d / 3), CONCAT(d * d), CAST(d / 3 AS CHAR), (d * d) * 100, ROUND(d * d, 4), CAST(d * d AS DECIMAL(10,6)) FROM d
SELECT q.x, q.x + 0, CONCAT(q.x) FROM (SELECT d * d AS x FROM d LIMIT 1) AS q
SELECT d * d AS x FROM d UNION SELECT 1
SELECT DISTINCT d * d FROM d ORDER BY d * d
DROP DATABASE kv_zd
CREATE DATABASE kv_zd
USE kv_zd
CREATE TABLE d (k INT, d DOUBLE(10,2), p DOUBLE)
INSERT INTO d VALUES (1, 1.25, 1.1), (2, 1.2, 2)
SELECT q.x * 1000 FROM (SELECT d * d AS x FROM d LIMIT 1) AS q
SELECT q.x * 1000 FROM (SELECT d * d AS x FROM d) AS q
SELECT q.x * 1000 FROM (SELECT d * d AS x FROM d UNION SELECT 1) AS q
SELECT q.x * 1000e0 FROM (SELECT d * d AS x FROM d LIMIT 1) AS q
SELECT d * d AS x FROM d ORDER BY x LIMIT 1
SELECT SUM(d * d), SUM(d / 3), AVG(d / 3), MAX(d / 3), MIN(-d) FROM d
SELECT IFNULL(d / 3, 0), IF(1, d / 3, 1), -(d / 3), ABS(d / 3) FROM d LIMIT 1
SELECT d / 3, COUNT(*) FROM d GROUP BY d / 3
SELECT (SELECT d * d FROM d LIMIT 1), (SELECT d * d FROM d LIMIT 1) * 1000
CREATE TABLE s (v VARCHAR(40), e DECIMAL(10,5), w DOUBLE)
INSERT INTO s SELECT d * d, d * d, d * d FROM d
SELECT * FROM s
SELECT STDDEV(d), VARIANCE(d), SUM(-TIME'10:00:00.25'), -TIME'10:00:00.50', SUM(1e0), AVG(NULL), SUM(NULL), SUM('1'), AVG('1') FROM d
SET @a = (SELECT d * d FROM d LIMIT 1)
SELECT @a, @a + 0
SELECT d * 1e300 FROM d LIMIT 1
SELECT LEFT(d * d, 9), LENGTH(d * d), d * d LIKE '1.56', HEX(d * d), d * d = '1.56' FROM d LIMIT 1
DROP DATABASE kv_zd
# Fixed decimals: in set operations, as text, compared and divided
CREATE DATABASE kv_fd
USE kv_fd
CREATE TABLE d (id INT PRIMARY KEY, d DOUBLE(10,2), e DOUBLE(8,3), f FLOAT(7,3), p DOUBLE, i INT, b BIGINT, u BIGINT UNSIGNED, n DECIMAL(8,4))
INSERT INTO d VALUES (1, 1.25, 1.125, 1.255, 1.1, 1, 1, 1, 1.5), (2, 1.5, 2.5, 2.5, 2, 5, 5, 5, 2.25), (3, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL)
SELECT d FROM d WHERE id = 1 UNION SELECT e FROM d WHERE id = 1
SELECT d FROM d WHERE id = 1 UNION SELECT n FROM d WHERE id = 1
SELECT d FROM d WHERE id = 1 UNION SELECT i FROM d WHERE id = 1
SELECT d FROM d WHERE id = 1 UNION SELECT b FROM d WHERE id = 1
SELECT d FROM d WHERE id = 1 UNION SELECT p FROM d WHERE id = 1
SELECT d FROM d WHERE id = 1 UNION SELECT NULL
SELECT f FROM d WHERE id = 1 UNION SELECT f FROM d WHERE id = 2
SELECT f FROM d WHERE id = 1 UNION SELECT n FROM d WHERE id = 1
SELECT f FROM d WHERE id = 1 UNION SELECT i FROM d WHERE id = 2
SELECT d / 3 FROM d WHERE id = 1 UNION SELECT 'a'
SELECT d FROM d WHERE id = 2 UNION SELECT 'a'
SELECT f FROM d WHERE id = 1 UNION SELECT 'a'
SELECT d / 3 FROM d WHERE id = 1 UNION SELECT x'61'
SELECT d / 3 FROM d WHERE id = 1 UNION SELECT p FROM d WHERE id = 2
SELECT CONCAT(d), CONCAT(d / 3), CONCAT(e), LENGTH(d) FROM d WHERE id = 1
SELECT d DIV i, e DIV i, p DIV i, i DIV d, f DIV i, d DIV e, n DIV d FROM d WHERE id = 1
SELECT d / 3 = 0.4166667, d / 3 = 0.42, d * e = 1.40625, d / 3 = p / 3, d / 3 BETWEEN 0.4166667 AND 1 FROM d WHERE id = 1
SELECT d/3 BETWEEN 0.4166667 AND 0.5 b1, d/3 BETWEEN 0.4166667 AND 0.4166667 b2, d*1.00 BETWEEN 1.25000000001 AND 2 b3, d BETWEEN 1.25000000001 AND 2 b4, d BETWEEN 1.2500000000001 AND 2 b5, d = 1.2500000000001 c5, d/3 BETWEEN CAST(0.4166667 AS DOUBLE) AND 1 b6, d/3 BETWEEN d/3+0 AND 1 b7, NOT d/3 BETWEEN 0.4166667 AND 1 b8, d/3 BETWEEN e/3 AND 1 b9, d/3 = e/3 c9, e/3 > d/3 c10 FROM (SELECT d, d + 0.000000001 e FROM d WHERE id = 1) q
SELECT -q.x, ABS(q.x), q.x + 1, SUM(q.x) FROM (SELECT NULL AS x) AS q GROUP BY q.x
SELECT -NULL, ABS(NULL)
SELECT NULLIF('1', b), NULLIF('5', b), NULLIF('5x', u), NULLIF('abc', b), NULLIF('5.4', b) FROM d ORDER BY id
SHOW WARNINGS
SELECT CONCAT(NULLIF('abc', b)), CONCAT(NULLIF('1e1', b)), NULLIF('1', i) FROM d WHERE id = 1
SHOW WARNINGS
SELECT i = CONCAT('1', 'x') FROM d ORDER BY id
SHOW WARNINGS
SELECT p IN ('1x', '2x') FROM d ORDER BY id
SHOW WARNINGS
SELECT i IN (SELECT '1x') FROM d ORDER BY id
SHOW WARNINGS
SELECT p = (SELECT '1x') FROM d ORDER BY id
SHOW WARNINGS
SELECT DATE'2024-01-01' = 'abc'
SHOW WARNINGS
SELECT b = ANY (SELECT '5'), b > ANY (SELECT '4'), b = ANY (SELECT '5' UNION SELECT '1') FROM d ORDER BY id
CREATE TABLE s (id INT PRIMARY KEY AUTO_INCREMENT, n DECIMAL(10,2))
INSERT INTO s (n) VALUES ('1e80')
INSERT INTO s (n) VALUES ('1e81')
INSERT INTO s (n) VALUES ('-1.5e81')
INSERT INTO s (n) VALUES (1e100)
INSERT IGNORE INTO s (n) VALUES ('1e80'), ('1e81'), ('-1.5e81'), (1e100)
SHOW WARNINGS
SELECT n FROM s ORDER BY id
DROP DATABASE kv_fd

# Zeros a DECIMAL has room for, and the digits of wide ones
CREATE DATABASE kv_wd
USE kv_wd
CREATE TABLE w7 (a DECIMAL(65,30), b DECIMAL(50,2), c DECIMAL(65,0))
INSERT INTO w7 VALUES (1.5, 2.5, 3)
SELECT SUM(a) s1, SUM(b) s2, SUM(c) s3, AVG(a) a1, AVG(b) a2, AVG(c) a3, SUM(a)+1 p1, SUM(b)+1 p2, SUM(b)*2 p3, SUM(b)/3 p4, IFNULL(SUM(b),1) p5, MAX(a) m1, CONCAT(SUM(b)) p6, -SUM(b) p7, SUM(b) DIV 2 p8, ROUND(SUM(b),1) p9 FROM w7
SELECT q.s, q.s+1 t FROM (SELECT SUM(b) s FROM w7) q
SELECT SUM(b) u FROM w7 UNION SELECT 1
SELECT SUM(.666666666666666666666666666666666666666666666666666666666666666666666666666666666)+0 x1, .666666666666666666666666666666666666666666666666666666666666666666666666666666666+0+0 x2, IFNULL(999999999+.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 1) x3, IFNULL(1.5, .6666666666666666666666666666666666666666666666666666666666666666666666666666+0) x4, CONCAT(999999999+.666666666666666666666666666666666666666666666666666666666666666666666666666666666) x5
SELECT -.666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 0 a1, -.666666666666666666666666666666666666666666666666666666666666666666666666666666666 - 0 a2, 0 - .666666666666666666666666666666666666666666666666666666666666666666666666666666666 a3, 0 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666 a4, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 - 0.0 a5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + -0.0 a6, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 - (1 - 1) a7, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + (1.5 - 1.5) a8
SELECT (999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666) + 0 b1, -(999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666) b2, ABS(999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666) b3, (999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666) * 1 b4, ROUND(999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, 70) b5, IFNULL((999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666) + 0, 1) b6, CAST(999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666 AS CHAR) b7
SELECT b / 3 d1, a / 3 d2, c / 3 d3, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 / 3 d4, 10000000000000000000000000000000000000000000000000000000000000000000000 / 3 d5, 100000000000000000000000000000000000000000000000000000000000 / 3 d6, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 % 3 d7, (a + 1) % 3 d8, (a + 1) * 1 d9, (a + 1) + 1 d10, (c + 1) / 3 d11, (c + 1) DIV 3 d12, (c+1)+1 d13, -(c+1) d14, (-(c+1))+1 d15, ABS(c+1) d16, (c + 1) % 3 d17, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 1 + 1 d18 FROM w7
SELECT IFNULL(999999999 + .5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a1, IFNULL(999999998 + .5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a2, IFNULL(0.5 - 0.25, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a3, IFNULL(1.5 - 0.5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a4, IFNULL(.5 * .5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a5, IFNULL(1 / 3, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a6, IFNULL(999999999.5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a7, IFNULL(1234567890 - 1234567889.5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a8, IFNULL(999999999 * 999999999, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a9, IFNULL(1000000000 * .5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a10, IFNULL(1234567890.5 % 7, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a11, IFNULL(-(999999999 + .5), .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a12, IFNULL(ROUND(999999999 + .5, 1), .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a13, IFNULL(0.0, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a14, IFNULL(1.5 - 1.5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a15, IFNULL(7, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a16, IFNULL(99999 * .5, .666666666666666666666666666666666666666666666666666666666666666666666666666666666) a17
SELECT ROUND(.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 70) b1, ROUND(.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 90) b2, ROUND(.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 30) b3, TRUNCATE(.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 70) b4, TRUNCATE(.666666666666666666666666666666666666666666666666666666666666666666666666666666666, 90) b5, ROUND(1.5 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, 90) b6, TRUNCATE(1.5 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, 40) b7, ROUND(1.5 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, 20) b8
SELECT SUM(a) c1, SUM(b) c2, AVG(a) c3, SUM(.666666666666666666666666666666666666666666666666666666666666666666666666666666666) c4 FROM w7 GROUP BY a
SELECT c DIV 1 f1, c DIV 1.5 f2, 1 DIV .1234567890123456789012345678901 f3, .1234567890123456789012345678901234567890 / 3 f4, 3 / .1234567890123456789012345678901234567890 f5, ROUND(.1234567890123456789012345678901, 31) f6, ROUND(.1234567890123456789012345678901, 90) f7 FROM w7
SELECT * FROM (SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666 x, 12.1234567890123456789012345678901234567890 y, 999999999999999999999999999999999999999999999999999999999999999999999.5 z) q
SELECT x = .666666666666666666666666666666666666666666666666666666666666666666666666666666666 g1, x = .666666666666666666666666666667 g2, x * 10 g3 FROM (SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666 x) q
SELECT * FROM (SELECT a + .1234567890123456789012345678901234567890 h1, a + .666666666666666666666666666666666666666666666666666666666666666666666666666666666 h2, SUM(.1234567890123456789012345678901234567890) h3, SUM(.666666666666666666666666666666666666666666666666666666666666666666666666666666666) h4 FROM w7 GROUP BY a) q
SELECT DISTINCT a + .1234567890123456789012345678901234567890 h1, a + .666666666666666666666666666666666666666666666666666666666666666666666666666666666 h2 FROM w7
SELECT * FROM (SELECT a + .1234567890123456789012345678901234567890 h1, 12.1234567890123456789012345678901234567890 h2 FROM w7) q
SELECT SUM(a) c1, SUM(b) c2 FROM w7 GROUP BY a ORDER BY SUM(b)
SELECT SUM(DISTINCT b) e1, SUM(a + 1) e2, SUM(-.666666666666666666666666666666666666666666666666666666666666666666666666666666666) e3, SUM(ABS(.666666666666666666666666666666666666666666666666666666666666666666666666666666666)) e4, SUM(-b) e5, SUM(b/3) e6 FROM w7
DROP DATABASE kv_wd
# Sums past 81 digits, and literals as errors write them
SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 0, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 - 0, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 1
SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666 + 1234567890, 1234567890 - .666666666666666666666666666666666666666666666666666666666666666666666666666666666, .666666666666666666666666666666666666666666666666666666666666666666666666666666666 - 1234567890
SELECT 999999999 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, 999999998 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666
SELECT .111111111111111111111111111111111111111111111111111111111111111111111111111111111 + .111111111111111111111111111111111111111111111111111111111111111111111111111111111, .111111111111111111111111111111111111111111111111111111111111111111111111111111111 - .666666666666666666666666666666666666666666666666666666666666666666666666666666666, .111111111111111111111111111111111111111111111111111111111111111111111111111111111 + .5, -.111111111111111111111111111111111111111111111111111111111111111111111111111111111 + .666666666666666666666666666666666666666666666666666666666666666666666666666666666, (.111111111111111111111111111111111111111111111111111111111111111111111111111111111 + .111111111111111111111111111111111111111111111111111111111111111111111111111111111) + 0
SELECT 1111111111111111111111111111111111111111.666666666666666666666666666666 + 0.77777777777777777777777777777777777777777777777777, 1111111111111111111111111111111111111111.666666666666666666666666666666 - 0.77777777777777777777777777777777777777777777777777
SELECT 999999999999999999999999999999999999999999999.5 + .5555555555555555555555555555555555555555, 999999999999999999999999999999999999999999999999999999999999999999999999 + .5, 9999999999999999999999999999999999999999999999999999999999999999999999999 - .11111111111111111111
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999 + 1
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999 + .5
SELECT 999999999999999999999999999999999999999999999999999999999999999999999999999999999 - 1
SELECT SUM(.666666666666666666666666666666666666666666666666666666666666666666666666666666666)
SELECT 4444444444444444444444444444444444444444444444444444444444444444444444444444444444 DIV 1
SELECT 444444444444444444444444444444444444444444444444444444444444444444444444444444444 DIV 1
SELECT 9223372036854775807 + (1.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666 > 1)
SELECT 9223372036854775807 + (.666666666666666666666666666666666666666666666666666666666666666666666666666666666666666666 > 0)
SELECT 9223372036854775807 + (0001.50 > .5)
SELECT 9223372036854775807 + (_latin1'é''x\n' = _latin1'é''x\n')
SELECT 9223372036854775807 + (_utf8mb4'é' = 'é')

# Text and doubles past a DECIMAL's digits, cast, divided and stored
CREATE DATABASE kv_held
USE kv_held
CREATE TABLE held_t (id INT PRIMARY KEY, d DECIMAL(10,2))
SET sql_mode = ''
SELECT CAST('-1e100' AS DECIMAL(10,2)), CAST(-1e100 AS DECIMAL(10,2)), CAST('1e100' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('-999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0.0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001' AS DECIMAL(10,2)), CAST('0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333' AS DECIMAL(10,2)), CAST('1.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333' AS DECIMAL(65,30))
SHOW WARNINGS
SELECT '0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333' = 0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333, '-999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999' < -1, '0.0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001' + 1.5
SHOW WARNINGS
SET sql_mode = DEFAULT
INSERT INTO held_t VALUES (1, '-1e100')
SHOW WARNINGS
INSERT INTO held_t VALUES (2, -1e100)
SHOW WARNINGS
INSERT INTO held_t VALUES (3, '-999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999')
SHOW WARNINGS
INSERT INTO held_t VALUES (4, -999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999)
SHOW WARNINGS
INSERT INTO held_t VALUES (1, -99999999.99), (2, 99999999.99), (3, -12.5)
INSERT INTO held_t VALUES (5, '0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333'), (6, 0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333), (7, '0.0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001')
SHOW WARNINGS
SELECT id, d FROM held_t ORDER BY id
SELECT id FROM held_t WHERE d = '-1e100'
SHOW WARNINGS
SELECT id FROM held_t WHERE d = '0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333'
SHOW WARNINGS
SELECT id FROM held_t WHERE d > '-999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999' ORDER BY id
SHOW WARNINGS
SET sql_mode = ''
SELECT CAST('12.5e100' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1234e80' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('  +12.5e100x' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('-0012.50e100' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0.5e100' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('.5e82' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST(1.25e100 AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST(-1.25e100 AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST(1234567e100 AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0.000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0.1111111111111111111111111111111111111111111111111111111111111111111111100000000000000000000' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0.111111111111111111111111111111111111111111111111111111111111111111111111000000001' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1e-100' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('12e-90' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('999999999999999999999999999999999999999999999999999999999999999999999999999999999' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('11111111111111111111111111111111111111111111111111111111111111111111111111111111.5' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000007' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST(1e-100 AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1e200' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1e2000' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1e100' AS DECIMAL(65,0)), CAST('99999999999999999999999999999999999999999999999999999999999999999' AS DECIMAL(65,0))
SHOW WARNINGS
SELECT '1e100' DIV 1
SHOW WARNINGS
SELECT '-12.5e100' DIV 1
SHOW WARNINGS
SELECT 1 DIV '12.5e100'
SHOW WARNINGS
SELECT 1.5e100 DIV 1
SHOW WARNINGS
SELECT '999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999' DIV 1
SHOW WARNINGS
SELECT '0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333' DIV 1
SHOW WARNINGS
SELECT 1 DIV '0.333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333'
SHOW WARNINGS
DELETE FROM held_t
INSERT INTO held_t VALUES (1, 0.33), (2, -5)
SELECT 1e19 DIV 1
SHOW WARNINGS
SELECT 1.5e19 DIV 1
SHOW WARNINGS
SELECT 99999999999999999999.5 DIV 1
SHOW WARNINGS
SELECT -1.5 DIV CAST(1 AS UNSIGNED)
SHOW WARNINGS
SELECT '1e19' DIV 1
SHOW WARNINGS
SELECT '.333333333333333333333333333333333333333333333333333333333333333333333333333' DIV 1
SHOW WARNINGS
SELECT CAST('.333333333333333333333333333333333333333333333333333333333333333333333333333333333' AS DECIMAL(65,30))
SHOW WARNINGS
SELECT CAST('.3333333333333333333333333333333333333333333333333333333333333333333333333333333333' AS DECIMAL(65,30))
SHOW WARNINGS
SELECT CAST('1e80' AS DECIMAL(65,0))
SHOW WARNINGS
SELECT CAST('0.004999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT CAST('1.23e-85' AS DECIMAL(10,2))
SHOW WARNINGS
SELECT id FROM held_t WHERE d < '12.5e100' ORDER BY id
SHOW WARNINGS
SELECT d < '12.5e100' FROM held_t ORDER BY id
SHOW WARNINGS
SELECT d = '0.33000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000' FROM held_t ORDER BY id
SHOW WARNINGS
SELECT 1.5 < '1e100', 1.5 < 1e100, 1.5 = '1.5000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
SHOW WARNINGS
SET sql_mode = DEFAULT
DROP DATABASE kv_held
CREATE DATABASE kv_cmp
USE kv_cmp
CREATE TABLE t (id INT PRIMARY KEY, d DECIMAL(30,2), b BIGINT, u BIGINT UNSIGNED, s VARCHAR(40), f DOUBLE)
INSERT INTO t VALUES (1, 9007199254740993, 9007199254740993, 18446744073709551615, '9007199254740993', 9007199254740992), (2, 12.50, 12, 12, '12.5', 12.5), (3, NULL, NULL, NULL, NULL, NULL)
SELECT id, d = '9007199254740992', d = '9007199254740993', d > '9007199254740992', '9007199254740992' < d, d <=> '9007199254740992', d = '9007199254740993.004' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '9007199254740992', b = '9007199254740993', b > '9007199254740992', b = '9007199254740992.9', u = '18446744073709551614', u > '18446744073709551614' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d = s, b = s, s = 9007199254740992, s = 9007199254740993.0 FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d IN ('9007199254740992'), d IN ('9007199254740992', '1'), b IN ('9007199254740992'), b IN ('9007199254740992', '1'), d IN (1, '9007199254740992') FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d BETWEEN '9007199254740992' AND '9007199254740992', b BETWEEN '9007199254740992' AND '9007199254740992' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d + 0 = '9007199254740992', b + 0 = '9007199254740992', -d = '-9007199254740992', ABS(d) = '9007199254740992' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d = CONCAT('900719925474099', '2'), b = CONCAT('900719925474099', '2') FROM t ORDER BY id
SHOW WARNINGS
SELECT 9007199254740993 = '9007199254740992', 9007199254740993.0 = '9007199254740992', '9007199254740992' = 9007199254740993.0, CAST(9007199254740993 AS DECIMAL(20)) = '9007199254740992'
SHOW WARNINGS
SELECT id, d = '12.5x', d = 'x', d = '', d = '  12.5  ', d = '1.25e1', d = '1.25e1x', d = '.125e2' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '12x', b = 'x', b = '', b = ' 12 ', b = '1.2e1', b = '12.0' FROM t ORDER BY id
SHOW WARNINGS
SELECT id FROM t WHERE d = '12.5x' ORDER BY id
SHOW WARNINGS
SELECT id FROM t WHERE b = '9007199254740992' ORDER BY id
SELECT id FROM t WHERE d = '9007199254740992' ORDER BY id
SELECT id FROM t WHERE d < 'abc' ORDER BY id
SHOW WARNINGS
SELECT id, CASE d WHEN '9007199254740992' THEN 1 ELSE 0 END, NULLIF(d, '9007199254740992'), CASE b WHEN '9007199254740992' THEN 1 ELSE 0 END, NULLIF(b, '9007199254740992') FROM t ORDER BY id
SHOW WARNINGS
SET @v = '9007199254740992'
SELECT id, d = @v, b = @v FROM t ORDER BY id
SELECT id, d = (SELECT '9007199254740992'), b = (SELECT '9007199254740992') FROM t ORDER BY id
SELECT id, d = x'39', b = x'39', d = _latin1'9007199254740992', d = N'9007199254740992' FROM t ORDER BY id
SELECT id, d = '9007199254740992' COLLATE utf8mb4_bin, (d, 1) = ('9007199254740992', 1), (b, 1) = ('9007199254740992', 1) FROM t ORDER BY id
SELECT SUM(d) = '9007199254741005.49', MAX(d) = '9007199254740992', MAX(b) = '9007199254740992' FROM t
SELECT id FROM t HAVING d = '9007199254740992'
DROP DATABASE kv_cmp
CREATE DATABASE kv_cmp
USE kv_cmp
CREATE TABLE t (id INT PRIMARY KEY, d DECIMAL(30,2), b BIGINT, u BIGINT UNSIGNED, s VARCHAR(120), f DOUBLE, KEY (b), KEY (d))
INSERT INTO t VALUES (1, 9007199254740993, 9007199254740993, 18446744073709551615, '9007199254740992', 9007199254740992), (2, 12.50, 12, 12, '12.5x', 12.5), (3, NULL, NULL, NULL, NULL, NULL)
SELECT id, d = s, b = s, d = CONCAT(s, ''), d + 0 = s, s = d FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = 9007199254740992e0, b > 9007199254740992e0, d = 9007199254740992e0, u = 18446744073709551614e0, b = 12.5e0, b + 0 = 9007199254740992e0 FROM t ORDER BY id
SELECT id, b = CONCAT('900719925474099', '2'), b = IF(1, '9007199254740992', ''), b = N'9007199254740992', b = _latin1'9007199254740992', b = '9007199254740992' COLLATE utf8mb4_bin FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = '99999999999999999999', b < '99999999999999999999', b > '-99999999999999999999', u > '-1', u = '-1', u < '1e30', b < '1e30', b = '9007199254740992 ', b = '9007199254740992x', b = '+9007199254740992', b = '9.007199254740992e15', b = '9007199254740992.0' FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b < '9007199254740993.5', b <= '9007199254740992.5', b > '9007199254740992.5', b >= '9007199254740992.4', b <=> '9007199254740992', b != '9007199254740992' FROM t ORDER BY id
SELECT id, IFNULL(b, 1) = '9007199254740992', COALESCE(b) = '9007199254740992', (b) = '9007199254740992', -b = '-9007199254740992', CAST(b AS SIGNED) = '9007199254740992', IF(1, b, b) = '9007199254740992' FROM t ORDER BY id
SELECT id, IFNULL(d, 1) = '9007199254740992', COALESCE(d) = '9007199254740992', CAST(b AS DECIMAL(30)) = '9007199254740992', IF(1, d, d) = '9007199254740992', ROUND(d) = '9007199254740992', d * 1.0 = '9007199254740992' FROM t ORDER BY id
SELECT id, d BETWEEN '9007199254740992' AND 9007199254740992.5, d BETWEEN '9007199254740992' AND 9007199254740992, b BETWEEN '9007199254740992' AND 9007199254740992, b BETWEEN '9007199254740992' AND '9007199254740992.5', b + 0 BETWEEN '9007199254740992' AND '9007199254740992', d + 0 BETWEEN '9007199254740992' AND '9007199254740992', '9007199254740992' BETWEEN d AND d, '9007199254740992' BETWEEN b AND b, d BETWEEN s AND s, b BETWEEN s AND s FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b IN ('9007199254740992', '1x'), b IN ('9007199254740992', 1), b IN (1, '9007199254740992', 1.5), b IN ('9007199254740992', 1.5e0), b IN ('9007199254740992', NULL), b IN ('9007199254740992', s), b NOT IN ('9007199254740992', '1'), b + 0 IN ('9007199254740992', '1'), '9007199254740992' IN (b), '9007199254740992' IN (b, 1), '9007199254740992' IN (d), '9007199254740992' IN (d, 1), d IN ('9007199254740992', NULL), d IN ('9007199254740992', '9007199254740992') FROM t ORDER BY id
SHOW WARNINGS
SELECT id, b = ANY (SELECT '9007199254740992'), b IN (SELECT '9007199254740992'), d = ANY (SELECT '9007199254740992'), d IN (SELECT '9007199254740992'), d > ALL (SELECT '9007199254740992'), d IN (SELECT s FROM t), b IN (SELECT s FROM t) FROM t ORDER BY id
SHOW WARNINGS
SELECT id, d = (SELECT s FROM t WHERE id = 1), b = (SELECT s FROM t WHERE id = 1), d = (SELECT MAX('9007199254740992') FROM t), d = NULLIF('9007199254740992', 'x'), d = USER(), d = NULL FROM t ORDER BY id
SHOW WARNINGS
SELECT id, NULLIF(b, '9007199254740992.5'), NULLIF('9007199254740992', d), NULLIF('9007199254740992', b), NULLIF(b + 0, '9007199254740992') FROM t ORDER BY id
SELECT id, CASE WHEN d = '9007199254740992' THEN 1 ELSE 0 END, (d, 1) IN (('9007199254740992', 1)), (d, 1) IN (('9007199254740992', 1), ('1', 1)), (b, 1) IN (('9007199254740992', 1), ('1', 1)), (d, 1) = (s, 1), (b + 0, 1) = ('9007199254740992', 1) FROM t ORDER BY id
SELECT x.id, x.b = '9007199254740992', x.d = '9007199254740992' FROM (SELECT id, b, d FROM t) AS x ORDER BY id
SELECT x.id, x.b = '9007199254740992', x.d = '9007199254740992' FROM (SELECT id, b, d FROM t LIMIT 5) AS x ORDER BY id
SELECT x.id, x.b = '9007199254740992' FROM (SELECT id, b + 0 AS b FROM t) AS x ORDER BY id
SELECT x.id, x.b = '9007199254740992' FROM (SELECT id, b + 0 AS b FROM t LIMIT 5) AS x ORDER BY id
SELECT b AS y FROM t HAVING y = '9007199254740992'
SELECT d AS y FROM t HAVING y = '9007199254740992'
SELECT b + 0 AS y FROM t HAVING y = '9007199254740992'
SELECT b, COUNT(*) FROM t GROUP BY b HAVING b = '9007199254740992'
SELECT id FROM t WHERE b > '9007199254740992' ORDER BY id
SELECT id FROM t WHERE d > '9007199254740992' AND b >= '9007199254740992.5' ORDER BY id
SELECT id FROM t WHERE b BETWEEN '9007199254740992' AND '9007199254740992' ORDER BY id
SELECT id FROM t WHERE b IN ('9007199254740992', '12') ORDER BY id
SELECT id FROM t WHERE u = '18446744073709551614' ORDER BY id
UPDATE t SET f = 1 WHERE b = '9007199254740992'
DELETE FROM t WHERE d = '9007199254740992'
SELECT id, f FROM t ORDER BY id
DELETE FROM t WHERE b = '12x'
SELECT d = 'a', d = 'a', d < 'b' FROM t ORDER BY id
SHOW WARNINGS
DROP DATABASE kv_cmp
CREATE DATABASE kv_cmp
USE kv_cmp
CREATE TABLE t (id INT PRIMARY KEY, d DECIMAL(30,2), b BIGINT, u BIGINT UNSIGNED)
INSERT INTO t VALUES (1, 9007199254740993, 9007199254740993, 9007199254740993), (2, 12.50, 12, 12)
SET @d = 9007199254740993.0
SELECT @d = '9007199254740992', @d > '9007199254740992'
SELECT id, b BETWEEN '9007199254740992' AND 9007199254740992.5, b BETWEEN '9007199254740992' AND 9007199254740992.0, b BETWEEN 1.5 AND '9007199254740992', b BETWEEN '1x' AND '9007199254740992', b BETWEEN '1x' AND 9007199254740992, d BETWEEN '1x' AND 9007199254740992 FROM t ORDER BY id
SHOW WARNINGS
SELECT MAX(b) AS y FROM t HAVING y = '9007199254740992'
SELECT id, b IN (SELECT '9007199254740992' UNION SELECT '1'), d IN (SELECT '9007199254740992' UNION SELECT '1'), d = (SELECT '9007199254740992' LIMIT 1), b = (SELECT '9007199254740992' WHERE 1) FROM t ORDER BY id
SELECT id, b = u, b = '9223372036854775808', d IN (1, '9007199254740992'), d IN ('9007199254740992', 1.5) FROM t ORDER BY id
SELECT x.id FROM t AS x JOIN t AS y ON x.b = y.u AND x.b = '9007199254740992'
PREPARE q FROM 'SELECT id FROM t WHERE b = ? ORDER BY id'
SET @s = '9007199254740992'
EXECUTE q USING @s
PREPARE q FROM 'SELECT id FROM t WHERE d = ? ORDER BY id'
EXECUTE q USING @s
DROP DATABASE kv_cmp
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
CREATE DATABASE IF NOT EXISTS kv_mrg
USE kv_mrg
DROP TABLE IF EXISTS t, o
CREATE TABLE t (id INT, b BIGINT, d DECIMAL(40,20))
CREATE TABLE o (b BIGINT, s VARCHAR(40))
INSERT INTO t VALUES (1, 9007199254740993, 0.12345678901234567891), (2, 9007199254740992, 0.12345678901234567892)
INSERT INTO o VALUES (9007199254740993, '9007199254740993')
SELECT 'q1', id FROM t WHERE b = (SELECT '9007199254740993')
SELECT 'q2', id FROM t WHERE b = (SELECT s FROM o)
SELECT 'q3', id FROM t WHERE b IN (SELECT '9007199254740993')
SELECT 'q4', id FROM t WHERE b IN (SELECT s FROM o)
SELECT 'q5', id FROM t WHERE b = ANY (SELECT s FROM o)
SELECT 'q6', id FROM t WHERE d = (SELECT '0.12345678901234567891')
SELECT 'q7', id FROM t WHERE d IN (SELECT '0.12345678901234567891')
SELECT 'q8', id FROM t WHERE d = (SELECT CONCAT('0.12345678901234567891') FROM o)
SELECT 'q9', (SELECT COUNT(*) FROM t WHERE o.b = '9007199254740993') FROM o
SELECT 'q10', (SELECT COUNT(*) FROM o WHERE t.b = '9007199254740993') FROM t
SELECT 'q11', id FROM (SELECT id, b FROM t) x WHERE b = '9007199254740993'
SELECT 'q12', id FROM (SELECT id, b FROM t LIMIT 5) x WHERE b = '9007199254740993'
SELECT 'q13', id FROM (SELECT id, b + 0 AS b FROM t) x WHERE b = '9007199254740993'
SELECT 'q14', id FROM (SELECT id, b + 0 AS b FROM t LIMIT 5) x WHERE b = '9007199254740993'
SELECT 'q15', t.id FROM t JOIN o ON t.b = '9007199254740993'
SELECT 'q16', t.id FROM t JOIN o ON t.b = o.s
SELECT 'q17', id FROM (SELECT id, b FROM (SELECT id, b + 0 AS b FROM t) y) x WHERE b = '9007199254740993'
SELECT 'q18', id FROM (SELECT id, b FROM (SELECT id, b AS b FROM t) y) x WHERE b = '9007199254740993'
SELECT 'q22', id FROM (SELECT id, b + 0 AS b FROM t UNION ALL SELECT id, b + 0 FROM t) x WHERE b = '9007199254740993'
SELECT 'q23', id FROM (SELECT id, IFNULL(b, 1) AS b FROM t) x WHERE b = '9007199254740993'
SELECT 'q24', x.id FROM (SELECT id, b + 0 AS b FROM t) x JOIN t ON x.id = t.id WHERE x.b = '9007199254740993'
SELECT 'q25', b FROM (SELECT MAX(b) AS b FROM t) x WHERE b = '9007199254740992'
SELECT 'q26', id FROM t WHERE b = (SELECT '9007199254740992' FROM DUAL WHERE 1)
SELECT 'q27', id FROM t WHERE b = (SELECT '9007199254740992' LIMIT 1)
SELECT 'q28', id FROM t WHERE b = (SELECT '9007199254740992' HAVING 1)
SELECT 'q29', id FROM t WHERE b = (SELECT '9007199254740992' UNION SELECT '9007199254740992')
SELECT 'q30', id FROM t WHERE b IN (SELECT '9007199254740992' FROM DUAL WHERE 1)
SELECT 'q31', id FROM t WHERE d = (SELECT '0.12345678901234567891' FROM DUAL WHERE 1)
SELECT 'q32', id FROM t WHERE b = ANY (SELECT '9007199254740992')
SELECT 'q33', id FROM t WHERE b = (SELECT '9007199254740992' UNION SELECT s FROM o WHERE 0)
SELECT 'q19', id FROM t WHERE CASE b WHEN '9007199254740993' THEN 1 ELSE 0 END
SELECT 'q20', id FROM t WHERE CASE d WHEN '0.12345678901234567891' THEN 1 ELSE 0 END
SELECT 'q21', id FROM t WHERE b BETWEEN (SELECT '9007199254740993') AND (SELECT '9007199254740993')
PREPARE p FROM 'SELECT ''p1'', id FROM t WHERE b = ?'
SET @a = '9007199254740993'
EXECUTE p USING @a
SET @a = 9007199254740993e0
EXECUTE p USING @a
PREPARE p FROM 'SELECT ''p2'', id FROM t WHERE d = ?'
SET @a = '0.12345678901234567891'
EXECUTE p USING @a
PREPARE p FROM 'SELECT ''p3'', id FROM t WHERE ? = b'
SET @a = '9007199254740993.0'
EXECUTE p USING @a
PREPARE p FROM 'SELECT ''p4'', id FROM t WHERE d BETWEEN ? AND ?'
SET @a = '0.12345678901234567891'
EXECUTE p USING @a, @a
SELECT 'r1', (SELECT b FROM o) = '9007199254740993.4', (SELECT b FROM o) = '9007199254740992'
SELECT 'r2', MAX(b) FROM t HAVING MAX(b) = '9007199254740992'
SELECT 'r3', b FROM t GROUP BY b HAVING b = '9007199254740992'
CREATE TABLE q (id INT PRIMARY KEY, a DECIMAL(20,6), g INT)
INSERT INTO q VALUES (1, 1.000000, 1), (2, 1.000001, 1), (3, 2.000000, 2), (4, 1.000000, 2)
SELECT DISTINCT a / 3 h FROM q
SELECT DISTINCT a / 300000 h FROM q
SELECT a / 300000 h, COUNT(*) c FROM q GROUP BY h
SELECT a / 300000 h, COUNT(*) c FROM q GROUP BY h HAVING h = 0.0000033333
SELECT a / 300000 FROM q UNION SELECT a / 300000 FROM q
SELECT COUNT(DISTINCT a / 300000) c, SUM(DISTINCT a / 300000) s, SUM(a / 300000) t FROM q
SELECT g, AVG(a / 300000) v FROM q GROUP BY g HAVING v = 0.00000333333500
SELECT g, AVG(a / 300000) v FROM q GROUP BY g HAVING v > 0.00000333333500
SELECT g, AVG(a / 300000) v FROM q GROUP BY g
SELECT g, SUM(a / 300000) v FROM q GROUP BY g HAVING v = 0.0000066667
SELECT g, SUM(a / 300000) v FROM q GROUP BY g
SELECT g, AVG(a) v FROM q GROUP BY g HAVING v = 1.0000005
SELECT g, AVG(a / 7) v FROM q GROUP BY g HAVING v = 0.21428571
SELECT g, AVG(a / 7) v FROM q GROUP BY g HAVING v = 0.21428571428571
SELECT g, AVG(a / 7) v FROM q GROUP BY g
SELECT id, a / 300000 h FROM q ORDER BY h DESC, id DESC
SELECT DISTINCT a / 300000 h, id FROM q ORDER BY h DESC, id DESC
SELECT DISTINCT a / 300000 h, g FROM q ORDER BY h DESC, g DESC
SELECT x = 0.0000033333, x FROM (SELECT DISTINCT a / 300000 x FROM q) z
CREATE TABLE q2 (id INT PRIMARY KEY, a DECIMAL(20,6), g INT)
INSERT INTO q2 VALUES (1, 1, 1), (2, 0, 1), (3, 0, 1), (4, 0.333333, 2), (5, 5, 3), (6, 5.000001, 3)
SELECT g, AVG(a) v FROM q2 GROUP BY g HAVING v = 0.3333333333
SELECT g, AVG(a) v FROM q2 GROUP BY g HAVING v > 0.3333333333
SELECT g, AVG(a) v FROM q2 GROUP BY g HAVING AVG(a) > 0.3333333333
SELECT g, SUM(a / 300000) v, AVG(a / 300000) w FROM q2 GROUP BY g
SELECT g, SUM(a / 300000) v, COUNT(DISTINCT id) w FROM q2 GROUP BY g
SELECT g, SUM(a / 300000) + 0 v, SUM(a / 300000) * 1000 w FROM q2 GROUP BY g
SELECT g FROM q2 GROUP BY g HAVING SUM(a / 300000) = 0.0000333334
SELECT id FROM q2 WHERE g = 3 ORDER BY a / 300000, id DESC
SELECT id FROM q2 WHERE g = 3 ORDER BY a / 300000 DESC, id
SELECT id, a / 300000 = 5 / 300000 e FROM q2 WHERE g = 3 ORDER BY a / 300000 + 0, id DESC
SELECT x.id FROM q2 x JOIN q2 y ON x.id = y.id WHERE x.g = 3 ORDER BY x.a / 300000 DESC, y.id
SELECT g, AVG(DISTINCT a / 300000) v FROM q2 GROUP BY g
SELECT g, MAX(a / 300000) v FROM q2 GROUP BY g HAVING v = 0.0000166667
SELECT MAX(a / 300000) v FROM q2 HAVING v = 0.0000166667
SELECT SUM(a / 300000) v FROM q2 WHERE g = 1 HAVING v = 0.0000033333
SELECT AVG(a) v FROM q2 WHERE g = 1 HAVING v = 0.3333333333
SELECT id, a + IF(id = 5, .1234567890123456789012345678901234567889, .1234567890123456789012345678901234567845) h FROM q2 WHERE g = 3 AND id < 6 OR id = 1 ORDER BY h
SELECT id, IF(id = 5, .1234567890123456789012345678901234567889, .1234567890123456789012345678901234567845) h FROM q2 WHERE g = 3 ORDER BY h, id
SELECT id, IF(id = 5, .1234567890123456789012345678901234567889, .1234567890123456789012345678901234567845) h FROM q2 WHERE g = 3 ORDER BY h DESC, id DESC
CREATE TABLE n9 (id INT PRIMARY KEY, a DECIMAL(65,2))
INSERT INTO n9 VALUES (1, 999999999999999999999999999999999999999999999999999999999999999.98), (2, 999999999999999999999999999999999999999999999999999999999999999.99)
SELECT DISTINCT a + id h FROM n9
SELECT a + id h, COUNT(*) c FROM n9 GROUP BY h
SELECT a + id h FROM n9 UNION SELECT a + id FROM n9
SELECT DISTINCT x.id, x.a * 0 + IF(x.id = 1, .1234567890123456789012345678901234567890, 0) h FROM n9 x JOIN n9 y ON x.id = y.id ORDER BY x.id
SELECT COUNT(DISTINCT a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901)) c, SUM(DISTINCT a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901)) s, AVG(DISTINCT a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901)) v, MAX(DISTINCT a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901)) m FROM q
SELECT a + IF(id = 1, .1234567890123456789012345678901234567890, .1234567890123456789012345678901) h, COUNT(*) c FROM q WHERE id IN (1, 4) GROUP BY h
SELECT .666666666666666666666666666666666666666666666666666666666666666666666666666666666 % 3 a, .000000000666666666666666666666666666666666666666666666666666666666666666666666666 % 3 b, MOD(.666666666666666666666666666666666666666666666666666666666666666666666666, 3) c, 2 % .666666666666666666666666666666666666666666666666666666666666666666666666666666666 d
SELECT IF(id=1,.1234567890123456789012345678901234567890,.1234567890123456789012345678901) x40_31 FROM q
SELECT IF(id=1,.1234567890123456789012345678901,.1234567890123456789012345678901234567890) x31_40 FROM q
SELECT IF(id=1,.1234567890123456789012345678901234567890,.123456789012345678901234567890) x40_30 FROM q
SELECT IF(id=1,.1234567890123456789012345678901,.1234567890123456789012345678901) x31_31 FROM q
SELECT IF(id=1,.12345678901234567890123456789012,.1234567890123456789012345678901) x32_31 FROM q
SELECT IF(id=1,.123456789012345678901234567890,.12345678901234567890) x30_20 FROM q
SELECT IF(id=1,.12345678901234567890,.1234567890) x20_10 FROM q
SELECT IF(id=1,.1234567890123456789012345678901234567890,.12345678901234567890) x40_20 FROM q
SELECT IF(id=1,.1234567890123456789012345678901234567890,.1234567890123456789012345678901234567890) x40_40 FROM q
SELECT IF(id=1,12.1234567890123456789012345678901234567890,.1234567890123456789012345678901) y, IF(id=1,.1234567890123456789012345678901234567890,12.1234567890123456789012345678901) y2, IFNULL(.1234567890123456789012345678901234567890,.1234567890123456789012345678901) n, COALESCE(.1234567890123456789012345678901234567890,.1234567890123456789012345678901) c, CASE WHEN id=1 THEN .1234567890123456789012345678901234567890 ELSE .1234567890123456789012345678901 END k FROM q
SELECT IF(id=1,.1234567890123456789012345678901234567890,a) z, IF(id=1,.1234567890123456789012345678901234567890,id) z2, IF(id=1,.1234567890123456789012345678901234567890,1) z3, IF(id=1,.12345678901234567890,1) z4, IF(id=1,.1234567890123456789012345678901234567890,0) z5 FROM q
SELECT a + .1234567890123456789012345678901234567890 h FROM q UNION ALL SELECT a + .1234567890123456789012345678901 FROM q WHERE id = 9
SELECT a + .1234567890123456789012345678901234567890 h FROM q WHERE id = 1 UNION SELECT 1
SELECT .1234567890123456789012345678901234567890 h UNION SELECT .1234567890123456789012345678901
SELECT .1234567890123456789012345678901234567890 h UNION SELECT .1234567890123456789012345678901234567890
SELECT .1234567890123456789012345678901 h UNION SELECT 1
SELECT 1234567890123456789012345678901234567890.1234567890123456789012345678901 h UNION SELECT 1
SELECT SUM(a + .1234567890123456789012345678901234567890) h FROM q UNION SELECT 1
SELECT a * 10000000000000000000000000000000000000000000000000000000000 h FROM q WHERE id = 1 UNION SELECT 1
SELECT x.h FROM (SELECT a + .1234567890123456789012345678901234567890 h FROM q WHERE id = 1 UNION SELECT .1234567890123456789012345678901) x
SELECT -.1234567890123456789012345678901 - .1234567890123456789012345678901 h, IF(1, -.1234567890123456789012345678901, .1234567890123456789012345678901234567890) i FROM q WHERE id = 1
SELECT IF(id = 1, a + .1234567890123456789012345678901, 1) i, IF(id = 1, ROUND(.1234567890123456789012345678901234567890, 31), .1234567890123456789012345678901234567890) j FROM q WHERE g = 1
SELECT 123456789012345678901234567890.123456789012345678901234567890 h UNION SELECT 1
SELECT 1234567890123456789012345678901234.123456789012345678901234567890 h UNION SELECT 1
SELECT 12345678901234567890123456789012345.123456789012345678901234567890 h UNION SELECT 1
SELECT 123456789012345678901234567890123456.123456789012345678901234567890 h UNION SELECT 1
SELECT 1234567890123456789012345678901234567890.1234567890123456789012345 h UNION SELECT 1
SELECT 1234567890123456789012345678901234567890.123456789012345678901234567890 h UNION SELECT 1
SELECT 123456789012345678901234567890123456789012345.1234567890 h UNION SELECT 1
SELECT 1234567890123456789012345678901234.1234567890123456789012345678901 h UNION SELECT 1
SELECT 12345678901234567890123456789012345.1234567890123456789012345678901 h UNION SELECT 1
SELECT 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h UNION SELECT 1
SELECT IF(id = 1, .1234567890123456789012345678901, NULL) a, IFNULL(.1234567890123456789012345678901, .12345678901234567890) b, COALESCE(.1234567890123456789012345678901) c FROM q WHERE id = 1
SELECT h FROM (SELECT DISTINCT 1234567890123456789012345678901234567890.1234567890123456789012345678901 h FROM q) x
SELECT IF(a > 0, 1234567890123456789012345678901234567890.1234567890123456789012345678901, 1) h, COUNT(*) c FROM q GROUP BY h
SELECT h FROM (SELECT DISTINCT 1234567890123456789012345678901234567890.123456789012345678901234567890 h FROM q) x
SELECT IF(a > 0, 1234567890123456789012345678901234567890.123456789012345678901234567890, 1) h, COUNT(*) c FROM q GROUP BY h
SELECT h FROM (SELECT DISTINCT 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h FROM q) x
SELECT IF(a > 0, 1234567890123456789012345678901234.1234567890123456789012345678901234567890, 1) h, COUNT(*) c FROM q GROUP BY h
SELECT h FROM (SELECT DISTINCT 12345678901234567890123456789012345.1234567890123456789012345678901 h FROM q) x
SELECT IF(a > 0, 12345678901234567890123456789012345.1234567890123456789012345678901, 1) h, COUNT(*) c FROM q GROUP BY h
SELECT DISTINCT 1234567890123456789012345678901234567890.1234567890123456789012345678901 h FROM q
SELECT DISTINCT 1234567890123456789012345678901234567890.1234567890123456789012345678901 h, g FROM q
SELECT g, 1234567890123456789012345678901234567890.1234567890123456789012345678901 h FROM q GROUP BY g
SELECT 1234567890123456789012345678901234567890.1234567890123456789012345678901 h, COUNT(*) FROM q GROUP BY h
SELECT COUNT(DISTINCT 1234567890123456789012345678901234567890.1234567890123456789012345678901) c, SUM(DISTINCT 1234567890123456789012345678901234567890.1234567890123456789012345678901) s FROM q
SELECT SUM(1234567890123456789012345678901234567890.1234567890123456789012345678901) s FROM q GROUP BY g
SELECT DISTINCT 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h FROM q
SELECT DISTINCT 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h, g FROM q
SELECT g, 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h FROM q GROUP BY g
SELECT 1234567890123456789012345678901234.1234567890123456789012345678901234567890 h, COUNT(*) FROM q GROUP BY h
SELECT COUNT(DISTINCT 1234567890123456789012345678901234.1234567890123456789012345678901234567890) c, SUM(DISTINCT 1234567890123456789012345678901234.1234567890123456789012345678901234567890) s FROM q
SELECT SUM(1234567890123456789012345678901234.1234567890123456789012345678901234567890) s FROM q GROUP BY g
SELECT DISTINCT 123.1234567890123456789012345678901234567890 h FROM q
SELECT DISTINCT 123.1234567890123456789012345678901234567890 h, g FROM q
SELECT g, 123.1234567890123456789012345678901234567890 h FROM q GROUP BY g
SELECT 123.1234567890123456789012345678901234567890 h, COUNT(*) FROM q GROUP BY h
SELECT COUNT(DISTINCT 123.1234567890123456789012345678901234567890) c, SUM(DISTINCT 123.1234567890123456789012345678901234567890) s FROM q
SELECT SUM(123.1234567890123456789012345678901234567890) s FROM q GROUP BY g
SELECT SUM(IF(id = 1, .1234567890123456789012345678901, 1)) s FROM q WHERE id > 1
SELECT SUM(DISTINCT IF(id = 1, .1234567890123456789012345678901, 1)) s FROM q WHERE id > 1
SELECT SUM(DISTINCT a + .1234567890123456789012345678901) s, AVG(DISTINCT a + .1234567890123456789012345678901) v FROM q
DROP TABLE q, q2, n9
SELECT ROUND(9223372036854775807, -1) a, ROUND(9223372036854775807, -18) b, ROUND(9223372036854775807, -19) c, ROUND(9223372036854775807, -20) d
SELECT ROUND(-9223372036854775808, -1) a
SELECT ROUND(-9223372036854775808, -19) a
SELECT ROUND(18446744073709551615, -1) a
SELECT ROUND(18446744073709551615, -19) a, ROUND(18446744073709551615, -20) b
SELECT TRUNCATE(9223372036854775807, -1) a, TRUNCATE(-9223372036854775808, -18) b, TRUNCATE(18446744073709551615, -19) c, TRUNCATE(18446744073709551615, -20) d
SELECT ROUND(5000000000000000000, -19) a
SELECT ROUND(4999999999999999999, -19) a
SELECT ROUND(-5000000000000000000, -19) a
SELECT ROUND(9223372036854775807, -9223372036854775808) a, ROUND(25, -18446744073709551615) b, ROUND(25, 18446744073709551615) c
SELECT ROUND(15000000000000000000, -19) a
SELECT ROUND(9223372036854775804, -1) a, ROUND(9223372036854775805, -1) b
SHOW WARNINGS
CREATE TABLE r37 (id INT PRIMARY KEY, b BIGINT, u BIGINT UNSIGNED, i INT)
INSERT INTO r37 VALUES (1, 9223372036854775804, 18446744073709551614, 2147483647), (2, -9223372036854775804, 14999999999999999999, -2147483648), (3, 9223372036854775807, 18446744073709551615, 5)
SELECT id, ROUND(b, -1), ROUND(u, -1), ROUND(i, -1), ROUND(i, -10), TRUNCATE(b, -19), TRUNCATE(u, -19) FROM r37 WHERE id < 3 ORDER BY id
SELECT ROUND(u, -19) FROM r37 WHERE id = 2
SELECT ROUND(b, -1) FROM r37 WHERE id = 3
SELECT ROUND(u, -1) FROM r37 WHERE id = 3
SELECT ROUND(b, -19) FROM r37 WHERE id = 3
SELECT ROUND(b, -20), ROUND(u, -20) FROM r37 WHERE id = 3
DROP TABLE r37
DROP DATABASE kv_mrg
SELECT CAST('a' AS BINARY(3)), CAST(12 AS BINARY(4)), CAST('é' AS BINARY(4)), CAST(DATE '2024-01-02' AS BINARY(12)), CONVERT('ab', BINARY(4)), CAST('ab' AS CHAR(4) CHARACTER SET binary), CAST(NULL AS BINARY(3))
SELECT CAST('a' AS BINARY(3)) = 'a', LENGTH(CAST('a' AS BINARY(3))), HEX(CAST('abc' AS BINARY(2)))
SHOW WARNINGS
SELECT CAST('a' AS BINARY(0))
SHOW WARNINGS
SELECT LENGTH(REPEAT('a', 67108864)), REPEAT('a', 67108865) IS NULL
SHOW WARNINGS
SELECT LPAD('a', 67108865, 'b') IS NULL, RPAD('a', 67108865, 'b') IS NULL
SHOW WARNINGS
SELECT CONCAT(REPEAT('a', 67108864), 'b') IS NULL, CONCAT_WS(',', REPEAT('a', 67108864), 'b') IS NULL
SHOW WARNINGS
SELECT REPLACE(REPEAT('a', 40000000), 'a', 'bb') IS NULL
SHOW WARNINGS
SELECT CAST('x' AS CHAR(67108865)) IS NULL, CAST('x' AS BINARY(67108865)) IS NULL
SHOW WARNINGS
SELECT CAST(CAST('x' AS SIGNED) AS CHAR(67108865)) IS NULL
SHOW WARNINGS
