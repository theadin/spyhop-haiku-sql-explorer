#!/bin/sh
# Takes a screenshot of the Haiku PC and saves it on this PC.
# Usage: tools/shot.sh FILE.png [--window]     (--window captures only the active window)
set -e

if [ -z "$1" ]; then
	echo "Usage: tools/shot.sh FILE.png [--window]" >&2
	exit 1
fi
target=$1

# With --window, include the window's border as well
options=""
if [ "$2" = "--window" ]; then
	options="--window --border"
fi

# Which PC to use. The settings file is next to this script, so FILE.png can be relative to the caller's folder.
toolsFolder=$(cd "$(dirname "$0")" && pwd)
if [ ! -f "$toolsFolder/haiku.local.env" ]; then
	echo "Create tools/haiku.local.env first (see tools/haiku.env.example)." >&2
	exit 1
fi
. "$toolsFolder/haiku.local.env"

# Haiku's screenshot program returns an error code even when it worked, so the picture itself is checked.
# The messages go to stderr, because stdout carries the picture.
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" "
	picture=/tmp/spyhop-shot-\$\$.png
	screenshot --silent --format=png $options \$picture >&2
	if [ ! -s \$picture ]; then echo 'No screenshot was made.' >&2; exit 1; fi
	cat \$picture
	rm \$picture" > "$target"
echo "Saved $target"
