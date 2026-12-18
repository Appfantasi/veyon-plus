#!/usr/bin/env bash

set -e

BASEDIR=$(pwd)
ARCH=$1
# Keep the build directory distinct from the Qt image's /tmp paths.
BUILDDIR=/tmp/veyon-plus-build-$ARCH

if [ -z "$ARCH" ]; then
  echo "Usage: $0 <architecture> [ninja-target ...]" >&2
  exit 2
fi

PREFIX=/usr/$ARCH-w64-mingw32
QT_CMAKE_CANDIDATE="$PREFIX/lib/qt6/bin/qt-cmake"

echo "=== Qt wrapper at build-script entry ==="
ls -l "$QT_CMAKE_CANDIDATE" || true
test -e "$QT_CMAKE_CANDIDATE" || {
  echo "Qt wrapper is already missing at build-script entry" >&2
  exit 1
}

echo "=== Cleaning bundled UltraVNC sources ==="
$BASEDIR/.ci/common/strip-ultravnc-sources.sh
echo "=== Qt wrapper after UltraVNC cleanup ==="
ls -l "$QT_CMAKE_CANDIDATE" || true
test -e "$QT_CMAKE_CANDIDATE" || {
  echo "UltraVNC cleanup removed or invalidated the Qt wrapper" >&2
  exit 1
}

# Use a unique build directory; never remove a shared image path.
BUILDDIR=$(mktemp -d "/tmp/veyon-plus-build-$ARCH.XXXXXX")
cd "$BUILDDIR"
echo "Build directory: $BUILDDIR"
echo "=== Qt wrapper after build-directory creation ==="
ls -l "$QT_CMAKE_CANDIDATE" || true
test -e "$QT_CMAKE_CANDIDATE" || {
  echo "Build-directory preparation removed or invalidated the Qt wrapper" >&2
  exit 1
}

# Qt 6 in the public CI image installs the cross-build wrapper below
# PREFIX/lib/qt6/bin, not PREFIX/bin as in Veyon's original CI image.
if [ -e "$PREFIX/bin/qt-cmake" ]; then
  QT_CMAKE="$PREFIX/bin/qt-cmake"
elif [ -e "$PREFIX/lib/qt6/bin/qt-cmake" ]; then
  QT_CMAKE="$PREFIX/lib/qt6/bin/qt-cmake"
else
  QT_CMAKE=$(find /usr /opt \( -type f -o -type l \) -name qt-cmake 2>/dev/null | grep -m1 "/$ARCH-w64-mingw32/" || true)
fi

if [ -z "$QT_CMAKE" ] || [ ! -e "$QT_CMAKE" ]; then
  echo "Could not locate Qt cross-build qt-cmake for $ARCH under $PREFIX" >&2
  echo "Expected candidate: $PREFIX/lib/qt6/bin/qt-cmake" >&2
  ls -la "$PREFIX/lib/qt6/bin" >&2 || true
  find /usr /opt \( -type f -o -type l \) -name qt-cmake -print 2>/dev/null | head -30 >&2 || true
  exit 1
fi

# Some public cross-build images ship the wrapper without its executable bit.
chmod +x "$QT_CMAKE"

# The public image places target Qt translation catalogs in share/qt6.
if [ -d "$PREFIX/translations" ]; then
  QT_TRANSLATIONS_DIR="$PREFIX/translations"
elif [ -d "$PREFIX/share/qt6/translations" ]; then
  QT_TRANSLATIONS_DIR="$PREFIX/share/qt6/translations"
elif [ -d "/usr/share/qt6/translations" ]; then
  QT_TRANSLATIONS_DIR="/usr/share/qt6/translations"
else
  echo "Could not locate Qt translation catalogs for $ARCH" >&2
  exit 1
fi

echo "Using Qt CMake: $QT_CMAKE"
echo "Using Qt translations: $QT_TRANSLATIONS_DIR"
echo "Using MinGW compiler: $(command -v $ARCH-w64-mingw32-g++ || true)"

"$QT_CMAKE" "$BASEDIR" \
  -G Ninja \
  -DQT_TRANSLATIONS_DIR="$QT_TRANSLATIONS_DIR" \
  -DWITH_BUNDLED_LIBVNC=ON \
  $CMAKE_FLAGS

if [ -z "$2" ] ; then
  ninja windows-binaries
else
  ninja "${@:2}"
fi

mv veyon-*win* "$BASEDIR"
