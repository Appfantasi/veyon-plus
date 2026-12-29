include(BuildVeyonPlugin)

build_veyon_plugin(usbstorage
	NAME UsbStorage
	SOURCES
	UsbStorageFeaturePlugin.cpp
	UsbStorageFeaturePlugin.h
	usbstorage.qrc
	)

if(WIN32)
	target_link_libraries(usbstorage PRIVATE
		advapi32
		setupapi
	)
endif()
