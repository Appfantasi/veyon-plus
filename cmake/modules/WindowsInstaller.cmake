set(WINDOWS_INSTALL_FILES "veyon-${VEYON_WINDOWS_ARCH}-${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_BUILD}")

set(DLLDIR "${MINGW_PREFIX}/bin")
set(DLLDIR_LIB "${MINGW_PREFIX}/lib")
if(VEYON_BUILD_WIN64)
	set(DLL_GCC "libgcc_s_seh-1.dll")
	set(DLL_DDENGINE "ddengine64.dll")
else()
	set(DLL_GCC "libgcc_s_dw2-1.dll")
	set(DLL_DDENGINE "ddengine.dll")
endif()

# Ask the selected MinGW compiler where its runtime DLLs are installed.
# GCC package layouts and version directory names vary between images.
set(MINGW_GCC_RUNTIME_DLLS)
foreach(_runtime_dll IN ITEMS libstdc++-6.dll libssp-0.dll ${DLL_GCC})
	execute_process(
		COMMAND "${MINGW_TOOL_PREFIX}gcc" "-print-file-name=${_runtime_dll}"
		RESULT_VARIABLE _runtime_query_result
		OUTPUT_VARIABLE _runtime_dll_path
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	if(NOT _runtime_query_result EQUAL 0 OR NOT EXISTS "${_runtime_dll_path}")
		file(GLOB _runtime_dll_candidates
			"${MINGW_PREFIX}/bin/${_runtime_dll}"
			"${MINGW_PREFIX}/lib/${_runtime_dll}"
			"/usr/lib/gcc/${MINGW_TARGET}/*/${_runtime_dll}"
		)
		if(_runtime_dll_candidates)
			list(GET _runtime_dll_candidates 0 _runtime_dll_path)
		endif()
	endif()
	if(NOT EXISTS "${_runtime_dll_path}")
		message(FATAL_ERROR "MinGW runtime DLL ${_runtime_dll} was not found via ${MINGW_TOOL_PREFIX}gcc or standard toolchain directories")
	endif()
	list(APPEND MINGW_GCC_RUNTIME_DLLS "${_runtime_dll_path}")
	message(STATUS "Using MinGW runtime DLL: ${_runtime_dll_path}")
endforeach()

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

# MinGW toolchains use different libjpeg DLL ABI names (for example libjpeg-8.dll).
# Resolve the runtime DLL at configure time, then add only a real copy command to the target.
file(GLOB JPEG_RUNTIME_DLLS "${DLLDIR}/libjpeg-*.dll")
set(JPEG_INSTALL_COMMANDS)
if(JPEG_RUNTIME_DLLS)
	set(JPEG_INSTALL_COMMANDS COMMAND cp ${JPEG_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})
endif()

	# MinGW toolchains differ in whether a separate PNG runtime DLL is shipped and how it is named.
	# Bundle any PNG runtime DLLs available in the toolchain instead of requiring libpng16-16.dll.
	file(GLOB PNG_RUNTIME_DLLS "${DLLDIR}/libpng*.dll")
	set(PNG_INSTALL_COMMANDS)
	if(PNG_RUNTIME_DLLS)
		set(PNG_INSTALL_COMMANDS COMMAND cp ${PNG_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})
	else()
		message(STATUS "No separate MinGW PNG runtime DLL found; skipping optional PNG runtime copy")
	endif()

# OpenSSL runtime DLL names vary by MinGW package ABI (for example libcrypto-4-x64.dll).
file(GLOB OPENSSL_CRYPTO_RUNTIME_DLLS "${DLLDIR}/libcrypto-*.dll")
file(GLOB OPENSSL_SSL_RUNTIME_DLLS "${DLLDIR}/libssl-*.dll")
if(NOT OPENSSL_CRYPTO_RUNTIME_DLLS OR NOT OPENSSL_SSL_RUNTIME_DLLS)
	message(FATAL_ERROR "OpenSSL runtime DLLs were not found in ${DLLDIR}; check the MinGW OpenSSL package")
endif()
set(OPENSSL_INSTALL_COMMANDS COMMAND cp ${OPENSSL_CRYPTO_RUNTIME_DLLS} ${OPENSSL_SSL_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})

# Qt Gui and text rendering require the FreeType runtime on Windows.
# Package layouts vary, so resolve the DLL from both common MinGW locations.
file(GLOB FREETYPE_RUNTIME_DLLS
	"${DLLDIR}/libfreetype-6.dll"
	"${DLLDIR_LIB}/libfreetype-6.dll"
)
if(NOT FREETYPE_RUNTIME_DLLS)
	message(FATAL_ERROR "libfreetype-6.dll was not found in ${DLLDIR} or ${DLLDIR_LIB}; Qt Gui runtime would be incomplete")
endif()
# Bundle the complete text-rendering dependency chain. Qt/FreeType may load
# HarfBuzz, Brotli and Zstandard dynamically at runtime.
set(TEXT_RENDERING_RUNTIME_DLLS)
foreach(_runtime_pattern IN ITEMS
	"libbz2-*.dll"
	"libbrotli*.dll"
	"libzstd*.dll"
	"libharfbuzz*.dll"
	"libgraphite2*.dll"
	"libpcre2-16-*.dll"
	"libpcre2-8-*.dll"
	"libglib-2.0*.dll"
	"libintl-*.dll"
	"libiconv-*.dll"
	"libffi-*.dll"
)
	file(GLOB _runtime_matches
		"${DLLDIR}/${_runtime_pattern}"
		"${DLLDIR_LIB}/${_runtime_pattern}"
		"${MINGW_PREFIX}/lib/qt6/bin/${_runtime_pattern}"
	)
	if(_runtime_matches)
		list(APPEND TEXT_RENDERING_RUNTIME_DLLS ${_runtime_matches})
	endif()
endforeach()
foreach(_required_runtime IN ITEMS libbrotlidec libzstd libharfbuzz-0 libgraphite2 libpcre2-16 libglib-2.0 libintl)
	set(_found_required FALSE)
	foreach(_runtime_dll IN LISTS TEXT_RENDERING_RUNTIME_DLLS)
		get_filename_component(_runtime_name "${_runtime_dll}" NAME)
		if(_runtime_name MATCHES "^${_required_runtime}.*\\.dll$")
			set(_found_required TRUE)
		endif()
	endforeach()
	if(NOT _found_required)
		message(FATAL_ERROR "Required text-rendering runtime ${_required_runtime} DLL was not found in ${DLLDIR}, ${DLLDIR_LIB} or ${MINGW_PREFIX}/lib/qt6/bin")
	endif()
endforeach()
list(REMOVE_DUPLICATES TEXT_RENDERING_RUNTIME_DLLS)
set(FREETYPE_INSTALL_COMMANDS COMMAND cp ${FREETYPE_RUNTIME_DLLS} ${TEXT_RENDERING_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})
message(STATUS "Using FreeType runtime DLL: ${FREETYPE_RUNTIME_DLLS}")
message(STATUS "Bundling text-rendering and internationalization runtime DLLs: ${TEXT_RENDERING_RUNTIME_DLLS}")

# MinGW packages may place these runtime DLLs in bin/ or lib/ depending on
# the toolchain image. Resolve both locations instead of assuming lib/.
file(GLOB ZLIB_RUNTIME_DLLS "${DLLDIR}/zlib1.dll" "${DLLDIR_LIB}/zlib1.dll")
if(NOT ZLIB_RUNTIME_DLLS)
	message(FATAL_ERROR "zlib1.dll was not found in ${DLLDIR} or ${DLLDIR_LIB}")
endif()
set(ZLIB_INSTALL_COMMANDS COMMAND cp ${ZLIB_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})

file(GLOB WINPTHREAD_RUNTIME_DLLS "${DLLDIR}/libwinpthread-1.dll" "${DLLDIR_LIB}/libwinpthread-1.dll")
if(NOT WINPTHREAD_RUNTIME_DLLS)
	message(FATAL_ERROR "libwinpthread-1.dll was not found in ${DLLDIR} or ${DLLDIR_LIB}")
endif()
set(WINPTHREAD_INSTALL_COMMANDS COMMAND cp ${WINPTHREAD_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})

# LDAP is optional. Do not stage LDAP/Cyrus SASL runtime libraries when the
# LDAP plugin is disabled (the Windows cross-build intentionally uses this mode).
set(LDAP_INSTALL_COMMANDS)
if(WITH_LDAP)
	file(GLOB SASL_RUNTIME_DLLS "${DLLDIR}/libsasl2-*.dll")
	if(NOT SASL_RUNTIME_DLLS)
		message(FATAL_ERROR "Cyrus SASL runtime DLL was not found in ${DLLDIR}; check the MinGW Cyrus SASL package")
	endif()
	set(LDAP_INSTALL_COMMANDS
		COMMAND cp ${SASL_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES}
		COMMAND cp ${DLLDIR}/libldap.dll ${DLLDIR}/liblber.dll ${WINDOWS_INSTALL_FILES})
else()
	message(STATUS "WITH_LDAP=OFF: skipping LDAP and Cyrus SASL runtime DLLs")
endif()

# QCA plugin layouts differ between MinGW package revisions. Resolve the
# OpenSSL provider from the supported Qt/QCA plugin locations instead of
# assuming the legacy lib/qca-qt6 directory.
file(GLOB QCA_OPENSSL_PLUGIN_DLLS
	"${MINGW_PREFIX}/share/qt6/plugins/crypto/libqca-ossl.dll"
	"${MINGW_PREFIX}/lib/qca-qt6/crypto/libqca-ossl.dll"
	"${MINGW_PREFIX}/lib/qt6/plugins/crypto/libqca-ossl.dll"
	"${MINGW_PREFIX}/plugins/crypto/libqca-ossl.dll"
	"${DLLDIR}/libqca-ossl.dll"
)
if(NOT QCA_OPENSSL_PLUGIN_DLLS)
	message(FATAL_ERROR "QCA OpenSSL plugin libqca-ossl.dll was not found. Checked ${MINGW_PREFIX}/share/qt6/plugins/crypto, ${MINGW_PREFIX}/lib/qca-qt6/crypto, ${MINGW_PREFIX}/lib/qt6/plugins/crypto, ${MINGW_PREFIX}/plugins/crypto and ${DLLDIR}")
endif()
message(STATUS "Using QCA OpenSSL plugin: ${QCA_OPENSSL_PLUGIN_DLLS}")

# Qt6HttpServer is required only when the optional WebAPI plugin is built.
# The Windows CI cross-build disables WITH_WEBAPI, so do not stage a DLL
# that is neither built nor needed in that configuration.
set(QT_HTTP_SERVER_INSTALL_COMMANDS)
if(WITH_WEBAPI)
	file(GLOB QT_HTTP_SERVER_RUNTIME_DLLS
		"${DLLDIR}/Qt6HttpServer.dll"
		"${MINGW_PREFIX}/lib/qt6/bin/Qt6HttpServer.dll"
	)
	if(NOT QT_HTTP_SERVER_RUNTIME_DLLS)
		message(FATAL_ERROR "WITH_WEBAPI=ON, but Qt6HttpServer.dll was not found in ${DLLDIR} or ${MINGW_PREFIX}/lib/qt6/bin")
	endif()
	set(QT_HTTP_SERVER_INSTALL_COMMANDS COMMAND cp ${QT_HTTP_SERVER_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES})
	message(STATUS "Using Qt HTTP Server runtime DLL: ${QT_HTTP_SERVER_RUNTIME_DLLS}")
else()
	message(STATUS "WITH_WEBAPI=OFF: skipping Qt6HttpServer.dll")
endif()

# Qt 6 plugin directories vary between MinGW image revisions. Resolve
# plugins from the standard MSYS2 share/, Qt lib/, and legacy plugin roots.
set(QT_PLUGIN_ROOTS
	"${MINGW_PREFIX}/share/qt6/plugins"
	"${MINGW_PREFIX}/lib/qt6/plugins"
	"${MINGW_PREFIX}/plugins"
)
set(QT_IMAGEFORMAT_PLUGIN)
set(QT_PLATFORM_PLUGIN)
set(QT_OPENSSL_PLUGIN)
set(QT_STYLE_PLUGINS)
foreach(_qt_plugin_root IN LISTS QT_PLUGIN_ROOTS)
	file(GLOB _qt_imageformat_candidate "${_qt_plugin_root}/imageformats/qjpeg.dll")
	file(GLOB _qt_platform_candidate "${_qt_plugin_root}/platforms/qwindows.dll")
	file(GLOB _qt_openssl_candidate "${_qt_plugin_root}/tls/qopensslbackend.dll")
	file(GLOB _qt_style_candidates "${_qt_plugin_root}/styles/*.dll")
	if(_qt_imageformat_candidate)
		list(APPEND QT_IMAGEFORMAT_PLUGIN ${_qt_imageformat_candidate})
	endif()
	if(_qt_platform_candidate)
		list(APPEND QT_PLATFORM_PLUGIN ${_qt_platform_candidate})
	endif()
	if(_qt_openssl_candidate)
		list(APPEND QT_OPENSSL_PLUGIN ${_qt_openssl_candidate})
	endif()
	if(_qt_style_candidates)
		list(APPEND QT_STYLE_PLUGINS ${_qt_style_candidates})
	endif()
endforeach()
if(NOT QT_IMAGEFORMAT_PLUGIN)
	message(FATAL_ERROR "Qt JPEG imageformat plugin qjpeg.dll was not found. Checked: ${QT_PLUGIN_ROOTS}")
endif()
if(NOT QT_PLATFORM_PLUGIN)
	message(FATAL_ERROR "Qt Windows platform plugin qwindows.dll was not found. Checked: ${QT_PLUGIN_ROOTS}")
endif()
if(NOT QT_OPENSSL_PLUGIN)
	message(FATAL_ERROR "Qt OpenSSL TLS plugin qopensslbackend.dll was not found. Checked: ${QT_PLUGIN_ROOTS}")
endif()
message(STATUS "Using Qt JPEG plugin: ${QT_IMAGEFORMAT_PLUGIN}")
message(STATUS "Using Qt Windows platform plugin: ${QT_PLATFORM_PLUGIN}")
message(STATUS "Using Qt OpenSSL TLS plugin: ${QT_OPENSSL_PLUGIN}")

add_custom_target(windows-binaries
	COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIGURATION>
	COMMAND rm -rf ${WINDOWS_INSTALL_FILES}*
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/interception
	COMMAND cp ${CMAKE_SOURCE_DIR}/3rdparty/interception/* ${WINDOWS_INSTALL_FILES}/interception
	COMMAND cp ${CMAKE_SOURCE_DIR}/3rdparty/ddengine/${DLL_DDENGINE} ${WINDOWS_INSTALL_FILES}
	COMMAND cp core/veyon-core.dll ${WINDOWS_INSTALL_FILES}
	# Exclude the staging directory: it contains already-copied Veyon binaries and must not be copied onto itself.
	COMMAND find . -path "./${WINDOWS_INSTALL_FILES}" -prune -o -type f -name 'veyon-*.exe' -exec cp '{}' ${WINDOWS_INSTALL_FILES}/ '\;'
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/plugins
	COMMAND find plugins/ -name '*.dll' -exec cp '{}' ${WINDOWS_INSTALL_FILES}/plugins/ '\;'
	COMMAND mv ${WINDOWS_INSTALL_FILES}/plugins/vnchooks.dll ${WINDOWS_INSTALL_FILES}
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/translations
	COMMAND cp translations/*qm ${WINDOWS_INSTALL_FILES}/translations/
	${JPEG_INSTALL_COMMANDS}
	${PNG_INSTALL_COMMANDS}
	${OPENSSL_INSTALL_COMMANDS}
	COMMAND cp ${DLLDIR}/libqca-qt6.dll ${WINDOWS_INSTALL_FILES}
	${LDAP_INSTALL_COMMANDS}
	COMMAND cp ${DLLDIR}/interception.dll ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${DLLDIR}/liblzo2-2.dll ${WINDOWS_INSTALL_FILES}
	${LIBVNC_INSTALL_COMMANDS}
	${ZLIB_INSTALL_COMMANDS}
	${WINPTHREAD_INSTALL_COMMANDS}
	${FREETYPE_INSTALL_COMMANDS}
	COMMAND cp ${MINGW_GCC_RUNTIME_DLLS} ${WINDOWS_INSTALL_FILES}
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/crypto
	COMMAND cp ${QCA_OPENSSL_PLUGIN_DLLS} ${WINDOWS_INSTALL_FILES}/crypto
	COMMAND cp ${DLLDIR}/Qt6Core.dll
				${DLLDIR}/Qt6Core5Compat.dll
				${DLLDIR}/Qt6Gui.dll
				${DLLDIR}/Qt6Widgets.dll
				${DLLDIR}/Qt6Network.dll
				${DLLDIR}/Qt6Concurrent.dll
				${DLLDIR}/Qt6WebSockets.dll
			${WINDOWS_INSTALL_FILES}
	${QT_HTTP_SERVER_INSTALL_COMMANDS}
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/imageformats
	COMMAND cp ${QT_IMAGEFORMAT_PLUGIN} ${WINDOWS_INSTALL_FILES}/imageformats
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/platforms
	COMMAND cp ${QT_PLATFORM_PLUGIN} ${WINDOWS_INSTALL_FILES}/platforms
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/styles
	COMMAND cp ${QT_STYLE_PLUGINS} ${WINDOWS_INSTALL_FILES}/styles
	COMMAND mkdir -p ${WINDOWS_INSTALL_FILES}/tls
	COMMAND cp ${QT_OPENSSL_PLUGIN} ${WINDOWS_INSTALL_FILES}/tls
	COMMAND ${MINGW_TOOL_PREFIX}strip ${WINDOWS_INSTALL_FILES}/*.dll ${WINDOWS_INSTALL_FILES}/*.exe ${WINDOWS_INSTALL_FILES}/plugins/*.dll ${WINDOWS_INSTALL_FILES}/platforms/*.dll ${WINDOWS_INSTALL_FILES}/styles/*.dll ${WINDOWS_INSTALL_FILES}/crypto/*.dll
	COMMAND cp ${CMAKE_SOURCE_DIR}/COPYING ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${CMAKE_SOURCE_DIR}/COPYING ${WINDOWS_INSTALL_FILES}/LICENSE.TXT
	COMMAND cp ${CMAKE_SOURCE_DIR}/README.md ${WINDOWS_INSTALL_FILES}/README.TXT
	COMMAND cp -ra ${CMAKE_SOURCE_DIR}/nsis ${WINDOWS_INSTALL_FILES}
	COMMAND cp ${CMAKE_BINARY_DIR}/nsis/veyon.nsi ${WINDOWS_INSTALL_FILES}
	COMMAND find ${WINDOWS_INSTALL_FILES} -ls
)

add_custom_target(create-windows-installer
	COMMAND makensis ${WINDOWS_INSTALL_FILES}/veyon.nsi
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

