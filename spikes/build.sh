#!/bin/sh
# Builds the Phase 0 test programs into spikes/out.
#   dbprobe      builds on Haiku and on Linux
#   editorprobe  builds on Haiku only
#
# On Haiku this needs the packages scintilla_devel and lexilla_devel, and the MariaDB client files unpacked in
# ~/spyhop-sdk/mariadb (or the folder in SPYHOP_MARIADB). They are unpacked from the "mariadb" and
# "mariadb_devel" packages instead of installed, because installing them also sets up a database server.
set -e

# Work from the folder this script is in
cd "$(dirname "$0")"
mkdir -p out

if [ "$(uname -s)" = "Haiku" ]; then
	architecture=$(uname -p)
	mariadb=${SPYHOP_MARIADB:-$HOME/spyhop-sdk/mariadb}
	scintillaHeaders=$(findpaths -e -a "$architecture" B_FIND_PATH_HEADERS_DIRECTORY scintilla)
	lexillaHeaders=$(findpaths -e -a "$architecture" B_FIND_PATH_HEADERS_DIRECTORY lexilla)

	# The two programs do not depend on each other, so compile them at the same time
	echo "Building dbprobe and editorprobe..."
	g++ -std=c++20 -Wall -Wextra -O2 -I"$mariadb/develop/headers" \
		dbprobe.cpp -o out/dbprobe -L"$mariadb/develop/lib" -lmariadb &
	dbprobeJob=$!
	g++ -std=c++20 -Wall -Wextra -O2 -I"$scintillaHeaders" -I"$lexillaHeaders" \
		editorprobe.cpp -o out/editorprobe -lscintilla -llexilla -lbe &
	editorprobeJob=$!

	# Wait for both, so that one failure does not hide the other's messages
	failed=0
	wait $dbprobeJob || { echo "dbprobe did not build"; failed=1; }
	wait $editorprobeJob || { echo "editorprobe did not build"; failed=1; }
	[ $failed -eq 0 ] || exit 1

	# LIBRARY_PATH replaces the default folders when it is not set yet, so the default ones are listed as well
	echo "To run dbprobe, tell Haiku where the client library and its login plugins are:"
	echo "  LIBRARY_PATH=\"$mariadb/lib:%A/lib:/boot/system/lib\" MARIADB_PLUGIN_DIR=\"$mariadb/lib/mysql/plugin\" out/dbprobe"
else
	# mariadb_config knows where the headers and the library are
	echo "Building dbprobe (editorprobe builds on Haiku only)..."
	g++ -std=c++20 -Wall -Wextra -O2 $(mariadb_config --cflags) dbprobe.cpp -o out/dbprobe $(mariadb_config --libs)
fi

echo "Done: $(pwd)/out"
