#!/usr/bin/env bash
# Host test of tools/ib01-upstream-changes.sh on two made-up repositories, with a fake gh that
# keeps the issue in files.
# Usage: test_ib01_upstream_changes.sh <scratch dir>
set -euo pipefail
T="$(realpath -m "$1")"
TOOL="$(cd "$(dirname "$0")/../../tools" && pwd)/ib01-upstream-changes.sh"
command -v jq > /dev/null || { echo "test_ib01_upstream_changes: skipped, no jq"; exit 0; }
rm -rf "$T"
mkdir -p "$T/bin" "$T/up/src" "$T/up/docs"
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@example.invalid GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@example.invalid
export T PATH="$T/bin:$PATH" UPSTREAM=them/up UPSTREAM_URL="$T/up" GITHUB_REPOSITORY=us/here
cat > "$T/bin/gh" <<'GH'
#!/usr/bin/env bash
set -euo pipefail
method=GET path='' body=''
[[ $1 == api ]]; shift
while (( $# )); do
    case "$1" in
        -X) method=$2; shift ;;
        -f) ;&
        -F) [[ $2 != body=@* ]] || body=${2#body=@}; shift ;;
        *) path=$1 ;;
    esac
    shift
done
[[ $method == GET ]] || echo "$method $path" >> "$T/calls"
case "$method $path" in
    "GET repos/us/here/issues") cat "$T/issues" ;;
    "GET repos/them/up/releases?per_page=100") cat "$T/releases" ;;
    "POST repos/us/here/issues")
        jq -n --rawfile b "$body" '[{number: 7, state: "open", body: $b}]' > "$T/issues.new"
        mv "$T/issues.new" "$T/issues"; cp "$body" "$T/last" ;;
    "POST repos/us/here/issues/7/comments") cp "$body" "$T/last" ;;
    "PATCH repos/us/here/issues/7")
        jq --rawfile b "$body" '.[0].body = $b' "$T/issues" > "$T/issues.new"
        mv "$T/issues.new" "$T/issues" ;;
    *) echo "fake gh: $method $path" >&2; exit 1 ;;
esac
GH
chmod +x "$T/bin/gh"
checks=0 fails=0
fail() { fails=$((fails + 1)); echo "FAIL test_ib01_upstream_changes: $1"; }
run() { # <what> <the calls that change something, joined by commas> [argument]
    checks=$((checks + 1))
    : > "$T/calls"; : > "$T/last"
    (cd "$T/here" && "$TOOL" ${3:+"$3"}) > "$T/out" 2>&1 || { fail "$1: failed"; cat "$T/out"; }
    [[ $(paste -sd, "$T/calls") == "$2" ]] || fail "$1: $(paste -sd, "$T/calls")"
}
has() { checks=$((checks + 1)); grep -qF -- "$1" "$T/last" || fail "no '$1'"; }
hasnt() { checks=$((checks + 1)); ! grep -qF -- "$1" "$T/last" || fail "has '$1'"; }
up() { git -C "$T/up" add -A; git -C "$T/up" commit -qm "$1"; }
open="POST repos/us/here/issues"
more="POST repos/us/here/issues/7/comments,PATCH repos/us/here/issues/7"
echo '[]' > "$T/issues"
echo '[{"tag_name": "v1", "published_at": "2026-01-01T00:00:00Z"}]' > "$T/releases"

git init -q -b main "$T/up"
seq 1 40 > "$T/up/src/radio.c"; seq 100 140 > "$T/up/src/gone.c"; echo x > "$T/up/Makefile"
echo s > "$T/up/src/split.c"
up base
git -C "$T/up" tag v1
git clone -q "$T/up" "$T/here"
mkdir "$T/here/radio"
git -C "$T/here" mv src/radio.c radio/radio.c
git -C "$T/here" rm -q src/gone.c
echo 41 >> "$T/here/radio/radio.c"
mkdir -p "$T/here/boards/ib01"
printf '# theirs, ours, part\nsrc/split.c\tradio/one.c\tthe rest\nsrc/split.c\tradio/two.c\ttwo()\nsrc/split.c\t-\tno use\n' \
    > "$T/here/boards/ib01/upstream-files.tsv"
git -C "$T/here" add -A
git -C "$T/here" commit -qam ours

run "nothing new, and a release we have" ""

echo 0 >> "$T/up/src/radio.c"; echo 0 >> "$T/up/src/gone.c"; echo 0 >> "$T/up/Makefile"
echo 0 > "$T/up/src/new.c"; echo 0 >> "$T/up/src/split.c"; up 'fix `it` for @someone, closes #1'
echo n > "$T/up/docs/n.md"; up "a note"
run "a dry run" "" --dry-run
run "the first changes" "$open"
has "2 commit(s)"
has "IB01"
has "\`fix 'it' for @someone, closes #1\`"
has '`src/radio.c`: perhaps here `radio/radio.c`'
has '`src/split.c`: in parts'
has '    - here `radio/one.c`, the rest'
has '    - here `radio/two.c`, two()'
has '    - not here, no use'
hasnt ': ;'
has '`src/gone.c`: no direct match here'
has '`src/new.c`: new there'
has '`Makefile`: same place here'
has '<summary>Notes alone</summary>'
hasnt '`docs/n.md`'
hasnt '`v1`'
run "the same again" ""

echo 1 >> "$T/up/src/radio.c"; up second
run "more while the issue is open" "$more"
has '`second`'
hasnt '`a note`'
run "told in the comment" ""

jq '.[0].state = "closed"' "$T/issues" > "$T/i"; mv "$T/i" "$T/issues"
run "closed, nothing new" ""
echo 2 >> "$T/up/src/radio.c"; up third
run "changes after closing" "$open"
has '`third`'
hasnt '`second`'

echo '[{"tag_name": "v2", "published_at": "2026-02-01T00:00:00Z"}, {"tag_name": "v1", "published_at": "2026-01-01T00:00:00Z"}]' > "$T/releases"
git -C "$T/up" tag v2
run "a release without a commit" "$more"
has '`v2`'
run "the release told" ""

git -C "$T/here" checkout -qb pr origin/main; git -C "$T/here" pull -q "$T/up" main
echo p > "$T/here/src/pr.c"; git -C "$T/here" add -A; git -C "$T/here" commit -qm "ours, merged there"
git -C "$T/up" pull -q "$T/here" pr
git -C "$T/here" checkout -q main; git -C "$T/here" merge -q -s ours -m merge pr
run "our own work, merged there" ""

for i in $(seq 1 600); do
    echo "$(git -C "$T/up" rev-parse HEAD) $i" > "$T/up/src/a-file-with-quite-a-long-name-$i.c"; up "commit $i of many"
done
run "a long list" "$more"
has "more did not fit"
checks=$((checks + 1)); (( $(wc -c < "$T/last") < 65536 )) || fail "too long for an issue"

git -C "$T/up" checkout -q --orphan other; git -C "$T/up" reset -q --hard v1; echo r > "$T/up/src/r.c"; up rewritten
git -C "$T/up" branch -qM main
run "their history rewritten" "$more"
has '`rewritten`'

echo "test_ib01_upstream_changes: $checks checks, $fails failed"
[[ $fails == 0 ]]
