#!/bin/sh
# Builds the installable package (.hpkg). It runs on the Haiku PC, through tools/package.sh:
#
#   sh tools/build-package.sh BUILD_FOLDER REVISION
#
# The build folder has to contain a finished build. The package is written there. Nothing is installed.
set -e
project=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
revision=$2
driver=~/spyhop-sdk/connector-c/install
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")

# A clean folder with the files at their places
stage=$build/package
rm -rf "$stage"
app=$stage/apps/Spyhop
mkdir -p "$app/lib" "$stage/data/licenses" "$stage/data/deskbar/menu/Applications" "$stage/documentation/packages/spyhop"
cp "$build/Spyhop" "$app/Spyhop"
cp "$driver/lib/libmariadb.so.3" "$app/lib/"
cp "$project/package/LICENSE-Spyhop" "$stage/data/licenses/Spyhop"
cp "$project/README.md" "$stage/documentation/packages/spyhop/"
# The LGPL asks for its text to come with the driver
cp "$driver/COPYING.LIB" "$stage/documentation/packages/spyhop/"
ln -s ../../../../apps/Spyhop/Spyhop "$stage/data/deskbar/menu/Applications/Spyhop"
sed "s/@VERSION@/$version/g; s/@REVISION@/$revision/g" "$project/package/PackageInfo.in" > "$stage/.PackageInfo"

# Without debug information the program is much smaller. "strip" drops the resources that are attached behind the program, so
# they are added again.
strip --strip-debug "$app/Spyhop" "$app/lib/libmariadb.so.3"
xres -o "$app/Spyhop" "$build/Spyhop.rsrc"
mimeset -f "$app/Spyhop"

# The program must find everything in the package or in the system, and nothing in the folders of the developer
if readelf -d "$app/Spyhop" "$app/lib/libmariadb.so.3" | grep -E 'RPATH|RUNPATH'; then
	echo "The program has a fixed library folder in it." >&2
	exit 1
fi

file=$build/spyhop-$version-$revision-x86_64.hpkg
rm -f "$file"
package create -q -C "$stage" "$file"
package list "$file" | head -40
ls -l "$file"
sha256sum "$file"
