#!/usr/bin/env bash
# Check the translation files (romfs/lang/*.lang) against English.
#
#   ./scripts/check-lang.sh
#
# en.lang is the reference: every other language must define exactly the same
# keys. A missing key is not a crash — uiText() falls back to English (see
# i18n.cpp) — so the UI silently turns English for that string and nobody
# notices. This turns that silent drift into a loud failure.
#
# Exits non-zero if any language is out of sync, so it can gate a commit.
set -euo pipefail

cd "$(dirname "$0")/.."
LANG_DIR="romfs/lang"
REF="$LANG_DIR/en.lang"

[ -f "$REF" ] || { echo "error: $REF not found" >&2; exit 1; }

# A key/value line is "key<TAB>value". Anything without a tab (blank lines used
# as section separators) is ignored by the parser, so ignore it here too.
keys_of() { grep -P '^\S+\t' "$1" | cut -f1 | sort; }

ref_keys=$(mktemp); trap 'rm -f "$ref_keys" "$cur_keys"' EXIT
cur_keys=$(mktemp)
keys_of "$REF" > "$ref_keys"
total=$(wc -l < "$ref_keys")

fail=0
for f in "$LANG_DIR"/*.lang; do
    lang=$(basename "$f" .lang)
    keys_of "$f" > "$cur_keys"

    missing=$(comm -23 "$ref_keys" "$cur_keys")
    extra=$(comm -13 "$ref_keys" "$cur_keys")
    dupes=$(cut -f1 < "$cur_keys" | uniq -d)
    empty=$(grep -P '^\S+\t\s*$' "$f" | cut -f1 || true)

    if [ -z "$missing$extra$dupes$empty" ]; then
        printf 'ok    %-6s %s keys\n' "$lang" "$total"
        continue
    fi
    fail=1
    printf 'FAIL  %s\n' "$lang"
    [ -n "$missing" ] && printf '        missing (falls back to English): %s\n' "$(echo $missing | tr '\n' ' ')"
    [ -n "$extra" ]   && printf '        unknown (typo or obsolete key):  %s\n' "$(echo $extra | tr '\n' ' ')"
    [ -n "$dupes" ]   && printf '        duplicated (first one wins):     %s\n' "$(echo $dupes | tr '\n' ' ')"
    [ -n "$empty" ]   && printf '        empty value:                     %s\n' "$(echo $empty | tr '\n' ' ')"
done

if [ "$fail" -ne 0 ]; then
    echo
    echo "Translations are out of sync with $REF."
    exit 1
fi
echo
echo "All languages in sync with en.lang ($total keys)."
