#!/bin/sh
# Release vX.Y.Z in two runs, because master is protected:
#  1. project() VERSION on origin/master is not X.Y.Z yet: push branch release/vX.Y.Z with the bump, open a pull request
#  2. after the merge, on master: tag vX.Y.Z and push it; .github/workflows/release.yml then creates the GitHub release
set -eu
usage() { echo "usage: $0 X.Y.Z" >&2; exit 2; }
die() { echo "$*" >&2; exit 1; }
[ $# -eq 1 ] || usage
v=$1
echo "$v" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || usage
tag=v$v
cd "$(git rev-parse --show-toplevel)"

[ -z "$(git status --porcelain --untracked-files=no)" ] || die "working tree not clean"
git fetch --quiet --tags origin master
! git rev-parse -q --verify "refs/tags/$tag" >/dev/null || die "tag $tag exists"
version() { git show "$1:CMakeLists.txt" | sed -n 's/^[[:space:]]*VERSION \([0-9.]*\)$/\1/p' | head -n1; }

if [ "$(version origin/master)" != "$v" ]; then
    branch=release/$tag
    back=$(git rev-parse --abbrev-ref HEAD)
    git switch --quiet -c "$branch" origin/master
    sed -i "s/^\([[:space:]]*VERSION \)[0-9.]*$/\1$v/" CMakeLists.txt
    if git diff --quiet; then
        git switch --quiet "$back" && git branch --quiet -D "$branch"
        die "no project() VERSION line on origin/master to bump"
    fi
    git commit --quiet -am "Bump version to $v"
    git push --quiet -u origin "$branch"
    git switch --quiet "$back"
    repo=$(git remote get-url origin | sed -E 's#^(git@|https://)github.com[:/]##; s#\.git$##')
    echo "Open the pull request and merge it once the tests pass:"
    echo "  https://github.com/$repo/compare/master...$branch?expand=1"
    echo "then run on master: $0 $v"
    exit 0
fi

[ "$(git rev-parse --abbrev-ref HEAD)" = master ] || die "not on master"
[ "$(git rev-parse HEAD)" = "$(git rev-parse origin/master)" ] || die "master differs from origin/master, pull first"

last=$(git describe --tags --abbrev=0 --match 'v[0-9]*' 2>/dev/null || true)
echo "Changes since ${last:-the beginning}:"
git log --oneline ${last:+$last..}HEAD
printf 'Release %s? [y/N] ' "$tag"; read -r ok
[ "$ok" = y ] || exit 1

git tag -a "$tag" -m "Release $tag"
git push origin "$tag"
