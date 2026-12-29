# Plan: Spyhop for Haiku, a native C++ rewrite (core client first)

## Context
Spyhop (C#, .NET 11, Avalonia) cannot run on Haiku. There is no supported .NET 11 runtime there, and Avalonia has neither a Skia build nor a windowing backend for it.
Decisions with the user (2026-12-15):
- Rewrite the app in C++ on the native Haiku API.
- The first release covers the core client only.
- The code lives in a new folder, `C:\x\spyhop_haiku`, with its own git repo.
- Building and testing happen on a real Haiku PC that Claude reaches over SSH.

The C# app stays the reference:
- `README.md` is the feature spec.
- The `src/MySqlExplorer.Core` classes are the logic to translate.
- The tests in `tests/MySqlExplorer.Tests` are the test cases to port.

## Technology
- **UI:** Haiku Application and Interface kits with the layout API (`BLayoutBuilder`). `BColumnListView` is used for small lists (connections, output log, history). Results use a custom virtual `BView` grid, so large results do not create one object per row.
- **SQL editor:** Scintilla with its Haiku backend, plus Lexilla's MySQL lexer (`SCLEX_MYSQL`). This is the same stack as Koder and Genio, which are both in HaikuPorts.
- **Database driver:** MariaDB Connector/C 3.4. It talks to both MySQL and MariaDB servers.
  - It comes from the HaikuPorts package `mariadb_devel` (recipe `mariadb-11.7.2`, which builds Connector/C 3.4.4; 64-bit Haiku only).
  - Do not install the `mariadb` package: its setup script creates a database and it starts a MariaDB server at every boot. For Phase 0, take only the client library, its plugins and the headers out of the package files (`package extract`) into a private folder.
  - Do not use the HaikuPorts package `libmysqlclient` 6.1.6 (MySQL Connector/C from 2015). It cannot log in with `caching_sha2_password`, the default on MySQL 8.0+.
  - `caching_sha2_password` is a separate plugin file that the library loads at run time. `MARIADB_PLUGIN_DIR` overrides the folder it looks in.
  - Connector/C 3.4 checks the server certificate by default, so the connection dialog needs a choice for self-signed servers.
- **Passwords:** the Haiku key store (`BKeyStore` / `BPasswordKey`, keyring "Spyhop"). `connections.json` never holds a password.
- **Data folder:** `find_directory(B_USER_SETTINGS_DIRECTORY)/Spyhop`, which is `~/config/settings/Spyhop`. The JSON files keep Spyhop's file and field names where practical (`connections.json`, `settings.json`, `history/`, `sessions/`, `schemacache/`).
- **Language and libraries:** C++20 with Haiku's GCC and CMake. Tests use doctest; JSON uses nlohmann/json. Both are vendored single-header libraries under the MIT licence.
- **Split:**
  - `core/` is plain C++ (the standard library and Connector/C only, no Haiku headers), so its tests also build and run in WSL Ubuntu on this PC.
  - `app/` is Haiku-only.
- **Names:**
  - Shown to the user as "Spyhop - SQL Explorer".
  - The program is `Spyhop`.
  - The app signature is `application/x-vnd.Spyhop-SQLExplorer`.

## Repository layout (`C:\x\spyhop_haiku`)
```
CMakeLists.txt      core lib + core tests everywhere; app only when building on Haiku
core/sql/           splitter (DELIMITER), limit, literal, line commenter, completion context, table-name locator
core/completion/    completion list, schema name cache
core/grid/          selection, layout, cell formatting, clipboard text
core/model/         ConnectionProfile, settings, history entry, session (SQL tabs)
core/store/         JSON stores (connections, settings, history, sessions, schema cache)
core/db/            DbSession (Connector/C), QueryExecutor, MetadataService, server detection
app/                BApplication, main window, home, connection dialog, workspace, navigator,
                    SQL tab (Scintilla), result grid view, output log, history, alerts, .rdef resources
tests/core/         doctest cases ported from the C# tests
tests/db/           opt-in integration tests against real MySQL and MariaDB servers
third_party/        doctest.h, nlohmann/json.hpp, Connector/C patches
tools/              sync-build.sh (copy over SSH, build, test), shot.sh (screenshot and copy back)
CLAUDE.md, README.md, Claude_Plan.md
```

## Threading (same behaviour as Spyhop, Haiku style)
- Each SQL tab owns a `SessionWorker` (a `BLooper`) with its own Connector/C connection. Each tab is one server session, as in Spyhop, and a connection handle is only ever used from its own thread. `mysql_library_init` runs once at startup.
- **Running a statement:**
  - The worker runs the statements from the splitter with `mysql_real_query` and streams rows with `mysql_use_result` into a shared row store (protected by a mutex).
  - About four times a second it posts a `BMessage` (counts only) to the tab, so the grid grows while rows arrive.
  - It handles multiple result sets (`mysql_next_result`), affected rows and the last insert id.
- **Stop:**
  - A short second connection sends `KILL QUERY <mysql_thread_id>`. Both servers accept this, and it is what MySqlConnector does for Spyhop.
  - Rows that already arrived stay on screen, read-only and marked incomplete.
- **Metadata:** navigator and autocomplete loads run on a separate metadata worker with its own connection.

## Phases

### Phase 0: machine setup and go/no-go test
- **You (on the Haiku PC):**
  - Install Haiku (a wired network connection is safest).
  - Turn on the SSH server (OpenSSH ships with Haiku).
  - Put your public SSH key into `~/config/settings/ssh/authorized_keys`.
  - Tell me the PC's address.
  - Login is by key only: I never type a password.
- **Me:**
  - With your OK, add a `Host haiku` entry to your SSH configuration.
  - Over SSH, install the development packages: `scintilla_devel` and `lexilla_devel` (CMake and g++ are already there).
  - Downloads (doctest, nlohmann/json) are confirmed with you one by one, with file name, source and size.
- **Test servers:** MySQL 8.4 and MariaDB 11.4 containers in Docker Desktop on this PC, reachable from the Haiku PC. I'll ask before starting them.
  - The generated test credentials go in `tests/servers.local.env`, which git ignores; a checked-in `.example` file shows the format.
  - Your own test servers work just as well.
- **Spike programs:**
  - `dbprobe` checks, on both servers: connect (plain, TLS, compressed), `SELECT VERSION()`, streaming 100k rows, `KILL QUERY` from a second connection, and a `CALL` that returns two result sets.
  - `editorprobe` opens a window with Scintilla and the MySQL lexer. It is started over SSH and captured with Haiku's `screenshot` tool, and I check the copied-back PNG.
- **Go/no-go:** if Connector/C or Scintilla cannot be made to work, stop and report before Phase 1.

### Phase 1: skeleton
- Create the folder and run `git init` (approved by choosing "own git repo"; nothing is committed without asking).
- Write:
  - `Claude_Plan.md` (this plan).
  - `CLAUDE.md`, carrying over the MySQL+MariaDB golden rule, the safety rule, the core/app split, the comment rules and the SSH build steps.
  - `README.md` and `.gitignore`.
- CMake targets: `spyhop_core`, `core_tests`, and on Haiku `Spyhop`.
- `.rdef` resources: signature, version and app flags. The icon is a placeholder for now; a proper icon is an HVIF vector made in Icon-O-Matic from the Spyhop artwork (`tools/app-icon-source.png`).
- Scripts:
  - `tools/sync-build.sh` copies the tree to `~/src/spyhop_haiku` with tar over SSH, then runs cmake and ctest there.
  - `tools/shot.sh` takes a screenshot and copies it back.

### Phase 2: core logic (portable, tests first)
Translate the C# classes and port their test cases one by one:
- **SQL:** `Sql/SqlStatementSplitter.cs`, `SqlLimit.cs`, `SqlLiteral.cs`, `SqlLineCommenter.cs`, `SqlCompletionContext.cs`, `SqlTableNameLocator.cs`.
- **Completion:** `Completion/SqlCompletion.cs`, `Services/SchemaCompletionCache.cs`.
- **Grid:** `Grid/GridSelection.cs`, `GridLayout.cs`, `GridCellFormatter.cs`.
- **Stores:** `Services/ConnectionStore.cs` (without the password part, which moves to the key store), `SettingsService.cs`, `QueryHistoryStore.cs`, the session store, `SchemaCacheStore.cs`, plus the navigator name filter, `QueryProgressFormatter.cs` and byte-size text.
- **Database:**
  - `Services/QueryExecutor.cs` (the row limit is skipped when the statement has its own `LIMIT`).
  - `Services/MetadataService.cs`: its SQL is copied, including the `IsMariaDbVersion` branches, and results are read by column name.
  - `DbSession` over Connector/C. Values go through prepared statements (`mysql_stmt_*`) and identifiers are quoted with backticks.
- The tests come from the matching files in `tests/MySqlExplorer.Tests`, for example `SqlStatementSplitterTests.cs`, `SqlCompletionSourceTests.cs` and `GridSelectionTests.cs`.

### Phase 3: app screens (core client)
- **Home:**
  - Connection list with New, Edit, Delete and Open.
  - The connection dialog has host, port, user, password with "save password", SSL, default schema, "Compress the connection" and Test Connection.
  - Opening a connection that is already open asks what to do, as in Spyhop.
- **Workspace** (one tab per connection in the main window):
  - A `BSplitView` holds the navigator and the SQL tabs, with the Output log and History below.
  - Navigator (`BOutlineListView`):
    - Loads on demand: schema → folders → objects → columns.
    - Folders show item counts; there is a filter box and Esc clears it.
    - The active schema is shown in bold.
    - Dragging a name into the editor inserts it in backticks.
- **SQL tab:**
  - A Scintilla editor with MySQL colours and a toolbar: Execute All, Current, Stop and Explain. This release is auto-commit only.
  - One result tab per result set, and a status line ("Waiting for the server…", "Receiving rows…", rows/s, elapsed time).
  - Footer: row count, size, and query vs fetch time.
- **Result grid** (custom `BView` in a `BScrollView`):
  - Draws only the visible rows. NULL is grey and a BLOB shows its size.
  - Columns resize by dragging, and double-clicking the edge fits the column.
  - Client-side sort, cell-range selection, and copy as TSV, as CSV or with headers.
  - Shows "N rows so far" while rows arrive.
- **Editor:**
  - Execute shortcuts: Ctrl+Enter, Ctrl+Shift+Enter and F5.
  - Autocomplete with Ctrl+Space and after `table.`, using Scintilla's completion list fed by the core.
  - Ctrl+/ comments lines, Ctrl+T opens a tab, Ctrl+S saves.
  - Opens and saves `.sql` files, including files dropped from Tracker.
  - SQL tabs are remembered per connection.
- **Haiku conventions:**
  - Spyhop's Ctrl shortcuts map to `B_COMMAND_KEY`, so they follow the user's Haiku keymap (Alt or Ctrl).
  - Colours come from the system (`ui_color`, light and dark) instead of Spyhop's Palette, and the syntax colours are picked by the brightness of the document background.
  - Questions use `BAlert`.
- **Confirmations:** closing a connection tab or the app asks first, as in Spyhop.

### Phase 4: package 0.1
- Build an `.hpkg` (`PackageInfo` + `package create`).
- Declare `lib:libscintilla` and `lib:liblexilla` as requirements. Do not require `lib:libmariadb`, because that would install a MariaDB server on the user's PC. Ship our own Connector/C build as a shared library with its LGPL licence instead.
- Upload to itch.io as with Spyhop (only when you say so).

### Later phases (each planned separately)
- Editable results with the review dialog, and manual commit.
- Cell viewers (JSON, XML, CSV, Decode, Hex, Image).
- Find in results and the column filter.
- Export (CSV, JSON, INSERT) and snippets.
- Tips and EXPLAIN.
- Table designer.
- Admin: users and privileges, status charts, connections, variables.
- Dump export and import.
- Re-opening connections and results.

The safety rule holds from the first of these: generated SQL that changes anything is shown in a review window and runs only after the user confirms. Values are sent as parameters and passwords are hidden.

## Rules carried over
- **MySQL and MariaDB:** every SQL feature works on both.
  - Detect the server by "MariaDB" in `VERSION()`.
  - Read results by column name, and tolerate missing columns and NULL vs ''.
  - Say what was tested against which real server.
- **Code style:** comment each code block, and prefer readable code to short code.
- **Asking first:**
  - Before starting the app, the spike programs or the containers (as your CLAUDE.md asks).
  - Before every download and every package install.
  - Before any git command other than `git init`. Commits happen only when you ask.

## Verification
- **Core tests:** every change runs the core tests in WSL (`cmake -S . -B build-wsl && cmake --build build-wsl && ctest --test-dir build-wsl`) and on Haiku over SSH (`tools/sync-build.sh`).
- **Database integration tests** (`tests/db/`, opt-in through `servers.local.env`) run against MySQL 8.4 and MariaDB 11.4:
  - connecting plain, with TLS and compressed
  - streaming a large result
  - Stop in the middle keeping the rows that arrived
  - an error in the middle of a stream
  - a `CALL` that returns two result sets
  - the navigator's metadata queries
- **UI:** I start Spyhop on the Haiku PC over SSH, take a screenshot with `screenshot`, copy the PNG back and check it. You also try each phase on the PC, since keyboard and mouse feel cannot be judged from screenshots.

## Unconfirmed (checked in Phase 0 or when first needed)
- Our own Connector/C build (needed for the release package) works on Haiku like the packaged one.
- Ctrl+Space is not taken by Haiku's input-method switching.

## Progress
### 2026-12-23: Phase 0 started
- `spikes/dbprobe.cpp` and `spikes/editorprobe.cpp` compile on Haiku with `spikes/build.sh` (no warnings with -Wall -Wextra).
- **Editor: GO.** `editorprobe` passed all 7 checks on Haiku R1/beta6: MySQL colouring, notifications to a subclass, completion list. The screenshot shows it drawn correctly. Not tested: typing, Ctrl+Space, dark colours.
- **Database driver: GO.** `dbprobe` passed all 6 checks from Haiku against real servers, MySQL 8.0.46 (login with `caching_sha2_password`) and MariaDB 10.11.19: plain, TLS and compressed connections, streaming 100,000 rows (0.4 to 0.6 s), `KILL QUERY` from a second connection, and a `CALL` with two result sets. Not tested: MySQL 8.4, MariaDB 11.x, certificate checking.
- **TLS can be dropped silently.** With certificate checking off, Connector/C connects UNENCRYPTED when the server has no TLS, even with `MYSQL_OPT_SSL_ENFORCE` on (seen on MariaDB 10.11, which has no certificate by default). `DbSession` must check `mysql_get_ssl_cipher()` after connecting and close the connection when the user required SSL. This needs an integration test.
- `LIBRARY_PATH` replaces the default library folders on Haiku when it is not set yet. Include `%A/lib:/boot/system/lib`, or no program starts.
- The temporary test containers were removed. **Phase 0 is complete: GO.** Next: Phase 1.
- Starting a windowed program over SSH works. `screenshot -s` saves the picture but returns exit code 80, so check the file and not the exit code.
- WSL Ubuntu has no compiler, CMake or MariaDB headers yet. They are needed for the portable core tests.
- Set up on the Haiku PC (with the user's OK):
  - Installed with `pkgman`: `scintilla_devel`, `lexilla_devel`, `haiku_devel` (build 101, to match the system; after a Haiku update it has to match again, or the system headers disappear).
  - Unpacked, not installed: the MariaDB client library, plugins and headers, in `~/spyhop-sdk/mariadb`.
  - Sources are copied to `~/src/spyhop_haiku`.
- Confirmed from the HaikuPorts recipes and sources:
  - Packages: `scintilla_devel` 5.3.4, `lexilla_devel` 5.4.6, `mariadb_devel` 11.7.2, `nlohmann_json` 3.12.0.
  - The editor class is `BScintillaView` (`ScintillaView.h`), a `BScrollView` with `SendMessage(...)` and a virtual `NotificationReceived(SCNotification*)`. The lexer comes from `CreateLexer("mysql")`.
  - Haiku's OpenSSH reads keys from `~/config/settings/ssh/authorized_keys`.
  - Silent screenshot: `screenshot -s -f png FILE`.
- Haiku PC checked over SSH (key login works):
  - Haiku R1/beta6 (hrev59866+101), x86_64, Core i7-3770, 449 GiB free.
  - Already there: g++ 15.3.0, CMake, make, Git, `findpaths`, `screenshot`. Not there: Ninja, MariaDB, Scintilla, Lexilla.
  - Available in its repositories: `mariadb` and `mariadb_devel` 11.7.2-1, `scintilla_devel` 5.3.4-2, `lexilla_devel` 5.4.6-1, `nlohmann_json`. doctest is not.

### 2026-12-23: Phase 1, skeleton built
- `git init` done (branch `main`), nothing committed yet.
- CMake targets `spyhop_core`, `core_tests` and `Spyhop` build on Haiku with g++ 15.3 and no compiler warnings. The core tests pass there. Not built in WSL (no compiler installed).
- First core code: `core/db/ServerVersion` (`IsMariaDbVersion`), with the C# test cases.
- `tools/sync-build.sh` copies, builds and tests. `tools/shot.sh` takes screenshots. Both work.
- The app has a main window with File and Help menus and a placeholder. It has no icon yet. Started on Haiku R1/beta6: the window and the About box are drawn correctly, and `hey Spyhop quit` ends it with exit code 0. The menus were not clicked by hand.
- **Phase 1 is complete.** Next: Phase 2 (core logic and tests).
- Make reports "clock skew" while the Haiku PC's clock is behind this PC. The effect is only that files are compiled again unnecessarily.

### 2026-12-23: Phase 2, core logic
- Moved to C++ with the C# test cases: SQL handling, autocomplete, results grid logic, saved data, and the reading side of the database part. On Haiku: 217 test cases with 2,282 checks, all passed, no compiler warnings.
- **Database tests: passed** from the Haiku PC on MySQL 8.0.46, MariaDB 10.11.19 without TLS and MariaDB 10.11.19 with TLS (15 test cases on each, about 20 seconds with `tools/db-tests.sh`): encryption modes, compression, wrong passwords, all column types, parameters, errors in the middle of the rows, row limit, `CALL` with two results, stopping at any moment, and everything the navigator reads. This includes refusing an unencrypted connection when SSL is required.
- **Not tested:** MySQL 5.7 and 8.4, MariaDB 11.x, a server certificate that IS trusted (only that an untrusted one is refused), and `Ping` on a connection that was idle for long.
- After a stop the servers still send about 100,000 rows before the statement ends: about half a second on a quiet network, several seconds on a busy one. The Phase 3 screen has to show "Stopping…" meanwhile.
- A PC clock that is behind makes a new server certificate "not yet valid", so the verifying SSL modes fail then. The Haiku PC's clock is about 5 minutes behind.
- **Phase 2 is complete.** Next: Phase 3 (the screens).
- Decisions:
  - Values stay the text the server sent. Numbers and times are compared by value when a column is sorted, also beyond the precision of a DOUBLE.
  - Rows are stored in large blocks (`ResultSet`), so the grid can read them while others arrive, without a lock around drawing.
  - After a `KILL QUERY` the session runs `DO SLEEP(0)`, and a statement only ends once a kill that is on its way has arrived. A late kill therefore cannot hit the next statement.
  - Settings that this app does not have (now only the theme) are not in `AppSettings`, but a save keeps them in the file.
  - A `connections.json` that cannot be read is kept as `connections.json.damaged`. An unknown SSL mode in it means "Required".
- Differences from the C# app:
  - `VerifyCA` also checks the host name, because Connector/C has no setting in between.
  - `LOAD DATA LOCAL` is switched off, as in the C# app.
  - Haiku has no TCP keepalive settings, so the worker has to call `DbSession::Ping` about once a minute (Phase 3).
- Passwords in the Haiku key store are Phase 3, because that needs Haiku headers.
- `tools/sync-build.sh` now copies changed files only, so an unchanged file is no longer compiled again when the clocks differ.

### 2026-12-23: Phase 3, the screens
- Written: connection list and dialog, key store passwords, workspace with navigator, SQL tabs, editor, results grid, output, history, saved tabs, drop/truncate/create schema with a review window.
- **Tested from the Haiku PC on MySQL 8.0, MySQL 8.4, MariaDB 10.11 (without and with TLS) and MariaDB 11.4:** 12 window tests (`tools/app-tests.sh`) and 15 database tests (`tools/db-tests.sh`), all passed. Unit tests: all passed.
- Bugs the window tests found, now fixed: a crash in Scintilla when text is inserted before the editor was drawn; the "no connections yet" hint staying after one was added.
- MariaDB 11.4's self-made certificate is accepted by the verifying SSL modes, because the server proves itself with the password. The README says so. A login without a password was not tried.
- The pictures of the tests are drawn in memory (`tests/app/WindowPicture`), because the Haiku PC's screen saver covers the screen.
- **Not tested:** saved passwords in the key store (Haiku may ask the user for permission), and everything that needs a real mouse or keyboard: typing, dragging, menus, file panels, Command+Space. Also not: MySQL 5.7, a trusted certificate, a connection that was idle for long.
- The user allowed starting the app, temporary test servers and local commits without asking until all phases are done, and wants all phases one after another.

### 2026-12-23: Phase 4, package 0.1
- `tools/build-connector.sh` builds Connector/C 3.4.8 from its unchanged source on Haiku, with the login methods built in and without `mysql_clear_password`. The project now uses that library for development too.
- `tools/package.sh` makes `dist/spyhop-0.1.0-1-x86_64.hpkg` (about 840 KB): program, driver, licences, Deskbar entry, icon. It needs Haiku R1/beta6, `scintilla` and `lexilla`.
- The icon is made by `tools/make-icon.js` after the Spyhop artwork.
- **Icon in Haiku's style (2026-12-27):** the blue tile is gone. The orca and the database stand free, with a black outline, light from the upper left and a shadow to the right, like Haiku's own icons. `rc` compiles it and Haiku's HVIF translator draws it correctly at 64 pixels. Package revision 8 has it and is installed on the Haiku PC, where the desktop shows it correctly. **Not tested:** how it looks in Deskbar.
- **Tested:** the app starts from the unpacked package and loads its own driver; all window and database tests pass on the five servers with that driver. **Not tested:** installing the package (that needs the user's OK).
- **Licence (decided 2026-12-24):** Spyhop is under the MIT licence. The text is in `LICENSE`, and in `package/LICENSE-Spyhop` for the package.
- **Licence notices (2026-12-29):** a check of the published package found that notices of code it contains were missing: Haiku's `BColumnListView` (Open Tracker License), PHP and Lucent code in Connector/C, and the LGPL text itself. They are now in `package/LICENSE-Spyhop`, `PackageInfo.in` and `tools/build-package.sh`. Package revision 10 has them (sha256 `ae736d36b085391fe88c64591a831509172d57e958ed83c50110118e4c7ff2e0`); its program and driver are identical to those of revision 9, and the core tests pass. It is published in the GitHub release `v0.1.0`, together with the source archive of Connector/C; both downloads have the right checksum. Revision 9, without the notices, is no longer in the release. The listing follows the latest GitHub release with the pattern `spyhop-*-{arch}.hpkg`, so nothing is entered there. With two packages in the release it chose revision 9. When revision 9 was removed, "Try it" on the site found revision 10, but the public download led to the removed file for several more minutes, so revision 9 was put back. Shortly after that the download switched to revision 10 (checksum checked). A release should have only one `.hpkg`, and the site needs some minutes to notice a change. Revision 9 was then removed for good. **Not done:** installing revision 10. The tag `v0.1.0` stays on the commit before these fixes.
- **Release 0.1.0 prepared (2026-12-29):** package revision 9 has the homepage in its metadata and a README that no longer says there is no release. Its program and driver are identical to those of revision 8; the core tests pass. It is published as GitHub release `v0.1.0`. `dist/` (not in git) has the package, the release notes and the text for the Spritz Depot listing. The user installed revision 9 from the GitHub release on the Haiku PC, where `scintilla` and `lexilla` were already installed: the file has the published checksum, and the app starts from Deskbar. **Not done:** installing on a PC without `scintilla` and `lexilla`.
- **Spritz Depot (2026-12-29):** the user published the listing, <https://spritzdepot.desktoponfire.com/app/io.github.theadin.spyhop>. Checked: its text and details, that the icon and screenshots load, and that its download has the published checksum. It follows the latest GitHub release. The three screenshots are in `dist/screenshots`, taken in light mode with invented data on MySQL 8.0. The window title in them was set by hand, because the real one shows the address of the server.

### 2026-12-23: Editing results and manual commit

- **Built:** editing the rows of a result, the review window with a script that can be changed, applying in one transaction (or behind a savepoint when one is open), Auto-commit, Commit, Roll back and the list of waiting statements.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 20 window tests, 8 of them new, and the database tests of `EditRunner`. They include errors in the middle, a script that would end the transaction, a lost connection, and closing a tab while its script runs.
- **Decided:** text pasted into one selected cell goes in as it is, also with tabs and line breaks. A block needs more than one selected cell, as in the C# app.
- **Fixed on the way:** every SQL tab has its own `TaskQueue`; before, answers for a closed tab could reach a view that was gone.
- **Not tested:** real mouse and keyboard use.

### 2026-12-23: Cell viewers, find and column filter

- **Built:** the value window (Text, JSON, XML, CSV, Decode, Changes; Image and Hex for bytes), editing a value in it, the find bar for results and for the editor, and the column filter.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** all 25 window tests, 5 of them new, and the unit tests of the core.
- **Decided:** nesting deeper than 200 is not formatted. Regular expressions are POSIX ones and work on bytes.
- **Not planned:** opening a result, output or history tab in a maximized window with a double click.
- **Not tested:** real mouse and keyboard use.

### 2026-12-23: Export, snippets and tips

- **Built:** export of a result as CSV, JSON or INSERT, the Snippets tab with its dialog, and the Query Tips window.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** all 29 window tests, 4 of them new, and all 21 database tests. The exported INSERT statements were loaded into a second table and gave the same rows.
- **Decided:** an export includes edits that are not applied yet, because it writes what is on screen.
- **Differs from the C# app:** the END of a CASE is not taken for a column name, so tips are not lost.
- **Not tested:** the file panel and real mouse and keyboard use.

### 2026-12-23: Table designer

- **Built:** `core/designer` (the model, reading a table, writing CREATE and ALTER), `app/designer/TableDesignerView`, and `app/grid/EditTable`, a table to fill in that the administration pages can use too. Every tab of a workspace is a `WorkspaceDocument` now; use `WorkspaceView::SqlTabs()` for the SQL tabs.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 31 window tests and 27 database tests, 2 and 6 of them new. A table with 21 kinds of columns is read, every column is written twice, and SHOW CREATE TABLE is the same as before.
- **Better than the C# app:** the primary key keeps its own column order and prefix lengths; a CHECK of a MariaDB column (every JSON column has one), the SRID of a MySQL column, and the comment and invisibility of an index are not lost.
- **Server rule:** MySQL 8.4 refuses to change a primary key while a foreign key of the same table points at it. Drop that key first.
- **Not tested:** dragging rows, the menus and other real mouse and keyboard use.

### 2026-12-23: Administration pages

- **Built:** the Server menu with server status, client connections, users and privileges, and system variables (`core/admin`, `app/admin`).
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 36 window tests and 32 database tests, 5 of each new. Every privilege that these servers list was granted, read back and revoked.
- **Better than the C# app:** the privileges come from `SHOW PRIVILEGES` instead of a fixed list, and the backslashes in schema patterns (`my\_db`) are kept, so a REVOKE finds the grant.
- **Decided:** privileges on tables, columns and routines, and the members of roles, are shown and not edited.
- **Not tested:** MySQL 5.7, and real mouse and keyboard use.

### 2026-12-24: Data export and import

- **Built:** `core/dump` (writing a dump, running a script), `app/dump` (the two pages in the Server menu).
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 38 window tests and 35 database tests, 2 and 3 of them new. On the four servers without the second MariaDB 10.11, a file of `mysqldump` or `mariadb-dump` was imported by Spyhop, and Spyhop's export was loaded by the server's own `mysql` or `mariadb` program. The data and the code were the same, with one exception below.
- **Differs from the original after an import on MariaDB:** the SQL mode of routines, triggers and events loses `NO_AUTO_CREATE_USER`. MySQL 8 refuses that mode, so the export leaves it out.
- **Better than the C# app:** the code keeps its SQL mode, TIMESTAMPs are written in UTC, views come in the order in which they need each other, code may contain `;;`, and an export that fails leaves no broken file.
- **Not tested:** the file panels, files of several GB, MySQL 5.7, and real mouse and keyboard use.

### 2026-12-24: Opening connections and results again

- **Built:** the check boxes of the Quit question, `OpenConnectionsStore`, `ResultsStore`, and opening everything again when the app starts.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 40 window tests, 2 of them new, all database tests, and the unit tests of the core.
- **Fixed:** since the commit before this one, "Explain" in the Query menu opened the export page, because both had the same code.
- **Differs from the C# app:** results are found by the name of their SQL tab too, not only by its place; closing a connection deletes its kept results.
- **Seen once:** Haiku's own window server (`app_server`, `EventDispatcher::_EventLoop`) crashed between two test runs, and the PC had to be restarted. It did not happen again in the next runs. The cause is not known.
- **Not tested:** passwords from the key store when connections are opened again, and real mouse and keyboard use.

### 2026-12-24: The leaping orca in the About window

- **Built:** `app/about/AboutWindow` instead of the alert, with the animation of the Windows app's About window. `core/about/SplashMotion` is the movement (a translation of `SplashThrobberMotion.cs`, with its tests), and `app/about/SplashView` draws it about 30 times a second while the window is open.
- **Checked:** two window tests that need no server, and pictures of 18 moments of the leap.
- **Differs from the C# app:** the picture is 96 pixels wide instead of 64 and grows with the font size. The first-run notice is not in the Haiku version.

### 2026-12-24: The author line, and the orca while something loads

- **Built:** the author line in the About window. `app/support/LoadingPanel` holds a view and shows the orca and a text in its place while the server is asked, when that takes longer than 0.2 seconds. The administration, export and import pages use it for their first load, and the table designer for reading and applying. The connection list shows a small orca beside "Connecting to…".
- **Differs from the C# app:** there the orca covers the whole tab, also at once and over the old content. While a connection is opened, the C# app shows no orca.
- **Not tested:** it compiles without warnings and the core tests pass, but nobody has seen it run. The new window tests (`About:*`, `Loading:*`, and one each in `AdminTests.cpp` and `DesignerTests.cpp`) are written and have not been run. The last two need the test servers.

### Smooth videos of the app (2026-12-24)
- The Haiku PC's screen can only be read at about 2 to 4 pictures a second (VESA driver), so live recordings stutter. `tools/recorder` makes
  videos picture by picture instead: `sh tools/recorder/record.sh start | record FOLDER [EVERY] | stop`. It needs Docker, ffmpeg and about 7
  minutes for the tour of 64 seconds. With EVERY (for example 12) it is a rehearsal of about a minute.
- The temporary MariaDB listens on 127.0.0.1 of this PC only; the Haiku PC reaches it through an SSH tunnel on its own port 3306.
- `SplashView::clock` exists for this: the recorder replaces it, so the orca moves by one picture at a time.
- Verified with MariaDB 10.11 on Haiku R1/beta6. Not tried with MySQL.

### 2026-12-24: Hanging after a while without use

- **Reported:** after a while without use, a query stayed at "Connecting…" and the table designer at "Reading from the server…", forever.
- **Cause:** the connection had died without a sign. The regular ping (and the one before a statement) waited for an answer without a limit, and the thread of that connection with it. In the hanging app, both sockets had exactly the 5 bytes of a ping waiting to be confirmed. Stop could not end such a wait either. Why the connection died (router, firewall or server) is not known.
- **Fixed:** `core/db/ServerWait` gives every wait a limit or a way out. A ping gives up after 10 seconds, a question of the app after 20 seconds without any data (it is then asked again on a new connection, which gets 2 minutes), and a statement of the user never by itself. After Stop, the connection is given up at once when the server cannot be reached or does not know the session, and otherwise after 30 seconds of silence. The connection for the schemas is tested when it was not used for 5 seconds. Pings are sent every 30 seconds instead of 60.
- **Also fixed:** the loss of an encrypted connection was reported as an SSL error (2026) and not seen as a lost connection.
- **Measured on Haiku R1/beta6:** `shutdown()` does not wake a thread in `recv()` or `poll()`; `SO_RCVTIMEO` works. With encryption the driver waits in a blocking `SSL_read`, so those sockets get a timeout of half a second, after which the driver asks `ServerWait`.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** 7 new database tests, without and with encryption, and 2 window tests: the reported case, which fails with the code before this change, and a connection that dies in the middle of a question. All 48 window tests passed. The silent connection is made by a relay in the tests, not by a real router. Package 0.1.0-5 has this fix.
- **Then found in 0.1.0-5, corrected in 0.1.0-6:** OpenSSL keeps errors in a list per thread, and closing a broken encrypted connection leaves one there. With the new half-second timeout the driver looked at that list whenever an answer took longer, and took the next connection of the same thread for broken: "TLS/SSL error: shutdown while in init". `ServerWait::Scope` now empties the list. A test shows it on every server with TLS, and another one uses connections where every answer takes 1.4 seconds. All database tests pass on the five servers. Of the window tests, 45 were run again and pass; the 3 of the suite `screen` could not run because of the screen saver.
- **Starting the installed app from a script:** the variable for another data folder is `SPYHOP_DATA_DIRECTORY`. With a wrong name the app uses the user's own data and re-opens their connections.
- **Corrected:** tests that had not been run before or only passed by luck. Two read the height of a view before the window was laid out. The ones that watch the orca now run alone (test suite `screen`), because Haiku does not draw a window that others cover. That includes the screen saver: `tools/app-tests.sh` then says that they were not run. On its own the orca moves at its 30 frames a second.

### 2026-12-29: The Preferences window

- **Built:** `app/preferences/PreferencesWindow` (File > "Preferences…", Command+comma, code `mprf`) with the row limit, editor font size, refresh rate and commit mode of new SQL tabs. `core/preferences/PreferencesForm` holds the check of the values, with the limits of the C# app's `SettingsDialog`. `AppSettings` got `startTabsInManualCommit` (`StartTabsInManualCommit` in the file, as in the C# app). The other three settings were already stored and used, but only the row limit could be changed, in the tab.
- **As in the C# app:** the row limit is one setting for all tabs, so "Rows" in a tab and the window change the same value. Open tabs keep their font and commit mode, and open pages their rate.
- **Also changed:** the "Rows" menu offers a limit that is not one of its own, for example 250, and a change shows in the other open tabs at once. Before, they kept showing the old one, although they used the new one.
- **Differs from the C# app:** there is no theme. Text that is not a number is refused with a message; the C# window marks the field and OK keeps the last valid number.
- **Verified:** it builds on the Haiku PC (hrev59866+105) without warnings, and all 405 unit tests of the core pass, 6 of them new. The app needs `scintilla_devel` and `lexilla_devel` on that PC; they had been removed on that day and were installed again.
- **Tested from the Haiku PC on MySQL 8.0 and 8.4 and MariaDB 10.11 (without and with TLS) and 11.4:** the three new window tests and the test of the menu commands pass on all five. They cover Cancel, a wrong value, OK and the file, the row limit and font of a new tab, the rate of a new page, and that the session of a new tab really has `@@autocommit = 0`. A picture of the window was checked.
- **All 51 window tests pass** on the same five servers.
- **Seen again:** before that full run, Haiku's window server crashed (`app_server`, `EventDispatcher::_AddTokens` called by `_EventLoop`, a general protection fault), right after the first run of the new tests. All windows hung until the PC was restarted. It is the crash that was seen once on 2026-12-24, also between two test runs. It did not happen in the full run after the restart. The cause is not known, and it is not ruled out that the tests cause it.
- **Not tested:** real mouse and keyboard use.
- **Installed (2026-12-29):** package `spyhop-0.1.0-11` with this window is installed on the Haiku PC. It is not published, and the installed app was not started by a script.

### 2026-12-29: Release 0.1.1 prepared

- **Contents:** the Preferences window, and the shorter author line in the About window. The version is 0.1.1 in `CMakeLists.txt` and the README.
- **Package:** `dist/spyhop-0.1.1-1-x86_64.hpkg` (sha256 `344c21712b686cc6caef7c9e3be4514d10cc17bd5aa739754907a5c0565d38ae`), with the release notes in `dist/release-notes-0.1.1.md`. The source archive of Connector/C is the same as for 0.1.0 and has to be attached again.
- **Checked:** a full build without warnings, and the core tests. The package was installed on the Haiku PC, where it replaced 0.1.0-11; the installed program is the one that was built. The window and database tests were not run again: only the version number changed since the window tests passed.
- **Not done:** publishing. The GitHub release needs the tag `v0.1.1` and only one `.hpkg` of its own. The release `v0.1.0` and its files stay on GitHub (decided by the user). The Spritz Depot listing follows the latest release, so nothing should have to be entered there; its download is to be checked some minutes later.
