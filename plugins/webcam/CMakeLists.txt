include(BuildVeyonPlugin)

build_veyon_plugin(webcam
	NAME Webcam
	SOURCES
	WebcamFeaturePlugin.cpp
	WebcamCaptureEngine.cpp
	WebcamAudioPlayer.cpp
	WebcamStreamServer.cpp
	WebcamStreamClient.cpp
	WebcamViewerWindow.cpp
	TeacherWebcamDialog.cpp
	WebcamFeaturePlugin.h
	WebcamCaptureEngine.h
	WebcamAudioPlayer.h
	WebcamStreamServer.h
	WebcamStreamClient.h
	WebcamViewerWindow.h
	TeacherWebcamDialog.h
	WebcamProtocol.h
	webcam.qrc
	)

if(WIN32)
	target_link_libraries(webcam PRIVATE
		mf
		mfplat
		mfreadwrite
		mfuuid
		ole32
		winmm
	)
endif()
