set(MINGW_TARGET x86_64-w64-mingw32)
set(MINGW_PLATFORM win64)

set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(WIN64 TRUE)

# Resolve the shared toolchain module relative to this file. Toolchain files
# are loaded before the project configures CMAKE_MODULE_PATH.
include("${CMAKE_CURRENT_LIST_DIR}/MinGWCrossCompile.cmake")
