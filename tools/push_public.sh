#!/bin/sh
# Publishing on the public GitHub (origin, branch main). The local branch keeps the whole
# history of the work; the public main gets ONE new commit per release with the tree of the
# local branch WITHOUT the paths of tools/public_exclude.txt. The local history never goes
# to GitHub.
#   sh tools/push_public.sh "commit message"        (after make_release.sh and a local commit)
#   sh tools/push_public.sh --dry "message"         (only shows what would go)
set -e
cd "$(dirname "$0")/.."
DRY=0
[ "$1" = "--dry" ] && { DRY=1; shift; }
MSG=${1:?commit message}
SRC=$(git rev-parse --abbrev-ref HEAD)
[ "$SRC" != main ] || { echo "the local branch must not be called main" >&2; exit 1; }
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "uncommitted changes - commit first" >&2; exit 1; }
PARENT=""
if git ls-remote --exit-code -q origin main >/dev/null 2>&1; then
	git fetch -q origin main
	PARENT="-p origin/main"
fi

IDX=$(mktemp)
export GIT_INDEX_FILE=$IDX
git read-tree "$SRC"
grep -v '^\s*#' tools/public_exclude.txt | sed '/^\s*$/d' | while read -r p; do
	git rm -r -q --cached --ignore-unmatch -- "$p" >/dev/null
done
TREE=$(git write-tree)
FILES=$(git ls-files | wc -l)
# checks: no file of the game (by name), nothing private, nothing big
BAD=$(git ls-files | grep -iE '(^|/)(private|extracted|build)/|\.(vdo|vdx|pkg|raw|wav|bin|cue|exe|lst)$' || true)
BIG=$(git ls-files -s | while read -r m h s p; do n=$(git cat-file -s "$h"); [ "$n" -gt 1000000 ] && echo "$p $n"; done || true)
unset GIT_INDEX_FILE
rm -f "$IDX"
[ -z "$BAD" ] || { echo "game or private files in the public tree:" >&2; echo "$BAD" >&2; exit 1; }
[ -z "$BIG" ] || { echo "files over 1 MB in the public tree:" >&2; echo "$BIG" >&2; exit 1; }

echo "public tree: $FILES files, $TREE"
[ "$DRY" = 1 ] && exit 0
C=$(git commit-tree "$TREE" $PARENT -m "$MSG")
git push origin "$C:refs/heads/main"
git fetch -q origin main
echo "main on GitHub: $(git rev-parse --short origin/main)"
