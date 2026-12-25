# The admin API and its Tir Admin plugin

Status: 2026-12-25: step 1 of the order below is coded on `feature/admin-api`; it compiles but for
one test file, mended and not yet rebuilt, and none of its tests has run;
no listener, route or page exists. The contract is
`../tir-admin/docs/admin-api.md`, version 1, with `plugins.md` beside it; what serves it
is Dannan's admin kit (`dannan/admin`, 0.16.0, `docs/guide/admin.md` there). Read for this:
the contract, the kit's headers, and the node as it is on `feature/storage`.

## Where it is built

A branch `feature/admin-api` off `feature/storage`, since the kit needs 0.16.0 and only that
branch and `feature/cross-range` are on it. It merges after both, on the tag.

## What the node lacks today

1. **No HTTP listener.** The node has the MySQL listener only. The admin listener is a second
   one, off unless `admin.port` is set, so a node configured as today serves nothing new.
2. **No list of its sessions.** Each `Connection` is held by its own reads and nothing counts
   them. A `server::Sessions` is needed: a connection enters itself when it starts and leaves
   when it ends, and tells it what it is doing. `information_schema.PROCESSLIST` (refused
   today) and `SHOW PROCESSLIST` need the same thing, so it is made for both, once, with
   MySQL's fields.
3. **No Dannan `Context`.** `admin::DannanRoutes` takes the node's `Nodes`, its HLC and the
   roster's votes, and a Kvasir node of one has none of them until it is a cluster. The contract
   says every service on Dannan serves `/api/v1/dannan/*`. Until then these answer 404, and the
   plugin leaves the library's Dannan screens out.

### What MySQL 8.4.13 shows of a session (observed 2026-12-25, `build/admin/`: `pl.log`, `tcp.log`)

- `SHOW [FULL] PROCESSLIST` lists by Id: Id, User, Host, db, Command, Time, State, Info. It
  takes no LIKE, no WHERE and no GLOBAL (1064). Info is the first 100 characters, whole with FULL.
- An idle session is Command `Sleep`, State empty and not NULL, Info NULL, Time the seconds
  since its last command *began* (a two-second Execute that ended a second ago shows 3); any
  command begins it again, a ping and a reset too. One with no database has db NULL.
- A running one is `Query`, Time the seconds since the statement began, Info the text without
  the spaces before it and the semicolon and spaces after it, a comment before it kept. An EXECUTE by
  name shows the prepared text with its values put in (`SELECT SLEEP(2), 1`);
  COM_STMT_EXECUTE the same, a string quoted and escaped (`'it\'s'`), its Command `Execute`.
- The values put in, by name and by COM_STMT_EXECUTE alike (`build/admin/exec.log`): NULL as
  `NULL`; an integer, a decimal and a double bare (`-7`, `1.50`, `1.5`, `1e100`); a string, a
  binary string, JSON and a DATE or DATETIME in single quotes, a fraction only where there is
  one. In a string `\\`, `'`, `"`, newline, return, NUL and 1A are escaped (`\\`, `\'`, `\"`,
  `\n`, `\r`, `\0`, `\Z`); a tab, `%` and `_` are not. A `?` in a string, a quoted name or a
  comment stays. The prepared text loses its outer spaces and last semicolon too. INFO is
  utf8mb3: a character past the BMP is `?`. (Not matched: MySQL shows a latin1 variable's own
  byte, which breaks the text off.) COM_STMT_EXECUTE's TIME was not seen, the probe's client
  sending none.
- A connection that has not signed in is User `unauthenticated user`, Command `Connect`, State
  `Receiving from client`, Info NULL. Host is `address:port` over TCP.
- A user without PROCESS sees every session of its own user, and no other.
- State: `init` for SHOW PROCESSLIST itself, `executing` for the SELECT over the view,
  `updating` for an UPDATE that waits for a row, `Waiting for table metadata lock` for a
  statement that waits for a definition (and a definition that waits for its users),
  `User sleep` in SLEEP().
- `information_schema.PROCESSLIST` has the same rows, Info whole, in no set order. Its ID is
  unsigned, TIME signed. Reading it warns 1287: `'INFORMATION_SCHEMA.PROCESSLIST' is
  deprecated and will be removed in a future release. Please use performance_schema.processlist
  instead`. SHOW [FULL] PROCESSLIST warns the very same, naming the view.
- KILL, for later: an unknown id is 1094 `Unknown thread id: N`, text and NULL being 0; KILL
  QUERY takes an expression (`KILL QUERY @k`), and ends SLEEP() with 1 and no error.
- The columns' types: `SHOW PROCESSLIST` Id LONGLONG 22 NOT_NULL BINARY NUM, User VAR_STRING
  128, Host 1020, db 256 nullable, Command 64, Time LONG 8 NOT_NULL BINARY NUM, State 120
  nullable, Info 400 nullable (LONG_BLOB 805306368 with FULL), text decimals 31. The view: ID
  LONGLONG 22 NOT_NULL UNSIGNED, USER 128, HOST 1044, DB 256, COMMAND 64, TIME LONG 8 NOT_NULL,
  STATE 256, INFO BLOB 786420; text decimals 0 (lengths in bytes, at utf8mb4). The view's
  types are the same under ORDER BY, and its numbers carry no BINARY flag, unlike SHOW's.
- State of a statement that waits for a row, by statement: `updating` for a one-table UPDATE
  or DELETE; `update` for INSERT ... VALUES (ON DUPLICATE KEY UPDATE too) and REPLACE;
  `executing` for INSERT ... SELECT that waits to write, an UPDATE or DELETE of a join, and a
  SELECT ... FOR UPDATE that scans; `statistics` where the row is read by its whole primary key
  (SELECT ... FOR UPDATE, the SELECT of an INSERT ... SELECT), MySQL reading it while it plans.
- State of DDL that waits: `Waiting for table metadata lock` for ALTER TABLE and TRUNCATE,
  `Waiting for schema metadata lock` for DROP DATABASE.
- The view's INFO holds 65535 bytes, cut to whole characters: 70000 one-byte characters
  show 65535, and as many two-byte ones end at 65534 bytes.
- The 1287 warning (`build/admin/pl2.log`): none at PREPARE, one at each EXECUTE; one for each
  place the statement names the view (a self join has two); before what evaluating warns of
  (1365 after it); a statement refused for an unknown column has its error alone.
- The view through a temporary table (GROUP BY, DISTINCT): the same types. `TIME + 1` is
  LONGLONG 12, so TIME counts as an INT's digits. EXECUTE of a prepared SHOW PROCESSLIST is State
  `init`, Info `SHOW PROCESSLIST`, Command `Query`. FULL's Info length is
  `max_allowed_packet` characters.
- Not probed: State while a commit is decided, and in a COM_STMT_PREPARE.

## The routes, read-only first

From the kit: `/health`, `/ready`, the manifest, the module, `whoami`, `cluster` (a list of
one), `node`, `openapi.json`, and `/session`. Kvasir's own, all lists by the kit's `ListSpec`,
so sorted, filtered and paged by the service:

| Route | Scope | What |
|---|---|---|
| `/api/v1/databases` | `kvasir:read` | name, character set, collation, number of tables |
| `/api/v1/tables` | `kvasir:read` | database, name, columns, collation; `filter[database]` |
| `/api/v1/tables/{database}/{name}` | `kvasir:read` | columns, keys, and the CREATE TABLE text |
| `/api/v1/variables` | `kvasir:read` | name, global value, type, scope, whether settable |
| `/api/v1/statistics` | `kvasir:read` | what COM_STATISTICS answers, as fields |
| `/api/v1/sessions` | `kvasir:sessions.read` | id, user, host, database, command, seconds, state, statement |

- The whole session list sits behind `kvasir:sessions.read`, not only the statement text: users
  and their addresses are other people's data too. `kvasir:admin` includes it, by the kit.
- No table contents are served. A person who wants rows has SQL.
- Database and table names may hold any character, `/` included: the detail route's captures are
  percent-decoded, and a test has such a name.
- Later, each with `kvasir:<area>.write`: ending a session (MySQL's KILL, which Kvasir does not
  have either), users and grants when the SQL surface has them.

## Credentials

The kit's, nothing written here: `TokenVerifier` over `admin.tokens` and `PasswordSignOn` over
`admin.users`, behind `FirstOf`. Admin users are not MySQL accounts: they have scopes, not
grants, and their configuration is apart. Password hashes run on the node's sign-in pool, which
exists for that. Lugh's verifier stays in the optional Lugh plugin.

## TLS

As the contract says: TLS 1.3, `X25519MLKEM768` alone, an ML-DSA-65 certificate for services and
an ECDSA one for browsers, never RSA. The ECDSA certificate is a named Relaxation of its own
(`tls.relaxations.<name>.refuse`), counted and WARNed, apart from the MySQL listener's.

## In the node

`server::Admin` holds the kit's `Api`, `Common`, the lists and the HTTP server, and takes the
catalog, the registry, the statistics, the sessions, the verifiers and the clocks by reference.
`Node` makes it, starts it after the storage is open, and stops it before anything it reads
goes. `/ready` and `/health` answer from one source.

## The page

The maintainer's ruling, 2026-12-25: "Generally, admin interfaces shouldn't care what they're served
under. Especially, because the individual admin interfaces should really be just containers for the
admin plugin for that system - the plugins can be combined in Tir Admin." And: "they're expected to
use the common component library and have compatible styling - there shouldn't be visual or stylistic
jarring between the different system admins." So:

- `ui/` in this repository, built on a build node: React and TypeScript on `tir-admin-ui` 0.1.7
  (contract 1), built by Vite. The plugin module is the admin. The standalone page is the
  one standalone host Tir Admin writes in `tir-admin-ui` for every service: it signs a person on, draws
  the frame and calls this module's own `mount(root, host)`. Kvasir writes no shell (the coordinator,
  2026-12-25). The page waits for the library's tag that has it.
- The library brings the overview. Ours: databases, tables, a table, variables, sessions, statistics.
- No setting holds the admin's own name or origin, and nothing reads `Host` to choose what to serve.
  The admin listener serves the admin alone. The plugin's requests go to
  `host.apiBase` and its links under `host.basePath`.
- The console is let in by the kit's list of allowed origins, empty by default. The page signs on by
  `POST /session` and a bearer token held in memory: no cookie, so no origin to compare.
- The library's components, classes, colours and font only. The standalone page declares Roboto, as
  the library asks. What the library lacks is asked of Tir Admin, not made here.
- The manifest names the password sign-on (`session`). The Debian package carries the built files.
- Tests: the screens' route table is reached only through the plugin module; the sources name no
  origin, colour, font or fixed path; the page works under another name, and under a base not `/`.

Answered by the maintainer, 2026-12-25, through the coordinator:

- Where it is served: at the root of its own host name ("No, drop path. Just domain. But - write in
  such a way as the resulting SPA does not assume it's under the root").
- Routing, the last word: "Proper grown up RESTful paths, no amateur-hour hash or query routing, real
  paths, path base injection (that's what the admin shell is for), refreshes work properly, hard
  linking works properly. No exceptions." So:
  - every screen has a real path (`/databases/app/tables/orders`), none in a hash or a query;
  - how the base is given is one design for every service, accepted by the coordinator 2026-12-25:
    `../tir-admin/docs/admin-base.md`. It is the reference; what follows is our part of it.
  - The base is a setting of the admin listener (`/`, or a path that starts and ends with `/`), checked
    when the node starts, never read from a request. The server sees the address the browser sees.
    Serving under a base, and filling it into the page, are Dannan 0.17.0's; until that pin the
    listener is written on the kit as it is, at its root, and the setting is not offered.
  - The plugin: the router's basename is `host.basePath`; calls go to `host.apiBase` + `/api/v1/...`;
    its files are found beside its module (`import.meta.url`); a screen's path is built with the
    library's helper, a segment at a time, never by joining strings.
  - The page answers every GET or HEAD under the base except the reserved names, by the first
    segment as sent: `assets`, `api`, `.well-known`, the module's prefix (`admin`), `session`, `health`,
    `ready`. An extension decides nothing. No screen of ours has one of those names or `signed-on`
    as its first segment (`sessions` is not `session`). What does not exist is our not-found screen.
  - A database or table may be named `.` or `..` in MySQL, quoted, and no address can hold that as a
    segment. The spelling is one for every service (G in `admin-base.md`, accepted by the
    coordinator 2026-12-25): a name that is any number of `~` followed by nothing, `.` or `..`
    gets one more `~` before it, and one is taken off when read. So `.` is `~.`, `..` is `~..`, `~.` is
    `~~.`, and every other name, `~x` too, is as it is. No two names share an address. The library's
    helper writes it on the page; Dannan's kit reads it in 0.17.0, on the routes that mark it, so
    ours are marked then and nothing of it is written here.
  - A list's paging, filters and sort may be in the query; the screen never is.
  - The manifest's `entry` and `password` have no leading slash (`../tir-admin/docs/plugins.md`).
  The gate: the library's source check, and its `checkRouting` in Playwright Test 1.66.1 on the built
  admin under a base that is not `/`: a hard link, a refresh and a link inside, each also with a dotted
  name, a trailing dot and a `%2F` in the path; a trailing slash; an unknown screen; a hard link opened
  signed out. Ours add the names `.`, `..`, `~.` and `~x`. Red first; no admin page merges without them.
- The theme: "Dark and light", in `tir-admin-ui`. No colours here, so nothing to do but the tag.

With Tir Admin, put there by the coordinator (not to be sent again): the standalone host, and a block
for preformatted text (a CREATE TABLE statement).

For the optional Lugh plugin, not begun: Lugh's `RelyingParty` is destroyed in an `on_stop` step, while
the io threads still run, and never after `run_node_program` has returned (Lugh 902ce5f, untagged,
mends keys and tokens that arrive after `stop()`).

## Order

1. `server::Sessions` and its tests, with PROCESSLIST's fields as MySQL 8.4 shows them.
2. The settings and the listener, with the kit's fixed routes and credentials.
3. The lists, one at a time, each red first.
4. The page, when the library's tag has the shell and Kvasir is on Dannan 0.17.0 (the base).
5. LLMS.yaml, the guide, the packaging.

## To settle

- Nothing. Lir's note, `../lir/TODO/2026-12-23-admin-plugin.md`, was read whole on 2026-12-25 and
  this design agrees with it: the kit's `Api`, `ListSpec` and verifier port, routes given the
  ports they read, percent-encoded names in paths, the server started after the store and stopped
  first. When Kvasir is a cluster, the sessions list follows its clients list: every node asked,
  and one that does not answer named in `unanswered`, never left out in silence.

## Answered by Tir Admin, 2026-12-25

No Dannan routes until Kvasir is a cluster, and none in `openapi.json` either; routes and screens
then go in together. It proposes the rule for the contract to the coordinator; not waited for.

- The page has `<Overview service="kvasir" copy={copyText} />`, without the `dannan` prop (it
  would show a 404 as a failed reading), `dannanRoutes()` or `dannanSections()`.
- `/api/v1/cluster` answers its own `id`, `next: null` and one member with `id`, `address`,
  `state` ("up") and `version`, all text and none null. The member's `id` is `/api/v1/node`'s,
  by which the page marks "this node". A test holds this shape. The address is therefore a
  setting or the bound one, never left out.
