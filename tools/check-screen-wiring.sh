#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-screen-wiring.sh — enforce the shell screen registry contract (P2-S4)
#
# Usage: tools/check-screen-wiring.sh [shell-repo-root]
# Validates src/shell_screens.def (one row per SCREEN_* enum, unique
# names/aliases, prototypes + definitions for handlers), the main.c registry
# dispatch, and matching state resets.
set -uo pipefail

ROOT="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
HDR="$ROOT/include/shell.h"
MAIN="$ROOT/src/main.c"
DEF="$ROOT/src/shell_screens.def"
STATE_H="$ROOT/include/shell_screen_state.h"
STATE_C="$ROOT/src/shell_screen_state.c"
fail=0

err() { printf 'FAIL  %s\n' "$*"; fail=$((fail + 1)); }

trim() {
    local s="$1"
    s="${s#"${s%%[![:space:]]*}"}"
    s="${s%"${s##*[![:space:]]}"}"
    printf '%s' "$s"
}

[ -f "$HDR" ] && [ -f "$MAIN" ] && [ -f "$DEF" ] || {
    echo "FAIL  shell repo not found at $ROOT"
    exit 1
}

# Extract enum playos_screen { ... } SCREEN_* names (minus the count sentinel).
screens=$(awk '/enum playos_screen \{/{f=1;next} f&&/};/{exit} f{print}' "$HDR" \
          | grep -oE 'SCREEN_[A-Z0-9_]+' | grep -vx 'SCREEN_COUNT' | sort -u)
[ -n "$screens" ] || { echo "FAIL  no SCREEN_* enum values found"; exit 1; }

declare -A seen_name=() seen_alias=()
row_count=0

printf '%-22s %-28s %-28s %-28s %-14s %-4s %-4s\n' \
       "ENUM" "ENTER" "UPDATE" "DRAW" "SCENE" "HUD" "BUSY"

while IFS= read -r line; do
    [ -n "$line" ] || continue
    row_count=$((row_count + 1))
    body="${line#SHELL_SCREEN(}"
    body="${body%)}"
    IFS=',' read -r id name topbar enter update draw hud busy <<< "$body"
    id=$(trim "$id"); name=$(trim "$name"); topbar=$(trim "$topbar")
    enter=$(trim "$enter"); update=$(trim "$update"); draw=$(trim "$draw")
    hud=$(trim "$hud"); busy=$(trim "$busy")

    if ! printf '%s\n' "$screens" | grep -qx "$id"; then
        err "$id: SHELL_SCREEN row for unknown screen"
    fi
    if [ -z "$name" ] || [ "$name" = '""' ]; then
        err "$id: missing scene/debug name"
    else
        if [ -n "${seen_name[$name]:-}" ]; then
            err "$id: duplicate name $name (also ${seen_name[$name]})"
        fi
        seen_name[$name]="$id"
    fi
    case "$topbar" in
        -1|0|1|2|3|4) ;;
        *) err "$id: topbar section '$topbar' out of range (-1..4)" ;;
    esac
    for op in "enter:$enter" "update:$update" "draw:$draw" \
              "hud_owns:$hud" "busy:$busy"; do
        kind="${op%%:*}"; fn="${op#*:}"
        [ "$fn" = "NULL" ] && continue
        if [ -z "$fn" ]; then
            err "$id: empty $kind handler"
            continue
        fi
        if ! grep -qE "(^|[[:space:]])${fn}\\(" "$HDR"; then
            err "$id: missing $kind prototype for $fn in include/shell.h"
        fi
        if ! grep -RqE "^${fn}\\(" "$ROOT/src"; then
            err "$id: no $kind definition for $fn in src/"
        fi
    done
    printf '%-22s %-28s %-28s %-28s %-14s %-4s %-4s\n' \
           "$id" "$enter" "$update" "$draw" "$name" \
           "$([ "$hud" = "NULL" ] && echo - || echo yes)" \
           "$([ "$busy" = "NULL" ] && echo - || echo yes)"
done < <(grep -E '^SHELL_SCREEN\(' "$DEF")

for screen in $screens; do
    count=$(grep -cE "^SHELL_SCREEN\(${screen}," "$DEF")
    [ "$count" -eq 1 ] || err "$screen: expected 1 SHELL_SCREEN row, found $count"
done
[ "$row_count" -eq "$(printf '%s\n' "$screens" | wc -l | tr -d ' ')" ] \
    || err "SHELL_SCREEN row count ($row_count) does not match enum count"

while IFS= read -r line; do
    [ -n "$line" ] || continue
    body="${line#SHELL_SCREEN_ALIAS(}"
    body="${body%)}"
    IFS=',' read -r alias id <<< "$body"
    alias=$(trim "$alias"); id=$(trim "$id")
    if [ -z "$alias" ] || [ "$alias" = '""' ]; then
        err "alias: empty alias name"
        continue
    fi
    if [ -n "${seen_alias[$alias]:-}" ]; then
        err "alias $alias: duplicate (also ${seen_alias[$alias]})"
    fi
    seen_alias[$alias]="$id"
    if [ -n "${seen_name[$alias]:-}" ]; then
        err "alias $alias: shadows canonical name of ${seen_name[$alias]}"
    fi
    if ! printf '%s\n' "$screens" | grep -qx "$id"; then
        err "alias $alias: unknown target $id"
    fi
done < <(grep -E '^SHELL_SCREEN_ALIAS\(' "$DEF")

for fn in shell_screen_enter shell_screen_update shell_screen_draw \
          shell_screen_hud_owns shell_screen_busy shell_screen_scene \
          shell_screen_topbar_section; do
    grep -q "${fn}(" "$MAIN" || err "main.c: missing registry call $fn()"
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
