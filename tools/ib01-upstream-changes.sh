#!/usr/bin/env bash
# Tell the owner what is new in the original project, the firmware of the IB01 alone, in
# an issue of this repository: its new commits on main, where the files they touch are
# here, and its new releases.
# An open issue gets a comment. A closed one has been dealt with, so later changes open
# another. The last commit and release told are in a hidden mark in the issue.
#   tools/ib01-upstream-changes.sh [--dry-run]    --dry-run prints the text and changes nothing
# For .github/workflows/ib01-upstream-changes.yml: only issues opened by its token count, as
# anyone can open one here and write a mark in it. Needs gh, jq and the whole history.
# Environment: GITHUB_REPOSITORY, UPSTREAM (owner/name), UPSTREAM_URL (to fetch from).
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
dry=0
case "${1:-}" in
    --dry-run) dry=1 ;;
    "") ;;
    *) echo "usage: $0 [--dry-run]" >&2; exit 2 ;;
esac
upstream=${UPSTREAM:-aavdiere/tado-bridge-firmware}
url=${UPSTREAM_URL:-https://github.com/$upstream}
repo=${GITHUB_REPOSITORY:-jeverley/tado-local-bridge}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git fetch -q --no-tags "$url" "+refs/heads/main:refs/ib01-upstream-changes/main" \
    "+refs/tags/*:refs/ib01-upstream-changes/tags/*"
new=$(git rev-parse refs/ib01-upstream-changes/main)
base=$(git merge-base HEAD "$new")

# The newest issue with a mark says how far we are.
gh api -X GET "repos/$repo/issues" -f creator='github-actions[bot]' -f state=all \
    -f sort=created -f direction=desc -f per_page=100 > "$tmp/issues"
jq '[.[] | select((.pull_request | not) and ((.body // "") | contains("<!-- ib01-upstream-changes:")))][0]
    // empty' "$tmp/issues" > "$tmp/issue"
number='' state='' seen='' told=''
if [[ -s $tmp/issue ]]; then
    number=$(jq -r .number "$tmp/issue") state=$(jq -r .state "$tmp/issue")
    mark=$(jq -r .body "$tmp/issue" | grep -oE '<!-- ib01-upstream-changes: [0-9a-f]{40} [0-9TZ:-]+ -->' | tail -n 1) \
        || { echo "ib01-upstream-changes: the mark in #$number is damaged" >&2; exit 1; }
    read -r _ _ seen told _ <<< "$mark"
fi

# What we have already is not listed, such as a pull request of ours merged there. If
# their history was rewritten, the last commit told may be gone: then all is listed.
range=("$new" "^HEAD")
if [[ -n $seen ]] && git cat-file -e "$seen^{commit}" 2> /dev/null; then range+=("^$seen"); fi

# Where each of their files is here: by our map, and for one that it does not name, such as
# a test or a tool, by what git takes for a rename since we parted.
map=boards/ib01/upstream-files.tsv
[[ -f $map ]] || map=/dev/null
git ls-tree -r --name-only "$base" > "$tmp/shared"
git -c core.quotePath=false diff --name-status -M40% -l5000 --diff-filter=RD "$base" HEAD > "$tmp/moved"
git -c core.quotePath=false log --reverse --no-merges --no-renames --name-only --date=short \
    --format='%x01%H%x09%ad%x09%s' "${range[@]}" > "$tmp/log"

# Their text is in code marks, so that a name or #number in it notifies and links nothing.
# An issue holds 65536 characters, so a long list is cut.
awk -F '\t' -v url="https://github.com/$upstream" -v notes="$tmp/notes" -v mapfile="$map" '
    function code(s) { gsub(/`/, "\047", s); return "`" s "`" }
    function plain(s) { gsub(/[<>@#`]/, "", s); return s }
    function flush() {
        if (entry == "") return
        if (is_code) { if (size + length(entry files) < 40000) { size += length(entry files); printf "%s%s", entry, files } else cut++ }
        else { if (nsize + length(entry) < 15000) { nsize += length(entry); printf "%s", entry > notes } else cut++ }
        entry = ""
    }
    FILENAME == mapfile {
        if (/^#/) next
        place = ($2 == "-") ? "not here" : "here " code($2)
        if ($3 != "") place = place ", " plain($3)
        if (!places[$1]++) mapped[$1] = place
        else mapped[$1] = mapped[$1] "\n    - " place
        next
    }
    FILENAME == ARGV[1] { shared[$0] = 1; next }
    FILENAME == ARGV[2] { to[$2] = ($1 == "D") ? "" : $3; next }
    /^\001/ {
        flush()
        hash = substr($1, 2); subject = $0; sub(/^[^\t]*\t[^\t]*\t/, "", subject)
        entry = "- [" substr(hash, 1, 7) "](" url "/commit/" hash ") " $2 " " code(subject) "\n"
        files = ""; is_code = 0; next
    }
    $0 == "" { next }
    {
        if ($0 !~ /\.md$/ && $0 !~ /^docs\//) is_code = 1
        if ($0 in mapped) where = (places[$0] > 1 ? "in parts\n    - " : "") mapped[$0]
        else if (!($0 in shared)) where = "new there"
        else if (!($0 in to)) where = "same place here"
        else if (to[$0] == "") where = "no direct match here"
        else where = "perhaps here " code(to[$0])
        files = files "  - " code($0) ": " where "\n"
    }
    END { flush(); if (cut) print "\n" cut " more did not fit. The link at the top shows them all." }
' "$tmp/shared" "$tmp/moved" "$map" "$tmp/log" > "$tmp/code"
commits=$(grep -c $'^\001' "$tmp/log" || true)

gh api "repos/$upstream/releases?per_page=100" > "$tmp/releases"
newest=$told
while IFS=$'\t' read -r at tag; do
    [[ -n $at && ! $at < $newest ]] || continue
    [[ $at != "$told" ]] || continue
    newest=$at
    git merge-base --is-ancestor "refs/ib01-upstream-changes/tags/$tag" HEAD 2> /dev/null && continue
    echo "- $at [release](https://github.com/$upstream/releases) \`${tag//\`/}\`" >> "$tmp/new-releases"
done < <(jq -r '[.[] | select(.published_at)] | sort_by(.published_at)[] | [.published_at, .tag_name] | @tsv' "$tmp/releases")

if [[ $commits == 0 && ! -s $tmp/new-releases ]]; then
    echo "ib01-upstream-changes: nothing new"
    exit 0
fi

{
    echo "**IB01:** new in [$upstream](https://github.com/$upstream): $commits commit(s)." \
        "[All changes](https://github.com/$upstream/compare/${seen:-$base}...$new)."
    if [[ -s $tmp/new-releases ]]; then printf '\n### Releases\n\n'; cat "$tmp/new-releases"; fi
    if [[ -s $tmp/code ]]; then printf '\n### Commits\n\n'; cat "$tmp/code"; fi
    if [[ -s $tmp/notes ]]; then
        printf '\n<details><summary>Notes alone</summary>\n\n'; cat "$tmp/notes"; printf '\n</details>\n'
    fi
} > "$tmp/text"
mark="<!-- ib01-upstream-changes: $new ${newest:-1970-01-01T00:00:00Z} -->"

if [[ $state == open ]]; then
    # The comment first: if the second call fails, changes are told twice and not lost.
    jq -r .body "$tmp/issue" | sed -E "s/<!-- ib01-upstream-changes: .* -->/$mark/" > "$tmp/body"
    what="a comment on #$number"
else
    {
        cat "$tmp/text"
        printf '\nThat project is firmware for the tado Internet Bridge (IB01) alone. A change to its radio or other code that is in a shared folder here can matter to other boards too.\n\nNothing is merged from there: a useful fix is ported by hand (`docs/decisions.md`, "A standalone project"). Where a file is here is from `boards/ib01/upstream-files.tsv`. "Perhaps" is a guess by likeness. Later changes come as a comment until this is closed.\n\n%s\n' "$mark"
    } > "$tmp/body"
    what="a new issue"
fi
if [[ $dry == 1 ]]; then
    echo "ib01-upstream-changes: would write $what:"
    if [[ $state == open ]]; then cat "$tmp/text"; else cat "$tmp/body"; fi
elif [[ $state == open ]]; then
    gh api -X POST "repos/$repo/issues/$number/comments" -F body=@"$tmp/text" > /dev/null
    gh api -X PATCH "repos/$repo/issues/$number" -F body=@"$tmp/body" > /dev/null
else
    gh api -X POST "repos/$repo/issues" -f title="IB01: upstream changes, $(date -u +%F)" \
        -F body=@"$tmp/body" > /dev/null
fi
[[ $dry == 1 ]] || echo "ib01-upstream-changes: wrote $what"
