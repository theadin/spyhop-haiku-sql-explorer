# Spyhop - SQL Explorer for Haiku

A native Haiku desktop client for MySQL and MariaDB, written in C++20. It is a rewrite of the C# app in `C:\x\mysql_explorer`, which stays the reference:
its `README.md` is the feature spec, `src/MySqlExplorer.Core` holds the logic to translate, and `tests/MySqlExplorer.Tests` holds the test cases to port.
`Claude_Plan.md` has the plan, the phases and what has been verified so far.

**Naming:** the user sees "Spyhop - SQL Explorer" (`AppInfo::kDisplayName`). The program is `Spyhop`, the signature is `application/x-vnd.Spyhop-SQLExplorer`
(in `core/AppInfo.h` and `app/Spyhop.rdef.in`; keep them in step). The version number is set only in `CMakeLists.txt`.

## Golden rule: everything must work on both MySQL and MariaDB

1. **Do not assume MySQL behavior.** Before writing SQL or code that reads a server response, think about whether MariaDB accepts the same syntax and returns the
   same shape. If you are not sure, say so instead of guessing, and mark it "unconfirmed on MariaDB".
2. **Prefer SQL that both servers accept.** When they differ, branch explicitly with `IsMariaDbVersion` (`core/db/ServerVersion.h`) and test each side.
3. **Read results by column name, not by position.** Tolerate columns a server does not return, and `NULL` where the other server has `''`.
4. **Versions differ too** (MySQL 5.7 / 8.0 / 8.4, MariaDB 10.x / 11.x). Do not depend on a recent feature without a fallback.
5. **Say what was verified**, and against which real server. Do not claim support that was not tested.

The C# project's `CLAUDE.md` lists the differences already known.

## Safety rules

- Anything that changes data, schema, privileges or server settings, and that the app generated, is shown as SQL in a review window first and only runs after the user
  confirms. Values are sent as parameters, identifiers are quoted, and passwords are hidden in the review text.
- **TLS:** with certificate checking off, Connector/C silently connects unencrypted when the server has no TLS, even with `MYSQL_OPT_SSL_ENFORCE`. `DbSession`
  therefore checks `mysql_get_ssl_cipher()` after connecting and refuses the connection when the user required SSL. Keep that check and its test, and open every
  connection through `DbSession`.
- Passwords go into the Haiku key store only, never into a JSON file, a log or a command line.

## Layout

- `core/` - portable logic, plain C++ and the standard library. **No Haiku headers here**, so it can be tested anywhere. New logic goes here, not in `app/`.
  Only `DbSession` and `FieldDescription` (CMake target `spyhop_db`) use Connector/C; the rest reaches the server through `QuerySource` and `StatementConnection`,
  which the tests replace with fakes.
- `app/` - the Haiku app: windows, views, resources. Haiku only.
- `tests/core/` - unit tests of `core/` with doctest. Every new source file has to be added to `CMakeLists.txt`.
- `tests/db/` - tests against real servers (target `db_tests`, not part of ctest).
- `tests/app/` - tests of the real windows against real servers (target `app_tests`, not part of ctest). Questions are answered by the test through `Question::SetResponder` and `ReviewWindow::SetResponder`; `SPYHOP_DATA_DIRECTORY` keeps the user's own files out of it.
- `spikes/` - the Phase 0 test programs (`dbprobe`, `editorprobe`). They are not part of the app.
- `third_party/` - unchanged copies of doctest and nlohmann/json.
- `tools/` - scripts that build and take screenshots on the Haiku PC.

## Building and testing

Everything is built on a real Haiku PC over SSH. Its login is in `tools/haiku.local.env` (not in git). From Git Bash:

```bash
sh tools/sync-build.sh           # copy, build, run the core tests (does not start the app)
sh tools/shot.sh FILE.png        # screenshot of the Haiku screen
sh tools/test-servers.sh start ADDRESS   # temporary MySQL and MariaDB servers in Docker (ask first)
sh tools/db-tests.sh             # run the database tests against them, on the Haiku PC
sh tools/app-tests.sh "" FOLDER  # run the window tests, and save pictures of the windows in FOLDER
sh tools/test-servers.sh stop    # remove those servers again
```

- The copy on the Haiku PC (`~/src/spyhop_haiku`) is updated on every run. Edit files here only. The build output is in `~/build/spyhop_haiku`.
- `haiku_devel` has to be the same build as the installed Haiku. After a Haiku update, missing system headers (`time.h`) mean it has to be updated too.
- Do not install the `mariadb` package there: it sets up a database server that starts at every boot. The client library is built by `tools/build-connector.sh` (run it on the Haiku PC) into `~/spyhop-sdk/connector-c/install`, and the package ships that same file.
- `LIBRARY_PATH` replaces Haiku's default library folders when it is not set yet, so include `%A/lib:/boot/system/lib`.
- `tools/app-tests.sh` tests all servers at the same time. A test that uses the clipboard belongs in the doctest suite "clipboard", which runs alone, because all programs share it.
- **Ask the user before** starting the app or a test program, starting database containers, downloading a file, or installing a package.

## Conventions

- Comment each block of code, saying what it does. Prefer readable code to short code.
- Style: tabs, about 110 characters per line, return type on its own line in `.cpp` files, `f` prefix for member variables, `k` prefix for constants (Haiku's style), namespace `spyhop`.
- Threading: a database connection is only ever used from its own worker thread. Windows get results as messages.
- The app: `ServerConnection` reads metadata on its own thread (`Ask`), `TabSession` runs the statements of one SQL tab, and `TaskQueue` brings results back to the window's thread. Changes the app makes itself go through `ReviewWindow` and then `ServerConnection::RunChanges`, which never repeats a statement.
- Every `SqlTabView` has a `TaskQueue` of its own, so answers that arrive after the tab was closed are dropped. A view must never hand its lambdas to the queue of its parent.
- Editing results: `ResultEdits` holds the edits on top of the rows that were read, `EditStatements` turns them into SQL with parameters, and `EditRunner` runs them on the tab's own session, in a transaction or behind a savepoint. Edits of a result go through `ReviewWindow::Edit`.
- `TransactionState` counts what waits for COMMIT, because no server reports it. Every statement the app runs on a tab's session has to be reported to it.
- `ResultGrid` numbers rows and columns as they are on screen. `DataRow` and `DataColumn` give the numbers in the result, which differ when it is sorted or columns are hidden. What is remembered between runs uses the result's columns.
- Export: `ResultExporter::Job` is a copy of the edits, so the file is written on another thread. Tips: `QueryTipAdvisor` is pure and gets its table information and EXPLAIN through functions.
- Dumps: `DumpExporter` and `ScriptImporter` (`core/dump`) are pure and get their sessions from outside; `JobPage` and `ScriptJob` (`app/dump`) run them with a session of their own on a thread of its own. To test with a file of `mysqldump`, set `SPYHOP_TEST_SCRIPT` (see `tests/db/DumpTests.cpp`).
- Opening connections again: `MainWindow::ReopenConnections` starts it, `OpenConnectionsStore` and `ResultsStore` keep what is needed. A save of results takes a ticket when the results are collected, so a late one on another thread cannot replace a newer one.
- Menu commands are four-letter codes: a new one must not be used yet. The test "Menu: every item has a command of its own" checks it.
- `SnippetLibrary` calls its listeners on the main window's thread. A view that listens must remove itself in its destructor.
- A dialog that can be resized gives `ModalWindow` its first size. Without one it is as small as its content allows.
- Administration: `core/admin` reads and writes the SQL, `AdminPage` is the base of the pages. `AdminStatement` has two texts: `sql` can hold a password and is only sent, `shownSql` is what is shown and logged. Text the app quotes itself needs `AdminSql::kUseBackslashes` to run first.
- `KILL` goes through `ServerConnection::RunOnce`, on the connection that is already open, because a full server accepts no new one.
- A view that is already in a layout must not get a second one (`BLayoutBuilder::Group<>(view, ...)`): that takes it out of its parent. Fill the one it has (`view->GroupLayout()`).
- A `BColumnListView` sorts on a thread of its own when it is added to a window. Do not move it to another window before that is done.
- The screen saver of the Haiku PC hides nothing from the tests, but a test that calls the debugger just stops: `/var/log/syslog` then has the reason and the stack.
- Dialogs and questions wait for their answer (`ModalWindow::Go`, `Question::Ask`), and the window behind them handles nothing meanwhile.
- Scintilla makes its fonts only once it is in a window, and crashes when it needed them earlier. `SqlEditor::AllAttached` takes care of that.
- Text in `core/` is UTF-8 and offsets are bytes, as in Scintilla. Values of a result stay the text the server sent; `ValueKind` says how to show and sort them.
- `DbSession::RequestStop` waits for the server: never call it on a window's thread. An idle session needs `Ping` every `kKeepAliveInterval`, because Haiku has no TCP keepalive setting.
- Never wait for the server without a way out: a connection can die without a sign, and Haiku does not notice. Everything `DbSession` does with the driver runs inside a `ServerWait::Scope` (`core/db/ServerWait.h`), with a limit or at least with Stop. `shutdown()` on a socket does not wake a thread that waits on it on Haiku. Test such cases with `tests/db/SilentRelay.h`. The scope also empties the error list of OpenSSL, which belongs to the thread and not to the connection.
- Shortcuts use Haiku's command key, so they follow the user's keymap (Alt or Ctrl).
- When behavior changes, update `README.md`. When something is verified or decided, update `Claude_Plan.md`.
