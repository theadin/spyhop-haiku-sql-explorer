# Spyhop - SQL Explorer for Haiku

A native [Haiku](https://www.haiku-os.org) desktop client for MySQL and MariaDB, written in C++.

**Status: early development.** The first screens work; there is no release yet. Tested on Haiku R1/beta6 with MySQL 8.0 and 8.4 and MariaDB 10.11 and 11.4.

## Features

**Connections**
- A list of saved connections: create, edit, duplicate, delete, and change the order.
- Passwords are kept in the Haiku key store, never in a file. A connection without a saved password asks for it.
- SSL/TLS from "never" to "check the certificate and the host name". When you require SSL, an unencrypted connection is refused.
- Test Connection shows the server version and whether the connection is encrypted. Compression is available for slow links.

**Navigator**
- Schemas, tables, views, columns, stored procedures, functions, triggers and events, read when you open them. A filter finds objects by name.
- Double-click a table or view to see its rows, and anything else to see its CREATE statement.
- Create, drop and truncate. The SQL is always shown first and only runs when you accept it.
- Drag a name into the editor.

**SQL editor**
- MySQL colours that follow your light or dark system colours, and suggestions for keywords, schemas, tables, columns and joins (Command+Space, or while you type). Enter, Tab or a double click accepts a suggestion.
- Every SQL tab is a server session of its own with its own schema. SQL tabs come back the next time you open the connection.
- Open and save `.sql` files, also by dropping them from Tracker.
- Run the whole script (F5 or Command+Shift+Enter) or the current statement (Command+Enter). UPDATE and DELETE without the primary key are asked about first. Explain shows how the server would run a statement.

**Results**
- Rows show up while they arrive, and Stop keeps the ones that are there.
- Sort by clicking a column title, select cells like in a spreadsheet, and copy as tab-separated text or CSV, with or without titles.
- A result can be kept while you run other statements.
- An output log, and a history of everything that was run on the connection.

**Editing results**
- When a SELECT reads one table and includes its primary key, its rows can be edited: type into cells, add and delete rows, paste values or blocks from a spreadsheet, set cells to NULL, or enter the current UTC time. A line above the rows says why a result is read-only. Computed columns are in italics and binary columns cannot be typed into.
- Nothing is saved until you press "Apply changes". The SQL is shown first and can still be changed. All statements run in one transaction, and each one must find exactly one row, otherwise nothing is saved.

**Transactions**
- Every SQL tab starts in auto-commit mode. With "Auto-commit" off, changes wait until you press Commit or Roll back; the tab shows how many statements are waiting and can list them. START TRANSACTION in a script works the same way.
- Closing a tab, a connection or the app asks first when something would be lost. After a lost connection the rest of a transaction is not run.

Shortcuts use Haiku's Command key, which is Alt or Ctrl depending on your keymap.

The table designer and the administration pages come later.

**Good to know**
- "Verify CA" also checks the host name, because the database driver has no setting in between.
- MariaDB 11.4 and later can make a certificate of their own. The driver trusts it when the server proves with your password that the certificate is its own, so the verifying modes accept it. That needs a login with a password.
- A clock that is behind makes new certificates "not yet valid". Turn on network time in Haiku's Time preferences.

## Building

You need 64-bit Haiku R1/beta6 or newer with g++, CMake and `haiku_devel`.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The program is `build/Spyhop`.

The database connection needs MariaDB Connector/C, which `tools/build-connector.sh` builds from its source without installing anything (see [third_party/README.md](third_party/README.md)). Without it that part and the app are left out. Do not install Haiku's `mariadb` package for this: it also sets up a database server.

`core/` and its tests use no Haiku headers, so they are meant to build on Linux with the same commands (not tried yet). The app is then left out.

To build on a Haiku PC from another computer, copy `tools/haiku.env.example` to `tools/haiku.local.env`, fill in the PC's SSH login, and run `sh tools/sync-build.sh`.

The database tests and the window tests need real servers. `tests/servers.env.example` explains how to set them up. `sh tools/db-tests.sh` and `sh tools/app-tests.sh` run the tests against them; the second one opens windows on the Haiku PC.

## Third-party code

See [third_party/README.md](third_party/README.md).
