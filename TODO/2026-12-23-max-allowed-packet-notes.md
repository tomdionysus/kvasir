# max_allowed_packet as a setting (2026-12-23)

Item 2 of the maintainer's order. Branch `feature/max-allowed-packet`,
worktree `build/wt-packet`, cut from develop; no code written yet.

## Observed on MySQL 8.4.13

From a throwaway container started with `--max-allowed-packet`, one limit at a
time (scripts and client: `build/packet-probe/`; the container is removed; the
reference server was not touched). L is the limit in force. Runs at 1,000,000,
32 MiB and 64 MiB are whole. The run at 1 GiB is not evidence past its first
two lines: the client timed out and its later answers are out of step.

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
  it is told.
- NULL with warning 1301 "Result of <name>() was larger than
  max_allowed_packet (<L>) - truncated", past L bytes: REPEAT, CONCAT,
  CONCAT_WS, REPLACE (and SPACE, INSERT, TO_BASE64, which Kvasir has not).
  Exactly L is kept. HEX, UPPER and REVERSE have no such check (HEX gave
  999,426 bytes at 999,424).
- CONCAT stops at the first NULL: a NULL before the overflow gives no warning
  from it, one after does.
- LPAD and RPAD: the length asked for times the widest character of the
  result's set, past L: 4 for utf8mb4 (L/4 kept, L/4 + 1 not), 1 for binary.
  A string already that long is cut and never refused. For latin1 and utf8mb3
  literals L/2 and L/3 + 1 characters were kept, which fits their own widths
  or none: the edge at L is not probed.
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
- CONCAT, CONCAT_WS and REPLACE are not checked; LPAD and RPAD compare
  characters, then the result's bytes.

## The shape

- A setting `max_allowed_packet` (flag, KVASIR_MAX_ALLOWED_PACKET, YAML), in
  bytes, default 67108864. SET GLOBAL stays refused until the cluster shares
  settings (the audit's own item).
- It is given once, to `VariableRegistry`; the connection's reader, the
  command phase's long data and the string functions read the variable, so no
  second copy exists. The constant left in `functions.cpp` is only the reported
  length, which does not follow the setting.
- To settle: out of range at start is refused by name (discipline 3) or
  clamped with a warning as MySQL does.
- Tests first, from the list above, seen to fail; then
  `docs/mysql-compatibility.md`, the man page and the shipped config.
