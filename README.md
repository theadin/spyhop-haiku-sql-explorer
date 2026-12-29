# Spyhop - SQL Explorer for Haiku

A native MySQL and MariaDB GUI client for [Haiku OS](https://www.haiku-os.org), written in C++. Browse schemas, write and run SQL, edit results, design tables and manage the server: a lightweight Haiku alternative to tools like MySQL Workbench, HeidiSQL and DBeaver.

**Status: early development.** All planned screens work. Version 0.1.1 is the latest release. Tested on 64-bit Haiku R1/beta6 with MySQL 8.0 and 8.4 and MariaDB 10.11 and 11.4.

![Spyhop on Haiku: the schema navigator, the SQL editor and the result of a query](docs/screenshots/editor.png)

## Installation

You need 64-bit Haiku R1/beta6 or newer.

- **With HaikuDepot:** add the repository `https://spritzdepot.desktoponfire.com/repo/x86_64/current`, then install Spyhop like any other package.
- **By hand:** download the `.hpkg` from the [Spritz Depot listing](https://spritzdepot.desktoponfire.com/app/io.github.theadin.spyhop) or from [GitHub releases](https://github.com/theadin/spyhop-haiku-sql-explorer/releases), and open it.

The package contains the database driver (MariaDB Connector/C, LGPL). It does not install a database server.

## Screenshots

The table designer:

![The table designer of Spyhop with the columns of a MySQL table](docs/screenshots/table-designer.png)

The server status page:

![The server status page of Spyhop with charts of queries, network traffic and connections](docs/screenshots/server-status.png)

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
- After a while without use, Spyhop checks that the server still answers before it runs anything, and connects again when the connection has died. That takes ten seconds at most. The output log says so, because SET variables and temporary tables of the old session are gone.
- Open and save `.sql` files, also by dropping them from Tracker.
- Run the whole script (F5 or Command+Shift+Enter) or the current statement (Command+Enter). UPDATE and DELETE without the primary key are asked about first. Explain shows how the server would run a statement.

**Results**
- Rows show up while they arrive, and Stop keeps the ones that are there. When the connection is dead, Stop gives up on it.
- Sort by clicking a column title, select cells like in a spreadsheet, and copy as tab-separated text or CSV, with or without titles.
- A result can be kept while you run other statements.
- An output log, and a history of everything that was run on the connection.

**Looking at values**
- Double-click a cell, press Enter on it or choose "Expand…" to see its whole value in a window: as text, formatted JSON or XML, a CSV table, or decoded (for example Base64). Binary values are shown as a picture when they are one, and as hexadecimal numbers.
- When the cell can be edited, the text can be changed there. The Changes tab shows which lines differ. The new value waits for "Apply changes" like any other edit.
- JSON and XML that is nested more than 200 levels deep is not formatted.

**Finding**
- Command+F finds text in the result when you are in it, otherwise in the editor, with match case, whole word and regular expressions. F3 and Shift+F3 (or Command+G and Command+Shift+G) go to the next and previous match.
- The "Columns" box below a result (Command+Shift+F) shows only the columns whose names match, or marks them. Running the script again keeps the filter and the find bar.
- Only the letters A to Z are compared without case, and a `.` in a regular expression stands for one byte, so it does not match a whole "é".

**Editing results**
- When a SELECT reads one table and includes its primary key, its rows can be edited: type into cells, add and delete rows, paste values or blocks from a spreadsheet, set cells to NULL, or enter the current UTC time. A line above the rows says why a result is read-only. Computed columns are in italics and binary columns cannot be typed into.
- Nothing is saved until you press "Apply changes". The SQL is shown first and can still be changed. All statements run in one transaction, and each one must find exactly one row, otherwise nothing is saved.

**Transactions**
- Every SQL tab starts in auto-commit mode, unless the preferences say otherwise. With "Auto-commit" off, changes wait until you press Commit or Roll back; the tab shows how many statements are waiting and can list them. START TRANSACTION in a script works the same way.
- Closing a tab, a connection or the app asks first when something would be lost. After a lost connection the rest of a transaction is not run.
- With an open connection, the question before quitting has two check boxes. The first one opens the same connections again the next time, and asks for passwords that are not saved. The second one also shows their results again, read-only and with the time they were read. The list and the results are also saved while the app runs, so they survive a crash.
- Results to show again are kept in `results/` of the data folder, not encrypted but readable by you only. Results with more than 100,000 rows or 20 MB are left out. The files are deleted when you quit without the check boxes, or close or delete the connection.

**Export, snippets and tips**
- "Export…" below a result writes all its rows and columns to a CSV, JSON or SQL file (INSERT statements), in the order on screen and with edits that are not applied yet.
- The Snippets tab beside the schemas keeps SQL you use often, with a name and a tag. It is inserted at the caret or opened in a new tab, and never run by itself. All connections share the snippets.
- "Tips" (Command+I) compares the current SELECT, UPDATE or DELETE with the tables' indexes and the server's execution plan, and suggests how to make it faster. The statement is not run, and suggested SQL is only shown and copied.

**Preferences** (File menu, Command+,)
- Row limit per result: the most rows that are read for a statement without a LIMIT of its own; 0 is no limit. It is the same setting as "Rows" above the editor, so a change in one place shows in the other and in all open tabs.
- Editor font size, from 8 to 40, for new SQL tabs.
- Refresh every (s): how often the server status and client connections pages are read again, from 1 to 3600 seconds. A page that is already open keeps its rate, and a rate chosen on a page is for that page only.
- Start new SQL tabs in manual-commit mode. This also counts for tabs that come back when a connection is opened. Each tab can still switch its own mode with "Auto-commit".
- The colours follow the system, so there is no theme to choose.

**Table designer**
- "Create table…" and "Alter table…" in the navigator's menu open a tab with the columns, indexes, foreign keys, triggers and options of a table. Type into the cells, tick the boxes, or choose from the menus; drag a row or use Up and Down to move a column.
- The SQL contains only what you changed. It is shown first, can still be changed, and runs only when you accept it. When a statement fails, the ones before it stay applied and your edits stay in the tab.
- Renaming a column also renames it in the indexes and foreign keys of the table. A column that they use cannot be deleted.
- Triggers are edited as whole CREATE TRIGGER statements. A changed trigger is dropped and created again.
- Indexes on expressions are not shown and stay as they are.
- Changing the character set of a table is for columns that are added later; the existing columns keep theirs.

**Administration** (the Server menu)
- Server status: queries per second, network traffic and connected threads as small charts, the most important numbers, and all counters of the server with a filter. It is read again every 2 seconds, or at the rate you choose on the page or in the preferences.
- Client connections: who is connected and what they run. You can stop a statement or close a connection.
- Users and privileges: add and drop accounts, set passwords, and grant or revoke privileges for the whole server or for one schema. The list of privileges comes from the server, so it fits MySQL and MariaDB. Privileges on single tables, columns and routines are only shown, on the Grants page.
- System variables, with a filter. Global ones can be changed until the server restarts.

**Data export and import** (Server menu)
- Data export writes chosen tables and views, with their structure, data or both, to an SQL script. Routines, triggers and events can be included. The script loads with this app and with the `mysql` and `mariadb` programs. A file is only there when the export is complete.
- Data import runs an SQL script of any size, also one from `mysqldump` or `mariadb-dump`. It asks first, stops at the first error or goes on, and lists the errors. Compressed and UTF-16 files are refused.
- Both can be stopped, and the rest of the app can be used while they run.
- Every change is shown as SQL first. Passwords and password hashes are hidden there and in the output log.

Shortcuts use Haiku's Command key, which is Alt or Ctrl depending on your keymap.

**About Spyhop** (Help menu)
- The version and the author, and the orca of the icon leaping out of the sea.
- The orca also leaps while a connection is opened, while a page of the Server menu loads for the first time, and while the table designer reads or changes a table.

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

## License

Spyhop is under the [MIT license](LICENSE). The libraries it uses keep their own licenses.

Spyhop is not affiliated with Oracle or MariaDB. MySQL and MariaDB are trademarks of their owners.
