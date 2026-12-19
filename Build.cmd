@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" (
 echo Arraste o arquivo BIN japones original para Build.cmd.
 pause
 exit /b 1
)
where cl.exe >nul 2>nul
if errorlevel 1 (
 for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat"
)
cmake -S . -B build-fast/windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release "-DBIN=%~f1" || goto failed
cmake --build build-fast/windows --parallel 4 || goto failed
start "" "build-fast\windows\play\LondonRecompiled.exe"
exit /b 0
:failed
pause
exit /b 1
