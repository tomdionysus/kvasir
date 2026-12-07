#!/bin/sh
#
# Kvasir - The Distributed Relational Database
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#
# One CI step on Debian 13, as the nodes have it, in GitHub's runner, a local
# container or a Pi; .github/workflows/ci.yml runs each as its own job.
#
#   tools/ci.sh check      the header block on every source, and clang-format
#   tools/ci.sh release    g++ release build, warnings as errors, and the tests
#   tools/ci.sh clang      the same with clang++ (and -Wthread-safety)
#   tools/ci.sh tidy       clang-tidy's use-after-move check, warnings as errors
#   tools/ci.sh asan       AddressSanitizer and UndefinedBehaviorSanitizer
#   tools/ci.sh tsan       ThreadSanitizer
#   tools/ci.sh coverage   a coverage build's tests; lcov report build-ci/coverage.info
#   tools/ci.sh fuzz       each libFuzzer target for KVASIR_FUZZ_SECONDS (60), side by side
#   tools/ci.sh deb        Kvasir's package against Dannan's from the apt repository, its
#                          tests inside the build, and lintian (as root in a clean trixie:
#                          it installs packages)
#
# Builds go under build-ci/ (KVASIR_CI_OUT to move it), one job per CPU
# (KVASIR_CI_JOBS to set it: 2 on the shared build nodes). Dannan is the
# installed libdannan-dev, from the tomcully.com apt repository
# (https://tomcully.com/apt/tomcully.sources), found by find_package at the
# version CMakeLists.txt names. Until Dannan ships sanitized packages (0.16.0), asan, tsan and fuzz build Dannan from that version's
# tag with its own switch, DANNAN_SANITIZE, and install it into a prefix under
# build-ci/ that the build finds first; the tag is cloned from the sibling
# checkout when there is one, else from its repository
# (KVASIR_DANNAN_REPOSITORY to name another). The tests' MySQL client libraries
# are built once, into build-ci/mysql-client, and every step after finds them
# there (cmake/mysql_client.cmake). Needs g++ cmake ninja-build pkg-config
# libdannan-dev libssl-dev libgtest-dev libtirpc-dev libncurses-dev, zlib1g-dev
# for the steps that build Dannan, and for its step clang, libclang-rt-19-dev,
# clang-format, clang-tidy or lcov.

set -eu

top=$(cd "$(dirname "$0")/.." && pwd)
out=${KVASIR_CI_OUT:-$top/build-ci}
jobs=${KVASIR_CI_JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}
step=${1:-}
# The Dannan release, read where it is set; its tag is the same number.
dannan_version=$(sed -n 's/^set(KVASIR_DANNAN_VERSION "\([0-9.]*\)".*/\1/p' "$top/CMakeLists.txt")
[ -n "$dannan_version" ] || { echo "no KVASIR_DANNAN_VERSION in CMakeLists.txt" >&2; exit 1; }
if [ -z "${KVASIR_DANNAN_REPOSITORY:-}" ]; then
  if [ -d "$top/../dannan/.git" ]; then
    KVASIR_DANNAN_REPOSITORY=$top/../dannan
  else
    KVASIR_DANNAN_REPOSITORY=https://github.com/tomdionysus/dannan.git
  fi
fi

# Warnings are errors in every build but the sanitizers': instrumented, g++
# warns inside libstdc++ and Asio, not in Kvasir.
configure() {
  dir="$1"
  shift
  cmake -S "$top" -B "$out/$dir" -G Ninja -DKVASIR_BUILD_TESTING=ON -DKVASIR_WARNINGS_AS_ERRORS=ON $client "$@"
  cmake --build "$out/$dir" -j "$jobs"
}
client="-DKVASIR_MYSQL_CLIENT_ROOT=$out/mysql-client -DKVASIR_MYSQL_CLIENT_JOBS=$jobs"

# Dannan from its tag, instrumented by its own switch (address or thread),
# built with the compiler of the step and installed into a prefix the step's
# configure names; kept between runs, keyed by version, sanitizer and
# compiler. The tools and tests are left out: Kvasir runs none of them.
sanitized_dannan() {
  prefix="$out/dannan-$dannan_version-$1-${CXX:-c++}"
  if [ ! -f "$prefix/lib/cmake/dannan/dannanConfig.cmake" ]; then
    rm -rf "$prefix" "$prefix-src" "$prefix-build"
    git clone --quiet --depth 1 --branch "$dannan_version" "$KVASIR_DANNAN_REPOSITORY" "$prefix-src"
    cmake -S "$prefix-src" -B "$prefix-build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDANNAN_SANITIZE="$1" \
      -DCMAKE_INSTALL_LIBDIR=lib -DDANNAN_BUILD_TOOLS=OFF -DDANNAN_BUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$prefix"
    cmake --build "$prefix-build" -j "$jobs"
    cmake --install "$prefix-build"
    rm -rf "$prefix-src" "$prefix-build"
  fi
}
if [ -z "${KVASIR_DANNAN_REPOSITORY:-}" ]; then
  if [ -d "$top/../dannan/.git" ]; then
    KVASIR_DANNAN_REPOSITORY=$top/../dannan
  else
    KVASIR_DANNAN_REPOSITORY=https://github.com/tomdionysus/dannan.git
  fi
fi

# The test binary and the Dannan it loads both carry the sanitizer: their
# undefined symbols name the runtime's entry points (`prefix`, __asan_ or
# __tsan_). Kvasir's library is static, inside the binary.
instrumented() {
  # The library the binary loads, not whatever else is installed.
  library=$(ldd "$1/kvasir_tests" | awk '$1 ~ "^libdannan\\.so" { print $3 }')
  if [ -z "$library" ]; then
    echo "$1/kvasir_tests loads no libdannan" >&2
    exit 1
  fi
  for file in "$1/kvasir_tests" "$(readlink -f "$library")"; do
    count=$(nm -D --undefined-only "$file" | grep -c "$2" || true)
    if [ "$count" -eq 0 ]; then
      echo "$file is not instrumented: no $2 symbols" >&2
      exit 1
    fi
    echo "$file: $count $2 symbols"
  done
  case "$library" in
    "$out"/*) ;;
    *) echo "$1/kvasir_tests loads $library, not the instrumented Dannan under $out" >&2; exit 1 ;;
  esac
}

case "$step" in
  check)
    cd "$top"
    missing=0
    for f in $(git ls-files '*.h' '*.cpp' '*.h.in'); do
      if ! head -3 "$f" | grep -qx '// Kvasir - The Distributed Relational Database'; then
        echo "no header block: $f"
        missing=1
      fi
    done
    [ "$missing" = 0 ]
    git ls-files '*.h' '*.cpp' | xargs clang-format --dry-run -Werror
    ;;
  release)
    configure release -DCMAKE_BUILD_TYPE=Release
    "$out/release/kvasir_tests"
    ;;
  clang)
    CXX=clang++ configure clang -DCMAKE_BUILD_TYPE=Release
    "$out/clang/kvasir_tests"
    ;;
  asan)
    # Kvasir's own targets take the flags Dannan's switch gives it.
    sanitized_dannan address
    flags="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined"
    configure asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKVASIR_WARNINGS_AS_ERRORS=OFF -DCMAKE_PREFIX_PATH="$prefix" \
      -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXE_LINKER_FLAGS="$flags" -DCMAKE_SHARED_LINKER_FLAGS="$flags"
    instrumented "$out/asan" __asan_
    ASAN_OPTIONS=detect_stack_use_after_return=1 UBSAN_OPTIONS=print_stacktrace=1 "$out/asan/kvasir_tests"
    ;;
  tsan)
    sanitized_dannan thread
    flags="-fsanitize=thread -fno-omit-frame-pointer"
    configure tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKVASIR_WARNINGS_AS_ERRORS=OFF -DCMAKE_PREFIX_PATH="$prefix" \
      -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXE_LINKER_FLAGS="$flags" -DCMAKE_SHARED_LINKER_FLAGS="$flags"
    instrumented "$out/tsan" __tsan_
    # Dannan's suppressions, installed with it: TSan's blind spots in Asio
    # (its executor count's fence above all), named there once.
    suppressions="$prefix/share/dannan/tsan-suppressions.txt"
    [ -f "$suppressions" ] || { echo "no $suppressions" >&2; exit 1; }
    TSAN_OPTIONS="halt_on_error=1 second_deadlock_stack=1 suppressions=$suppressions" "$out/tsan/kvasir_tests"
    ;;
  coverage)
    configure coverage -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS=--coverage -DCMAKE_EXE_LINKER_FLAGS=--coverage -DCMAKE_SHARED_LINKER_FLAGS=--coverage
    find "$out/coverage" -name '*.gcda' -delete
    (cd "$out/coverage" && ./kvasir_tests)
    ignore=inconsistent,inconsistent,mismatch,negative,unused
    # A closing brace after a returned object is a line gcov counts and never
    # runs; it is not code.
    lcov --quiet --capture --directory "$out/coverage" --ignore-errors "$ignore" --filter brace,blank --output-file "$out/all.info"
    lcov --quiet --extract "$out/all.info" "$top/kvasir/*" --ignore-errors "$ignore" --output-file "$out/library.info"
    lcov --quiet --remove "$out/library.info" "$top/kvasir/test/*" "$top/kvasir/fuzz/*" --ignore-errors "$ignore" --output-file "$out/coverage.info"
    rm "$out/all.info" "$out/library.info"
    lcov --summary "$out/coverage.info" --ignore-errors "$ignore"
    ;;
  tidy)
    # Configured, not built: clang-tidy reads the compile commands. Use after
    # move counts the unsequenced kind too, a value moved into one argument
    # and read in another (the stack's rule, 2026-11-20).
    # The client test's headers come from the MySQL client build, so it runs
    # first (once; later configures find it).
    CXX=clang++ cmake -S "$top" -B "$out/tidy" -G Ninja -DKVASIR_BUILD_TESTING=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON $client
    cmake --build "$out/tidy" -j "$jobs" --target kvasir_mysql_client
    tidy=$(command -v run-clang-tidy || command -v run-clang-tidy-19)
    "$tidy" -p "$out/tidy" -j "$jobs" -quiet -checks='-*,bugprone-use-after-move' -warnings-as-errors='*' -header-filter="$top/kvasir/.*" "$top/kvasir/.*"
    ;;
  fuzz)
    # Dannan instrumented as Kvasir's fuzz build is (address and undefined),
    # by clang.
    export CXX=clang++ CC=clang
    sanitized_dannan address
    configure fuzz -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKVASIR_BUILD_TESTING=OFF -DKVASIR_BUILD_FUZZING=ON -DKVASIR_WARNINGS_AS_ERRORS=OFF \
      -DCMAKE_PREFIX_PATH="$prefix"
    mkdir -p "$out/fuzz/findings"
    # The targets side by side, one process each: libFuzzer's -fork mode
    # leaks in its own driver, which would hide a leak in Kvasir's code.
    targets="packet lexer parser execute"
    pids=""
    for target in $targets; do
      mkdir -p "$out/fuzz/corpus/$target"
      "$out/fuzz/${target}_fuzz" -max_total_time="${KVASIR_FUZZ_SECONDS:-60}" -max_len=4096 -timeout=10 \
        -artifact_prefix="$out/fuzz/findings/$target-" "$out/fuzz/corpus/$target" > "$out/fuzz/$target.log" 2>&1 &
      pids="$pids $!"
    done
    failed=0
    for pid in $pids; do
      wait "$pid" || failed=1
    done
    for target in $targets; do
      echo "== $target"
      tail -n 3 "$out/fuzz/$target.log"
    done
    if [ "$failed" != 0 ]; then
      grep -h -A 30 '^==[0-9]*==ERROR\|deadly signal\|uncaught exception' "$out"/fuzz/*.log || true
      exit 1
    fi
    ;;
  deb)
    # Dannan's packages come from the apt repository, as a user's build has
    # them (docs/packaging.md).
    if [ ! -f /etc/apt/sources.list.d/tomcully.sources ]; then
      curl -fsSLo /etc/apt/sources.list.d/tomcully.sources https://tomcully.com/apt/tomcully.sources
    fi
    apt-get update
    cd "$top"
    apt-get build-dep -y ./
    DEB_BUILD_OPTIONS="parallel=$jobs" tools/build-deb.sh
    lintian --fail-on error,warning build-deb/*.changes
    ;;
  *)
    echo "usage: tools/ci.sh check|release|clang|tidy|asan|tsan|coverage|fuzz|deb" >&2
    exit 2
    ;;
esac
