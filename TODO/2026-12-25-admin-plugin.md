# The admin API and its Tir Admin plugin

Status: proposed, 2026-12-25. Nothing is coded. The contract is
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

`ui/` in this repository, as Lir has it, built on a build node: React and TypeScript on `tir-admin-ui` 0.1.7 (contract 1), one
route table with two entries, the standalone page and the plugin's module, built by Vite. The
library brings the overview. Ours: databases, tables, a table, variables, sessions, statistics.
The manifest carries `"password": "/session"`. The Debian package carries the built files.

## Order

1. `server::Sessions` and its tests, with PROCESSLIST's fields as MySQL 8.4 shows them.
2. The settings and the listener, with the kit's fixed routes and credentials.
3. The lists, one at a time, each red first.
4. The page.
5. LLMS.yaml, the guide, the packaging.

## To settle

- Lir's `feature/admin-api` is ahead: its note, `../lir/TODO/2026-12-23-admin-plugin.md`, is to
  be read whole before the listener is written, so the stack's are alike.

## Answered by Tir Admin, 2026-12-25

No Dannan routes until Kvasir is a cluster, and none in `openapi.json` either; routes and screens
then go in together. It proposes the rule for the contract to the coordinator; not waited for.

- The page has `<Overview service="kvasir" copy={copyText} />`, without the `dannan` prop (it
  would show a 404 as a failed reading), `dannanRoutes()` or `dannanSections()`.
- `/api/v1/cluster` answers its own `id`, `next: null` and one member with `id`, `address`,
  `state` ("up") and `version`, all text and none null. The member's `id` is `/api/v1/node`'s,
  by which the page marks "this node". A test holds this shape. The address is therefore a
  setting or the bound one, never left out.
