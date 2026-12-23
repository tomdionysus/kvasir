# max_allowed_packet as a setting (2026-12-23)

Item 2 of the maintainer's order. Branch `feature/max-allowed-packet`,
worktree `build/wt-packet`, cut from develop.

## Observed on MySQL 8.4.13

From a throwaway container started with `--max-allowed-packet`, one limit at a
time (scripts and client: `build/packet-probe/`; the container is removed; the
reference server was not touched). L is the limit in force. Runs at 1,000,000,
1 MiB (2026-12-24), 32 MiB and 64 MiB are whole. The run at 1 GiB is not evidence past its first
two lines: the client timed out and its later answers are out of step. Two
containers asked for 5 and 1500 never took a connection, and their logs were
not seen: what MySQL makes of a value below 1024 is not known from them.

- The value is rounded down to a multiple of 1024 (1,000,000 is 999,424).
  Above 1 GiB it is 1 GiB, with a warning in the server's log. The minimum,
  1024, is the manual's; not probed. GLOBAL and SESSION both show it.
- A command's payload (its command byte counted) of L - 1 bytes is taken; one
  of L is refused, 1153 (08S01), and the connection closes. The same for a
  payload in several fragments (32 MiB).
- COM_STMT_SEND_LONG_DATA is bounded for each parameter, not the statement:
  exactly L is taken, L + 1 is not; two parameters of 0.9 L each are taken.
  Past it the execute answers 1105 (HY000) "Parameter of prepared statement
  which is set through mysql_send_long_data() is longer than
  'max_allowed_packet' bytes". COM_STMT_RESET clears it.
  An execute whose other parameter had no value answered 1835 first, twice,
  and the 1105 came at the next execute that had both: the error is kept until
  it is told. The data sent ahead is not kept: each execute uses it up.
- NULL with warning 1301 "Result of <name>() was larger than
  max_allowed_packet (<L>) - truncated", past L bytes: REPEAT, CONCAT,
  CONCAT_WS, REPLACE (and SPACE, INSERT, TO_BASE64, which Kvasir has not).
  Exactly L is kept, counted in the result's own bytes (a two-byte character
  stops at L/2 in utf8mb3 and utf8mb4, at L in latin1). HEX, UPPER, REVERSE
  and CONVERT ... USING have no such check (HEX gave 2 L at 1 MiB).
- CAST and CONVERT have the check, on the length asked for and not on the
  result: CHAR(n) with n characters past L, whatever the set, is NULL with
  "Result of cast_as_char() ...", BINARY(n) with n bytes past L "Result of
  cast_as_binary() ...", even of 'a' and even of NULL. n of exactly L is kept,
  and CHAR or BINARY with no length has no check.
- CONCAT stops at the first NULL: a NULL before the overflow gives no warning
  from it, one after does. An argument that is itself NULL by 1301 gives its
  own warning only. CONCAT_WS skips such an argument, keeping its warning, and
  counts its separators (L/2 + 1 + L/2 is past L).
- LPAD and RPAD, when the length asked for, n, is more than the string's c
  characters: the string's bytes in the result's set, and (n - c) times that
  set's widest character, past L (settled 2026-12-24 by the edges at 64 MiB;
  it explains every earlier probe, the utf8mb3 literal's one more included).
  It comes before an empty pad's empty result. A string already that long is
  cut and never refused. A NULL pad is NULL with no warning.
- REPLACE is checked only where it lengthens: a string already past L (HEX's)
  is kept by a replacement no longer than what it replaces, and when nothing is
  found. REPEAT once is the string itself, unchecked. CONCAT of one argument,
  or with '', is checked.
- CAST past L does not evaluate its argument: what that would warn of is not
  said.
- A result's column type and length do not follow the setting: at 32 MiB and
  at 64 MiB they are the same (64 MiB, 268435456 for a length not known).
- One row may be longer than L (two columns of L each).

## What Kvasir does today that differs

- The limit is a constant in four places: `protocol/packet.h` (PacketLimits),
  `server/commands.h` (max_long_data_bytes), `exec/functions.cpp`, and
  `exec/variables.cpp` (the variable shown).
- `PacketReader` takes a payload of exactly L. Its restricted limit, before
  sign-in, is Kvasir's own.
- Long data is bounded for the whole statement, and answers 1153.
- CONCAT, CONCAT_WS and REPLACE are not checked, nor is CAST;
  LPAD and RPAD compare characters, then the result's bytes.

## The shape

- A setting `max_allowed_packet` (flag, KVASIR_MAX_ALLOWED_PACKET, YAML), in
  bytes, default 67108864. SET GLOBAL stays refused until the cluster shares
  settings (the audit's own item).
- It is given once, to `VariableRegistry`; the connection's reader, the
  command phase's long data and the string functions read the variable, so no
  second copy exists. The constant left in `functions.cpp` is only the reported
  length, which does not follow the setting.
- At start: rounded down to a multiple of 1024 as MySQL does; below 1024 or
  above 1 GiB refused, naming the setting (discipline 3, and as `listen.port`
  does). MySQL lowers a value above 1 GiB with a warning instead: a start-up
  difference only, no client sees it.
- `NodeSettings` holds it, `Node` hands it to the registry; `EvalSettings`
  carries it to the functions as it does `div_precision_increment`.
- Tests first, from the list above, seen to fail; then
  `docs/mysql-compatibility.md`, the man page and the shipped config.
