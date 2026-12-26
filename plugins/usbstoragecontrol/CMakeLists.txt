if(VEYON_BUILD_WINDOWS AND VEYON_BUILD_WIN64)
	include(BuildVeyonPlugin)

	build_veyon_plugin(usbstoragecontrol
		NAME UsbStorageControl
		SOURCES
		UsbStorageControlPlugin.cpp
		UsbStorageControlPlugin.h
		UsbPolicy.h
		UsbControl.h
		usbstoragecontrol.qrc
	)

	target_link_libraries(usbstoragecontrol PRIVATE
		setupapi
		cfgmgr32
		advapi32
	)
endif()
