#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
echo "========================================================"
echo "   CONSTRUCTION DE HEXAL 3.0.0 (Linux/macOS + Qt6 + 3D)"
echo "========================================================"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
cp -f build/hexal ./hexal
chmod +x ./hexal
if [ -f build/libhexal_qt6.so ]; then
  cp -f build/libhexal_qt6.so ./libhexal_qt6.so
  echo "  + Moteur graphique Qt 6 : ./libhexal_qt6.so"
elif [ -f build/libhexal_qt6.dylib ]; then
  cp -f build/libhexal_qt6.dylib ./libhexal_qt6.dylib
  echo "  + Moteur graphique Qt 6 : ./libhexal_qt6.dylib"
fi
if [ -f build/libhexal_3d.so ]; then
  cp -f build/libhexal_3d.so ./libhexal_3d.so
  echo "  + Moteur 3D OpenGL      : ./libhexal_3d.so"
elif [ -f build/libhexal_3d.dylib ]; then
  cp -f build/libhexal_3d.dylib ./libhexal_3d.dylib
  echo "  + Moteur 3D OpenGL      : ./libhexal_3d.dylib"
fi
echo ""
echo "HEXAL 3.0.0 construit avec succès : ./hexal"
./hexal version
./hexal diagnostic
