set(WINDOWS_INSTALL_FILES "veyon-${VEYON_WINDOWS_ARCH}-${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_BUILD}")

set(DLLDIR "${MINGW_PREFIX}/bin")
set(DLLDIR_LIB "${MINGW_PREFIX}/lib")
string(REGEX MATCH "^[^.]+" GCC_VERSION_MAJOR ${CMAKE_CXX_COMPILER_VERSION})
set(DLLDIR_GCC "/usr/lib/gcc/${MINGW_TARGET}/${GCC_VERSION_MAJOR}-posix")
if(VEYON_BUILD_WIN64)
	set(DLL_GCC "libgcc_s_seh-1.dll")
	set(DLL_DDENGINE "ddengine64.dll")
else()
	set(DLL_GCC "libgcc_s_dw2-1.dll")
	set(DLL_DDENGINE "ddengine.dll")
endif()

# Native MSYS2/MinGW environments place GCC runtime DLLs in the MinGW bin
# directory, while cross-compilation environments commonly use DLLDIR_GCC.
if(NOT EXISTS "${DLLDIR_GCC}/${DLL_GCC}")
	set(DLLDIR_GCC "${MINGW_PREFIX}/bin")
endif()

# Resolve NSIS to an absolute Windows path. Ninja executes custom commands via
# cmd.exe on Windows, so relying on the MSYS2 shell PATH is not sufficient.
if(NOT DEFINED MAKENSIS_EXECUTABLE OR MAKENSIS_EXECUTABLE STREQUAL "")
	set(MAKENSIS_EXECUTABLE "C:/Program Files (x86)/NSIS/makensis.exe")
endif()
if(NOT EXISTS "${MAKENSIS_EXECUTABLE}")
	find_program(MAKENSIS_EXECUTABLE NAMES makensis.exe makensis)
endif()
if(NOT MAKENSIS_EXECUTABLE OR NOT EXISTS "${MAKENSIS_EXECUTABLE}")
	message(FATAL_ERROR "NSIS compiler makensis.exe was not found. Set MAKENSIS_EXECUTABLE to its full path.")
endif()

if(WITH_BUNDLED_LIBVNC)
	# the bundled LibVNCServer/LibVNCClient are linked statically; the TurboJPEG library is needed if it
	# was found instead of using LibVNCServer's TurboJPEG shim on top of libjpeg
	if(TURBOJPEG_LIBRARY)
		set(LIBVNC_INSTALL_COMMANDS COMMAND cp ${DLLDIR}/libturbojpeg.dll ${WINDOWS_INSTALL_FILES})
	endif()
else()
	set(LIBVNC_INSTALL_COMMANDS
		COMMAND cp ${DLLDIR}/libvncclient.dll ${WINDOWS_INSTALL_FILES}
		COMMAND cp ${DLLDIR}/libvncserver.dll ${WINDOWS_INSTALL_FILES})
endif()

add_custom_target(windows-binaries
	COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIGURATION>
	COMMAND bash ${CMAKE_SOURCE_DIR}/cmake/modules/WindowsBinaries.sh
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_BINARY_DIR}"
		"${WINDOWS_INSTALL_FILES}"
		"${DLLDIR}"
		"${DLLDIR_LIB}"
		"${DLLDIR_GCC}"
		"${DLL_GCC}"
		"${DLL_DDENGINE}"
		"${MINGW_TOOL_PREFIX}"
	WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)

add_custom_target(create-windows-installer
	COMMAND bash ${CMAKE_SOURCE_DIR}/cmake/modules/WindowsInstaller.sh
		"${CMAKE_BINARY_DIR}"
		"${WINDOWS_INSTALL_FILES}"
		"${MAKENSIS_EXECUTABLE}"
	DEPENDS windows-binaries
)

add_custom_target(prepare-dev-nsi
	COMMAND sed -i ${WINDOWS_INSTALL_FILES}/veyon.nsi -e "s,/SOLID lzma,zlib,g"
	DEPENDS windows-binaries)

add_custom_target(dev-nsi
	DEPENDS prepare-dev-nsi create-windows-installer
)
