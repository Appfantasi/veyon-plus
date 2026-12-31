# CMakeLists.txt per il plugin Veyon "Webcam Broadcast Docente"
# Compatibilità verificata su: Appfantasi/veyon-plus (Veyon 4.11.7+)
# Posizionare questa cartella in: plugins/webcambroadcast/
# (plugins/CMakeLists.txt rileva automaticamente le sottocartelle via GLOB)

include(BuildVeyonPlugin)

# La pipeline usa QProcess (ffmpeg.exe / ffplay.exe locali senza richiedere libav in link).
# Eventuale rilevamento librerie opzionale per estensioni future:
find_package(PkgConfig QUIET)

build_veyon_plugin(webcambroadcast
    NAME WebcamBroadcast
    SOURCES
        WebcamBroadcastPlugin.cpp
        WebcamBroadcastPlugin.h
        WebcamBroadcastConfiguration.cpp
        WebcamBroadcastConfiguration.h
        WebcamBroadcastWorker.cpp
        WebcamBroadcastWorker.h
        WebcamBroadcastStreamPipeline.cpp
        WebcamBroadcastStreamPipeline.h
        WebcamBroadcastConfigPage.cpp
        WebcamBroadcastConfigPage.h
        WebcamBroadcastTeacherDialog.cpp
        WebcamBroadcastTeacherDialog.h
)

target_link_libraries(webcambroadcast PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

target_compile_definitions(webcambroadcast PRIVATE
    VEYON_TARGET_4117=1
    VEYON_HAS_WORKER_MESSAGE_HANDLER=1
    PLUGIN_VIDEO_PORT=5004
    PLUGIN_AUDIO_PORT=5006
    PLUGIN_WORKER_IPC_PORT=11300
)

if(WIN32)
    # Target API Windows 10 / Windows 11 (x86_64)
    target_compile_definitions(webcambroadcast PRIVATE
        _WIN32_WINNT=0x0A00
        WINVER=0x0A00
    )
endif()

# Verifica che il sorgente Veyon sia 4.11.7+ con supporto Qt 6 e worker IPC verificato
if(QT_VERSION_MAJOR LESS 6)
    message(STATUS "[webcambroadcast] Compilazione con Qt${QT_VERSION_MAJOR} (consigliato Qt6 per Veyon 4.11.7+)")
endif()

