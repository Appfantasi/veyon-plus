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

# Explicitly load Veyon's matching MinGW toolchain file. Without it MINGW_TARGET
# stays empty, so WindowsInstaller.cmake looks for runtime DLLs in /bin and /lib.
case "$1" in
	x86_64) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win64Toolchain.cmake" ;;
	i686) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win32Toolchain.cmake" ;;
	*) echo "Unsupported MinGW target: $1" >&2; exit 2 ;;
esac

"$QT_CMAKE" $BASEDIR \\
	-G Ninja \\
	-DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \\
	-DQT_TRANSLATIONS_DIR="$PREFIX/translations" \\
	-DWITH_BUNDLED_LIBVNC=ON \\
	$CMAKE_FLAGS

if [ -z "$2" ] ; then
	ninja windows-binaries
else
	ninja ${@:2}
fi

mv veyon-*win* $BASEDIR

