#!/bin/sh
# Print the vwhdd version: usage: version.sh [SRCDIR]
# Releases are git tags vX.Y.Z (make them with ./release.sh X.Y.Z). Output:
#   $VWHDD_VERSION set          -> printed as is (package builds pass it into Docker)
#   on tag vX.Y.Z, clean tree   -> X.Y.Z
#   N commits after vX.Y.Z      -> X.Y.Z+rN.g<hash>[.dirty<UTC time>]
#   git, no v* tag yet          -> <VERSION>+r<all commits>.g<hash>[.dirty...]
#   no git (tarball)            -> <VERSION>
# dpkg and rpm order these as X.Y.Z < X.Y.Z+r1.gA < X.Y.Z+r2.gB < next release,
# so installing any newer build upgrades the old one.
# Upstream whdd tags (1.0 ... 3.1) have no "v" and are ignored on purpose.

if [ -n "$VWHDD_VERSION" ]; then
    echo "$VWHDD_VERSION"
    exit
fi

cd "${1:-.}" || exit 1
top=$(pwd -P)

# Trust this checkout even when it belongs to another user (sudo, shared /opt):
# git refuses such repos ("dubious ownership"). Only read-only commands run here.
g() { git -c safe.directory="$top" "$@"; }

# Only our own checkout: a tarball unpacked inside another git repo must not take its history.
if [ "$(g rev-parse --show-toplevel 2>/dev/null)" != "$top" ]; then
    if [ -e .git ]; then
        echo "warning: git cannot read $top (is git installed?);" \
            "using plain VERSION, builds will not upgrade each other" >&2
    fi
    cat VERSION
    exit
fi

hash=$(g rev-parse --short=7 HEAD)
# fileMode=false: checkouts with wrong exec bits are not "dirty".
dirty=
if [ -n "$(g -c core.fileMode=false status --porcelain --untracked-files=no 2>/dev/null)" ]; then
    dirty=".dirty$(date -u +%Y%m%d%H%M%S)"
fi

if desc=$(g describe --tags --long --match 'v[0-9]*' --abbrev=7 2>/dev/null); then
    # desc = v1.2.3-<count>-g<hash>
    count=${desc%-g*}
    count=${count##*-}
    base=${desc%-*-g*}
    base=${base#v}
else
    count=$(g rev-list --count HEAD)
    base=$(cat VERSION)
fi

if [ "$count" = 0 ] && [ -z "$dirty" ]; then
    echo "$base"
else
    echo "$base+r$count.g$hash$dirty"
fi
