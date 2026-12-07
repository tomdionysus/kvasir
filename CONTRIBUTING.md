# Contributing to Kvasir

Everyone taking part follows the [Code of Conduct](CODE_OF_CONDUCT.md).

## Read first

`TODO/ACTIVE.md` is the plan and `TODO/COMPLETED.md` is the record. Kvasir is
the distributed SQL database, a MySQL-compatible, multi-master, leaderless
relational database with ACID transactions, and a hosted system on a stack
with one set of conventions: Dannan the network layer (`../dannan`), Dagda the
store (`../dagda`), Lugh the directory (`../lugh`) and Lir the event system
(`../lir`). `../dagda/TODO/2026-11-03-stack.md` says what each owns. Hosted
systems use Dannan as their network layer and Dagda for what they persist, and
no code is duplicated between the projects. The design is
`TODO/2026-11-15-kvasir-design.md`.

`../dannan/CONTRIBUTING.md` is the reference text for the conventions the
projects share. This file states Kvasir's side of them more briefly; where the
two differ, Dannan's governs, and this file is brought into line.

The four laws and five disciplines (`docs/principles-and-laws.md`, a verbatim
copy of Macha's) govern every change here, cited by number. A change that
touches scheduling, admission, priority, retry or recovery says which law it
serves and which discipline it follows.

## Branches

- `main` is the last stable state. Nothing is committed to it directly; stable
  states reach it by merging `develop`.
- `develop` is where work happens.
- Each feature or milestone is a branch off `develop`, `feature/<short-name>`,
  gated there and squash-merged back into `develop` as one commit.

## Tags and releases

- Tags are exactly `x.y.z` semver: annotated, no `v` prefix, no suffix, cut from
  `main`.
- The tag, the CMake `project(... VERSION ...)` and `--version` are the same
  number.

## Commits

- Subjects are short imperative prose. No emoji, no ticket prefixes.
- Keep unrelated changes in separate commits: a move, a rename, a fix and a feature
  are four commits. A commit that moves files does not change their content.
- A commit message ends with its last line of prose. No tool attribution trailers.

## Building and testing

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKVASIR_BUILD_TESTING=ON -DKVASIR_WARNINGS_AS_ERRORS=ON
cmake --build build -j2
./build/kvasir_tests
```

or `tools/ci.sh release`, which does the same. Dannan is the installed
`libdannan-dev` from the tomcully.com apt repository, found by `find_package`
at the release `KVASIR_DANNAN_VERSION` names; it is never copied in or
fetched. A move to a new Dannan release changes that one line, and
`debian/control`'s bounds. Run the test binary rather than `ctest`.
A real MySQL client library (libmysqlclient 8.4.13 and Connector/C++ 26.10.0,
built from Oracle's source by `cmake/mysql_client.cmake`) drives a node in the
tests only, never in Kvasir itself; it is built once into
`KVASIR_MYSQL_CLIENT_ROOT` (`build-ci/mysql-client` for `tools/ci.sh`).
ASan and TSan (`tools/ci.sh asan`, `tsan`) run once before a feature with code
changes is merged, and to hunt a bug. Until Dannan ships sanitized packages
(Dannan 0.16.0) they, and `fuzz`, build Dannan from its tag with
its own switch, `DANNAN_SANITIZE`, into a prefix under `build-ci/` (cloned
from `../dannan` when there is one, else from the repository
`KVASIR_DANNAN_REPOSITORY` names), and check that the test binary loads it. Hosted CI runs `tools/ci.sh`'s `check`, `release`, `clang`,
`tidy`, `coverage`, `fuzz` and `deb` steps on pushes to `develop` and `main`.
The differential gate replays MySQL 8.4's recorded answers inside
`kvasir_tests`; recording them against a MySQL 8.4 server
(`tools/record_mysql.sh`) is done by hand. The commit protocol's simulations
(Dannan's simulator) and the fuzz targets' smoke runs are in `kvasir_tests`
too.

Write tests from the MySQL 8.4 manual's documented behaviour, the design and
the laws, not from the current behaviour.

## Dependencies

Dannan, Dagda (from the persistence stage), Boost (Asio), OpenSSL, yaml-cpp
(through Dannan's configuration reader), plus GoogleTest for the test build,
which is also gaining Oracle's MySQL Connector/C++, to drive a node as a client
would (tests only, never linked by Kvasir).
Prefer writing something by hand over adding a library, and say so if a
dependency really is the right call. The SQL parser is written by hand, and
nothing of MySQL or MariaDB is linked or copied.

## Layout

One layout for all the projects, as `../dannan/CONTRIBUTING.md` "Layout" gives
it, with `<p>` = `kvasir`: the library target `kvasir` in `kvasir/`, public
headers in `kvasir/include/kvasir/`, subsystems in `kvasir/<subsystem>/`
(`protocol`, `sql`, `catalog`, `exec`, `txn`, `server`), tests in
`kvasir/test/` (one binary `kvasir_tests`), fuzz targets in `kvasir/fuzz/`
(registered with Dannan's fuzz harness), tools in `tools/`. No presets.

## Shared code

What more than one project needs lives once, in the lowest project that needs
it, and the others link it. Kvasir links Dannan's listener, configuration
reader, crypto primitives, logging, time sources, thread-safety contract,
Status surface and test fixtures, and writes none of its own. When Kvasir finds
itself writing something another project has, or needs, it asks that
project's session instead.

## Errors

An operation that could not happen throws (`std::invalid_argument` for a
caller's mistake, `std::runtime_error` or a named subclass for bytes or a
system that refused). An operation that happened returns its result, and one
that happened on more than one node returns its evidence (who answered, what
failed and why), never a bare boolean. A read that finds nothing succeeds with
an empty value. A statement's refusal is its MySQL error: the number, the
SQLSTATE and the message, in MySQL's words.

## Style

- Formatting is `.clang-format` (Google base, 160 columns): run `clang-format -i`
  on the files you changed. Two-space indent, `#pragma once`, braces on the same
  line, headers `.h`.
- `snake_case` for functions, methods, variables and files; `PascalCase` for
  types; private and protected members prefixed with `_`. Namespaces are
  `<project>::<subsystem>`.
- Every source file starts with the Kvasir header block (`CLAUDE.md` has it).
- No emoji anywhere.
- Dependency injection over globals; the only process global is the io context.
- Each component logs through its own scoped logger.
- Thread-safety annotations on every guarded member; contracts declare their
  waits and thread safety beside each operation.
- Comments are sparse and explain intent, not mechanics.

## Plan

`TODO/ACTIVE.md` is the plan and `TODO/COMPLETED.md` is the record. Move items
across as they land.
