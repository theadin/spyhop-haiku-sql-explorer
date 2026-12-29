#!/bin/sh
# Builds MariaDB Connector/C, the database driver, on the Haiku PC. Run it ON HAIKU, in the project folder:
#
#   sh tools/build-connector.sh
#
# The source has to be in ~/spyhop-sdk/connector-c (see third_party/README.md); nothing is downloaded. The result goes to
# ~/spyhop-sdk/connector-c/install, where CMakeLists.txt looks for it. Nothing is installed in the system.
set -e
version=3.4.8
checksum=156aed3b49f857d0ac74fb76f1982968bcbfd8382da3f5b6ae71f616729920d7
folder=~/spyhop-sdk/connector-c
cd "$folder"

# The headers of OpenSSL and zlib. They come from the "_devel" packages of Haiku, which are unpacked here instead of
# installed, so this also works when those packages are inactive because they are older than the libraries.
rm -rf sysroot && mkdir sysroot
for package in openssl3_devel zlib_devel; do
	package extract -C sysroot /boot/system/packages/$package-*.hpkg
done
rm -f sysroot/.PackageInfo

# Always from the original source
echo "$checksum  src.tar.gz" | sha256sum -c -
rm -rf "mariadb-connector-c-$version-src" build install
tar xzf src.tar.gz

# Haiku has the socket functions in libnetwork; the checks of the build need it too.
#
# The login methods are part of the library, so no plugin folder has to be found at run time. mysql_clear_password is left
# out: it would send the password as readable text to any server that asks for it.
cmake -S "mariadb-connector-c-$version-src" -B build \
	-DCMAKE_C_STANDARD_LIBRARIES=-lnetwork -DCMAKE_REQUIRED_LIBRARIES=network \
	-DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DCMAKE_INSTALL_PREFIX="$folder/install" \
	-DINSTALL_LIBDIR=lib -DINSTALL_INCLUDEDIR=develop/headers -DINSTALL_PLUGINDIR=lib/plugin \
	-DOPENSSL_INCLUDE_DIR="$folder/sysroot/develop/headers" -DZLIB_INCLUDE_DIR="$folder/sysroot/develop/headers" \
	-DOPENSSL_SSL_LIBRARY=$(ls /boot/system/lib/libssl.so.3) -DOPENSSL_CRYPTO_LIBRARY=$(ls /boot/system/lib/libcrypto.so.3) \
	-DZLIB_LIBRARY=$(ls /boot/system/lib/libz.so.1) \
	-DWITH_SSL=OPENSSL -DWITH_CURL=OFF -DWITH_UNIT_TESTS=OFF -DWITH_EXTERNAL_ZLIB=ON \
	-DCLIENT_PLUGIN_CACHING_SHA2_PASSWORD=STATIC -DCLIENT_PLUGIN_SHA256_PASSWORD=STATIC \
	-DCLIENT_PLUGIN_CLIENT_ED25519=STATIC -DCLIENT_PLUGIN_PARSEC=STATIC \
	-DCLIENT_PLUGIN_MYSQL_CLEAR_PASSWORD=OFF -DCLIENT_PLUGIN_DIALOG=OFF -DCLIENT_PLUGIN_AUTH_GSSAPI_CLIENT=OFF \
	-DCLIENT_PLUGIN_ZSTD=OFF
cmake --build build --parallel 7
cmake --install build > install.log

# The licence goes into the package with the library (see tools/build-package.sh)
cp "mariadb-connector-c-$version-src/COPYING.LIB" install/
find install -type f | grep -v -E '/(man|headers)/' | xargs ls -l
