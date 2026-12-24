if(NOT WITH_VEYON_PLUS_WEBCAM)
	message(STATUS "Veyon Plus webcam plugin disabled (set WITH_VEYON_PLUS_WEBCAM=ON to build)")
	return()
endif()

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
	message(FATAL_ERROR "Veyon Plus webcam is currently supported only on Windows x64")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libswscale
)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)

set(SOURCES
    WebcamPlugin.cpp
    WebcamWindowCapture.cpp
    WebcamWindowCapture.h
    WebcamH264Encoder.cpp
    WebcamH264Decoder.cpp
    WebcamOpusEncoder.cpp
    WebcamOpusDecoder.cpp
    WebcamStreamReceiver.cpp
    WebcamStreamSender.cpp
)

# Resolve the shared plugin version template from the source tree explicitly.
set(VEYON_PLUGIN_BUILD_VERSION_TEMPLATE
    "${CMAKE_SOURCE_DIR}/cmake/modules/VeyonPluginBuildVersion.cpp.in"
)

build_veyon_plugin(webcam NAME Webcam SOURCES ${SOURCES})

target_link_libraries(webcam PRIVATE
    Qt6::Multimedia
    Qt6::Network
    PkgConfig::FFMPEG
    PkgConfig::OPUS
    dwmapi
    d3d11
    dxgi
    windowsapp
)

if(MINGW)
    # Only the native WGC translation unit needs C++ exceptions. Compile it
    # separately and without Veyon's no-exceptions precompiled header; applying
    # -fexceptions to the entire plugin makes GCC reject that shared PCH.
    set_source_files_properties(WebcamWindowCapture.cpp PROPERTIES
        COMPILE_OPTIONS "-fexceptions"
        SKIP_PRECOMPILE_HEADERS ON
        SKIP_UNITY_BUILD_INCLUSION ON
    )
endif()
