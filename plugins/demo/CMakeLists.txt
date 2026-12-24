include(BuildVeyonPlugin)

find_package(PkgConfig REQUIRED)
pkg_check_modules(DEMO_OPUS REQUIRED IMPORTED_TARGET opus)

build_veyon_plugin(demo
	NAME Demo
	SOURCES
	DemoFeaturePlugin.cpp
	DemoAudioTransmitter.cpp
	DemoAudioReceiver.cpp
	../webcam/WebcamOpusEncoder.cpp
	../webcam/WebcamOpusDecoder.cpp
	../webcam/WebcamStreamSender.cpp
	../webcam/WebcamStreamReceiver.cpp
	DemoConfigurationPage.cpp
	DemoConfigurationPage.ui
	DemoServer.cpp
	DemoServerConnection.cpp
	DemoServerProtocol.cpp
	DemoClient.cpp
	DemoFeaturePlugin.h
	DemoAudioTransmitter.h
	DemoAudioReceiver.h
	../webcam/WebcamOpusEncoder.h
	../webcam/WebcamOpusDecoder.h
	../webcam/WebcamStreamSender.h
	../webcam/WebcamStreamReceiver.h
	DemoConfiguration.h
	DemoConfigurationPage.h
	DemoServer.h
	DemoServerConnection.h
	DemoServerProtocol.h
	DemoClient.h
	demo.qrc
	)

target_link_libraries(demo PRIVATE
	Qt6::Multimedia
	Qt6::Network
	PkgConfig::DEMO_OPUS
)
