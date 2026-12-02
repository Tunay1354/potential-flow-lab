@echo off
rem Flowy 2.0 (C++): build what changed and start it - the same as F5 in VS Code, without VS Code.
rem Needs (once): Visual Studio Build Tools 2022 with "Desktop development with C++", CMake, Qt 6.12.1 MSVC 2022 64-bit in C:\Qt.
setlocal
set "QT_DIR=C:\Qt\6.12.1\msvc2022_64"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo Visual Studio Build Tools with C++ were not found.
    pause
    exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
pushd "%~dp0cpp"
cmake --preset windows-dev || goto :failed
cmake --build --preset windows-dev || goto :failed
popd
set "PATH=%QT_DIR%\bin;%PATH%"
start "" "C:\flowy-build\windows-dev\Flowy.exe"
exit /b 0
:failed
popd
echo.
echo The build failed: send a screenshot of the lines above.
pause
exit /b 1
