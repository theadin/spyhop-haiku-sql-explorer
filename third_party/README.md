# Third-party code

Unchanged copies of single-header libraries. Both are under the MIT licence; the licence notice is in each file.

| File | Version | Source | SHA-256 |
|---|---|---|---|
| `doctest/doctest.h` | 2.4.12 | <https://github.com/doctest/doctest> | `94029a7d32da24a56249658147dbd2b33ff0b9ed665295cbbaf19aafff5b0ced` |
| `nlohmann/json.hpp` | 3.12.0 | <https://github.com/nlohmann/json> | `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63` |

## MariaDB Connector/C

The database driver, version 3.4.8, under the LGPL 2.1 (or later). Its source is not in this repository, and it is not changed:

- Source: <https://archive.mariadb.org/connector-c-3.4.8/mariadb-connector-c-3.4.8-src.tar.gz>
- SHA-256: `156aed3b49f857d0ac74fb76f1982968bcbfd8382da3f5b6ae71f616729920d7`

Put it on the Haiku PC as `~/spyhop-sdk/connector-c/src.tar.gz` and run `sh tools/build-connector.sh` there. The script checks the file, and builds with the OpenSSL and zlib that come with Haiku. The login methods are part of the library; `mysql_clear_password` is left out, because it sends the password as readable text.

The package contains the library as a file of its own (`lib/libmariadb.so.3` next to the program), so it can be replaced by another build. The LGPL text is in the package as `documentation/packages/spyhop/COPYING.LIB`.

## Notices in the package

The program also contains parts of Haiku's static libraries, among them `BColumnListView` (Open Tracker License). [package/LICENSE-Spyhop](../package/LICENSE-Spyhop) has the notices of all code of others in the package. Keep it up to date when a library is added or updated.
