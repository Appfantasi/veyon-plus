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

# qt-cmake owns CMAKE_TOOLCHAIN_FILE for Qt cross-builds. Chainload Veyon's
# MinGW toolchain through Qt instead, so it is also active in nested try_compile
# projects (including the compiler ABI checks).
case "$1" in
	x86_64) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win64Toolchain.cmake" ;;
	i686) TOOLCHAIN_FILE="$BASEDIR/cmake/modules/Win32Toolchain.cmake" ;;
	*) echo "Unsupported MinGW target: $1" >&2; exit 2 ;;
esac

# Verify GNU Make is available for the Unix Makefiles generator.
# Do not force CMAKE_MAKE_PROGRAM: CMake must initialize that generator-owned
# cache entry itself so it is also available to nested try_compile projects.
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
echo "GNU Make available: $MAKE_VERSION ($MAKE_BIN); CMake will select the generator program"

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

# Pass the compilers explicitly as cache entries as well as through the toolchain.
CMAKE_ARGS=(
	-G "Unix Makefiles"
	"-DQT_CHAINLOAD_TOOLCHAIN_FILE=$TOOLCHAIN_FILE"
	"-DCMAKE_C_COMPILER=${MINGW_TOOL_PREFIX}gcc"
	"-DCMAKE_CXX_COMPILER=${MINGW_TOOL_PREFIX}g++"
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
# Keep try_compile directories on failure so the nested configure can be diagnosed.
if ! "$QT_CMAKE" --debug-trycompile "${CMAKE_ARGS[@]}" "$BASEDIR"; then
	echo "=== CMake cache: compiler and generator settings ===" >&2
	grep -E '^(CMAKE_(C|CXX)_COMPILER|CMAKE_MAKE_PROGRAM|CMAKE_TOOLCHAIN_FILE|CMAKE_TRY_COMPILE_TARGET_TYPE):' CMakeCache.txt >&2 || true
	for LOG_FILE in CMakeFiles/CMakeError.log CMakeFiles/CMakeConfigureLog.yaml; do
		if [ -f "$LOG_FILE" ]; then
			echo "=== Tail of $LOG_FILE ===" >&2
			tail -n 160 "$LOG_FILE" >&2
		fi
	done
	for TRY_DIR in CMakeFiles/CMakeScratch/TryCompile-*; do
		[ -d "$TRY_DIR" ] || continue
		echo "=== Preserved try_compile directory: $TRY_DIR ===" >&2
		find "$TRY_DIR" -maxdepth 4 -type f \( -name CMakeLists.txt -o -name CMakeCache.txt -o -name CMakeConfigureLog.yaml -o -name Makefile \) -print >&2
		if [ -f "$TRY_DIR/CMakeCache.txt" ]; then
			grep -E '^(CMAKE_(C|CXX)_COMPILER|CMAKE_MAKE_PROGRAM|CMAKE_TOOLCHAIN_FILE):' "$TRY_DIR/CMakeCache.txt" >&2 || true
		fi
		if [ -f "$TRY_DIR/CMakeFiles/CMakeConfigureLog.yaml" ]; then
			tail -n 100 "$TRY_DIR/CMakeFiles/CMakeConfigureLog.yaml" >&2
		fi
	done
	exit 1
fi

# Build through CMake so the selected generator (Unix Makefiles) is honored.
shift
if [ "$#" -eq 0 ]; then
	# Produce the actual NSIS Setup executable, not only the unpacked staging folder.
	# create-windows-installer depends on windows-binaries and packages all staged files.
	cmake --build "$BUILDDIR" --target create-windows-installer
else
	cmake --build "$BUILDDIR" --target "$@"
fi

# Fail clearly if the installer target did not produce its expected Windows Setup.
shopt -s nullglob
INSTALLER_FILES=(veyon-*win*-setup.exe)
if [ "${#INSTALLER_FILES[@]}" -ne 1 ]; then
	echo "Expected exactly one Windows Setup executable, found ${#INSTALLER_FILES[@]}" >&2
	printf '  %s\n' "${INSTALLER_FILES[@]}" >&2
	exit 1
fi
mv "${INSTALLER_FILES[0]}" "$BASEDIR/"
