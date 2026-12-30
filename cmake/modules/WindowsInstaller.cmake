set(WINDOWS_INSTALL_FILES "veyon-${VEYON_WINDOWS_ARCH}-${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_BUILD}")

set(DLLDIR "${MINGW_PREFIX}/bin")
set(DLLDIR_LIB "${MINGW_PREFIX}/lib")
execute_process(
  COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libstdc++-6.dll
  OUTPUT_VARIABLE DLL_STDCXX_PATH
  OUTPUT_STRIP_TRAILING_WHITESPACE)

# Some MinGW toolchains return only the DLL filename instead of its full path.
# Resolve it from the active UCRT64 bin directory in that case.
if(NOT IS_ABSOLUTE "${DLL_STDCXX_PATH}" OR NOT EXISTS "${DLL_STDCXX_PATH}")
	set(DLL_STDCXX_PATH "${DLLDIR}/libstdc++-6.dll")
endif()
if(NOT EXISTS "${DLL_STDCXX_PATH}")
	message(FATAL_ERROR "Could not locate libstdc++-6.dll: ${DLL_STDCXX_PATH}")
endif()

if(VEYON_BUILD_WIN64)
	set(DLL_GCC "libgcc_s_seh-1.dll")
	set(DLL_DDENGINE "ddengine64.dll")
else()
	set(DLL_GCC "libgcc_s_dw2-1.dll")
	set(DLL_DDENGINE "ddengine.dll")
endif()

set(WINDOWS_EXTRA_PLUGIN_COMMANDS)
if(DEFINED VEYON_PLUS_INTERNETCONTROL_DLL AND NOT "${VEYON_PLUS_INTERNETCONTROL_DLL}" STREQUAL "")
	if(NOT EXISTS "${VEYON_PLUS_INTERNETCONTROL_DLL}")
		message(FATAL_ERROR "Internet Control DLL not found: ${VEYON_PLUS_INTERNETCONTROL_DLL}")
	endif()
	list(APPEND WINDOWS_EXTRA_PLUGIN_COMMANDS
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${VEYON_PLUS_INTERNETCONTROL_DLL}"
			"${WINDOWS_INSTALL_FILES}/plugins/internetcontrol.dll"
		COMMAND ${CMAKE_COMMAND} -E compare_files
			"${VEYON_PLUS_INTERNETCONTROL_DLL}"
			"${WINDOWS_INSTALL_FILES}/plugins/internetcontrol.dll"
	)
endif()

add_custom_target(windows-binaries
	COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIGURATION>
	COMMAND rm -rf ${WINDOWS_INSTALL_FILES}*
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/interception
	COMMAND cp ${CMAKE_SOURCE_DIR}/3rdparty/interception/* ${WINDOWS_INSTALL_FILES}/interception
	COMMAND cp ${CMAKE_SOURCE_DIR}/3rdparty/ddengine/${DLL_DDENGINE} ${WINDOWS_INSTALL_FILES}
	COMMAND cp core/veyon-core.dll ${WINDOWS_INSTALL_FILES}
	COMMAND find . -mindepth 2 -name 'veyon-*.exe' -exec cp '{}' ${WINDOWS_INSTALL_FILES}/ '\;'
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/plugins
	COMMAND find plugins/ -name '*.dll' -exec cp '{}' ${WINDOWS_INSTALL_FILES}/plugins/ '\;'
	${WINDOWS_EXTRA_PLUGIN_COMMANDS}
	COMMAND test -f ${WINDOWS_INSTALL_FILES}/plugins/webcam.dll
	COMMAND test -f ${WINDOWS_INSTALL_FILES}/plugins/classroomchat.dll
	COMMAND test -f ${WINDOWS_INSTALL_FILES}/plugins/filetransfer.dll
	COMMAND mv ${WINDOWS_INSTALL_FILES}/plugins/lib*.dll ${WINDOWS_INSTALL_FILES}
	COMMAND mv ${WINDOWS_INSTALL_FILES}/plugins/vnchooks.dll ${WINDOWS_INSTALL_FILES}
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/translations
	COMMAND cp translations/*qm ${WINDOWS_INSTALL_FILES}/translations/
	COMMAND cp ${DLLDIR}/libjpeg-8.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libpng16-16.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libcrypto-*.dll ${DLLDIR}/libssl-*.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libqca-qt6.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libsasl2-3.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libldap.dll ${DLLDIR}/liblber.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/interception.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/liblzo2-2.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libvncclient.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libvncserver.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/zlib1.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/libwinpthread-1.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLL_STDCXX_PATH} ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/${DLL_GCC} ${WINDOWS_INSTALL_FILES}
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/crypto
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/crypto/libqca-ossl.dll ${WINDOWS_INSTALL_FILES}/crypto
	COMMAND cp ${DLLDIR}/Qt6Core.dll
				${DLLDIR}/Qt6Core5Compat.dll
				${DLLDIR}/Qt6Gui.dll
				${DLLDIR}/Qt6Widgets.dll
				${DLLDIR}/Qt6Network.dll
				${DLLDIR}/Qt6Concurrent.dll
				${DLLDIR}/Qt6HttpServer.dll
				${DLLDIR}/Qt6WebSockets.dll
				${WINDOWS_INSTALL_FILES}
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/imageformats
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/imageformats/qjpeg.dll ${WINDOWS_INSTALL_FILES}/imageformats
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/platforms
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/platforms/qwindows.dll ${WINDOWS_INSTALL_FILES}/platforms
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/styles
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/styles/*.dll ${WINDOWS_INSTALL_FILES}/styles
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/tls
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/tls/qopensslbackend.dll ${WINDOWS_INSTALL_FILES}/tls
	# Qt Multimedia loads its FFmpeg backend dynamically at runtime.
	COMMAND ${CMAKE_COMMAND} -E make_directory ${WINDOWS_INSTALL_FILES}/multimedia
	COMMAND cp ${MINGW_PREFIX}/share/qt6/plugins/multimedia/ffmpegmediaplugin.dll ${WINDOWS_INSTALL_FILES}/multimedia
	# Resolve and bundle the full transitive MinGW/Qt runtime dependency closure.
	COMMAND ${CMAKE_COMMAND} -DVEYON_STAGE_DIR=${WINDOWS_INSTALL_FILES} -DVEYON_MINGW_BIN_DIR=${DLLDIR} -P ${CMAKE_SOURCE_DIR}/cmake/modules/DeployWindowsRuntimeDependencies.cmake
	COMMAND find ${WINDOWS_INSTALL_FILES} -type f -name '*.dll' -exec ${DLLDIR}/strip.exe '{}' '\\;'
	COMMAND find ${WINDOWS_INSTALL_FILES} -type f -name '*.exe' -exec ${DLLDIR}/strip.exe '{}' '\\;'
	COMMAND cp ${CMAKE_SOURCE_DIR}/COPYING ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${CMAKE_SOURCE_DIR}/COPYING ${WINDOWS_INSTALL_FILES}/LICENSE.TXT
	COMMAND cp ${CMAKE_SOURCE_DIR}/README.md ${WINDOWS_INSTALL_FILES}/README.TXT
	COMMAND unix2dos ${WINDOWS_INSTALL_FILES}/*.TXT
	COMMAND cp -ra ${CMAKE_SOURCE_DIR}/nsis ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${CMAKE_BINARY_DIR}/nsis/veyon.nsi ${WINDOWS_INSTALL_FILES}
	COMMAND find ${WINDOWS_INSTALL_FILES} -ls
)

add_custom_target(create-windows-installer
	COMMAND ${CMAKE_COMMAND} -E chdir ${WINDOWS_INSTALL_FILES} makensis veyon.nsi
	COMMAND mv ${WINDOWS_INSTALL_FILES}/veyon-*setup.exe .
	COMMAND rm -rf ${WINDOWS_INSTALL_FILES}
	DEPENDS windows-binaries
)

add_custom_target(prepare-dev-nsi
	COMMAND sed -i ${WINDOWS_INSTALL_FILES}/veyon.nsi -e "s,/SOLID lzma,zlib,g"
	DEPENDS windows-binaries)

add_custom_target(dev-nsi
	DEPENDS prepare-dev-nsi create-windows-installer
)
