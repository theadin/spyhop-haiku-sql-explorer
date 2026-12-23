#!/bin/sh
# Starts or removes the temporary database servers for tools/db-tests.sh, in Docker on this PC.
#
#   sh tools/test-servers.sh start ADDRESS   ADDRESS is this PC's address as seen from the Haiku PC
#   sh tools/test-servers.sh stop
#
# "start" makes five containers with random passwords and opens their ports to the local network, so stop them when the
# tests are done. It never touches other containers. The data lives in the containers and is gone when they are removed.
set -e
cd "$(dirname "$0")/.."

containers="spyhop-test-mysql80 spyhop-test-mysql84 spyhop-test-mariadb114 spyhop-test-mariadb1011 spyhop-test-mariadb1011-tls"
work=tests/containers.local.env

# Git Bash would otherwise turn the paths inside the containers into Windows paths
export MSYS_NO_PATHCONV=1

case "$1" in
start)
	if [ -z "$2" ]; then
		echo "Give this PC's address as seen from the Haiku PC." >&2
		exit 1
	fi
	if [ -e tests/servers.local.env ]; then
		echo "tests/servers.local.env already exists. Run \"stop\" first, or remove it when it is your own." >&2
		exit 1
	fi

	# Random passwords, given to Docker in a file and not on the command line
	umask 077
	password=$(openssl rand -hex 16)
	rootPassword=$(openssl rand -hex 16)
	printf '%s\n' "MYSQL_ROOT_PASSWORD=$rootPassword" "MYSQL_DATABASE=spyhop_test" "MYSQL_USER=spyhop" \
		"MYSQL_PASSWORD=$password" > "$work"
	sed "s/^TEST_HOST=.*/TEST_HOST=$2/; s/^TEST_PASSWORD=.*/TEST_PASSWORD=$password/;
		s/^TEST_ADMIN_PASSWORD=.*/TEST_ADMIN_PASSWORD=$rootPassword/" tests/servers.env.example \
		> tests/servers.local.env

	# MySQL makes its own certificate. MariaDB 10.11 has none, which is what one of the tests needs. --pull never: only
	# images that are already on this PC are used.
	docker run -d --pull never --name spyhop-test-mysql80 --env-file "$work" -p 33180:3306 mysql:8.0 \
		--log-bin-trust-function-creators=1
	docker run -d --pull never --name spyhop-test-mariadb1011 --env-file "$work" -p 33181:3306 mariadb:10.11

	# The newer versions. Both make a certificate of their own.
	docker run -d --pull never --name spyhop-test-mysql84 --env-file "$work" -p 33183:3306 mysql:8.4 \
		--log-bin-trust-function-creators=1
	docker run -d --pull never --name spyhop-test-mariadb114 --env-file "$work" -p 33184:3306 mariadb:11.4

	# The last server makes a self-signed certificate inside the container and then starts as usual
	docker run -d --pull never --name spyhop-test-mariadb1011-tls --env-file "$work" -p 33182:3306 \
		--entrypoint sh mariadb:10.11 -c '
			mkdir -p /etc/spyhop-tls && cd /etc/spyhop-tls &&
			openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=spyhop-test -keyout key.pem -out cert.pem &&
			chown -R mysql:mysql . &&
			exec docker-entrypoint.sh mariadbd --ssl-cert=/etc/spyhop-tls/cert.pem --ssl-key=/etc/spyhop-tls/key.pem'

	# The servers start twice: once to set themselves up, without a network port, and then for good
	for container in $containers; do
		client=mariadb-admin
		case "$container" in *mysql*) client=mysqladmin ;; esac
		tries=0
		until docker exec "$container" sh -c "MYSQL_PWD=\"\$MYSQL_PASSWORD\" $client -h 127.0.0.1 -u spyhop ping" \
				> /dev/null 2>&1; do
			tries=$((tries + 1))
			if [ $tries -ge 60 ]; then
				echo "$container did not start:" >&2
				docker logs --tail 20 "$container" >&2
				exit 1
			fi
			sleep 1
		done
		echo "$container is ready"
	done
	;;
stop)
	# Only the containers of this script, with their data
	for container in $containers; do
		docker rm -f -v "$container" 2> /dev/null || true
	done
	rm -f "$work" tests/servers.local.env
	;;
*)
	echo "Usage: sh tools/test-servers.sh start ADDRESS | stop" >&2
	exit 1
	;;
esac
