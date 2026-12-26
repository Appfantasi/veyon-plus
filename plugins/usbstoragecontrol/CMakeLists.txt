if(WIN32)
	include(BuildVeyonPlugin)

	build_veyon_plugin(usbstoragecontrol
		NAME USBStorageControl
		SOURCES
		USBStorageControlFeaturePlugin.cpp
		USBStorageControlFeaturePlugin.h
		USBStoragePolicy.cpp
		USBStoragePolicy.h
		usbstoragecontrol.qrc
	)
	target_link_libraries(usbstoragecontrol PRIVATE setupapi cfgmgr32 uuid)
endif()
