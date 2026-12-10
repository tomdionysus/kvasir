# Character sets after utf8mb3: what MySQL 8.4.13 does (observed 2026-12-10)

Not built. MySQL has 41 character sets. The order proposed here: latin1 and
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
duplicate of 'ab ', so it pads; `_bin` was not probed.

- `latin1_bin`, `ascii_bin`: the byte itself.
- `ascii_general_ci`: a-z as A-Z, the rest itself.
- `latin1_swedish_ci` (the default): a-z as A-Z; 80 to BF themselves; from C0,
  a letter with an accent as its base letter, except Ä Æ ä æ 5C, Å å 5B,
  Ö ö 5D, Ü ü as Y (59), Ð ð as D, Ø ø D8, Þ þ DE; ×, ß, ÷ and ÿ themselves.
- `latin1_german1_ci`, `latin1_general_ci` and `latin1_general_cs` have
  tables of their own. All the tables are made again by
  `WEIGHT_STRING(CONVERT(UNHEX(..) USING latin1) COLLATE ...)` over 0 to 255.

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

## To probe before code

PAD SPACE of `_bin`; a result's character latin1 lacks; a connection whose
handshake asks for id 8; LIKE, LOCATE, UPPER and LOWER over latin1; index
order; ORDER BY a converted column.
