include(BuildVeyonPlugin)

build_veyon_plugin(privatechat
	NAME PrivateChat
	SOURCES
	ChatAttachmentTransfer.cpp
	PrivateChatFeaturePlugin.cpp
	PrivateChatWindow.cpp
	ChatAttachmentTransfer.h
	PrivateChatFeaturePlugin.h
	PrivateChatWindow.h
	privatechat.qrc
	)
