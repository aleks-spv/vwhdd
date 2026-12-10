#!/bin/sh
# Make a release: ./release.sh X.Y.Z
# Writes VERSION (used for builds without git), commits it and creates the
# annotated tag vX.Y.Z. Nothing is pushed: `git push origin vX.Y.Z` when ready.
set -eu

cd "$(dirname "$0")"

new=${1:-}
case "$new" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *)
        echo "usage: $0 X.Y.Z   (SemVer: fix -> Z+1, feature -> Y+1, breaking -> X+1)" >&2
        exit 1
        ;;
esac
if ! echo "$new" | grep -Eq '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$'; then
    echo "error: '$new' is not X.Y.Z with plain numbers" >&2
    exit 1
fi

if git rev-parse -q --verify "refs/tags/v$new" >/dev/null; then
    echo "error: tag v$new already exists" >&2
    exit 1
fi
if [ -n "$(git -c core.fileMode=false status --porcelain --untracked-files=no)" ]; then
    echo "error: uncommitted changes; commit or stash them first" >&2
    exit 1
fi

# The new release must sort above every build made so far.
if last=$(git describe --tags --abbrev=0 --match 'v[0-9]*' 2>/dev/null); then
    last=${last#v}
else
    last=$(cat VERSION)
fi
if [ "$last" != "$new" ] &&
    [ "$(printf '%s\n%s\n' "$last" "$new" | sort -V | tail -n 1)" != "$new" ]; then
    echo "error: $new is not newer than $last" >&2
    exit 1
fi
if git rev-parse -q --verify "refs/tags/v$last" >/dev/null && [ "$last" = "$new" ]; then
    echo "error: $new is already released" >&2
    exit 1
fi

if [ "$(cat VERSION)" != "$new" ]; then
    echo "$new" > VERSION
    git add VERSION
    git commit -q -m "Release v$new"
fi
git tag -a "v$new" -m "vwhdd $new"
echo "Tagged v$new at $(git rev-parse --short=7 HEAD). Build: ./build-packages.sh"
