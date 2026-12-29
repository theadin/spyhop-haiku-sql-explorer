# Spyhop - SQL Explorer for Haiku
#
# Targets:
#   spyhop_core  portable logic, no Haiku headers (builds on Haiku and on Linux)
#   core_tests   unit tests of spyhop_core (run them with ctest)
#   spyhop_db    the database connection (needs MariaDB Connector/C)
#   db_tests     tests of spyhop_db against a real server (run them with tools/db-tests.sh)
#   Spyhop       the app itself (Haiku only)
#   app_tests    tests of the app's windows against a real server (run them with tools/app-tests.sh)

cmake_minimum_required(VERSION 3.20)
project(Spyhop VERSION 0.1.1 LANGUAGES CXX)

# C++20 without compiler-specific extensions
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optimised build with debug symbols, unless the caller asks for something else
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Warnings for our own code. Third-party headers are included as SYSTEM, so they stay quiet.
add_library(spyhop_warnings INTERFACE)
target_compile_options(spyhop_warnings INTERFACE -Wall -Wextra)

# Haiku finds the callers in a crash report by the frame pointers, as its own libraries have them
add_compile_options(-fno-omit-frame-pointer)


# ---- Portable core ----

add_library(spyhop_core STATIC
	core/about/SplashMotion.cpp
	core/admin/AdminSql.cpp
	core/admin/Privileges.cpp
	core/admin/ServerAdmin.cpp
	core/admin/StatusHistory.cpp
	core/completion/JoinSuggesters.cpp
	core/completion/SchemaCompletionCache.cpp
	core/completion/SqlCompletion.cpp
	core/db/ExpectedRows.cpp
	core/db/MetadataService.cpp
	core/db/QueryExecutor.cpp
	core/db/QueryProgressText.cpp
	core/db/QueryRunMonitor.cpp
	core/db/QueryTable.cpp
	core/db/ServerVersion.cpp
	core/designer/TableDdl.cpp
	core/designer/TableDefinition.cpp
	core/designer/TableDesign.cpp
	core/designer/TableReader.cpp
	core/designer/TriggerStatement.cpp
	core/edit/EditStatement.cpp
	core/edit/EditableResult.cpp
	core/edit/ResultEdits.cpp
	core/edit/TransactionState.cpp
	core/dump/DumpExporter.cpp
	core/dump/ScriptImporter.cpp
	core/export/ResultExporter.cpp
	core/grid/ColumnFilter.cpp
	core/grid/GridCellText.cpp
	core/grid/GridClipboard.cpp
	core/grid/GridColumnSizer.cpp
	core/grid/GridFind.cpp
	core/grid/GridLayout.cpp
	core/grid/GridPaste.cpp
	core/grid/GridSelection.cpp
	core/model/ConnectionProfile.cpp
	core/model/NameFilter.cpp
	core/model/ResultSet.cpp
	core/navigator/NavigatorTree.cpp
	core/preferences/PreferencesForm.cpp
	core/sql/DataChangeStatement.cpp
	core/sql/JoinContextParser.cpp
	core/sql/ObjectTemplates.cpp
	core/sql/ScriptTableReferences.cpp
	core/sql/SelectAnalyzer.cpp
	core/sql/SqlCompletionContext.cpp
	core/sql/SqlIdentifier.cpp
	core/sql/SqlKeywords.cpp
	core/sql/SqlLimit.cpp
	core/sql/SqlLineCommenter.cpp
	core/sql/SqlLiteral.cpp
	core/sql/SqlStatementCheck.cpp
	core/sql/SqlStatementSplitter.cpp
	core/sql/SqlTableNameLocator.cpp
	core/sql/SqlTokenizer.cpp
	core/sql/TransactionStatement.cpp
	core/store/ConnectionStore.cpp
	core/store/JsonFile.cpp
	core/store/OpenConnectionsStore.cpp
	core/store/QueryHistoryStore.cpp
	core/store/ResultsStore.cpp
	core/store/SchemaCacheStore.cpp
	core/store/SessionStore.cpp
	core/store/SettingsStore.cpp
	core/store/SnippetLibrary.cpp
	core/store/TextFile.cpp
	core/text/ByteSize.cpp
	core/text/NumberText.cpp
	core/text/TextFind.cpp
	core/text/TextSearch.cpp
	core/text/UtcTime.cpp
	core/tips/ExplainPlan.cpp
	core/tips/QueryShape.cpp
	core/tips/QueryTipAdvisor.cpp
	core/viewer/CellTextAnalysis.cpp
	core/viewer/CsvText.cpp
	core/viewer/HexDump.cpp
	core/viewer/JsonText.cpp
	core/viewer/LineDiff.cpp
	core/viewer/ValueDecoder.cpp
	core/viewer/XmlText.cpp
)
target_include_directories(spyhop_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(spyhop_core SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_compile_definitions(spyhop_core PUBLIC SPYHOP_VERSION="${PROJECT_VERSION}")
target_link_libraries(spyhop_core PRIVATE spyhop_warnings)


# ---- Unit tests of the core ----

enable_testing()
add_executable(core_tests
	tests/core/main.cpp
	tests/core/AdminTests.cpp
	tests/core/ByteSizeTests.cpp
	tests/core/DesignerTests.cpp
	tests/core/DumpTests.cpp
	tests/core/EditTests.cpp
	tests/core/ExportTests.cpp
	tests/core/FindTests.cpp
	tests/core/GridCellTextTests.cpp
	tests/core/GridLayoutTests.cpp
	tests/core/GridSelectionTests.cpp
	tests/core/JoinSuggesterTests.cpp
	tests/core/MetadataServiceTests.cpp
	tests/core/NameFilterTests.cpp
	tests/core/NavigatorTreeTests.cpp
	tests/core/PreferencesTests.cpp
	tests/core/QueryExecutorTests.cpp
	tests/core/QueryRunTests.cpp
	tests/core/QueryShapeTests.cpp
	tests/core/QueryTipTests.cpp
	tests/core/SchemaCompletionCacheTests.cpp
	tests/core/SelectAnalyzerTests.cpp
	tests/core/ServerVersionTests.cpp
	tests/core/SnippetTests.cpp
	tests/core/SplashMotionTests.cpp
	tests/core/SqlCompletionContextTests.cpp
	tests/core/SqlCompletionTests.cpp
	tests/core/SqlLimitTests.cpp
	tests/core/SqlLineCommenterTests.cpp
	tests/core/SqlLiteralTests.cpp
	tests/core/SqlStatementSplitterTests.cpp
	tests/core/SqlTableNameLocatorTests.cpp
	tests/core/StatementCheckTests.cpp
	tests/core/ReopenTests.cpp
	tests/core/StoreTests.cpp
	tests/core/TableReferenceTests.cpp
	tests/core/TextTests.cpp
	tests/core/TransactionTests.cpp
	tests/core/ViewerTests.cpp
)
target_link_libraries(core_tests PRIVATE spyhop_core spyhop_warnings)
add_test(NAME core_tests COMMAND core_tests)


# ---- Database connection ----

# MariaDB Connector/C, built from source by tools/build-connector.sh. The "mariadb" package has it too, but installing that
# would also set up a database server.
set(SPYHOP_MARIADB "$ENV{HOME}/spyhop-sdk/connector-c/install" CACHE PATH "Folder with the MariaDB Connector/C files")

if(EXISTS ${SPYHOP_MARIADB}/develop/headers/mysql.h)
	add_library(spyhop_db STATIC
		core/db/DbSession.cpp
		core/db/EditRunner.cpp
		core/db/FieldDescription.cpp
		core/db/ServerWait.cpp
	)
	target_include_directories(spyhop_db SYSTEM PRIVATE ${SPYHOP_MARIADB}/develop/headers)

	# The driver's encryption library, with the headers that the driver was built with (see tools/build-connector.sh)
	find_library(SPYHOP_CRYPTO NAMES libcrypto.so.3 crypto PATHS /boot/system/lib REQUIRED)
	target_include_directories(spyhop_db SYSTEM PRIVATE ${SPYHOP_MARIADB}/../sysroot/develop/headers)
	target_link_libraries(spyhop_db PRIVATE ${SPYHOP_CRYPTO})
	target_link_libraries(spyhop_db PUBLIC spyhop_core PRIVATE spyhop_warnings ${SPYHOP_MARIADB}/lib/libmariadb.so.3)

	# Haiku has the socket functions in a library of their own
	if(HAIKU)
		target_link_libraries(spyhop_db PUBLIC network)
	endif()

	# Not part of ctest: it needs a server
	add_executable(db_tests
		tests/db/main.cpp
		tests/db/AdminTests.cpp
		tests/db/DbSessionTests.cpp
		tests/db/DeadConnectionTests.cpp
		tests/db/DesignerTests.cpp
		tests/db/DumpTests.cpp
		tests/db/EditRunnerTests.cpp
	)
	target_compile_definitions(db_tests PRIVATE SPYHOP_PLUGIN_DIRECTORY="${SPYHOP_MARIADB}/lib/plugin")
	target_link_libraries(db_tests PRIVATE spyhop_db spyhop_warnings)
else()
	message(STATUS "MariaDB Connector/C not found in ${SPYHOP_MARIADB}: building without the database connection")
endif()


# ---- The app (Haiku only) ----

if(HAIKU AND TARGET spyhop_db)
	# Everything but main(), so the tests can use the real windows
	add_library(spyhop_app STATIC
		app/AppServices.cpp
		app/MainWindow.cpp
		app/SpyhopApp.cpp
		app/about/AboutWindow.cpp
		app/about/SplashView.cpp
		app/admin/AccountWindow.cpp
		app/admin/AdminPage.cpp
		app/admin/ChartView.cpp
		app/admin/ProcessesPage.cpp
		app/admin/RecordList.cpp
		app/admin/StatusPage.cpp
		app/admin/UsersPage.cpp
		app/admin/VariablesPage.cpp
		app/connection/ConnectionWindow.cpp
		app/dump/ExportPage.cpp
		app/dump/ImportPage.cpp
		app/dump/JobPage.cpp
		app/dump/ScriptJob.cpp
		app/connection/ServerConnection.cpp
		app/designer/TableDesignerView.cpp
		app/editor/CodeView.cpp
		app/editor/EditorStyle.cpp
		app/editor/SqlEditor.cpp
		app/grid/CellEditor.cpp
		app/grid/EditTable.cpp
		app/grid/ResultGrid.cpp
		app/home/HomeView.cpp
		app/preferences/PreferencesWindow.cpp
		app/snippets/SnippetWindow.cpp
		app/snippets/SnippetsView.cpp
		app/support/ClipboardText.cpp
		app/support/Colours.cpp
		app/support/ContextMenuFilter.cpp
		app/support/FindBar.cpp
		app/support/LoadingPanel.cpp
		app/support/ModalWindow.cpp
		app/support/ChoiceWindow.cpp
		app/support/PasswordStore.cpp
		app/support/Question.cpp
		app/support/TabPanel.cpp
		app/support/TaskQueue.cpp
		app/support/TextPrompt.cpp
		app/support/Worker.cpp
		app/tips/TipsWindow.cpp
		app/viewer/PictureView.cpp
		app/viewer/ValueView.cpp
		app/viewer/ValueWindow.cpp
		app/workspace/LogViews.cpp
		app/workspace/NavigatorView.cpp
		app/workspace/ResultView.cpp
		app/workspace/SqlTabView.cpp
		app/workspace/SqlTextWindow.cpp
		app/workspace/TabSession.cpp
		app/workspace/WorkspaceView.cpp
	)

	# The column lists are private Haiku classes that come as a static library
	set(HAIKU_HEADERS /boot/system/develop/headers)
	target_include_directories(spyhop_app SYSTEM PUBLIC ${HAIKU_HEADERS}/private/interface ${HAIKU_HEADERS}/private/shared
		${HAIKU_HEADERS}/scintilla ${HAIKU_HEADERS}/lexilla)
	target_compile_definitions(spyhop_app PRIVATE SPYHOP_PLUGIN_DIRECTORY="${SPYHOP_MARIADB}/lib/plugin")
	target_link_libraries(spyhop_app PUBLIC spyhop_db spyhop_core PRIVATE spyhop_warnings
		PUBLIC scintilla lexilla columnlistview shared tracker translation localestub be)

	# Not part of ctest: they open windows and need a server
	add_executable(app_tests
		tests/app/AboutTests.cpp
		tests/app/AdminTests.cpp
		tests/app/CrashReport.cpp
		tests/app/DeadConnectionTests.cpp
		tests/app/DumpTests.cpp
		tests/app/DesignerTests.cpp
		tests/app/EditTests.cpp
		tests/app/HomeTests.cpp
		tests/app/PreferencesTests.cpp
		tests/app/ReopenTests.cpp
		tests/app/TestApp.cpp
		tests/app/ToolTests.cpp
		tests/app/ViewerTests.cpp
		tests/app/WindowPicture.cpp
		tests/app/WorkspaceTests.cpp
	)
	target_compile_definitions(app_tests PRIVATE SPYHOP_PLUGIN_DIRECTORY="${SPYHOP_MARIADB}/lib/plugin")
	target_link_libraries(app_tests PRIVATE spyhop_app spyhop_warnings)

	add_executable(Spyhop app/main.cpp)
	# No folder of the developer in the program: the package has the driver in "lib" next to it, where Haiku looks first.
	# The same link in the build folder lets it start from there too.
	set_target_properties(Spyhop PROPERTIES SKIP_BUILD_RPATH ON)
	add_custom_command(TARGET Spyhop POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/lib
		COMMAND ${CMAKE_COMMAND} -E create_symlink ${SPYHOP_MARIADB}/lib/libmariadb.so.3 ${CMAKE_CURRENT_BINARY_DIR}/lib/libmariadb.so.3
		VERBATIM)
	target_link_libraries(Spyhop PRIVATE spyhop_app spyhop_warnings)

	# Fill the version number into the resource file, compile it, attach it to the program,
	# and let Haiku register the file type and signature
	configure_file(app/Spyhop.rdef.in ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rdef @ONLY)
	add_custom_command(
		OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc
		COMMAND rc -o ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rdef
			${CMAKE_CURRENT_SOURCE_DIR}/app/Icon.rdef
		DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rdef app/Icon.rdef
		COMMENT "Compiling the app resources"
		VERBATIM)
	target_sources(Spyhop PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc)
	set_property(TARGET Spyhop APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc)
	add_custom_command(TARGET Spyhop POST_BUILD
		COMMAND xres -o $<TARGET_FILE:Spyhop> ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc
		COMMAND mimeset -f $<TARGET_FILE:Spyhop>
		COMMENT "Adding the resources to Spyhop"
		VERBATIM)

	# Makes videos of the app. Only built when it is asked for: cmake --build BUILD_FOLDER --target recorder
	add_executable(recorder EXCLUDE_FROM_ALL tools/recorder/Recorder.cpp)
	target_link_libraries(recorder PRIVATE spyhop_app spyhop_warnings game)
	add_custom_command(TARGET recorder POST_BUILD
		COMMAND xres -o $<TARGET_FILE:recorder> ${CMAKE_CURRENT_BINARY_DIR}/Spyhop.rsrc
		COMMAND mimeset -f $<TARGET_FILE:recorder>
		VERBATIM)
	add_dependencies(recorder Spyhop)
endif()
