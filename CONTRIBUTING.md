# Contributing to PlayOS

## Architecture First

Before writing code, check [`playos-spec`](https://github.com/PlayOS-Foundation/playos-spec) for the relevant specification document. Every component has a spec. If your change affects the public `libplayos` API, read `platform-api.md` first.

## Branching

- `main` — always releasable; requires PR + review
- `sprint/N` — sprint work branch; merged to main when the sprint exit gate passes
- `fix/short-description` — bug fixes

## Pull Requests

- One logical change per PR
- Link the relevant sprint or ADR
- CI (`.github/workflows/shell-verify.yml`: build + `ctest` + `check-screen-wiring.sh` + `check-test-flags.sh`, plus `-Werror` and ASan/UBSan jobs) must pass before merge
- Cross-repo changes must be coordinated (link related PRs)

## Commit Messages

```
component: short description in imperative mood

Longer explanation if needed. Reference sprint numbers and ADRs:
  Implements: Sprint-1 exit criterion 3
  See: playos-spec/runtime-ipc.md
```

## Code Style

- C: C99, 4-space indent, snake_case, prefix all public symbols with `playos_`
- No compiler warnings (`-Wall -Wextra` locally; the CI `werror` job configures with `-DPLAYOS_WERROR=ON`)
- All public API functions must have Doxygen comments

## Building and testing

Host dependencies (Ubuntu): `build-essential cmake pkg-config libwayland-dev
wayland-protocols libegl1-mesa-dev libgles2-mesa-dev libasound2-dev libcurl4-openssl-dev`.

The shell needs `libplayos` from `playos-platform-api` (stub backend for host builds; ALSA and
libcurl headers), and `libplayos-trusted`/`libplayos-store` from `playos-runtime`, which in turn
needs the canonical IPC sources in `playos-refdistro/src/playos-init/ipc`.

```bash
# sibling checkouts expected at ../playos-platform-api, ../playos-runtime, ../playos-refdistro
cmake -S ../playos-platform-api -B ../playos-platform-api/build \
  -DPLAYOS_BACKEND=stub -DCMAKE_INSTALL_PREFIX="$HOME/playos-deps"
cmake --build ../playos-platform-api/build -j"$(nproc)"
cmake --install ../playos-platform-api/build
cmake -S ../playos-runtime -B ../playos-runtime/build \
  -DPLAYOS_IPC_DIR="$PWD/../playos-refdistro/src/playos-init/ipc"
cmake --build ../playos-runtime/build -j"$(nproc)"

cmake -B build -DBUILD_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_PREFIX_PATH="$HOME/playos-deps" \
  -DPLAYOS_RUNTIME_DIR="$PWD/../playos-runtime"
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
bash tools/check-screen-wiring.sh
bash tools/check-test-flags.sh build/compile_commands.json
```

Optional flags (both default OFF, applied to the shell and host tests):

- `-DPLAYOS_WERROR=ON` — build with `-Werror`; CI's `werror` job is blocking.
- `-DPLAYOS_SANITIZE=ON` — build and link with ASan+UBSan; CI's `sanitize` job runs `ctest`
  with `ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1`.

Add host tests with the `add_shell_test(<name> SOURCES ... [INCLUDES ...] [DEFINES ...]
[LIBS ...] [OPTIONS ...] [LINK_OPTIONS ...])` CMake helper in `CMakeLists.txt`; it creates
`test_<name>`, applies `-Wall -Wextra -UNDEBUG` automatically and registers `add_test()`.

## ADRs

Architecture changes that affect more than one repo require an ADR in `playos-spec/adr/`. File an issue in `playos-spec` first.

## Licensing and contribution terms

This repository is licensed under the **MIT License** (`LICENSE`; see `NOTICE`
and `THIRD_PARTY_NOTICES.md` where present for third-party exceptions). By
contributing you certify the Developer Certificate of Origin with a
`Signed-off-by` line (`git commit -s`). New source files must include an
`SPDX-License-Identifier: MIT` header (except documented third-party files,
which keep their own headers/license). Run `tools/check-license.sh` before
opening a PR.

