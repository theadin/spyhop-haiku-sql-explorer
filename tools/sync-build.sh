#!/bin/sh
# Copies this project to the Haiku PC over SSH, builds it there and runs the core unit tests.
# Run it from Git Bash on Windows, or from any Unix shell. It does not start the app.
#
# On the Haiku PC, ~/src/spyhop_haiku is a plain copy that every run updates: never edit files there.
# The build output is kept in ~/build/spyhop_haiku, so later builds only compile what changed.
set -e

# Work from the project folder, whatever folder the script was called from
cd "$(dirname "$0")/.."

# Which PC to use
if [ ! -f tools/haiku.local.env ]; then
	echo "Create tools/haiku.local.env first (see tools/haiku.env.example)." >&2
	exit 1
fi
. tools/haiku.local.env

# Send the source files to a folder next to the current copy, so a broken connection cannot leave half a copy. Then only
# the files whose content differs are copied over, which gives them the Haiku PC's own time. Everything else keeps its
# time, so make compiles only what really changed, even when the clocks of the two PCs differ.
echo "Copying to $HAIKU_SSH..."
tar --exclude=.git --exclude='./build*' --exclude=spikes/out --exclude='*.local.env' -cf - . \
	| ssh -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" '
		set -e
		mkdir -p ~/src
		rm -rf ~/src/spyhop_haiku.new
		mkdir ~/src/spyhop_haiku.new
		tar -xf - -C ~/src/spyhop_haiku.new
		mkdir -p ~/src/spyhop_haiku

		# New and changed files
		cd ~/src/spyhop_haiku.new
		find . -type f | while read -r file; do
			if ! cmp -s "$file" ~/src/spyhop_haiku/"$file"; then
				mkdir -p ~/src/spyhop_haiku/"$(dirname "$file")"
				cp "$file" ~/src/spyhop_haiku/"$file"
			fi
		done

		# Files that were deleted here
		cd ~/src/spyhop_haiku
		find . -type f | while read -r file; do
			[ -e ~/src/spyhop_haiku.new/"$file" ] || rm "$file"
		done
		rm -rf ~/src/spyhop_haiku.new'

# Configure, build and test. Seven jobs leave the PC usable while it builds. After an error the other files are still
# compiled, so one run shows every error.
echo "Building..."
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" '
	set -e
	cmake -S ~/src/spyhop_haiku -B ~/build/spyhop_haiku
	cmake --build ~/build/spyhop_haiku --parallel 7 -- -k
	ctest --test-dir ~/build/spyhop_haiku --output-on-failure --parallel 6'
