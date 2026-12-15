@echo off
chcp 65001 >nul
setlocal
set "VSIX=%~dp0hexal-language-3.0.3.vsix"
where code >nul 2>nul
if %errorlevel%==0 (
  if exist "%VSIX%" (
    echo Installation officielle dans Visual Studio Code via VSIX...
    call code --install-extension "%VSIX%" --force
    if %errorlevel%==0 (
      echo Extension HEXAL 3.0.3 installee avec succes dans Visual Studio Code !
      goto fin
    )
  )
)
set "EXTROOT=%USERPROFILE%\.vscode\extensions"
set "DEST=%EXTROOT%\hexal-project.hexal-language-3.0.3"
if not exist "%EXTROOT%" mkdir "%EXTROOT%"
for /d %%D in ("%EXTROOT%\hexal-project.hexal-language-*") do rmdir /S /Q "%%~fD" 2>nul
if exist "%DEST%" rmdir /S /Q "%DEST%"
xcopy "%~dp0*" "%DEST%\" /E /I /Y >nul
echo Extension HEXAL 3.0.3 copiee dans : %DEST%
echo Redemarrez Visual Studio Code.
:fin
if "%HEXAL_NO_PAUSE%"=="" pause
