if(VEYON_BUILD_WINDOWS)
	include(BuildVeyonPlugin)

	build_veyon_plugin(internetcontrol
		NAME InternetControl
		SOURCES
		InternetControlPlugin.cpp
		InternetControlPlugin.h
		InternetControl.h
		internetcontrol.qrc
	)

	target_link_libraries(internetcontrol PRIVATE advapi32 ole32 oleaut32)
endif()
