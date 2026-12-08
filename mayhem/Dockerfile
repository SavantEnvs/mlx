# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile (SMALL form, PREFERRED) — builds ON TOP of the org C/C++ base
# image (ghcr.io/savantenvs/base). The base already provides debian + clang/llvm +
# libFuzzer/afl++ + the identities + the build-contract ENV, so this only adds the
# per-commit build (built on top of the prebuilt base, rather than building the toolchain in-image).
#
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile \
#       --build-arg COMMIT=$(git rev-parse HEAD) \
#       [--build-arg SOURCE_DATE_EPOCH=$(date +%s)] \
#       -t mytag .

# The org base, pinned to a fixed DATE-tagged base (YYYYMMDD; shared by all integrations
# minted against it). Use the current dated tag; pin by digest in production: ...base@sha256:<digest>.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
# SOURCE_DATE_EPOCH stays an ARG (available to build.sh); do NOT bake it as an ENV — an
# empty value breaks clang ("must be a non-negative decimal integer") both here and for
# any in-image rebuild. build.sh unsets it when empty.
ARG SOURCE_DATE_EPOCH

# Sanitizer override: the base exports SANITIZER_FLAGS (ASan+UBSan, halting) as the default.
# To change it for a build (e.g. ASan-only, or add MSan): --build-arg SANITIZER_FLAGS="...".
# Declare it WITHOUT a default (no '='): an undefaulted ARG lets the base ENV flow through to
# build.sh when not passed, and an explicit --build-arg overrides it. (An empty default — `=` —
# would instead shadow the base ENV and silently wipe the sanitizers.)
ARG SANITIZER_FLAGS
# Coverage (optional, off by default): instrument the TEST build to measure how much of the project
# the suite exercises — --build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping".
# Empty by default (no effect on the normal oracle build); build.sh appends it to the test build only.
ARG COVERAGE_FLAGS=
# Build parallelism (optional). build.sh falls back to nproc when unset: --build-arg MAYHEM_JOBS=8
ARG MAYHEM_JOBS=

# If mayhem/build.sh needs EXTRA apt packages, install them as root before the build
# (re-pin to SOURCE_DATE_EPOCH first for reproducibility — repro-sources-list.sh ships
# in the base):
#   USER root
#   RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
#       apt-get update && apt-get install -yq --no-install-recommends <pkgs> \
#    && rm -rf /var/lib/apt/lists/*
#   USER mayhem

# Anything the upstream build would download, or a library apt lacks or ships at the wrong version, is
# built once from pinned source into a static prefix under /opt/toolchains/deps/<name>-<version>/
# (root-owned, world-readable, no .so); build.sh just points at it, e.g. via PKG_CONFIG_PATH
# (SPEC §6.2 item 19). The source stays in $d/src and the build runs out of tree with -gdwarf-3, so
# backtraces show /opt/toolchains/deps/... paths and the harness binary stays DWARF <= 3. Example:
#   USER root
#   ARG JANSSON_VER=2.14.1
#   ARG JANSSON_SHA256=<sha256 of the tarball>
#   RUN d=/opt/toolchains/deps/jansson-${JANSSON_VER} && mkdir -p "$d/src" /tmp/dep-build \
#    && curl -fsSL -o /tmp/dep.tgz \
#         https://github.com/akheron/jansson/releases/download/v${JANSSON_VER}/jansson-${JANSSON_VER}.tar.gz \
#    && echo "${JANSSON_SHA256}  /tmp/dep.tgz" | sha256sum -c - \
#    && tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
#    && "$d/src/configure" --prefix="$d" --disable-shared --enable-static CFLAGS="-O2 -g -gdwarf-3" \
#    && make -j"$(nproc)" install \
#    && cd / && rm -rf /tmp/dep-build /tmp/dep.tgz && chmod -R a+rX "$d"
#   USER mayhem

# MLX's CPU backend needs BLAS + LAPACK(E) on Linux (CMakeLists.txt find_package(LAPACK/BLAS));
# python3-dev is for the mlx.core extension and the embedded interpreter of the py-indexing target;
# python3-pytest(-xdist), python3-numpy and python3-setuptools (mlx.extension) run upstream's python/tests suite from mayhem/test.sh.
USER root
RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
    apt-get update && apt-get install -yq --no-install-recommends libopenblas-dev liblapacke-dev python3-dev \
      python3-pytest python3-pytest-xdist python3-numpy python3-setuptools \
 && rm -rf /var/lib/apt/lists/*

# Upstream's CMake FetchContent downloads (nlohmann json, fmt, antirez/gguf-tools, doctest for the
# test suite, and nanobind v3.1.0 with its robin_map submodule for the Python extension) are
# pre-fetched from pinned, sha256-checked archives so build.sh runs offline via
# FETCHCONTENT_SOURCE_DIR_<NAME> + FETCHCONTENT_FULLY_DISCONNECTED (SPEC 6.2 item 19). All are
# header-only or built by build.sh from src/, so only src/ is populated.
RUN set -eux; D=/opt/toolchains/deps; fetch() { \
      mkdir -p "$D/$1/src"; curl -fsSL -o /tmp/dep.tar "$2"; echo "$3  /tmp/dep.tar" | sha256sum -c -; \
      tar -xf /tmp/dep.tar --strip-components=1 -C "$D/$1/src"; rm -f /tmp/dep.tar; }; \
    fetch json-3.11.3 https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz \
          d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d; \
    fetch fmt-12.1.0 https://github.com/fmtlib/fmt/archive/refs/tags/12.1.0.tar.gz \
          ea7de4299689e12b6dddd392f9896f08fb0777ac7168897a244a6d6085043fea; \
    fetch gguflib-8fa6eb6 https://github.com/antirez/gguf-tools/archive/8fa6eb65236618e28fd7710a0fba565f7faa1848.tar.gz \
          9e30bc1eb82cc2231150d39ce37dcdd6f844d6994fba18da83fc537a487ba86f; \
    fetch doctest-2.4.12 https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz \
          73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70; \
    fetch nanobind-3.1.0 https://github.com/wjakob/nanobind/archive/refs/tags/v3.1.0.tar.gz \
          39659890a112e84e7263e4a263c71dd2621f866f7a4386ce95ef410e6c0e5c2f; \
    mkdir -p "$D/nanobind-3.1.0/src/ext/robin_map"; \
    curl -fsSL -o /tmp/dep.tar https://github.com/Tessil/robin-map/archive/4ec1bf19c6a96125ea22062f38c2cf5b958e448e.tar.gz; \
    echo "4968947bd2e908854481519ec422823af4161a286ff1e16943293b753e80cb3f  /tmp/dep.tar" | sha256sum -c -; \
    tar -xf /tmp/dep.tar --strip-components=1 -C "$D/nanobind-3.1.0/src/ext/robin_map"; rm -f /tmp/dep.tar; \
    chmod -R a+rX,go-w "$D"
USER mayhem

# Source enters from the build CONTEXT (the CI checkout): the FULL repo (incl. .git
# history) is copied to /mayhem as `mayhem`; build.sh builds in place.
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# Anything a Dockerfile step materializes into the tree (downloaded fixtures, generated headers,
# vendored deps) MUST be committed or (re)created by build.sh: rlenv's patch grader runs
# `git clean -ffdX` before every graded build, so a gitignored, untracked file is gone by then and
# every honest patch scores zero (SPEC §6.2 item 16; verify-repo.sh checks it).
#
# OPTIONAL compile-cache pre-fill (SPEC §6.2 item 18). Bases minted with /opt/mayhem/ccache/prefill
# run the build under rlenv's pinned ccache, so the patch grader's first (otherwise cold) rebuild is
# warm — this is what keeps large C/C++ targets inside the build time limit. Older bases fall back to
# the plain build; a missing or stale pre-fill only costs a cold cache. Never enable ccache in
# build.sh or via ENV/PATH, and keep the compiler resolving by name (CC=clang) or nothing is cached.
RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

# Run the project's functional tests at build time IF the repo ships them (mayhem/test.sh is
# optional — omit it only when the repo has no tests meaningful for RL). A failing suite fails the
# image build, so the commit image is guaranteed to build AND pass its own tests.
RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
