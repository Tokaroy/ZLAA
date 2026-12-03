#!/bin/bash
# build_archive_deps.sh - build the libraries Add Mod unpacks mods with on Android: libarchive (reads .zip, .rar,
# .7z; BSD 2-clause) and liblzma from XZ Utils (the LZMA/LZMA2 that .7z files use; 0BSD), as static libraries
# installed into $LAA_ANDROID/prefix (default ~/laar-build/android/prefix), next to SDL3. zlib is the NDK's.
#
# Sources are downloaded once into ~/laar-build/deps/src (outside the repo).
set -euo pipefail

LIBARCHIVE=v3.8.11; XZ=v5.8.4
SRC=$HOME/laar-build/deps/src; mkdir -p "$SRC"
A=${LAA_ANDROID:-$HOME/laar-build/android}
PREFIX=$A/prefix
[ -d "$SRC/libarchive-$LIBARCHIVE" ] || git clone -q --depth 1 -b $LIBARCHIVE https://github.com/libarchive/libarchive.git "$SRC/libarchive-$LIBARCHIVE"
[ -d "$SRC/xz-$XZ" ] || git clone -q --depth 1 -b $XZ https://github.com/tukaani-project/xz.git "$SRC/xz-$XZ"

NDK=$(ls -d "$A"/sdk/ndk/* | head -1)
B=$HOME/laar-build/deps/build-android-archive
map="-ffile-prefix-map=$SRC/= -ffile-prefix-map=$B/= -ffile-prefix-map=$HOME/="   # (no build machine's folders)
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_PREFIX_PATH="$PREFIX" -DCMAKE_FIND_ROOT_PATH="$PREFIX"
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a
        -DANDROID_PLATFORM=android-30 "-DCMAKE_C_FLAGS=$map")

# liblzma only (no xz/xzdec programs, no translations)
cmake -S "$SRC/xz-$XZ" -B "$B/xz" "${common[@]}" -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF \
    -DXZ_TOOL_LZMAINFO=OFF -DXZ_TOOL_SCRIPTS=OFF -DXZ_NLS=OFF -DXZ_DOC=OFF -DBUILD_TESTING=OFF > /dev/null
cmake --build "$B/xz" > /dev/null && cmake --install "$B/xz" > /dev/null

# libarchive: reading only what mods come in (its own RAR/RAR5/7z/zip readers; zlib, liblzma), no programs, no
# crypto, XML, ACLs, extended attributes or other compressors
cmake -S "$SRC/libarchive-$LIBARCHIVE" -B "$B/libarchive" "${common[@]}" -DENABLE_TAR=OFF -DENABLE_CPIO=OFF \
    -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_TEST=OFF -DENABLE_INSTALL=ON -DENABLE_LZMA=ON -DENABLE_ZLIB=ON \
    -DENABLE_BZip2=OFF -DENABLE_LZ4=OFF -DENABLE_ZSTD=OFF -DENABLE_LIBB2=OFF -DENABLE_LZO=OFF -DENABLE_OPENSSL=OFF \
    -DENABLE_MBEDTLS=OFF -DENABLE_NETTLE=OFF -DENABLE_CNG=OFF -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF \
    -DENABLE_WIN32_XMLLITE=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF -DENABLE_ACL=OFF -DENABLE_XATTR=OFF \
    -DENABLE_ICONV=OFF > /dev/null
cmake --build "$B/libarchive" --target archive_static > /dev/null
install -m 644 "$B/libarchive/libarchive/libarchive.a" "$PREFIX/lib/libarchive.a"
install -m 644 "$SRC/libarchive-$LIBARCHIVE/libarchive/archive.h" "$SRC/libarchive-$LIBARCHIVE/libarchive/archive_entry.h" \
    "$PREFIX/include/"
echo "android: libarchive $LIBARCHIVE + liblzma (XZ $XZ) installed in $PREFIX"
