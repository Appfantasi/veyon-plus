include(BuildVeyonPlugin)

build_veyon_plugin(classroomchat
	NAME ClassroomChat
	SOURCES
	ClassroomChatFeaturePlugin.cpp
	ClassroomChatFeaturePlugin.h
	ClassroomChatAttachmentReceiver.cpp
	ClassroomChatAttachmentReceiver.h
	classroomchat.qrc
)
