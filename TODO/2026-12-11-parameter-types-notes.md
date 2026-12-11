# The type of a parameter at the prepare - what MySQL 8.4 answers

Observed on the 8.4.13 reference server, 2026-12-11, from the parameter
definitions COM_STMT_PREPARE sends. The probes are `build/param_matrix.py` and
`build/param_mixed.py` (22 places by 49 neighbours, and the mixed cases);
their answers `build/param_matrix.out`, grouped in `.short`, and
`build/param_mixed.out`, all ignored by git.

## The rule

- An operator or function that types its operands together gives a parameter
  the type of its **first operand, left to right, whose type is known**. The
  others do not count: `? IN (i, d)` and `COALESCE(i, d, ?)` are integers,
  `? IN (s, i)` a string, `? BETWEEN dt AND s` a DATE.
- An expression made only of parameters has no type yet, and takes its
  parent's: `(? + ?) + d`, `-? = d`, `ABS(?) = d`, `COALESCE(?, ?) + d` and
  `IF(i, ?, ?) + d` are DECIMAL; `(? + ?) = i` integers. One typed inside is
  settled there: in `(? + 1) + 1.5` and `d + (? + i)` the `?` is an integer.
- It does not pass into a subquery (`(SELECT ?) + i` is a string), nor through
  what types its own operands: CONCAT, a comparison (`(? = ?) = d`), AND, IS
  NULL.
- With nothing known anywhere, the place's own default holds (below).

## The type given, by the known operand's

| Known operand | Parameter |
|---|---|
| any integer, TRUE, COUNT, LENGTH, a comparison | LONGLONG 21, signed or unsigned as it is |
| DECIMAL, SUM or AVG of an integer, `i / 2` | NEWDECIMAL 67, 30 decimals |
| FLOAT, DOUBLE | DOUBLE 23, 31 |
| VARCHAR, CHAR, ENUM, a string | VAR_STRING 65532, in the operand's collation |
| a latin1 column | VAR_STRING 262140, reported in the connection's collation |
| TEXT | BLOB type, 4294967295, connection's collation |
| VARBINARY, NULL, X'41' | VAR_STRING 65535, binary |
| BLOB | BLOB type, 4294967295, binary |
| DATE, CURDATE() | DATE 40, 0 decimals |
| DATETIME, TIMESTAMP, NOW() | DATETIME 104, 6 decimals |
| TIME | TIME 68, 6 decimals |
| YEAR | YEAR 4, unsigned |
| BIT | BIT 64, unsigned |
| JSON | JSON 4294967292 |

A user variable never set (`@u`) is not a known type: the place's default.

## The places

- Operands typed together: `+ - * / % DIV`, MOD(), the comparisons and `<=>`,
  BETWEEN, IN, `| & ^`, COALESCE, IFNULL, NULLIF, GREATEST, LEAST, INTERVAL(),
  FIELD, STRCMP. IF types its second and third together. CASE types its value
  with the WHENs, and its THENs with ELSE. A row compares item by item.
- Default when none is known: DOUBLE for `+ - * / %`, unary minus, ABS, SUM,
  AVG, POW, SQRT, FLOOR, CEILING, SIGN, RAND; LONGLONG for DIV; binary string
  for `| & ^ ~` and the left of `<<`; a string for the rest.
- A fixed type whatever stands beside it:
  - integer: AND, OR, XOR, NOT, IF's condition, WHERE ?, the right of `<<`,
    LEFT, SUBSTRING, REPEAT, LPAD and LOCATE's numbers, ROUND and TRUNCATE's
    second, CHAR, ELT's first, CAST AS SIGNED and UNSIGNED, INTERVAL ? DAY.
    LIMIT is unsigned.
  - DECIMAL: ROUND, TRUNCATE and FORMAT's first, FROM_UNIXTIME, CAST AS
    DECIMAL, INTERVAL ? SECOND.
  - string: CONCAT, LIKE (binary beside a binary operand), REGEXP, LENGTH,
    UPPER, REPLACE, HEX, MAX, COUNT, GROUP_CONCAT, IS NULL, SET @z, DO, a
    searched CASE's WHEN. BINARY ? and CAST AS BINARY are binary.
  - DATETIME: DATEDIFF, YEAR, DATE_FORMAT, TIMESTAMPDIFF, UNIX_TIMESTAMP, CAST
    AS DATETIME and AS TIME. DATE: CAST AS DATE, `? + INTERVAL 1 DAY`.
- INSERT's, REPLACE's, ON DUPLICATE KEY UPDATE's, INSERT ... SELECT's and
  UPDATE's value is of its column's type by the table above; an expression
  there is typed by its own operands (`VALUES (? + 1)` into a DECIMAL is an
  integer).
- It holds in WHERE, ON, HAVING (an alias too), ORDER BY, subqueries (the
  outer query's columns too), derived tables and each part of a UNION. A bare
  `SELECT ?` in a UNION is a string.
- `? IN (SELECT d ...)` and `? = ANY (SELECT d ...)` are DECIMAL; `(?, 1) IN
  (SELECT d, i ...)` a string.

## Shape proposed for Kvasir, nothing written yet

- `infer_parameters()` walks each expression top-down with an `Evaluator` over
  the sources it already builds, so an operand's type is the one it will have
  when it runs and no second set of rules is kept.
- One function, `parameter_for(const ResultType&)`, is the table above; one
  `operands(expr)` says which arguments are typed together, the fixed types
  and the default.
- Types not followed at first: BIT, JSON and YEAR beside a parameter, if
  Kvasir has no such type.
- EXECUTE needs no new rule: `typed_parameters()` starts from these types.

## At the execute (probed 2026-12-11, `build/param_exec.py`)

The rule of `TODO/2026-12-11-syntax-gaps-notes.md` holds from each type:

- DECIMAL beside `d`: '1.5x' reads 1.5 with 1292 "Truncated incorrect DECIMAL
  value: '1.5x'" (`d = ?` is 1, `d + ?` 3.000... with 30 decimals); 1 stays a
  DECIMAL; a DOUBLE value makes it a DOUBLE, kept after.
- DOUBLE beside `r`: the same with "DOUBLE value". A string beside `s`: 1.5
  is a DECIMAL there, and `s = 1.5` compares as DOUBLEs.
- DATE beside `dt`: '2026-01-02' and 20260102 are the date; 'x' and 5 are NULL
  with 1292 "Incorrect datetime value: 'x'", so IFNULL(?, dt) gives `dt`;
  '2026-01-02 03:00:00' is not equal to the date, so its time is not lost.
- DATETIME beside `dm`: '2026-01-02' is midnight, 1 is NULL with the same
  1292. TIME beside `tm`: '03:04:05.5' is the time, 30405 is 03:04:05.
- IFNULL(?, d) has the parameter's 30 decimals; IFNULL(?, i) of 'x' is 0 with
  "Truncated incorrect INTEGER value".
- COALESCE(NULL, d, ?): the NULL counts as a known operand, so the parameter
  is a binary string and the column a string (250, 1048560).
