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

# Use GNU Make for the cross-build. The image ships both Make and Ninja;
# CMake's Ninja generator is currently failing its nested compiler ABI check
# in this container, so prefer the standard Unix Makefiles generator.
MAKE_BIN=$(command -v make || command -v gmake || true)
if [ -z "$MAKE_BIN" ] || [ ! -x "$MAKE_BIN" ]; then
	echo "GNU Make not found on PATH; cannot configure Unix Makefiles" >&2
	exit 127
fi
MAKE_VERSION=$("$MAKE_BIN" --version 2>&1 | head -n 1)
if [ -z "$MAKE_VERSION" ]; then
	echo "Unable to determine GNU Make version at $MAKE_BIN" >&2
	exit 127
fi
echo "Using $MAKE_VERSION ($MAKE_BIN)"

# Verify that the expected MinGW compilers are available before configuring.
MINGW_TOOL_PREFIX="/usr/bin/$1-w64-mingw32-"
test -x "${MINGW_TOOL_PREFIX}gcc" || {
	echo "MinGW C compiler not found: ${MINGW_TOOL_PREFIX}gcc" >&2
	exit 127
}
test -x "${MINGW_TOOL_PREFIX}g++" || {
	echo "MinGW C++ compiler not found: ${MINGW_TOOL_PREFIX}g++" >&2
	exit 127
}
"${MINGW_TOOL_PREFIX}gcc" --version | head -n 1
"${MINGW_TOOL_PREFIX}g++" --version | head -n 1

# Pass the compilers both through the toolchain and as explicit cache entries.
# This keeps them available to CMake's nested try_compile ABI checks.
CMAKE_ARGS=(
	-G "Unix Makefiles"
	"-DCMAKE_MAKE_PROGRAM=$MAKE_BIN"
	"-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN_FILE"
	"-DCMAKE_C_COMPILER=${MINGW_TOOL_PREFIX}gcc"
	"-DCMAKE_CXX_COMPILER=${MINGW_TOOL_PREFIX}g++"
	-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY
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
# Pass all generator/compiler options before the source directory.
if ! "$QT_CMAKE" "${CMAKE_ARGS[@]}" "$BASEDIR"; then
	echo "=== CMake cache: compiler and generator settings ===" >&2
	grep -E '^(CMAKE_(C|CXX)_COMPILER|CMAKE_MAKE_PROGRAM|CMAKE_TOOLCHAIN_FILE|CMAKE_TRY_COMPILE_TARGET_TYPE):' CMakeCache.txt >&2 || true
	for LOG_FILE in CMakeFiles/CMakeError.log CMakeFiles/CMakeConfigureLog.yaml; do
		if [ -f "$LOG_FILE" ]; then
			echo "=== Tail of $LOG_FILE ===" >&2
			tail -n 160 "$LOG_FILE" >&2
		fi
	done
	exit 1
fi

# Build through CMake so the selected generator (Unix Makefiles) is honored.
shift
if [ "$#" -eq 0 ]; then
	cmake --build "$BUILDDIR" --target windows-binaries
else
	cmake --build "$BUILDDIR" --target "$@"
fi

mv veyon-*win* $BASEDIR
