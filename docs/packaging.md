# Packaging

Kvasir is packaged for Debian trixie, on x86-64 and arm64, as:

- `kvasir`: `kvasir-node`, its settings, its systemd unit and its manual page.
  Kvasir's own library is linked into the binary: no other program links it, so
  there is no library or development package. Dannan's shared library comes
  from Dannan's package, `libdannan0.15`, through `${shlibs:Depends}`.
- `kvasir-dbgsym`: its debug symbols.

The package is built with debhelper from `debian/`, driving the CMake build.
Dannan is always the installed package, never a copy: the build finds it with
`find_package(dannan <version> CONFIG)`, links Kvasir's static library into
`kvasir-node`, and defines the install rule for the binary. `debian/` adds the
rest.

## What it installs

| Path | What |
|---|---|
| `/usr/bin/kvasir-node` | the node |
| `/etc/kvasir/config.yaml` | the settings, a conffile: listen address and port, the TLS certificate and key paths, `ack_level: ephemeral` |
| `/etc/kvasir/secrets.yaml` | the accounts, made by the first install with no accounts, mode 0600, owned by `kvasir`; never replaced, removed on purge |
| `/var/lib/kvasir` | the node's state directory (systemd's `StateDirectory`); empty in this release |
| `kvasir.service` | the systemd unit, installed disabled and not started |
| `kvasir-node(1)` | the manual page |

The system user and group `kvasir` are made by `systemd-sysusers`. Before
enabling the unit, put the certificate and key where `config.yaml` says
(`/etc/kvasir/node.pem` and `node.key`, readable by `kvasir`) and add an
account to `secrets.yaml`; the README's "Run a node" says how.

## Building

On Debian trixie, natively for the machine's architecture, from a git
checkout, with the tomcully.com apt repository, which holds Dannan's
packages, in apt's sources:

```sh
sudo curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
sudo apt update
sudo apt install dpkg-dev
sudo apt build-dep ./
tools/build-deb.sh
```

The packages are written to `build-deb/`. The tests run inside the build,
all of them, those that drive a node with Debian's MariaDB client included
(`libmariadb-dev` is a build dependency for them); `DEB_BUILD_OPTIONS=nocheck`
skips them.

`tools/ci.sh deb` does all of it in a clean trixie (GitHub's container, or
`docker run debian:trixie` on a build node): the apt repository added, Dannan's
packages installed from it by the build dependencies, then Kvasir's, then
lintian. CI runs it on x86-64 and arm64 and fails on any lintian error or
warning.

A release's packages, x86-64 and arm64, are built by
`.github/workflows/deb.yml` on GitHub runners, in a clean trixie. (Until 0.1.1
arm64 was built on a build node; the build nodes keep an older Dannan
installed for other projects.) It is started by hand for a version and builds
that tag, or the branch `deb/<version>` where an old release needs a packaging
fix, against Dannan's published packages, with the tests and lintian as above:
`gh workflow run deb.yml -f version=0.2.1`. The packages are the run's
artifacts, one for each architecture.
Both are staged for the tomcully.com apt repository, which the maintainer signs
and publishes.

## Versions

The version comes from `git describe`. The tag `0.1.0` gives `0.1.0`; a build
three commits later gives `0.1.0+git3.gabc1234`, which sorts after `0.1.0` and
before `0.1.1`. Release tags sit on `main`, so a build on `develop`, where none
is reachable, gives the tree's version and the commit, `0.1.0+git.gabc1234`.
Uncommitted changes add `.dirty`. A build of a tag must match
`project(kvasir VERSION ...)` in `CMakeLists.txt`, or the script refuses it.
Only builds of a tag are released.
