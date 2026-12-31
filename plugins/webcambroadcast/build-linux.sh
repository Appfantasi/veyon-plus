#!/usr/bin/env bash
set -euo pipefail

# Script di compilazione del plugin "Webcam Broadcast Docente" dentro il sorgente Veyon
VEYON_SRC="${1:-../veyon}"
PLUGIN_DEST="${VEYON_SRC}/plugins/webcambroadcast"

echo "1) Installazione dipendenze Debian/Ubuntu consigliate..."
# sudo apt-get install -y build-essential cmake ninja-build pkg-config libavcodec-dev libavformat-dev libavdevice-dev libavutil-dev libswscale-dev libswresample-dev ffmpeg

echo "2) Copia sorgenti in ${PLUGIN_DEST}"
mkdir -p "${PLUGIN_DEST}"
cp -f ./*.h ./*.cpp ./*.json CMakeLists.txt "${PLUGIN_DEST}/"

echo "3) Verifica registrazione in plugins/CMakeLists.txt"
if ! grep -q "add_subdirectory(webcambroadcast)" "${VEYON_SRC}/plugins/CMakeLists.txt"; then
  echo "add_subdirectory(webcambroadcast)" >> "${VEYON_SRC}/plugins/CMakeLists.txt"
  echo "Aggiunto add_subdirectory(webcambroadcast)"
fi

echo "4) Configurazione e compilazione CMake"
cmake -B "${VEYON_SRC}/build" -S "${VEYON_SRC}" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "${VEYON_SRC}/build" --target webcambroadcast

echo "Plugin compilato. Per installare: sudo cmake --install ${VEYON_SRC}/build"
