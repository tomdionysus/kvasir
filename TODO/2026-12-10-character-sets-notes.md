# Character sets after utf8mb3: what MySQL 8.4.13 does (observed 2026-12-10)

MySQL has 41 character sets. latin1 and ascii come first, with their default
and `_bin` collations, as older schemas and tools use them most: columns and
databases in them are built, sessions speaking them are next. The rest by
demand, each refused (1235) until then.

## Bytes

- latin1 is Windows-1252, with 81, 8D, 8F, 90 and 9D as the control
  characters of the same number. A column stores one byte a character:
  HEX and LENGTH see the latin1 bytes, octet length 10 for VARCHAR(10).
- ascii is the bytes 00 to 7F.
- A character the set lacks: stored into a column, 1366 ("Incorrect string
  value: '\xE4\xB8\xAD' for column 'l' at row 1", the bytes as sent);
  through CONVERT or CAST, `?`.
- An introducer relabels the bytes: `_latin1'é'` from a utf8mb4 client is two
  characters.

## Weights (WEIGHT_STRING of every byte)

One byte a character. A UNIQUE latin1_swedish_ci column takes 'AB' as a
duplicate of 'ab '. Every latin1 and ascii collation is PAD SPACE, `_bin`
too ('ab' = 'ab ' under latin1_bin and ascii_bin).

- `latin1_bin`, `ascii_bin`: the byte itself.
- `ascii_general_ci`: a-z as A-Z, the rest itself.
- `latin1_swedish_ci` (the default): a-z as A-Z; 80 to BF themselves; from C0,
  a letter with an accent as its base letter, except Ä Æ ä æ 5C, Å å 5B,
  Ö ö 5D, Ü ü as Y (59), Ð ð as D, Ø ø D8, Þ þ DE; ×, ß, ÷ and ÿ themselves.
- `latin1_german1_ci`, `latin1_general_ci` and `latin1_general_cs` have
  tables of their own. All the tables are made again by
  `WEIGHT_STRING(CONVERT(UNHEX(..) USING latin1) COLLATE ...)` over 0 to 255.

Ids: latin1_swedish_ci 8, latin1_bin 47, ascii_general_ci 11, ascii_bin 65;
for later, latin1_german1_ci 5, danish 15, german2 31 (sort length 2, the only
one that is not 1), general_ci 48, general_cs 49, spanish 94. CHARACTER_SETS
describes them as "cp1252 West European" and "US ASCII", MAXLEN 1.

## Strings over a latin1 column

- ORDER BY follows the weights, with or without a key on the column; ORDER BY
  `CONVERT(l USING utf8mb4)` follows utf8mb4_0900_ai_ci instead.
- LIKE and LOCATE compare by weight: `l LIKE 'e%'` and LOCATE('e', l) find
  'É', and LIKE 'É' finds 'e'.
- UPPER and LOWER stay latin1 and map accented letters (E9 and C9, FE and DE,
  F8 and D8); ß, ÿ and the euro sign map to themselves.
- CONCAT with a literal that fits, or a number, is latin1_swedish_ci. An
  ascii column with a latin1_bin one gives latin1_bin, and so does a
  latin1_bin column with a latin1_swedish_ci one.
- `_ascii x'E9'` converted to utf8mb4 is `?`, with warning 1300, "Invalid
  ascii character string: 'E9'". `_latin1 x'80818D'` is the euro sign, U+0081
  and U+008D.

## Expressions

- latin1 or ascii beside utf8mb4 columns: converted to utf8mb4 and compared
  under its collation; latin1 beside ascii compares as latin1.
- A literal beside a latin1 or ascii column is converted to the column's set
  when every character has a place there (`l = 'É'` is true); otherwise 1267,
  "(latin1_swedish_ci,IMPLICIT) and (utf8mb4_0900_ai_ci,COERCIBLE)". The same
  rule makes a utf8mb3 column beside a literal past the BMP 1267, so one
  change should do both.
- `l COLLATE utf8mb4_bin`: 1253, "not valid for CHARACTER SET 'latin1'".

## Replies and the session

- Results go out in character_set_results: a utf8mb4 session gets the
  column's characters as utf8mb4, its length four bytes a character.
- `SET NAMES latin1` makes literals latin1 under latin1_swedish_ci, and
  results latin1 with collation id 8 and one byte a character.
- SHOW CREATE DATABASE of a latin1 database: `DEFAULT CHARACTER SET latin1`,
  no COLLATE for the default collation.

- A result's character the set lacks goes out as `?` (latin1 and ascii).
  `SET NAMES ascii` makes literals ascii_general_ci.
- A handshake naming latin1 or ascii sets client, connection and results to
  it: latin1_swedish_ci and results' id 8, or ascii_general_ci and id 11,
  with lengths of one byte a character. The bytes sent are taken as that
  set's: C3 A9 is two characters (HEX C3A9, LENGTH 2), under ascii too.
  Under ascii, a column name's other bytes show as `?`.

## Every latin1 byte (observed over 00 to FF, 2026-12-10)

- Characters: Windows-1252's, and 81, 8D, 8F, 90 and 9D are the control
  characters of the same number. So U+0080 has no place in latin1.
- latin1_swedish_ci's weights are the byte, but for: a to z as A to Z; C0 to
  DE as `AAAA\[\CEEEEIIIIDNOOOO]`, D7, D8, `UUUYY`, DE; E0 to FE as C0 to DE,
  with F7 itself. DF and FF weigh as themselves, and so do 80 to BF (8A and
  9A, S and s with a caron, differ).
- UPPER and LOWER pair only a to z, and E0 to FE (not F7) with C0 to DE. 8A
  with 9A, 8C with 9C, 8E with 9E and FF with 9F are not paired, though
  Unicode pairs them: latin1 needs a mapping of its own.

## A literal the column's set cannot hold (probed 2026-12-10)

The same for latin1, ascii and utf8mb3 columns, with a utf8mb4 literal. All
are HY000. A literal that fits keeps the column's collation.

- Which refusal depends on the function, then on how many strings it has:
  - **Illegal mix**, the operation named as MySQL names it: `=` `like` `concat`
    `coalesce` `if` `case` `ifnull` `nullif` `greatest` `strcmp`
    `find_in_set` `concat_ws` `between` ` IN ` (with its spaces), and REGEXP
    as `regexp_like`.
    - Two strings, 1267: "Illegal mix of collations
      (latin1_swedish_ci,IMPLICIT) and (utf8mb4_0900_ai_ci,COERCIBLE) for
      operation '='".
    - Three, 1270: the three in the arguments' order, with commas and no
      "and". A literal that would fit is listed as well.
    - Four or more, 1271: "Illegal mix of collations for operation 'concat'".
  - **Cannot convert**, 3854, however many: LOCATE, POSITION, INSTR, REPLACE,
    FIELD, TRIM, LPAD, INSERT, SUBSTRING_INDEX. "Cannot convert string
    '\xE4\xB8\xAD' from utf8mb4 to latin1".

  RPAD answers 3854 too; ELT, LEAST, MAKE_SET, EXPORT_SET and every
  comparison (`<=>` `<>` `<`) answer the illegal mix. NOT IN is ' IN ' and
  NOT LIKE 'like'.
- What 3854 shows of the string: its first six bytes, then `...` if there are
  more; a byte that is not printable ASCII as `\xE4`, a newline as `\x0A`
  (`'a\xE4\xB8\xADbc...'`). REPLACE refuses its third argument as well.
- What counts as a literal that may fit, beside a latin1 column: a constant
  expression, by its value. CONCAT('é'), CONCAT(1, 'é') and (SELECT 'é')
  compare; CONCAT('中'), and (SELECT '中'), are 1267, shown as COERCIBLE.
  VERSION() compares.
- A column or user variable is never tried by its value. At the same
  coercibility the wider set wins and the narrower is converted: `l = u`, `l =
  @v` with @v = '中' (false, no refusal), `l IN (u, 'a')`. Under `l COLLATE
  latin1_bin` a utf8mb4 column, CONCAT('', u) and @v are 1267 (EXPLICIT and
  IMPLICIT), whatever they hold, but an ascii column compares, its set being
  within latin1.
- An operand that is not a constant is converted as its value comes, row by
  row, and answers 3854 when the set lacks it, in a comparison too: `l =
  IF(LENGTH(l)=1, '中', 'a')`, `l = MAX('中')`, `l = (SELECT '中' FROM t LIMIT
  1)` and a row's IN, `(l, 1) IN (('中', 1), ('a', 1))`. The same with 'é'
  compare. So only a constant gives the illegal mix by its value; `(l, 1) =
  ('中', 1)` is 1267, and UNION names 'UNION'.
- The functions answering 3854 convert every argument that way, a column
  included: LOCATE(u, l COLLATE latin1_bin) is 1, for 1267 in a comparison.
- A subquery has the coercibility of what it selects (a literal's COERCIBLE,
  with a FROM too, a column's IMPLICIT). CAST AS CHAR and AS BINARY are
  IMPLICIT, of NULL or a number as well; DATE_FORMAT, DAYNAME, FORMAT and
  GET_FORMAT are COERCIBLE; VERSION() and @@version are SYSCONST; HEX(u) is ASCII and compares
  under any set.
- A bound parameter: 3988 (HY000), "Conversion from collation
  utf8mb4_0900_ai_ci into latin1_swedish_ci impossible for parameter".
- Bytes that are not their text's: `x'E9' = u` is 3854, "Cannot convert string
  '\xE9' from binary to utf8mb4".
- An operation that gives a string (concat, concat_ws, if, ifnull, coalesce,
  case's results, UNION) refuses an operand that is not a constant unless it
  is ASCII: CONCAT(l, IF(n=1, 'é', 'a')) is 1267, with 'e' it is joined. A
  comparison (=, like, between, strcmp, nullif, case's operand, IN) converts it
  row by row instead. UPPER('é') in a UNION is a constant.
- The 3854 functions convert to their first string's set (LOCATE, POSITION and
  INSTR to the searched string's), never to the wider: REPLACE(l, 'x', u),
  REPLACE(l, u, 'x'), LPAD(l, 5, u), TRIM(u FROM l), LOCATE(u, l) with u = '中'
  are 3854, though `l = u` compares; LOCATE(l, u) is 0.

## Stores and casts (observed)

- Into BLOB and VARBINARY, a latin1 value gives its byte; from VARBINARY into
  latin1 its bytes are read as latin1 (x'E9' stored as E9), into ascii and
  utf8mb4 1366 when they are not its own ('\xE9x\xE9').
- A character the set lacks: 1366 "Incorrect string value: '\xC3\xA9' for
  column 'k' at row 1"; under INSERT IGNORE a question mark, the rest kept
  ('é中a' in latin1 is E93F61, the warning from the bad character on:
  '\xE4\xB8\xADa'), where utf8mb3 and utf8mb4 stop there.
- A latin1 TINYTEXT holds 255 of 'é', and 256 are 1406.
- CAST(l AS BINARY) is the bytes, BINARY(2) two of them; CAST(l AS CHAR) is
  utf8mb4 (LENGTH 5 for 'éxé').

## Where the bytes show (observed, l = 'é' in latin1)

LENGTH 1, BIT_LENGTH 8, ASCII and ORD 233, HEX E9, MD5, SHA1, CRC32 and
TO_BASE64 of the byte E9, CAST AS BINARY E9, CONCAT with x'01' E901, and `l =
x'E9'` true where `l = BINARY 'é'` (two utf8mb4 bytes) is false.

Beside a VARBINARY column b = x'E9': `l = b`, `l = BINARY l`, `b LIKE l` and `l
LIKE x'E9'` are true, LOCATE(x'E9', l) and LOCATE(l, b) are 1, and CONCAT(l, b)
and CONCAT(b, l) are E9E9; `l = BINARY u` and `u = BINARY l` are false, each
text giving its own set's bytes. A result converted to utf8mb4 has that set's
bytes: LENGTH(REPLACE('é', l, l)) is 2, LENGTH(TRIM(l FROM 'éa')) 1.

## Design

Every string Kvasir holds stays UTF-8, whatever its character set, and is
converted only where its bytes show. MySQL's latin1 gives each of its 256
bytes a character of its own, and ascii its 128, so nothing is lost either
way, and every function, LIKE and comparison works as it does now. Held as
latin1 bytes instead, each of them would need to know the set.

- One pure unit, `kvasir/exec/charset.{h,cpp}`: whether a set holds a
  character, UTF-8 to the set's bytes (`?` or a refusal for what it lacks),
  and the bytes to UTF-8.
- The set's bytes are made where a string becomes binary (a cast, a binary
  operand beside it, a BLOB column), in LENGTH and OCTET_LENGTH, and in what
  is sent to a client whose results are in the set.
- Collations: one table of 256 weights each, over the set's byte, PAD SPACE.
- The refusals above go in the one place that chooses a collation, which has
  to know whether a literal fits.
- Choosing a collation refuses a constant the chosen set lacks, and a wider
  column under an explicit collation (the illegal mix). Everything else is
  converted where values are compared, which is where 3854 comes from.
- Two steps, each with its own gate: columns and databases in latin1 and
  ascii first, with the refusals; then sessions that speak them (SET NAMES,
  the handshake's ids 8 and 11, introducers).

## Step (a), by file (read 2026-12-10, under `kvasir/`)

What it was to change, built as the last section says. `catalog/table.cpp`, `exec/ddl.cpp` and `create_database` need no change.

- New `exec/utf8.h`: one decoder (over Dannan's `encoding::utf8_length`) and
  encoder, in place of the copies in `casing.cpp` and `collation.cpp`; then
  `exec/charset.{h,cpp}` on it.
- `exec/collation.cpp`: one `Padded` class of one-byte weights; ids 8, 47, 11
  and 65 in `collation_by_id`. ascii_general_ci weighs a to z as A to Z; both
  _bin collations weigh the byte (observed over every byte).
- `exec/casing.{h,cpp}`: `Casing::latin1`, for ids 8 and 47.
- `exec/variables.cpp`: the two sets join utf8mb3 in the collations only
  columns hold. They stay in `other_charsets`, which is what refuses SET
  NAMES until step (b).
- `catalog/table.cpp` `max_bytes_per_character` and `expression.cpp`
  `widest_character`: 1 for both.
- `exec/store.cpp` `store_string`: `charset_holds` for the utf8mb3 special
  case (1366 for what the set lacks); lengths in bytes (TEXT) are the set's.
- `exec/expression.cpp`: `superset` (utf8mb4, then utf8mb3, latin1, ascii).
  `aggregate_collations` takes the operands' expressions beside their
  derivations and, once a collation is chosen, refuses (1267, 1270, 1271 for
  four or more) an operand of a wider set that is a column or other IMPLICIT
  one, a constant whose value the set lacks, and, where the result is a string,
  one that is neither constant nor ASCII. Constants are found by `foldable`
  (`functions.cpp`), with a subquery of a constant and no FROM added.
- A new `Evaluator::under(value, operand, collation)`, called at each
  `compare_values` (11 places) and LIKE, gives an operand as the chosen
  collation compares it: text beside binary as its set's bytes, binary beside
  latin1 or ascii text read in that set, text the set lacks 3854. It needs the
  operand's own set (`charset_of`, from `derivation`).
- `exec/functions.cpp`: LENGTH and OCTET_LENGTH of the set's bytes; the 3854
  functions convert each argument to their first (or searched) string's set;
  CONCAT with a binary string joins the set's bytes; STRCMP as a comparison.
- `exec/cast.cpp` CAST AS BINARY, and `flow_value` where the result is binary:
  the set's bytes.
- `exec/store.cpp` and its callers (`session.cpp` `stored_text`, `ddl.cpp`
  305): `store` must be told the value's own set, for text into a BLOB and
  binary into latin1; a character latin1 or ascii lacks becomes `?` under
  IGNORE, and 1366 shows the text from that character on (`escaped_bytes` now
  starts at the first byte past ASCII).
- `exec/session.cpp` `set_part` and what fills a result's columns: a column's
  own collation and coercibility, not the collation it is sent in, for UNION,
  derived tables and INSERT ... SELECT.

How `aggregate_collations` is to change (decided 2026-12-10): it is given, for
each string, its derivation, its expression and type, and whether the operation
gives a string or compares. `text_derivation`'s callers in `functions.cpp`
(STRCMP, CONCAT, CONCAT_WS) and `flow_type`'s in `expression.cpp` have the
expressions to hand; `set_part` has only types, and needs the select items'
expressions. Three operands make 1270 and four or more 1271, which today's code
does not do (1270 for any number past two).

Found reading the rest of the code (2026-12-10):

- `expression.cpp` `is_bin` lists the _bin collations by id (46, 309, 83) and
  must gain 47 and 65, or their columns lose the BINARY flag.
- `derivation` gives every subquery IMPLICIT and any other call SYSCONST. A
  subquery takes what it selects, CAST ... AS CHAR is IMPLICIT, and the date
  and format functions COERCIBLE.
- The places that compare, for `under`: in `expression.cpp` ANY and ALL, a
  plain comparison, IN (a query and a list), BETWEEN, LIKE, CASE, NULLIF and
  the three row comparisons, whose sides may be a subquery's columns; STRCMP
  and LOCATE in `functions.cpp` compare for themselves.
- LOCATE catches an illegal mix and compares bytes; 3854 must pass through it.
- `store` has three callers. `ddl.cpp` `set_default` already refuses anything
  but a stored value with `invalid_default`, and the one in `session.cpp` for
  integer keys does not change.
- No change of their own: `joined_type.cpp`, `format.cpp` (both by
  `widest_character`) and `information_schema.cpp` (by
  `max_bytes_per_character`).
- `expression.h`'s opening comment says 1270 for IN and BETWEEN: bring it up to
  date with 1270, 1271 and 3854.
- Kvasir had no HEX then (nor COLLATION or COERCIBILITY), so those differential statements
  show bytes by LENGTH and by comparing. Nor has it SHOW CREATE TABLE: what
  a column and a table hold is shown by information_schema.

### How step (a) is written (done 2026-12-10, COMPLETED.md)

- `TextOperand` (derivation, a constant's text, whether it is ASCII only,
  whether it is a parameter, for 3988) is what choosing a collation asks of a
  string. `text_operand(expr)` gives it, and `aggregate_collations` takes a
  function giving the operand at a place, asked only when the chosen set is
  narrower than that string's. `aggregate_texts` is the same over expressions,
  for `functions.cpp`; `aggregated_collation` over operands, for `select_set`.
- `under(value, expr, type, collation)` and the public `under(value, charset,
  collation)` are called wherever strings are compared, the row comparisons by
  way of `compare_elements` (IN over rows converts even a constant by its
  value), and in `flow_value`, whose result is in the merged collation.
- `text_charset(expr)` is the set a value is in as a column stores it or a cast
  reads it; `store` and `stored_text` take that set, `escaped_bytes` both sets.
  `charset_end` (charset.h) is where the first character a set lacks begins.
- `Column::text` (session.h) is the column's `TextOperand`: filled by
  `TableColumns::column` for a table's, by `item_text` for an expression,
  and by `select_set` for a joined column. `select_set` converts each part's
  strings to the joined collation; INSERT ... SELECT stores by
  `operand_charset`. `derived_view` needs no change: a column's `type` is in
  its own collation already (`reported()` alone gives the client's).
- `_wants_text` (session.h) says whether a SELECT fills its expression
  columns' `text`. `select_with_text` sets it, for a set operation's parts and
  INSERT ... SELECT's source; `nested_select` clears it unless
  `query_operands` asks; both restore it when they throw. `item_text` gives
  nothing without it.
- LOCATE's window is as long as the needle in the searched string's set's
  bytes, so in latin1 and ascii it counts characters: POSITION('e' IN 'éxé')
  in a latin1 column is 1.

## Step (b): sessions that speak latin1 and ascii (probed 2026-12-10)

The client here sends UTF-8 bytes whatever it names, so 'é' is C3 A9.

- The statement's bytes are read in character_set_client, then each literal is
  converted to character_set_connection: under latin1 'é' is two characters
  (LENGTH 2, HEX C3A9), and with a utf8mb4 connection HEX C383C2A9.
- An introducer takes the bytes as sent, whatever the client's set:
  `_utf8mb4'é'` and `_binary'é'` are C3A9, `_latin1'é'` two characters from a
  utf8mb4 client. Bytes that are not the named set's: `_utf8mb4 x'E9'` is 1300,
  "Invalid utf8mb4 character string: 'E9'"; `_ascii'é'` is taken. N'é' alone is
  read in the client's set first.
- A literal the connection's set lacks becomes `?` with warning 1300, "Cannot
  convert string '\xE4\xB8\xAD' from utf8mb4 to latin1", once per literal.
- ascii keeps bytes past 7F: HEX('é') is C3A9, LENGTH 2, equal to itself,
  UPPER leaves them, CONCAT joins them, and a client in ascii gets them back as
  they were. Converted to utf8mb4 each is `?`: by CONVERT or CAST with warning
  1300 "Invalid ascii character string: 'C3A9'", by the connection's set with
  "Cannot convert string '\xC3\xA9' from ascii to utf8mb4". Beside a utf8mb4
  value that is not a literal it is an illegal mix, 1267.
- Expressions with no string of their own (CONCAT(1), CAST(1 AS CHAR),
  DATE_FORMAT) are in the connection's collation; USER() stays
  utf8mb3_general_ci.
- Results: values and names go out in character_set_results, `?` for what it
  lacks, lengths of one byte a character, collation id 8 or 11. With it NULL
  each column goes in its own set's bytes and under its own collation. Messages
  are converted too (1292 shows the text as sent).
- `SET NAMES latin1 COLLATE latin1_bin` compares by byte; COLLATE of another
  set is 1253. SET CHARACTER SET latin1 sets client and results, and the
  connection to the database's set. character_set_client = ucs2 is 1231.

### Design

- A statement's text becomes UTF-8 as it arrives, from the client's set, before
  the lexer, and everything goes out through one conversion in `reported()`'s
  place. The functions in between do not change.
- An introducer's literal, and a binary one, needs the bytes as sent: made
  again from the UTF-8 by `charset.h`'s conversion, which is exact for latin1.
- ascii's bytes past 7F have no character, so they need a stand-in that the
  conversion back recognises. Proposed: the code points U+DC80 to U+DCFF, which
  no valid UTF-8 text holds, made only by `charset.cpp` from ascii bytes, kept
  by ascii, and `?` to any other set. To prove first: that no path lets one
  into a utf8mb4 column, and that a client cannot send one.

utf8mb3 sessions belong to the same step (decided 2026-12-10): no session
speaks it yet either, SET NAMES utf8 and handshake id 33 are what older clients
send, and it is the same change. Observed: SET NAMES utf8 gives client,
connection and results utf8mb3, collation utf8mb3_general_ci, warning 3719
("'utf8' is currently an alias for the character set UTF8MB3, ..."); lengths of
three bytes a character. Probed since:

- From a utf8mb3 client with a utf8mb3 connection, 'a😀b' keeps its bytes (HEX
  61F09F988062, LENGTH 6, sent back whole) with warning 1300 "Invalid utf8mb3
  character string: 'F09F98'" (its first three bytes) at each mention. With a
  utf8mb4 connection it is `a????b`, one `?` a byte, warning "Cannot convert
  string 'a\xF0\x9F\x98\x80b' from utf8mb3 to utf8mb4". From a utf8mb4 client
  with a utf8mb3 connection it is `a?b`, "from utf8mb4 to utf8mb3".
- `_utf8mb4'a😀b'` there holds the character, and is sent as `a?b`. An alias
  past the BMP from a utf8mb3 client is an error, 1300, "Invalid utf8mb3
  character string: 'a\xF0\x9F\x98\x80'".
- SET collation_connection = latin1_bin makes the connection latin1, PAD SPACE.
- In a latin1 session `é` (C3 A9) as a column is named `Ã©` in
  information_schema, and is found again by the same bytes; 'é' into a utf8mb4
  column stores C383C2A9; a column's '中' is sent as `?`, its length one byte a
  character. A name that has a byte A9 alone unquoted is a syntax error (1064),
  © being no letter of an identifier.

Decided from these (2026-12-10), each as the least that answers as MySQL does:

- Conversion in lives in one method of Session, which the command phase and the
  differential test both call on a statement's bytes; conversion out of names
  and values is in `Session::execute`, so the differential test covers it, and
  a second method serves errors and the OK packet's info.
- A literal's bytes as sent (introducers, `_binary`) are made again by
  `own_bytes` from the client's set, as the literal is parsed ("written so
  far" below; first planned for the evaluator).
- utf8mb3 needs no stand-ins: a character past the BMP stays UTF-8, which gives
  MySQL's LENGTH, HEX and reply. ascii does, as designed above.

### Seen while recording the statements (2026-12-10)

Deprecation: SET NAMES utf8mb3, and character_set_connection = utf8mb3, warn
1287 "'utf8mb3' is deprecated and will be removed in a future release. Please
use utf8mb4 instead"; the name utf8 warns 3719 instead, in SET
character_set_client too; a utf8mb3 collation by collation_connection warns
3778 "'utf8mb3_bin' is a collation of the deprecated character set UTF8MB3.
Please consider using UTF8MB4 with an appropriate collation instead." Kvasir
has none of the three yet. utf8_bin and utf8_general_ci are taken as utf8mb3_bin and utf8mb3_general_ci. latin1 and
ascii warn nothing. COLLATE of another set 1253, an unknown one 1273. A 1253
names the collation as utf8mb3_bin even where utf8_bin was written.

Lengths: a system variable is 21845 under latin1 and ascii, 65535 under
utf8mb3, 87380 under utf8mb4; a user variable MEDIUM_BLOB 16777215 in a one-byte set;
SHOW WARNINGS' Message 512 and 1536. `HEX(_utf8mb4'中')` is 8 under latin1. Under latin1
`HEX(COLUMN_NAME)` of information_schema is 384, decimals 0, through a temporary
table (ORDER BY).

ascii, a client's literal with bytes past 7F ('é' sent as C3 A9):

- Warning 1300 "Invalid ascii character string: 'C3A9'" once per mention. CONVERT
  to ascii gives it twice, to binary, latin1 or utf8mb4 once.
- The value comes back as sent, also through `@a`, CONVERT to ascii and to
  binary; CONVERT to latin1 or utf8mb4 gives 3F3F.
- `@a` set so, read after SET NAMES utf8mb4: HEX still C3A9, sent as `??`, and
  CONCAT(@a, 'x') is `??x` with no warning; with `_utf8mb4'中'` it is 1267.
- CHAR_LENGTH 2, INSTR('aéb','b') 4, REVERSE by byte: a byte is a character.
- Column names: each such byte is `?` (`HEX('??')`, an alias, `a??`), but a
  literal alone loses the ones it begins with: 'éa' is named `a`, 'é' has an
  empty name.
- INSERT of 'é' from an ascii connection into a utf8mb4, latin1 or ascii column is
  1366 "Incorrect string value: '\xC3\xA9' for column 'c' at row 1", so no
  stand-in reaches a column that way. Beside a utf8mb4 column, 1267.
- ascii client, utf8mb4 connection: 3F3F, "Cannot convert string '\xC3\xA9' from
  ascii to utf8mb4".

utf8mb4 client, latin1 connection: 'é' is E9; '中' is `?`, in its column's name
too. An alias past the BMP from a utf8mb3 client is 1300. SET CHARACTER SET
latin1 leaves the connection utf8mb4.

A syntax error quotes the rest as sent, so `near '<A9>'` holds a raw byte. The
two statements that do so are for a unit test, not the recorded file, which stays
UTF-8 (decided 2026-12-10).

### Names, introducers and 1300, probed last (2026-12-10)

- A bare name (`SELECT 1 AS a<byte>`, every byte 80 to FF): an ascii client's is
  1064 for all of them; a latin1 client's is taken for 83, 8A, 8C, 8E, 9A, 9C,
  9E, 9F and C0 to FF but D7 and F7, and 1064 for the rest, AA, B5 and BA among
  them. (`probe.sh` echoes its statements: look for the answer, not the text.)
- An ascii client's `` `é` `` is the name `??` in a table made so, and `` `??` ``
  finds it.
- 1300 "Invalid ascii character string: 'C3A962'" quotes at most three bytes
  from the first wrong one, the good bytes after it included. Adjacent strings
  joined ('é' 'é') are one literal and one warning; two literals, two.
- "Cannot convert string 'a\xC3\xA9bcd...' from ascii to utf8mb4" quotes from the
  string's start: six bytes, then "...".
- `_utf8mb4 x'61E962'` is an error, 1300, "Invalid utf8mb4 character string:
  'E962'". `_ascii x'E9'` is sent as `?`, `_latin1 x'E9'` as é.
- From a utf8mb4 client `_utf8mb3'a😀'` is sent as `a????`, warning 1287 then
  1300 'F09F98'; from a utf8mb3 client it comes back whole, with the same two.
- N'a😀' is the same with 3720 ("NATIONAL/NCHAR/NVARCHAR implies the character
  set UTF8MB3, which will be replaced by UTF8MB4 in a future release. ...", the
  rest to be probed) in 1287's place.
- `_ascii'é' = 'a'` from a utf8mb4 client is 1267, (ascii_general_ci,COERCIBLE)
  and (utf8mb4_0900_ai_ci,COERCIBLE), after two 1300s.
- An introducer MySQL does not know (`_nosuch'a'`) is 1054, unknown column.

What follows for the code (proposed, to prove by test): stand-ins are not valid
UTF-8, so the lexer already refuses them in a bare name; a latin1 client's
characters that are no letters (©) are valid, so the lexer needs to be told to
refuse them, by an option in `LexerOptions` that the session sets.

One decoder in `utf8.h`, beside the strict `decode`, takes ED B2 80 to ED B3 BF
as one character, for `charset.cpp`, `collation.cpp`, `casing.cpp` and `like.cpp`.
`charset_holds` and `charset_end` refuse a stand-in for every set, ascii too, so
storing one is 1366; `to_charset` gives its byte to ascii and `?` to any other.

### Step (b), written so far (2026-12-10; not yet compiled, built or tested)

- Stand-ins: `exec/utf8.h` (`is_stand_in`, `stand_in_base`, `decode_held`),
  `charset.cpp` both ways, and `collation.cpp` (ascii weighs one as its byte),
  `casing.cpp` and `like.cpp` through `decode_held`. `from_charset` now gives
  utf8mb4's bytes back as they are.
- The lexer: `LexerOptions::client` (`ClientSet` utf8, latin1 or ascii) decides
  a bare name's letters, and makes a stand-in in a quoted name `?`.
- Their tests: `exec_charset_test.cpp` (three new; the ascii line of
  WhatASetLacksIsAQuestionMark is replaced by them), `sql_lexer_test.cpp` (two).
- `charset.cpp` and `.h`, no tests yet: `from_charset` leaves utf8mb3's bytes
  whole, as MySQL gives a four-byte character back; `own_bytes` (its inverse),
  `converted` (held in one set, as another holds it, saying whether anything
  was lost), `sent_bytes` (the bytes that go out), `invalid_at` (for 1300).
- `variables.cpp` and `.h`: one table of 14 collations; latin1, utf8mb3 and
  ascii out of `other_charsets`, `utf8` kept there, since DDL's `CHARACTER SET
  utf8` stays refused; `without_utf8_alias` and `charset_warning` (3719, 1287),
  used by the charset and collation variables, with 3778 for a utf8mb3
  collation. `find_column_collation` and `default_column_collation` are gone,
  their users in ddl.cpp, expression.cpp and session.cpp on `find_collation`
  and `default_collation`. No tests yet.

Decided (2026-12-10): each string literal is converted once, as it is parsed,
not as it is evaluated. `value()` runs once a row, and MySQL warns once a
mention; and typing, constant folding and names read `e.value` in many places,
which then all see the converted text. This replaces the earlier decision that
the parser does not change:

- `ParserOptions` gets a function called on each string node `strings()` makes,
  given by the session (empty: nothing changes). It sets the node's value, and
  its `path` (the names), in the literal's own set, and `charset` to the
  introducer's set in lower case (`utf8` and national as `utf8mb3`); none where
  there is no introducer, whose set is the connection's.
- No introducer: client and connection the same set, the bytes stay, with 1300
  "Invalid ... character string" (hex of at most three bytes from
  `invalid_at`); else `converted`, with 1300 "Cannot convert string" when
  something was lost (`shown_bytes` of `own_bytes`). utf8mb4 to utf8mb4 does
  nothing, as today.
- An introducer: the bytes sent (`own_bytes` of the client's set) read by
  `from_charset`; bytes invalid in utf8mb4 are an error 1300, in ascii and
  utf8mb3 a warning.
- `_set x'..'` and `_set b'..'` are string nodes with an introducer and an empty
  `path`, so that the name is the text as written; today's parser does not take
  them, and `column_name` must use the item's text when `path` is empty.
- The warnings wait in the session and go first in the next `execute` or
  `prepare`. A refusal there is a `SqlError` out of `sql::parse`: `query`,
  `prepare` and the differential test catch it already, but it must be recorded.
- `type()` and `derivation()` then take a literal's collation from `charset`, at
  the set's default and COERCIBLE; `Session::item_text`'s special case goes.

To write, in this order:

- `session`: `parser_options()` sets `lexer.client`; one method reads a
  statement's bytes, one writes a message's; `execute` and `prepare` convert
  names and values (before `reported()` drops the column's own collation);
  `bind` reads a string parameter in the client's set. A name going out has `?`
  for a stand-in, even to ascii; a value has the byte.
- A failed SET NAMES changes nothing (observed), so the collation is checked
  before character_set_client is set. SET NAMES warns once, not for each of the
  three variables; SET CHARACTER SET warns nothing.
- `user_variable_type`: MEDIUM_BLOB 16777215 in a one-byte set.
- A utf8mb3 value goes to utf8mb3 results unconverted, as MySQL sends it whole
  (`sent_bytes`).
- `column_name` and `alias_name` show a stand-in as `?`; a literal alone loses
  its leading ones.
- Then the literals, the casts, the commands, and the fuzz targets
  (`lexer_fuzz.cpp`, `parser_fuzz.cpp`: `client` from the first byte).

### Step (b), which warning when (observed 2026-12-10)

- SET NAMES utf8 COLLATE utf8mb3_unicode_ci: 3719, then 3778. SET NAMES
  utf8mb3 COLLATE utf8mb3_bin: 1287, then 3778.
- SET character_set_client or character_set_results = utf8mb3: 1287.
- SET collation_connection = utf8_bin: 3778 only, naming `utf8mb3_bin`.
- SET CHARACTER SET utf8mb3: none.
- `N'a'` and CAST(... AS NCHAR): 3720, "NATIONAL/NCHAR/NVARCHAR implies the
  character set UTF8MB3, which will be replaced by UTF8MB4 in a future release.
  Please consider using CHAR(x) CHARACTER SET UTF8MB4 in order to be
  unambiguous." `_utf8'a'` and CONVERT(... USING utf8): 3719.
  CAST(... AS CHAR CHARACTER SET utf8mb3): 1287.
- An introducer takes `x'..'` and `b'..'` too: `_latin1 x'E9'` is é, named as
  written, NOT NULL; `_binary x'61'` is a VAR_STRING of length 1, BINARY.
- `N'ab' 'cd'` is one string, named `ab`, as without the N.

### Step (b), literals and casts probed last (observed 2026-12-10)

- N'..' reads the bytes as sent, as `_utf8mb3'..'` does (from a latin1 client
  HEX(N'é') is C3A9, one character): the two are one case.
- Order: the deprecations of the whole statement (1287, 3719, 3720; CONVERT's
  and CAST's too) come first, then the 1300s in order.
- `_set'..'` has its set's default collation, without the BINARY flag, also
  under SET NAMES utf8mb4 COLLATE utf8mb4_bin; so do CONVERT USING and CAST
  CHARACTER SET. `_utf8mb4 x'..'` is NOT NULL, its length by its characters.
- A literal alone is named by its own value sent to the results' set:
  `_latin1'é'` from utf8mb4 `Ã©`, `_utf8mb3'a😀'` `a????`, N'é' to latin1 the
  byte E9. `_ascii'éa'` and `_binary'éa'` are `a`, the leading bytes past 7F
  dropped, whatever the client; `_binary'é'` has an empty name.
- A generated name keeps a character past the BMP from a utf8mb3 client
  (`1 + 'a😀'` whole); from a utf8mb4 client it is `?`. An alias `a😀` is `a?`
  from a utf8mb4 client, and 1300 from a utf8mb3 one, as a table's name is.
- A 1466 or a message shows no more than that. `1 AS '中'` in latin1 goes back
  whole, as bytes.
- CONVERT('中' USING latin1) and CAST('é' AS CHAR CHARACTER SET ascii) are `?`
  with no warning; CONVERT('a😀' USING utf8mb3) is `a?`, no warning.
- From binary: USING ascii x'E9' is the byte E9 (HEX E9, sent `?`) with 1300;
  USING utf8mb3 or utf8mb4 a byte that is not its own gives NULL with 1300
  ("Invalid utf8mb4 character string: 'E962'"); latin1 takes every byte.
- ascii to ascii warns 1300 again for what is past 7F.

### Step (b), how the code is to be written (decided 2026-12-10)

- The parser's function also takes each CAST and CONVERT node that names a
  character set, not only string literals: MySQL gives every deprecation of a
  statement before its 1300s, and once a mention, which only the parse can do.
  The session keeps the two kinds apart and joins them, deprecations first.
- The parser never backtracks over a taken token, so each node comes once. A
  statement that waits for a lock is parsed again and so warns afresh; what
  waited in the session from its first parse must be dropped.
- `_binary'..'` holds the raw bytes as its value, and its `path` reads them as
  ascii, so that the name drops the leading bytes past 7F.
- `column_name(item, client set)` gives a name held in utf8mb3: a literal alone
  from its own set, anything else from the client's. It goes out by
  `sent_bytes("utf8mb3", results, name)`.
- Values are converted in `Session::execute` before `reported()` puts the
  results' collation in the type's place, so the differential test covers them.
  A binary column's value is sent as it is: `sent_bytes` does not look for
  "binary" itself.
- SET NAMES checks the collation before any variable changes. The variables that
  follow another are set without warning again.
- A 1253 names the collation `utf8mb3_bin` where `utf8_bin` was written.
- A set MySQL knows and Kvasir does not convert is 1235 as an introducer; an
  unknown introducer is 1054 "Unknown column '_foo' in 'field list'".

### Step (b), second part written (2026-12-10; not yet compiled, built or tested)

- `sql/parser`: `ParserOptions::literal`; `_set x'..'`, `_set 0x..` and
  `_set b'..'`; CAST(... AS NCHAR), its set `national`.
- `exec/literal.h/.cpp` (new): `read_literal`, `LiteralWarnings` (deprecations
  apart from 1300s), `introduced` (1235, 1054), `named_set` (1235, 1115),
  `from_client`. `shown_bytes` and `invalid_bytes` are in `charset`.
- `exec/expression`: a literal's type by its introducer; `column_name(item,
  client, connection)` and `held_name`. `exec/cast.cpp`: every set, the bytes of
  a binary operand read in it. LENGTH and INSTR use `own_bytes`.
- `exec/session`: `parse(sent, placeholders)` reads one statement's bytes and
  records every refusal as a `SqlError` (decided: commands.cpp and the
  differential test then need no parser, no line counting and no catch of their
  own); `for_client(text)` for messages and info; `send_columns` for names and
  values; SET NAMES, SET CHARACTER SET, `bind`, `user_variable_type`.
- `Session::refuse_wide_names` (1300 for a utf8mb3 client's name past the BMP:
  the text lexed again, only when it has a byte from F0 up);
  `server/commands.cpp`, the differential test and the fuzz targets on the new
  methods.
- Tests: `exec_literal_test.cpp` (new), and in the charset, expression,
  variables, session, parser and commands tests; five expectations changed, as
  the sets they called refused are spoken now.
- Still to do: the first compile; what the differential test then shows.

### Step (b), by file (read 2026-12-10, before any of it was written)

- `server/commands.cpp`: `query`, `prepare` and COM_INIT_DB hand over the
  client's bytes as they came: the place to read them in character_set_client.
  A waiting statement is kept as text and run again, so keep the bytes sent.
  `definitions`, `respond`, `ok`'s info and `error` send names, values and
  messages as they are: character_set_results there, once for all.
- `exec/session.cpp`: `take_client_collation` and `set` (SET NAMES, CHARACTER
  SET, the variables) go by `default_collation` and `find_collation(name)`,
  which know only the sets sessions speak; `execute` and `prepare` report types
  by `results_collation()`; `bind` takes a string parameter's bytes as they are
  (they are in character_set_client); `eval_settings` gives
  `result_max_bytes` as 4 or 1 (by `widest_character` instead).
- `exec/variables.cpp`: latin1, ascii and utf8mb3 move from
  `column_collations` to `collations`, and out of `other_charsets`.
- `exec/expression.cpp`: a string literal's collation by its introducer
  (`derivation`, about line 545: only binary and utf8mb4 today) and its value
  in the connection's set, with the warning 1300; `text_charset` beside it.
- `exec/cast.cpp` about line 387: CAST ... CHARACTER SET and CONVERT USING take
  utf8mb4 only; the three sets are wanted there too.
- `sql/parser.cpp` `strings` and the introducer (about 1721 and 1779): the
  charset is kept on the node; the bytes as sent are made again from it.
- With character_set_results NULL each column goes in its own set's bytes, so
  what converts a row needs each column's own collation, which `reported()`
  replaces: convert before it, or keep both.

### The first run (2026-12-10), and what it asks for

All observed on 8.4.13.

- **HEX(x)**, one argument (1582 otherwise). Its collation is the connection's,
  COERCIBLE; it may always be NULL. A number, YEAR among them, is 16
  characters long whatever its type; a string is two characters for each byte
  its own set could need (a TEXT or BLOB: its length times its set's widest
  character, times two), so VARCHAR(10) is 80 in utf8mb4 and 20 in latin1; a
  date or time is twice its text; NULL and '' are 0. The type then follows the
  length as the other string functions' do (HEX of a BLOB is MEDIUM_BLOB
  524280 under utf8mb4). Capitals.
  - A string gives its own set's bytes, a hex literal and a date's text too.
  - An integer gives its 64 bits with no leading zeros: 0 is `0`, -1 sixteen F,
    BIGINT UNSIGNED's largest sixteen F. A DECIMAL rounds half away from zero
    (2.5 is 3, -1.5 is FFFFFFFFFFFFFFFE), a DOUBLE half to even (2.5e0 is 2).
  - Past a BIGINT: 7FFFFFFFFFFFFFFF or 8000000000000000, a DECIMAL at once
    past the signed range. With 1292: "Truncated incorrect DECIMAL value:
    '99999999999999999999.0'" for any DECIMAL; "Truncated incorrect INTEGER
    value: '1e30'" for a DOUBLE column (-9223372036854775808 too), and none for
    the literal 1e30. `HEX(-1e30)` and `HEX(1e30+0)` are 1690, "BIGINT value is
    out of range in '-(1e30)'": not to be built now.
- **1267 from a constant.** A constant the chosen collation's set cannot take
  is refused when the collations are aggregated, its own set narrower or not:
  an ascii client's 'é', or a utf8mb3 client's four-byte character, beside a
  utf8mb4 or latin1 string. So `c = 'é'`, CONCAT, IF, LIKE, UNION and
  `_utf8mb4'a' = 'é'` (1267), IN of three (1270), `c = CONCAT('é', 'a')`, and a
  bound parameter (3988). LOCATE, REPLACE and `c = @v` stay 3854. The place is
  the last loop of `aggregate_collations` (`exec/expression.cpp`), which skips
  a set no wider than the chosen one: there, a constant that `converted` loses.
- **SHOW WARNINGS under a _bin collation**: Level and Message are not BINARY
  (nor are SHOW PROCESSLIST's, GRANTS' and CREATE TABLE's strings), while a
  string expression is. `show_warnings` (`exec/session.cpp`) takes `text_type`,
  which sets it.

All three are written (2026-12-10). HEX(-1e30) and HEX(1e30+0) answer
8000000000000000 and 7FFFFFFFFFFFFFFF here, where MySQL gives 1690: a
recorded difference.
