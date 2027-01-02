#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-screen-wiring.sh — enforce the shell screen wiring contract (Sprint 78)
#
# Usage: tools/check-screen-wiring.sh [shell-repo-root]
# Checks every SCREEN_* enum for prototypes, definitions, main enter/update/draw
# wiring, PERF scene name, debug-screen route, and matching state resets.
set -uo pipefail

ROOT="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
HDR="$ROOT/include/shell.h"
MAIN="$ROOT/src/main.c"
STATE_H="$ROOT/include/shell_screen_state.h"
STATE_C="$ROOT/src/shell_screen_state.c"
fail=0

err() { printf 'FAIL  %s\n' "$*"; fail=$((fail + 1)); }

[ -f "$HDR" ] && [ -f "$MAIN" ] || { echo "FAIL  shell repo not found at $ROOT"; exit 1; }

# Extract enum playos_screen { ... } SCREEN_* names.
screens=$(awk '/enum playos_screen \{/{f=1;next} f&&/};/{exit} f{print}' "$HDR" \
          | grep -oE 'SCREEN_[A-Z0-9_]+' | sort -u)
[ -n "$screens" ] || { echo "FAIL  no SCREEN_* enum values found"; exit 1; }

# Isolate the debug-override function body (first closing brace at column 0).
debug_body=$(awk '/^shell_debug_screen_override\(/{f=1} f{print} f&&/^}/{exit}' "$MAIN")

printf '%-22s %-28s %-28s %-28s %-12s %-6s\n' \
       "ENUM" "ENTER" "UPDATE" "DRAW" "SCENE" "DEBUG"
for screen in $screens; do
    # Find the function wired in main.c for each operation.
    enter_fn=$(grep -E "case ${screen}:[[:space:]]*screen_[a-z0-9_]+_enter\(" "$MAIN" \
               | head -1 | sed -E 's/.*(screen_[a-z0-9_]+_enter)\(.*/\1/')
    update_fn=$(grep -E "case ${screen}:[[:space:]]*screen_[a-z0-9_]+_update\(" "$MAIN" \
               | head -1 | sed -E 's/.*(screen_[a-z0-9_]+_update)\(.*/\1/')
    draw_fn=$(grep -E "case ${screen}:[[:space:]]*screen_[a-z0-9_]+_draw\(" "$MAIN" \
               | head -1 | sed -E 's/.*(screen_[a-z0-9_]+_draw)\(.*/\1/')
    scene=$(grep -E "case ${screen}:[[:space:]]*return \"[a-z_]+\";" "$MAIN" \
            | head -1 | sed -E 's/.*return "([a-z_]+)".*/\1/')

    for op in enter update draw; do
        fn_var="${op}_fn"
        fn="${!fn_var}"
        if [ -z "$fn" ]; then
            err "$screen: no main.c $op case"
        else
            if ! grep -qE "screen_[a-z0-9_]+_${op}\\(" "$HDR"; then
                err "$screen: missing prototype for $fn in include/shell.h"
            fi
            if ! grep -RqE "^${fn}\\(" "$ROOT/src"; then
                err "$screen: no definition for $fn in src/"
            fi
        fi
    done
    if [ -z "$scene" ]; then
        err "$screen: no shell_perf_scene() mapping"
    fi
    if ! printf '%s\n' "$debug_body" | grep -q "$screen"; then
        err "$screen: no debug-screen route in shell_debug_screen_override()"
    fi
    printf '%-22s %-28s %-28s %-28s %-12s %-6s\n' \
           "$screen" "${enter_fn:-MISSING}" "${update_fn:-MISSING}" \
           "${draw_fn:-MISSING}" "${scene:-MISSING}" \
           "$(printf '%s\n' "$debug_body" | grep -q "$screen" && echo yes || echo NO)"
done

# Every shell_*_state struct in the state header must have a reset hook.
if [ -f "$STATE_H" ] && [ -f "$STATE_C" ]; then
    while read -r st; do
        [ -n "$st" ] || continue
        name="${st#struct }"
        reset="${name}_reset"
        grep -q "${reset}(" "$STATE_H" || err "state $name: missing ${reset} declaration"
        grep -q "^${reset}(" "$STATE_C" || err "state $name: missing ${reset} definition"
    done < <(grep -oE 'struct shell_[a-z0-9_]+_state' "$STATE_H" | sort -u)
else
    err "screen state header/source missing"
fi

if [ "$fail" -ne 0 ]; then
    printf '\n%d screen wiring violation(s)\n' "$fail"
    exit 1
fi
printf '\nOK: %d enum screens wired and state resets present\n' \
       "$(printf '%s\n' "$screens" | wc -l | tr -d ' ')"
exit 0
