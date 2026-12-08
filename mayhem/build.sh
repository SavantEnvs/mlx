#!/usr/bin/env bash
#
# mayhem/build.sh — build this repo's fuzz harness(es). EDIT per repo.
#
# Runs inside the commit image (mayhem/Dockerfile) as `mayhem` in /mayhem. The base image
# (ghcr.io/savantenvs/base) already exports the build contract — use these, don't redefine:
#   CC, CXX             stock clang / clang++
#   LIB_FUZZING_ENGINE  -fsanitize=fuzzer   (link into each harness that has a LLVMFuzzer entry)
#   SANITIZER_FLAGS     -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
#                       (ASan + UBSan, both set to HALT — so Mayhem catches memory AND UB defects)
#   DEBUG_FLAGS         -g -gdwarf-3   (DWARF debug info — always on for fuzz/standalone builds,
#                       independent of the sanitizer off-switch; DWARF version must be < 4)
#   RUST_DEBUG_FLAGS    -C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3
#                       (thread through RUSTFLAGS on every cargo-fuzz build)
#   GO_DEBUG_FLAGS      -gcflags=all=-N -l
#                       (thread through go build / go-fuzz-build so the linked ELF keeps symbols)
#   SRC                 /mayhem (the repo source)
#
# Contract: build EVERYTHING here — one runnable binary per fuzz harness, AND the project's test
# suite (so mayhem/test.sh only has to RUN it, never compile). Keep it ADDITIVE (build upstream as
# upstream documents; don't edit upstream files). IMPORTANT: build the PROJECT ITSELF with
# $SANITIZER_FLAGS and $DEBUG_FLAGS (not just the harness) so the fuzzed code is instrumented
# AND carries DWARF < 4 symbols — otherwise ASan/UBSan only see the harness, not the library
# you're trying to find bugs in, and backtraces won't resolve project source lines. Build the TEST
# suite with the project's NORMAL flags (a clean, independent build) so test.sh stays an honest
# functional oracle and won't false-fail on benign UB. Leave the test binary/runner where test.sh
# expects it.
set -euo pipefail

# clang rejects SOURCE_DATE_EPOCH='' (empty) — it must be unset or a valid integer.
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

# Build knobs come from the ENVIRONMENT (overridable), with sane defaults — no if-statements,
# just parameter-expansion fallbacks. Default sanitizers are the base's ASan+UBSan (halting); override
# per build via the Dockerfile's `--build-arg SANITIZER_FLAGS="..."`.
# NB: SANITIZER_FLAGS uses `=` (no colon) on purpose — `=` only fills when the var is UNSET, so an
# explicit EMPTY value (`--build-arg SANITIZER_FLAGS=`) is honored and builds with NO sanitizers
# (useful when you want the program's natural crash / full backtrace, not an ASan report). The other
# knobs use `:=` (default on empty too). MAYHEM_JOBS sets build parallelism (falls back to nproc).
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
# DEBUG_FLAGS carries DWARF debug info INDEPENDENTLY of the sanitizer off-switch (so an empty
# SANITIZER_FLAGS still yields DWARF symbols). DWARF MUST be < 4 (Mayhem triage can't read >=4); clang-19's
# plain `-g` emits DWARF-5, so `-gdwarf-3` is explicit. Apply $DEBUG_FLAGS to the fuzz/harness/standalone
# builds (NOT the test/oracle build). Rust/Go carry the same intent via their language flags below.
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${RUST_DEBUG_FLAGS:=-C debuginfo=2 -C force-frame-pointers=yes -C llvm-args=-gdwarf-3}"
: "${GO_DEBUG_FLAGS:=-gcflags=all=-N -l}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
# COVERAGE_FLAGS: empty by default → no effect on the normal oracle build. Set it via the Dockerfile's
# `--build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping"` to instrument the TEST
# build for source-coverage measurement (how much of the project the test suite actually exercises —
# a quality signal for the oracle; complements the anti-reward-hack sabotage check). APPEND it to the
# test build's compile+link flags in step 3 (NOT the fuzz build); after `test.sh` runs, merge with
# `llvm-profdata` and report with `llvm-cov`. Empty value is honored (`=`, not `:=`).
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS RUST_DEBUG_FLAGS GO_DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

TARGETS="fuzz_npy fuzz_safetensors fuzz_gguf fuzz_import_function fuzz_ops fuzz_einsum"
OUT="$SRC/mayhem/out"          # build dirs; ignored by mayhem/.gitignore (SPEC 6.2 item 16)
D=/opt/toolchains/deps         # pinned FetchContent sources baked by mayhem/Dockerfile

# Upstream's CMake FetchContent deps resolve from the in-image cache; never the network.
CMAKE_COMMON=(
  -G Ninja
  -DMLX_BUILD_METAL=OFF -DMLX_BUILD_CUDA=OFF -DMLX_BUILD_EXAMPLES=OFF -DMLX_BUILD_BENCHMARKS=OFF
  -DMLX_USE_CCACHE=OFF
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON
  -DFETCHCONTENT_SOURCE_DIR_JSON="$D/json-3.11.3/src"
  -DFETCHCONTENT_SOURCE_DIR_FMT="$D/fmt-12.1.0/src"
  -DFETCHCONTENT_SOURCE_DIR_GGUFLIB="$D/gguflib-8fa6eb6/src"
  -DFETCHCONTENT_SOURCE_DIR_DOCTEST="$D/doctest-2.4.12/src"
  -DFETCHCONTENT_SOURCE_DIR_NANOBIND="$D/nanobind-3.1.0/src"
)

# 1) libmlx (CPU backend + gguflib) with the sanitizers, SanCov and DWARF-3.
# The fuzz tree is a Debug build so NDEBUG stays undefined and every assert() (and the
# `#ifndef NDEBUG` checks in mlx/allocator.h) is live, as in upstream's own Linux CI (Debug). The
# per-config Debug flags are emptied so $DEBUG_FLAGS alone sets the DWARF version (-gdwarf-3), and
# the optimisation level is explicit. A non-Release type also keeps nanobind from stripping the
# mlx.core extension, so py-indexing frames inside it resolve to python/src and mlx/.
FUZZ_CFLAGS="-O1 $SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS"
# The only C sources are antirez/gguflib (gguflib.c, fp16.c), which reads the mmapped GGUF through
# unaligned uint32/uint64 pointers by design (packed format, x86 tolerates it). UBSan's alignment
# check fires on every real GGUF file there (gguflib.c:192), so only that one check is relaxed, and
# only for the C compile; MLX's own C++ keeps the full ASan+UBSan set.
GGUFLIB_CFLAGS="$FUZZ_CFLAGS"
[ -z "$SANITIZER_FLAGS" ] || GGUFLIB_CFLAGS="$FUZZ_CFLAGS -fno-sanitize=alignment"
# The Python extension (mlx.core, nanobind) is built in the same tree with the same flags, for the
# py-indexing target; stub generation is off (it would write into python/mlx).
cmake -S "$SRC" -B "$OUT/fuzz" "${CMAKE_COMMON[@]}" -DMLX_BUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS_DEBUG= -DCMAKE_CXX_FLAGS_DEBUG= \
  -DMLX_BUILD_PYTHON_BINDINGS=ON -DMLX_BUILD_PYTHON_STUBS=OFF -DPython_EXECUTABLE=/usr/bin/python3 \
  -DCMAKE_C_FLAGS="$GGUFLIB_CFLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_CFLAGS"
cmake --build "$OUT/fuzz" -j"$MAYHEM_JOBS" --target mlx gguflib core
# mlx is a namespace package: the built mlx/core*.so goes under $OUT/py, and the pure-Python modules
# it imports at init (mlx._reprlib_fix, mlx.__array_api_info) come from the source tree python/mlx.
mkdir -p "$OUT/py/mlx"
rm -f "$OUT"/py/mlx/core.cpython-*.so
cp -f "$OUT"/fuzz/core.cpython-*.so "$OUT/py/mlx/"

# 2) Harnesses: libFuzzer binary + standalone reproducer each, LSan off (lsan_off.cc).
LIBS=("$OUT/fuzz/libmlx.a" "$OUT/fuzz/mlx/io/libgguflib.a" -llapacke -llapack -lopenblas -lpthread -ldl -lm)
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"
for t in $TARGETS; do
  $CXX -std=c++20 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -I"$SRC" \
    -c "$SRC/mayhem/harnesses/$t.cpp" -o "$OUT/$t.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/$t.o" "$OUT/lsan_off.o" \
    "${LIBS[@]}" -o "$SRC/$t"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OUT/standalone_main.o" "$OUT/$t.o" "$OUT/lsan_off.o" \
    "${LIBS[@]}" -o "$SRC/$t-standalone"
done

# py-indexing: a libFuzzer binary that embeds CPython and imports the sanitized mlx.core extension.
PY_PATHS="$SRC/mayhem/harnesses:$OUT/py:$SRC/python"
$CXX -std=c++20 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link $(python3-config --includes) \
  -DPY_PATHS="\"$PY_PATHS\"" -c "$SRC/mayhem/harnesses/fuzz_py_indexing.cpp" -o "$OUT/fuzz_py_indexing.o"
PY_LIBS=($(python3-config --ldflags --embed))
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/fuzz_py_indexing.o" "$OUT/lsan_off.o" \
  "${PY_LIBS[@]}" -o "$SRC/fuzz_py_indexing"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OUT/standalone_main.o" "$OUT/fuzz_py_indexing.o" "$OUT/lsan_off.o" \
  "${PY_LIBS[@]}" -o "$SRC/fuzz_py_indexing-standalone"

# 3) Upstream's test suites, a separate build with the project's normal flags (Release): the
# doctest binary (tests/) and the mlx.core extension that python/tests runs under pytest.
# This tree is built with GCC, as on upstream's Linux CI: the CPU backend's mx::compile preprocesses
# its kernel preamble with the build compiler (mlx/backend/cpu/CMakeLists.txt) but JIT-compiles it at
# run time with a hardcoded `g++` (jit_compiler.cpp), and a clang-preprocessed preamble does not
# compile under g++ (`__make_integer_seq`, `__builtin_operator_new`, ...).
CC=gcc CXX=g++ cmake -S "$SRC" -B "$OUT/test" "${CMAKE_COMMON[@]}" -DCMAKE_BUILD_TYPE=Release -DMLX_BUILD_TESTS=ON \
  -DMLX_BUILD_PYTHON_BINDINGS=ON -DMLX_BUILD_PYTHON_STUBS=OFF -DPython_EXECUTABLE=/usr/bin/python3 \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build "$OUT/test" -j"$MAYHEM_JOBS" --target tests core
mkdir -p "$OUT/test-py/mlx"
rm -f "$OUT"/test-py/mlx/core.cpython-*.so
cp -f "$OUT"/test/core.cpython-*.so "$OUT/test-py/mlx/"
