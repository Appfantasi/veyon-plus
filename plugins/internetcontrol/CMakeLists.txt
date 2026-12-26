if(WIN32)
	include(BuildVeyonPlugin)

	build_veyon_plugin(internetcontrol
		NAME InternetControl
		SOURCES
		InternetControlFeaturePlugin.cpp
		InternetControlFeaturePlugin.h
		InternetControlPolicy.cpp
		InternetControlPolicy.h
		InternetControlSubnetCalculator.cpp
		InternetControlSubnetCalculator.h
		InternetControlSubnetCalculatorDialog.cpp
		InternetControlSubnetCalculatorDialog.h
		InternetControlNetworkProfilesDialog.cpp
		InternetControlNetworkProfilesDialog.h
		internetcontrol.qrc
	)
	target_link_libraries(internetcontrol PRIVATE fwpuclnt ws2_32 Qt${QT_MAJOR_VERSION}::Network)
endif()
