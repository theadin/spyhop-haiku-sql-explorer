#!/bin/sh
# Makes the video of the tour on the Haiku PC. The mouse there moves by itself meanwhile.
#
#   sh tools/recorder/record.sh start           starts the temporary database, in Docker on this PC
#   sh tools/recorder/record.sh record FOLDER [EVERY]
#                                               records into FOLDER/tour.mkv; with EVERY it is a quick rehearsal
#   sh tools/recorder/record.sh stop            removes the database
#
# The database can only be reached from this PC. The Haiku PC gets to it through the SSH connection.
set -e
cd "$(dirname "$0")/../.."
. tools/haiku.local.env

container=spyhop-video-mariadb
work=tests/video.local.env
port=33190
export MSYS_NO_PATHCONV=1

case "$1" in
start)
	# Random passwords, given to Docker in a file and not on the command line
	umask 077
	printf '%s\n' "MARIADB_ROOT_PASSWORD=$(openssl rand -hex 16)" "MARIADB_DATABASE=shop" "MARIADB_USER=demo" \
		"MARIADB_PASSWORD=$(openssl rand -hex 6)" > "$work"
	docker run -d --pull never --name "$container" --env-file "$work" -p "127.0.0.1:$port:3306" mariadb:10.11
	tries=0
	until docker exec "$container" sh -c 'MYSQL_PWD="$MARIADB_PASSWORD" mariadb-admin -h 127.0.0.1 -u demo ping' > /dev/null 2>&1; do
		tries=$((tries + 1))
		[ $tries -lt 60 ] || { docker logs --tail 20 "$container" >&2; exit 1; }
		sleep 1
	done
	echo "The database is ready"

	# Some work for the charts of the server status, more and less of it in turn, until the container is removed
	docker exec -d "$container" sh -c 'i=0; while :; do i=$((i + 1)); n=$((40 + (i * 37) % 160))
		while [ $n -gt 0 ]; do echo "SELECT 1;"; n=$((n - 1)); done; sleep 1
		done | MYSQL_PWD="$MARIADB_PASSWORD" mariadb -u demo > /dev/null'
	;;
record)
	[ -n "$2" ] || { echo "Give the folder for the video." >&2; exit 1; }

	# The same data for every take
	{ echo "DROP DATABASE shop; CREATE DATABASE shop; USE shop;"; cat tools/recorder/sample.sql; } \
		| docker exec -i "$container" sh -c 'MYSQL_PWD="$MARIADB_ROOT_PASSWORD" mariadb -u root'

	# The password goes through the connection's input, so it is on no command line
	password=$(sed -n 's/^MARIADB_PASSWORD=//p' "$work")
	ssh -o BatchMode=yes -o ExitOnForwardFailure=yes -R "127.0.0.1:3306:127.0.0.1:$port" "$HAIKU_SSH" 'sh -s' <<REMOTE
export SPYHOP_RECORDER_PASSWORD='$password'
mkdir -p /tmp/spyhop-video
data=\$(mktemp -d /tmp/spyhop-recorder-XXXXXX)
cd ~/build/spyhop_haiku
./recorder 1 /tmp/spyhop-video/part1.mkv "\$data" $3 < /dev/null &&
./recorder 2 /tmp/spyhop-video/part2.mkv "\$data" $3 < /dev/null
REMOTE

	# Both parts in one file
	scp -q -o BatchMode=yes "$HAIKU_SSH:/tmp/spyhop-video/part*.mkv" "$2/"
	printf "file 'part1.mkv'\nfile 'part2.mkv'\n" > "$2/parts.txt"
	(cd "$2" && ffmpeg -hide_banner -loglevel error -y -f concat -i parts.txt -c copy tour.mkv)
	;;
stop)
	docker rm -f -v "$container" 2> /dev/null || true
	rm -f "$work"
	;;
*)
	echo "Usage: sh tools/recorder/record.sh start | record FOLDER [EVERY] | stop" >&2
	exit 1
	;;
esac
