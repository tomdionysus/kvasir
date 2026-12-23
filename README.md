# Kvasir - The Distributed Relational Database

[![Release](https://img.shields.io/github/v/tag/tomdionysus/kvasir?sort=semver&label=release)](https://github.com/tomdionysus/kvasir/tags)
[![CI](https://github.com/tomdionysus/kvasir/actions/workflows/ci.yml/badge.svg)](https://github.com/tomdionysus/kvasir/actions/workflows/ci.yml)
[![codecov](https://codecov.io/gh/tomdionysus/kvasir/branch/develop/graph/badge.svg)](https://codecov.io/gh/tomdionysus/kvasir)
[![CodeQL](https://github.com/tomdionysus/kvasir/actions/workflows/codeql.yml/badge.svg)](https://github.com/tomdionysus/kvasir/actions/workflows/codeql.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

Kvasir is a MySQL-compatible relational database. Any MySQL 8.4 client, driver or
tool connects to a Kvasir node and speaks SQL to it as it would to MySQL. Kvasir is
written to become a leaderless, multi-master cluster with ACID transactions, on
[Dannan](https://github.com/tomdionysus/dannan), the network layer, and
[Dagda](https://github.com/tomdionysus/dagda), the store.

**Kvasir is a prototype.** It is not ready for any data you need to keep, and it will
stay a prototype until it has a durable store and has been tested on a cluster.
Today it is one node, in memory: it keeps nothing on disk and does not yet join other
nodes, so everything is lost when the node stops. It therefore starts only at the
`ephemeral` acknowledgement level, whose promise is exactly that.

## Project map

[`LLMS.yaml`](LLMS.yaml) describes this project for people and for AI agents:
what it is, how to integrate with it, the standards it follows and where the
documentation is.

## Install

The releases from 0.1.1 on are for Debian 13 (x86-64 or arm64) in the
tomcully.com apt repository; 0.2.0 needs Dannan 0.15 and OpenSSL 3.5, which
apt brings. They are the same prototype: one node, in memory.

```
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install kvasir
```

## Build

What this branch adds since the last release is built from source. It needs a C++20
compiler (GCC 14 or Clang 19), CMake 3.24 or later, OpenSSL 3.5, Dannan's
development package (`libdannan-dev` 0.15, which brings the Boost, 1.92.0, and
yaml-cpp it was built with) from the tomcully.com apt repository, and
GoogleTest and Debian's MariaDB client library (`libmariadb-dev`, which the
tests drive a node with) for the tests. Dannan is always the installed
package, found by `find_package`; `-DKVASIR_DANNAN_VERSION` names another
release. On Debian 13:

```
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install g++ cmake ninja-build pkg-config libdannan-dev libssl-dev libgtest-dev libmariadb-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKVASIR_BUILD_TESTING=ON
cmake --build build
./build/kvasir_tests
```

The node is `build/kvasir-node`.

## Run a node

A node needs a TLS certificate and key (clients sign in only over TLS), at least one
account, and an acknowledgement level, which has no built-in default.

1. Make a credential for each account. The password is read from standard input:

   ```
   echo 'a password' | kvasir-node hash-password
   ```

2. Start the node with the certificate chain and key, the account and the level:

   ```
   kvasir-node --tls-certificate node.pem --tls-key node.key --ack-level ephemeral \
               --users "root:<credential>" [--listen-host 0.0.0.0] [--listen-port 3306]
   ```

3. Connect with any MySQL client:

   ```
   mysql -h <node> -u root -p --ssl-mode=REQUIRED
   ```

Every setting is a command-line flag, a key in the settings file (`--config PATH`,
`$KVASIR_CONFIG`, or `/etc/kvasir/config.yaml`), a key in `secrets.yaml` beside it,
or a `KVASIR_*` variable; `docs/man/kvasir-node.1` lists them. SIGINT or SIGTERM stops the
node.

## What a node does

Kvasir is "MySQL compatible, not MySQL based": the MySQL 8.4 Reference Manual and its
client/server protocol are the specification, and nothing of MySQL is copied. Each
behaviour is tested, and a differential gate replays 5018 statements, among them what
Connector/J, Python's and Go's drivers send as they connect and the queries behind
Connector/J's metadata calls, and compares every column's type, length, flags,
value and error with what a MySQL 8.4.13 server answered: all 5018 match.
Connector/J's `getTables` and `getColumns` against a running node answer as
MySQL's do, field for field.

MySQL 8.4 is the reference Kvasir is measured against, and the floor it must reach:
anything a client can do against MySQL 8.4 is to work against Kvasir, at the same
scale, with MySQL's own limits as the only limits. What is not covered yet is
refused with MySQL's error for it, and each such gap is a defect in the plan, not a
choice.

- **Connections.** The MySQL client/server protocol over TLS, `caching_sha2_password`
  only, accounts from the settings with Argon2id credentials, and a back-off on
  failed sign-ins.
- **Statements.** SELECT (DISTINCT, WHERE, GROUP BY, HAVING, ORDER BY, LIMIT) over
  inner and outer joins, derived tables and subqueries; UNION, INTERSECT and EXCEPT;
  INSERT (with IGNORE, ON DUPLICATE KEY UPDATE and SELECT) and REPLACE; UPDATE and
  DELETE over one table or several; CREATE and DROP of databases and tables, ALTER
  DATABASE, SHOW DATABASES, TABLES, CREATE DATABASE, CREATE TABLE, WARNINGS and
  ERRORS, `information_schema`'s tables that drivers read, SET (variables, NAMES,
  CHARACTER SET), USE, and prepared statements, through the protocol and as SQL.
- **Transactions.** BEGIN, START TRANSACTION, COMMIT and ROLLBACK at READ COMMITTED,
  REPEATABLE READ and SERIALIZABLE over multi-version rows, with row and range locks,
  locking reads, lock waits, the lock-wait
  timeout and deadlock detection, answered with MySQL's errors.
- **Types and expressions.** MySQL's integer, decimal, float, string and temporal types,
  keys
  and AUTO_INCREMENT; MySQL's result types, exact decimals, overflow, division and
  conversion rules.
- **Functions.** The aggregates (COUNT, SUM, AVG, MIN, MAX, the bit and variance
  families), the flow control functions, and the common string, number,
  date and time functions.
- **Collations.** utf8mb4_0900_ai_ci and _as_cs from Unicode's UCA 9.0.0 table,
  utf8mb4_unicode_ci and utf8mb3_unicode_ci from its 4.0.0 table, the general_ci
  collations, latin1_swedish_ci, and the binary ones, under MySQL's
  coercibility rules.

Not yet built, and refused, as not supported (1235) or as a syntax error (1064):
ALTER TABLE, foreign keys and CHECK constraints, common table expressions, window
functions, views, stored programs, users and grants, and the BIT, ENUM,
SET, JSON and spatial types. `docs/mysql-compatibility.md` has the full coverage and
the known differences.

## Where it is going

The design is `TODO/2026-11-15-kvasir-design.md` and the plan, in order, is
`TODO/ACTIVE.md`. In short: the node's state in Dagda; the commit protocol proven in
Dannan's deterministic simulator; then the cluster. A table's rows are split into
ranges, each replicated across failure domains and decided by Dannan's leaderless
agreement, so that every node takes every statement with no leader and no failover.

Each session will choose how far a commit has gone before it is answered, a standard
shared with Mimir and Dagda:

| `ack_level` | The node answers | An answered commit is lost if |
|---|---|---|
| `ephemeral` | after its local checks | the node stops first (the only level Kvasir keeps today) |
| `persisted` | once one node's disk has it | that disk is lost first |
| `decided` | once a majority has agreed it, in memory | a majority of its replicas lose power together |
| `replicated` | once a majority has it on disk | never, while a majority's disks survive |

## The Tir stack

Kvasir is one of the Tir stack, projects each in its own repository, sharing one set of
conventions and no duplicated code:

- [Dannan](https://github.com/tomdionysus/dannan), the network layer: reachability,
  membership, leaderless agreement, identity and the shared primitives.
- [Dagda](https://github.com/tomdionysus/dagda), the store.
- [Mimir](https://github.com/tomdionysus/mimir), the key-value database, Kvasir's
  sibling.
- [Lugh](https://github.com/tomdionysus/lugh), the directory and sign-on.
- [Lir](https://github.com/tomdionysus/lir), the event system.

## Development

`tools/ci.sh` runs one step at a time: `check` (header blocks and formatting),
`release`, `clang`, `tidy`, `coverage` and `deb`, which CI runs on each push,
and `fuzz`, `asan` and `tsan`, run before a release. `deb` builds a Debian package
(`docs/packaging.md`) to keep the packaging working; only a release's are published.
Build options are
`KVASIR_BUILD_TESTING`, `KVASIR_BUILD_FUZZING` (clang with libFuzzer),
`KVASIR_WARNINGS_AS_ERRORS` and `KVASIR_DANNAN_VERSION` (the Dannan release).

Conventions: [CONTRIBUTING.md](CONTRIBUTING.md). Everyone taking part follows the
[Code of Conduct](CODE_OF_CONDUCT.md).

## Licence

Copyright (C) 2026 Tom Cully. Licensed under the GNU GPLv3; see `LICENSE`. Unicode's
data files in `kvasir/data/unicode/` are under the Unicode License v3, beside them.
