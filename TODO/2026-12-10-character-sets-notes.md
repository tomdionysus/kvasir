# Character sets after utf8mb3: what MySQL 8.4.13 does (observed 2026-12-10)

latin1 and ascii are being built (the plan says how far). MySQL has 41 character sets. The order proposed here: latin1 and
ascii first, with their default and `_bin` collations, as older schemas and
tools use them most; the rest by demand, each refused (1235) until then.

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

Written, not yet built or committed: utf8.h, charset, collation, casing,
variables and their unit tests (the first four items), `expression.{h,cpp}`
and `functions.cpp`. "Where the code stands", at the end, says what is left.
`catalog/table.cpp`, `exec/ddl.cpp` and `create_database` need no change.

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
- Kvasir has no HEX, COLLATION or COERCIBILITY, so the differential statements
  show bytes by LENGTH and by comparing. SHOW CREATE TABLE goes in the session
  tests, as the recorder keeps only its first line.

### Where the code stands (2026-12-10, written but never compiled)

Written: `expression`, `functions`, `cast`, `store` and `ddl`, all of them.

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
  `TableColumns::column` for a table's, by `item_operand` for an expression,
  and by `select_set` for a joined column. `select_set` converts each part's
  strings to the joined collation; INSERT ... SELECT stores by
  `operand_charset`. `derived_view` needs no change: a column's `type` is in
  its own collation already (`reported()` alone gives the client's).

Left to write, all in `session.{h,cpp}` (the tree does not compile until then):

1. `select_set` calls `part_of`, not yet written. The parts are now plain
   ResultSets: drop `SetPart` and `set_part` from session.h, make `part_of` a
   lambda that runs `select`, adds `_warnings` to `warnings` and gives the
   result, and read `part.columns` and `part.rows` for `part.result.*`.
2. `item_operand` only where operands are wanted: a member flag, false inside
   `nested_select` unless `query_operands` asks (restored by its `Restore`),
   true while `select_set` runs its parts and INSERT ... SELECT its source,
   and restored when either throws. The four places that push an expression's
   column leave `text` empty without it.

To check when it first compiles: that STRCMP evaluates both arguments before a
mix matters; that a row subquery's types and operands are the same length;
that `store.cpp` includes `charset.h`, and Dannan's `base.h` only if used; that
`lower_text` is defined before its first use.
