#!/usr/bin/env bash
# Merges upstream end4pC into the current branch, with the bloom-shell rebrand applied on the fly.
#
#   tools/sync-upstream.sh [REF]    fetch and merge REF (default: upstream/main)
#   tools/sync-upstream.sh --continue   after resolving real conflicts: rebrand what is left and commit
#   tools/sync-upstream.sh --abort      drop the merge in progress
#
# How it avoids rename conflicts: during the merge every text file of the three sides (base, ours, upstream) is passed through
# tools/rename.pl as a git "clean" filter (merge -X renormalize), so "end4pC" and "bloom" compare as equal and only real changes
# can conflict. Files upstream adds still carry the old name afterwards: they are rebranded and moved before the merge commit.
set -euo pipefail

UPSTREAM_REMOTE=upstream
UPSTREAM_URL=https://github.com/pctrade/end4pC.git

root="$(git rev-parse --show-toplevel)"
cd "$root"
rename="$root/tools/rename.pl"
[ -x "$rename" ] || { echo "error: $rename is missing or not executable" >&2; exit 1; }

die() { echo "error: $*" >&2; exit 1; }

# Files the rebrand must never touch (licenses keep the original copyright; AGENTS.md and the script name the old name on purpose).
skip_file() {
    case "$1" in
        LICENSE | THIRD_PARTY.md | AGENTS.md | tools/rename.pl | tools/sync-upstream.sh) return 0 ;;
    esac
    return 1
}

# Rebrands the contents of every tracked text file and moves files whose path still holds the old name.
rebrand_tree() {
    local file target
    while IFS= read -r -d '' file; do
        skip_file "$file" || [ ! -f "$file" ] || "$rename" "$file"
    done < <(git grep -Ilz -i 'end4pc' -- . 2>/dev/null || true)
    # paths: only merged entries (an unmerged one is renamed by --continue, once it is resolved)
    while IFS= read -r file; do
        [ -n "$file" ] || continue
        skip_file "$file" && continue
        target="${file//end4pC/bloom}"
        [ "$target" = "$file" ] && continue
        mkdir -p "$(dirname "$target")"
        git mv -f -- "$file" "$target"
    done < <(git ls-files -- '*end4pC*')
}

unmerged() { git diff --name-only --diff-filter=U; }

finish() {
    rebrand_tree
    git add -u
    [ -z "$(unmerged)" ] || die "conflicts are still unresolved:$(printf '\n  %s' $(unmerged))"
    local left
    left="$(git grep -I -n -i 'end4pc' -- . ':!LICENSE' ':!THIRD_PARTY.md' ':!AGENTS.md' ':!tools/rename.pl' ':!tools/sync-upstream.sh' |
        grep -vE 'pctrade/end4pC|End4pC Material Symbols' || true)"
    [ -z "$left" ] || printf 'note: lines that still say end4pC (extend tools/rename.pl?):\n%s\n' "$left"
    git commit --no-edit --quiet
    echo "Merged: $(git log -1 --format='%h %s')"
}

case "${1:-}" in
    --abort)
        git merge --abort
        exit 0
        ;;
    --continue)
        git rev-parse -q --verify MERGE_HEAD >/dev/null || die "no merge in progress"
        finish
        exit 0
        ;;
    -h | --help)
        sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
esac

ref="${1:-$UPSTREAM_REMOTE/main}"
git rev-parse -q --verify MERGE_HEAD >/dev/null && die "a merge is already in progress: finish it with --continue or drop it with --abort"
[ -z "$(git status --porcelain --untracked-files=no)" ] || die "the working tree has uncommitted changes: commit or stash them first"

if [ "$ref" = "$UPSTREAM_REMOTE/main" ]; then
    git remote get-url "$UPSTREAM_REMOTE" >/dev/null 2>&1 || git remote add "$UPSTREAM_REMOTE" "$UPSTREAM_URL"
    git fetch --quiet "$UPSTREAM_REMOTE"
fi
git rev-parse -q --verify "$ref^{commit}" >/dev/null || die "unknown ref: $ref"

if git merge-base --is-ancestor "$ref" HEAD; then
    echo "Already up to date with $ref."
    exit 0
fi
echo "Merging $ref ($(git rev-list --count HEAD.."$ref") new commits)..."

# The clean filter only exists for this one command: nothing is written to the repository's config or attributes.
attrs="$(mktemp)"
trap 'rm -f "$attrs"' EXIT
{
    echo '* filter=bloomrename'
    for f in LICENSE THIRD_PARTY.md tools/rename.pl tools/sync-upstream.sh; do echo "$f -filter"; done
    for ext in png jpg jpeg gif webp ico svgz bgra ttf otf woff woff2 mp3 ogg wav flac pdf zip gz xz zst; do echo "*.$ext -filter"; done
} > "$attrs"

if [ "$ref" = "$UPSTREAM_REMOTE/main" ]; then title="upstream end4pC"; else title="$ref"; fi
status=0
git -c core.attributesFile="$attrs" -c filter.bloomrename.clean="$rename" -c filter.bloomrename.smudge=cat \
    merge --no-ff --no-commit -X renormalize -m "chore: merge $title ($(git rev-parse --short "$ref"))" "$ref" || status=$?

if [ -n "$(unmerged)" ]; then
    rebrand_tree
    echo
    echo "Real conflicts (both sides changed the same lines):"
    unmerged | sed 's/^/  /'
    echo "Resolve them, then run: tools/sync-upstream.sh --continue   (or --abort)"
    exit 1
fi
[ "$status" -eq 0 ] || die "git merge failed (exit $status)"
finish
