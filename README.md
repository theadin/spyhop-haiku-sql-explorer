# Spyhop - SQL Explorer for Haiku

A native [Haiku](https://www.haiku-os.org) desktop client for MySQL and MariaDB, written in C++.

**Status: early development.** The logic behind the first release is written and tested (the database part on MySQL 8.0 and MariaDB 10.11), but the app itself still opens an empty window and cannot connect to a server yet.

## Planned for the first release

- Saved connections, with passwords in the Haiku key store
- A navigator with schemas, tables, views and columns
- An SQL editor with MySQL colouring and autocomplete
- A results grid that fills while the rows are still arriving, and a Stop button
- An output log and a query history

Editing results, the table designer and the administration pages come later.

## Building

You need 64-bit Haiku R1/beta6 or newer with g++, CMake and `haiku_devel`.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The program is `build/Spyhop`.

The database connection needs the files of the `mariadb` and `mariadb_devel` packages (MariaDB Connector/C), unpacked into `~/spyhop-sdk/mariadb` or the folder in `-DSPYHOP_MARIADB=...`. Without them that part is left out. Do not install the `mariadb` package for this: it also sets up a database server.

`core/` and its tests use no Haiku headers, so they are meant to build on Linux with the same commands (not tried yet). The app is then left out.

To build on a Haiku PC from another computer, copy `tools/haiku.env.example` to `tools/haiku.local.env`, fill in the PC's SSH login, and run `sh tools/sync-build.sh`.

The database tests need real servers. `tests/servers.env.example` explains how to set them up, and `sh tools/db-tests.sh` runs the tests against them.

## Third-party code

See [third_party/README.md](third_party/README.md).
