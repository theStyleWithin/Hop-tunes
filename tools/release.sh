#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Cut a release the easy way:  tools/release.sh        (checks, then asks before tagging and pushing)
#                              tools/release.sh --dry-run   (only checks)
# The version comes from CMakeLists.txt; the tag is v<version> on the tip of origin/main. The tag then starts the release builds
# (see docs/RELEASING.md). Nothing is changed unless every check passes and you answer yes.
set -euo pipefail
dry=0; [ "${1:-}" = "--dry-run" ] && dry=1
cd "$(git rev-parse --show-toplevel)"
bad() { echo "NOT READY: $*" >&2; exit 1; }
ok()  { echo "ok: $*"; }

git fetch -q origin main
sha=$(git rev-parse origin/main)
ver=$(git show origin/main:CMakeLists.txt | sed -n 's/^project(hop-tunes VERSION \([0-9.]*\).*/\1/p')
[ -n "$ver" ] || bad "no version in CMakeLists.txt on origin/main"
tag="v$ver"
ok "main is ${sha:0:7}, version $ver, tag $tag"

git ls-remote --exit-code --tags origin "refs/tags/$tag" >/dev/null 2>&1 && bad "$tag already exists on origin"
git rev-parse -q --verify "refs/tags/$tag" >/dev/null && bad "$tag exists locally (git tag -d $tag, then run again)"
ok "$tag is not used yet"

changelog=$(git show origin/main:CHANGELOG.md)         # (read into a variable: "grep -q" closing a pipe early would trip pipefail)
grep -qE "^## \[$ver\] - [0-9]{4}-[0-9]{2}-[0-9]{2}" <<<"$changelog" || bad "CHANGELOG.md has no dated '## [$ver] - YYYY-MM-DD' section"
ok "changelog has a dated $ver section"
metainfo=$(git show origin/main:packaging/io.github.thestylewithin.Hop-tunes.metainfo.xml)
grep -q "<release version=\"$ver\"" <<<"$metainfo" || bad "metainfo has no <release version=\"$ver\">"
ok "metainfo lists $ver"
git cat-file -e "origin/main:docs/release-notes/$ver.md" 2>/dev/null && ok "hand-written release notes found" || echo "note: no docs/release-notes/$ver.md (the release text will be the changelog section)"

if command -v gh >/dev/null 2>&1; then     # CI on that exact commit: everything must be done and green (skipped is fine; 'floor' is a known failure on main)
  repo=$(git remote get-url origin | sed -E 's#(git@github.com:|https://github.com/)##; s#\.git$##')
  runs=$(gh api "repos/$repo/commits/$sha/check-runs?per_page=100" --jq '.check_runs[] | "\(.name)\t\(.status)\t\(.conclusion // "")"' 2>/dev/null || true)
  if [ -n "$runs" ]; then
    echo "$runs" | awk -F'\t' '$2!="completed"{n++} END{exit n>0}' || bad "CI on ${sha:0:7} is still running"
    fails=$(echo "$runs" | awk -F'\t' '$2=="completed" && $3!="success" && $3!="skipped" && $1!="floor"{print $1" ("$3")"}')
    [ -z "$fails" ] || bad "CI failed on ${sha:0:7}: $fails"
    ok "CI on ${sha:0:7} is green (apart from the known 'floor')"
  else echo "note: could not read CI for ${sha:0:7}; check it by hand"; fi
else echo "note: gh is not installed; check CI on ${sha:0:7} by hand"; fi

[ $dry -eq 1 ] && { echo "dry run: ready to tag $tag at ${sha:0:7}"; exit 0; }
read -r -p "Tag $tag at ${sha:0:7} and push it (this starts the release)? [y/N] " a
[ "$a" = "y" ] || [ "$a" = "Y" ] || { echo "nothing done"; exit 0; }
git tag -a "$tag" "$sha" -m "Hop-tunes $ver"
git push origin "$tag"
echo "pushed $tag: the release builds are starting (see the Actions tab)"
