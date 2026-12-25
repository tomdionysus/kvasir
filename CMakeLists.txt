#
# Kvasir - The Distributed Relational Database
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#

cmake_minimum_required(VERSION 3.24)

project(kvasir VERSION 0.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Executables at the top of the build tree: ./build/kvasir_tests.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(KVASIR_BUILD_TESTING "Build kvasir_tests (GoogleTest)" OFF)
option(KVASIR_BUILD_FUZZING "Build the libFuzzer targets in kvasir/fuzz; needs a clang that ships libFuzzer" OFF)
option(KVASIR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
include(GNUInstallDirs)

# Dannan, the network layer, is always an installed package, found by its
# CMake config: libdannan-dev from the apt repository or, for a sanitizer or
# fuzz build, Dannan built from its tag with the same sanitizers and
# installed into a prefix on CMAKE_PREFIX_PATH (tools/ci.sh). Never a copy
# and never fetched. Its version file is SameMinorVersion: 0.15.0 takes any
# 0.15.x. Its config brings the Boost it was built with, exactly
# (Boost's types are in Dannan's ABI), so Kvasir finds no Boost of its own.
set(KVASIR_DANNAN_VERSION "0.15.0" CACHE STRING "The Dannan release Kvasir is built against")
find_package(dannan ${KVASIR_DANNAN_VERSION} CONFIG REQUIRED)
# Dannan 0.15.0 needs 3.5, for ML-KEM and ML-DSA in TLS.
find_package(OpenSSL 3.5 REQUIRED COMPONENTS Crypto SSL)
find_package(Threads REQUIRED)

# A fuzz build runs under its sanitizers, and links a Dannan built with the
# same ones: instrumented and plain code sharing containers give ASan false
# reports. AddressSanitizer
# cannot start on a kernel with a 39-bit address space; there, "undefined".
set(KVASIR_FUZZ_SANITIZERS "address,undefined" CACHE STRING "The -fsanitize= list a fuzz build is compiled with")
if(KVASIR_BUILD_FUZZING)
  add_compile_options(-fsanitize=${KVASIR_FUZZ_SANITIZERS} -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  # Clang's UBSan checks a widening multiply with __muloti4, which only
  # compiler-rt's builtins hold (libclang-rt-19-dev).
  add_link_options(-fsanitize=${KVASIR_FUZZ_SANITIZERS} --rtlib=compiler-rt -unwindlib=libgcc)
endif()

# Only Kvasir's own code is instrumented for libFuzzer's coverage, so the
# fuzzer explores Kvasir's parsers and not Dannan's internals.
if(KVASIR_BUILD_FUZZING)
  add_compile_options(-fsanitize=fuzzer-no-link)
endif()

add_library(kvasir_warnings INTERFACE)
target_compile_options(kvasir_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(kvasir_warnings INTERFACE -Wthread-safety)
endif()
# A function or lambda that ends without returning its value compiles with a
# warning and crashes when run, so it is an error in every build.
target_compile_options(kvasir_warnings INTERFACE -Werror=return-type)
if(KVASIR_WARNINGS_AS_ERRORS)
  target_compile_options(kvasir_warnings INTERFACE -Werror)
endif()

configure_file(kvasir/include/kvasir/version.h.in ${PROJECT_BINARY_DIR}/generated/kvasir/version.h @ONLY)

add_subdirectory(kvasir)
add_subdirectory(tools)

if(KVASIR_BUILD_TESTING)
  find_package(GTest 1.14 CONFIG REQUIRED)
  # A real MySQL client library drives a node in the tests, never in Kvasir
  # itself: the MariaDB Connector/C Debian ships (libmariadb-dev), found by
  # pkg-config (the maintainer, 2026-12-07).
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(kvasir_mariadb REQUIRED IMPORTED_TARGET libmariadb)
  add_subdirectory(kvasir/test)
endif()

if(KVASIR_BUILD_FUZZING)
  add_subdirectory(kvasir/fuzz)
endif()
