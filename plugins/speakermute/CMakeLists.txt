include(BuildVeyonPlugin)

build_veyon_plugin(speakermute
	NAME SpeakerMute
	SOURCES
	SpeakerMuteFeaturePlugin.cpp
	SpeakerMuteFeaturePlugin.h
	speakermute.qrc
	)

if(WIN32)
	target_link_libraries(speakermute PRIVATE
		ole32
		uuid
	)
endif()
