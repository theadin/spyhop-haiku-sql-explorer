#!/bin/sh
# Builds the package on the Haiku PC and copies it to "dist" here. Run tools/sync-build.sh first, so the build is current.
#
#   sh tools/package.sh [REVISION]
#
# The revision (default 1) counts packages of the same version.
set -e
cd "$(dirname "$0")/.."
. ./tools/haiku.local.env
revision=${1:-1}
ssh -n -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" "sh ~/src/spyhop_haiku/tools/build-package.sh ~/build/spyhop_haiku $revision"
mkdir -p dist
scp -q -o BatchMode=yes "$HAIKU_SSH:build/spyhop_haiku/spyhop-*-$revision-x86_64.hpkg" dist/
ls -l dist
