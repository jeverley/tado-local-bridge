#!/usr/bin/env bash
# Host test of boards/ib01/upstream-files.tsv: each file it names is there, a file of theirs in
# more than one place says which part is where, and the names in a part are in that file.
# Usage: test_upstream_files.sh <scratch dir>
set -euo pipefail
T="$(realpath -m "$1")"
cd "$(dirname "$0")/../.."
mkdir -p "$T"
# check <map>: a line for each thing wrong
check() {
    awk -F '\t' '
        function bad(s) { print FILENAME ":" FNR ": " s }
        /^#/ { next }
        NF < 2 || NF > 3 || $1 == "" || $2 == "" { bad("not: theirs, ours, part, divided by tabs"); next }
        seen[$1, $2]++ { bad($1 " -> " $2 " is there twice") }
        { places[$1]++; if ($3 == "") { bare[$1] = FNR } }
        $2 == "-" { if ($3 == "") bad($1 ": say what is not here, and why"); next }
        {
            text = ""
            while ((got = (getline line < $2)) > 0) text = text "\n" line
            close($2)
            if (got < 0) { bad($2 " is not there: it moved, or was split or removed"); next }
            rest = $3
            while (match(rest, /[A-Za-z_][A-Za-z0-9_]*\(\)|[A-Z][A-Z0-9]*_[A-Z0-9_]*[A-Z0-9]/)) {
                name = substr(rest, RSTART, RLENGTH); sub(/\(\)$/, "", name)
                rest = substr(rest, RSTART + RLENGTH)
                if (text !~ ("(^|[^A-Za-z0-9_])" name "([^A-Za-z0-9_]|$)")) bad($2 " has no " name)
            }
        }
        END { for (f in bare) if (places[f] > 1) print FILENAME ":" bare[f] ": " f " is in " places[f] " places: say which part this is" }
    ' "$1"
}
checks=0 fails=0
fail() { fails=$((fails + 1)); echo "FAIL test_upstream_files: $1"; }
finds() { # <what it has to say> <the map>
    checks=$((checks + 1))
    printf '%b' "$2" > "$T/map.tsv"
    check "$T/map.tsv" > "$T/said"
    grep -qF -- "$1" "$T/said" || { fail "no '$1'"; cat "$T/said"; }
}
finds "is not there" 'src/a.c\tradio/none.c\n'
finds "say which part this is" 'src/a.c\tradio/store.c\nsrc/a.c\tradio/store.h\tthe rest\n'
finds "has no gone_from_here" 'src/a.c\tradio/store.c\tthis: gone_from_here()\n'
finds "has no GONE_FROM_HERE" 'src/a.c\tradio/store.h\tthis: GONE_FROM_HERE\n'
finds "say what is not here" 'src/a.c\t-\n'
finds "is there twice" 'src/a.c\tradio/store.c\ta\nsrc/a.c\tradio/store.c\tb\n'
finds "divided by tabs" 'src/a.c radio/store.c\n'

checks=$((checks + 1))
wrong=$(check boards/ib01/upstream-files.tsv)
[[ -z $wrong ]] || fail "correct the map, by boards/ib01/CLAUDE.md:"$'\n'"$wrong"
echo "test_upstream_files: $checks checks, $fails failed"
[[ $fails == 0 ]]
