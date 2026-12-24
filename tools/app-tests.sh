#!/bin/sh
# Runs the window tests on the Haiku PC against servers from tests/servers.local.env. Windows open and close on the Haiku PC
# meanwhile. The servers are tested at the same time, except for the test cases that use the clipboard, which all programs
# share, or that need a window nothing covers: those run at the end, one server after another. Run tools/sync-build.sh first.
#
#   sh tools/app-tests.sh ["SERVER ..." [SHOTS_FOLDER [DOCTEST_OPTIONS]]]
#
# Without servers, all of them are used. With a folder on this PC, pictures of the windows of the first server are saved there.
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
export SPYHOP_TEST_ADMIN_USER='$TEST_ADMIN_USER' SPYHOP_TEST_ADMIN_PASSWORD='$TEST_ADMIN_PASSWORD'
rm -rf /tmp/spyhop-shots /tmp/spyhop-app-tests && mkdir /tmp/spyhop-shots /tmp/spyhop-app-tests
cd /tmp/spyhop-app-tests

# Runs the tests on one server. The name of its log comes first, then more options.
run() {
	log=\$1
	shift
	portAndTls=\${server#*:}
	export SPYHOP_TEST_PORT=\${portAndTls%:*} SPYHOP_TEST_TLS=\${portAndTls#*:}
	timeout -k 5 100 ~/build/spyhop_haiku/app_tests -d $options "\$@" > \$log 2>&1 < /dev/null \
		|| echo "exit code \$?" >> \$log.failed
}

first=yes
for server in $TEST_SERVERS; do
	name=\${server%%:*}
	case " $(echo $wanted) " in *" \$name "*) ;; *) continue ;; esac
	( [ -z '$shots' ] || [ \$first = no ] || export SPYHOP_TEST_SHOTS=/tmp/spyhop-shots; run \$name.log '-tse=clipboard,screen' ) &
	first=no
done
wait

# The screen saver covers every window, and Haiku does not draw covered windows. The tests that watch an animation would only
# fail then, so they are left out, and that counts as a failure of the whole run.
alone=clipboard,screen
if ps -a | grep -v grep | grep -q screen_blanker; then
	alone=clipboard
	echo "NOT RUN: the test suite 'screen', because the screen saver is on. Move the mouse of the Haiku PC and start again." > screensaver.failed
fi
for server in $TEST_SERVERS; do
	name=\${server%%:*}
	case " $(echo $wanted) " in *" \$name "*) ;; *) continue ;; esac
	run \$name.clipboard.log "-ts=\$alone"
	echo "===== \$name"
	cat \$name.log \$name.clipboard.log
done
! cat *.failed 2> /dev/null
REMOTE

# Fetch the pictures
if [ -n "$shots" ]; then
	mkdir -p "$shots"
	ssh -n -o BatchMode=yes "$HAIKU_SSH" 'cd /tmp/spyhop-shots && tar cf - .' | tar xf - -C "$shots"
fi
exit $code
