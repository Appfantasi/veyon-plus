#!/usr/bin/env bash

set -e

BASEDIR=$(pwd)
BUILDDIR=/tmp/build-$1

$BASEDIR/.ci/common/strip-ultravnc-sources.sh

rm -rf $BUILDDIR
mkdir $BUILDDIR
cd $BUILDDIR

PREFIX=/usr/$1-w64-mingw32
# Qt 6 in the public MinGW image installs qt-cmake under lib/qt6/bin.
# Keep compatibility with images that provide the traditional bin path.
QT_CMAKE="$PREFIX/bin/qt-cmake"
if [ ! -x "$QT_CMAKE" ]; then
	QT_CMAKE="$PREFIX/lib/qt6/bin/qt-cmake"
fi
if [ ! -x "$QT_CMAKE" ]; then
	echo "Qt CMake wrapper not found; checked $PREFIX/bin/qt-cmake and $PREFIX/lib/qt6/bin/qt-cmake" >&2
	exit 127
fi

# Explicitly load Veyon's matching MinGW toolchain file.
# Without it MINGW_TARGET stays empty and runtime DLL paths are incorrect.
case "$1" in
	x86_64) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win64Toolchain.cmake" ;;
	i686) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win32Toolchain.cmake" ;;
	*) echo "Unsupported MinGW target: $1" >&2; exit 2 ;;
esac

# Build an argument vector instead of relying on escaped shell line continuations.
# This guarantees Qt CMake receives the toolchain file and optional-feature flags.
CMAKE_ARGS=(
	-G Ninja
	"-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN_FILE"
	"-DQT_TRANSLATIONS_DIR=$PREFIX/translations"
	-DWITH_BUNDLED_LIBVNC=ON
)
if [ -n "${CMAKE_FLAGS:-}" ]; then
	read -r -a EXTRA_CMAKE_FLAGS <<< "$CMAKE_FLAGS"
	CMAKE_ARGS+=("${EXTRA_CMAKE_FLAGS[@]}")
fi
# Keep optional components disabled for the Windows cross-build even if inherited flags differ.
CMAKE_ARGS+=(-DWITH_LDAP:BOOL=OFF -DWITH_WEBAPI:BOOL=OFF)

echo "Configuring Veyon Windows target $1 with:"
printf '  %q\n' "${CMAKE_ARGS[@]}"
"$QT_CMAKE" "$BASEDIR" "${CMAKE_ARGS[@]}"

if [ -z "$2" ] ; then
	ninja windows-binaries
else
	ninja ${@:2}
fi

mv veyon-*win* $BASEDIR

