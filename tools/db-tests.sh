#!/bin/sh
# Runs the database tests on the Haiku PC against the servers in tests/servers.local.env, all at the same time.
#
#   sh tools/db-tests.sh ["SERVER ..."]     without servers, all of them are used
#
# Run tools/sync-build.sh first. The exit code is 0 only when every server passed.
set -e

# Work from the project folder, whatever folder the script was called from
cd "$(dirname "$0")/.."
for file in tools/haiku.local.env tests/servers.local.env; do
	if [ ! -f "$file" ]; then
		echo "$file is missing (see tools/haiku.env.example and tests/servers.env.example)." >&2
		exit 1
	fi
	. "./$file"
done

# Keep only the wanted servers
if [ -n "$1" ]; then
	all=$TEST_SERVERS
	TEST_SERVERS=
	for server in $all; do
		case " $1 " in *" ${server%%:*} "*) TEST_SERVERS="$TEST_SERVERS $server" ;; esac
	done
fi

# The commands travel through the SSH connection's input, so the password is in no command line and in no file there
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HAIKU_SSH" 'sh -s' <<REMOTE
export SPYHOP_TEST_HOST='$TEST_HOST' SPYHOP_TEST_USER='$TEST_USER'
export SPYHOP_TEST_PASSWORD='$TEST_PASSWORD' SPYHOP_TEST_SCHEMA='$TEST_SCHEMA'
export SPYHOP_TEST_ADMIN_USER='$TEST_ADMIN_USER' SPYHOP_TEST_ADMIN_PASSWORD='$TEST_ADMIN_PASSWORD'
logs=\$(mktemp -d)

# Twelve runs for each server, all at the same time: the slow tests, which do not get in each other's way, and everything
# else. A run that hangs is ended after a minute and a half.
start() {
	log="\$logs/\$name.\$1"
	shift
	(
		code=0
		timeout 90 ~/build/spyhop_haiku/db_tests -d "\$@" > "\$log.log" 2>&1 || code=\$?
		echo \$code > "\$log.code"
	) &
}
for server in $TEST_SERVERS; do
	name=\${server%%:*}
	portAndTls=\${server#*:}
	export SPYHOP_TEST_PORT=\${portAndTls%:*} SPYHOP_TEST_TLS=\${portAndTls#*:}
	start 1 -tce='Stop:*,Execute: the row limit*,Admin: every privilege*,Dump:*,Dead connection:*,Distant server:*'
	start 2 -tc='Stop:*'
	start 3 -tc='Execute: the row limit*'
	start 4 -tc='Admin: every privilege*'
	start 5 -tc='Dump:*'
	start 6 -tc='*the test before*,*own queries*,*does not harm*'
	start 7 -tc='Dead connection: a long*'
	start 8 -tc='*network is gone'
	start 9 -tc='*only this connection*'
	start 10 -tc='*rows that arrived'
	start 11 -tc='*large statement'
	start 12 -tc='Distant server:*'
done
wait

# Show the results one after another
failed=0
for server in $TEST_SERVERS; do
	name=\${server%%:*}
	for run in 1 2 3 4 5 6 7 8 9 10 11 12; do
		code=\$(cat "\$logs/\$name.\$run.code")
		echo "===== \$name, part \$run of 12 (exit code \$code)"
		cat "\$logs/\$name.\$run.log"
		[ "\$code" = 0 ] || failed=1
	done
done
rm -r "\$logs"
exit \$failed
REMOTE
