set(MINGW_TARGET i686-w64-mingw32)
set(MINGW_PLATFORM win32)

set(CMAKE_SYSTEM_PROCESSOR i686)

# Resolve the shared toolchain module relative to this file. Toolchain files
# are loaded before the project configures CMAKE_MODULE_PATH.
include("${CMAKE_CURRENT_LIST_DIR}/MinGWCrossCompile.cmake")
