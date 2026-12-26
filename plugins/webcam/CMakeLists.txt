if(NOT WITH_VEYON_PLUS_WEBCAM)
	message(STATUS "Veyon Plus webcam plugin disabled (set WITH_VEYON_PLUS_WEBCAM=ON to build)")
	return()
endif()

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
	message(FATAL_ERROR "Veyon Plus webcam is currently supported only on Windows x64")
endif()

if(NOT QT_MAJOR_VERSION EQUAL 6)
	message(FATAL_ERROR "Veyon Plus webcam requires the official Veyon build to use Qt 6")
endif()
find_package(Qt6 COMPONENTS Multimedia REQUIRED)

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libswscale
)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)

set(SOURCES
    WebcamPlugin.cpp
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
)

