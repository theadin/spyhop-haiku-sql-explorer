#!/bin/sh
# Runs the window tests on the Haiku PC against servers from tests/servers.local.env, one server after another, because
# they share the screen and the clipboard. Windows open and close on the Haiku PC meanwhile.
# Run tools/sync-build.sh first.
#
#   sh tools/app-tests.sh ["SERVER ..." [SHOTS_FOLDER [DOCTEST_OPTIONS]]]
#
# Without servers, all of them are used. With a folder on this PC, pictures of the windows are saved there.
set -e
cd "$(dirname "$0")/.."
. ./tools/haiku.local.env
. ./tests/servers.local.env
wanted=${1:-$(for server in $TEST_SERVERS; do echo "${server%%:*}"; done)}
shots=$2
options=$3

# The commands travel through the SSH connection's input, so the password is in no command line
code=0
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" 'sh -s' <<REMOTE || code=$?
export SPYHOP_TEST_HOST='$TEST_HOST' SPYHOP_TEST_USER='$TEST_USER'
export SPYHOP_TEST_PASSWORD='$TEST_PASSWORD' SPYHOP_TEST_SCHEMA='$TEST_SCHEMA'
rm -rf /tmp/spyhop-shots && mkdir /tmp/spyhop-shots
[ -z '$shots' ] || export SPYHOP_TEST_SHOTS=/tmp/spyhop-shots
failed=0
for server in $TEST_SERVERS; do
	name=\${server%%:*}
	case " $(echo $wanted) " in *" \$name "*) ;; *) continue ;; esac
	portAndTls=\${server#*:}
	export SPYHOP_TEST_PORT=\${portAndTls%:*} SPYHOP_TEST_TLS=\${portAndTls#*:}
	echo "===== \$name"
	timeout -k 5 100 ~/build/spyhop_haiku/app_tests -d $options 2>&1 || { echo "exit code \$?"; failed=1; }
done
exit \$failed
REMOTE

# Fetch the pictures
if [ -n "$shots" ]; then
	mkdir -p "$shots"
	ssh -n -o BatchMode=yes "$HAIKU_SSH" 'cd /tmp/spyhop-shots && tar cf - .' | tar xf - -C "$shots"
fi
exit $code
