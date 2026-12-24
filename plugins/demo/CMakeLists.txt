include(BuildVeyonPlugin)

build_veyon_plugin(demo
	NAME Demo
	SOURCES
	DemoFeaturePlugin.cpp
	DemoConfigurationPage.cpp
	DemoConfigurationPage.ui
	DemoServer.cpp
	DemoServerConnection.cpp
	DemoServerProtocol.cpp
	DemoClient.cpp
	DemoFeaturePlugin.h
	DemoConfiguration.h
	DemoConfigurationPage.h
	DemoServer.h
	DemoServerConnection.h
	DemoServerProtocol.h
	DemoClient.h
	demo.qrc
	)

if(WIN32 AND WITH_VEYON_PLUS_WEBCAM)
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(DEMO_OPUS REQUIRED IMPORTED_TARGET opus)

	target_sources(demo PRIVATE
		DemoAudioCapture.cpp
		DemoAudioCapture.h
		DemoAudioPlayer.cpp
		DemoAudioPlayer.h
		DemoAudioProtocol.h
	)

	target_link_libraries(demo PRIVATE
		Qt6::Multimedia
		PkgConfig::DEMO_OPUS
		ole32
		uuid
	)

	target_compile_definitions(demo PRIVATE VEYON_DEMO_SYSTEM_AUDIO=1)
endif()
