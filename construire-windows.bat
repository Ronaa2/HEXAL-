@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"
echo ========================================================
echo   CONSTRUCTION DE HEXAL 3.0.0 (NATIF x64 + Qt6 + 3D)
echo ========================================================

set "QT_CMAKE_ARG="
if not "%HEXAL_QT_DIR%"=="" (
  set "QT_CMAKE_ARG=-DCMAKE_PREFIX_PATH=%HEXAL_QT_DIR%"
) else if exist "C:\Qt\6.8.3\msvc2022_64\lib\cmake\Qt6" (
  set "QT_CMAKE_ARG=-DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64"
)

cmake -S . -B build -G "Visual Studio 17 2022" -A x64 %QT_CMAKE_ARG%
if errorlevel 1 (
  echo Essai avec le generateur CMake par defaut...
  cmake -S . -B build -A x64 %QT_CMAKE_ARG%
  if errorlevel 1 goto erreur
)
cmake --build build --config Release --parallel
if errorlevel 1 goto erreur

if exist "build\Release\hexal.exe" (
  copy /Y "build\Release\hexal.exe" "hexal.exe" >nul
) else if exist "build\hexal.exe" (
  copy /Y "build\hexal.exe" "hexal.exe" >nul
)
if exist "build\Release\hexal_qt6.dll" (
  copy /Y "build\Release\hexal_qt6.dll" "hexal_qt6.dll" >nul
)
if exist "build\Release\hexal_3d.dll" (
  copy /Y "build\Release\hexal_3d.dll" "hexal_3d.dll" >nul
)
if exist "build\Release\HEXAL-3.0.0-Setup.exe" (
  copy /Y "build\Release\HEXAL-3.0.0-Setup.exe" "HEXAL-3.0.0-Setup.exe" >nul
)

echo.
echo HEXAL 3.0.0 construit avec succes : hexal.exe
if exist "hexal_qt6.dll" echo   + Moteur graphique Qt 6 : hexal_qt6.dll
if exist "hexal_3d.dll"  echo   + Moteur 3D OpenGL      : hexal_3d.dll
if exist "HEXAL-3.0.0-Setup.exe" echo   + Installateur Windows  : HEXAL-3.0.0-Setup.exe
echo Lancez : .\hexal.exe version
echo          .\hexal.exe diagnostic
echo          .\hexal.exe exemples\bonjour.hex
echo.
if "%HEXAL_NO_PAUSE%"=="" pause
exit /b 0
:erreur
echo.
echo Echec de la construction. Consultez les erreurs ci-dessus.
if "%HEXAL_NO_PAUSE%"=="" pause
exit /b 1
