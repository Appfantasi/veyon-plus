if(WIN32)
	include(BuildVeyonPlugin)

	build_veyon_plugin(internetcontrol
		NAME InternetControl
		SOURCES
		InternetControlFeaturePlugin.cpp
		InternetControlFeaturePlugin.h
		InternetControlPolicy.cpp
		InternetControlPolicy.h
	)
	target_link_libraries(internetcontrol PRIVATE fwpuclnt ws2_32)
endif()
