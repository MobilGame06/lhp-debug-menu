@echo off
if /I "%VSCMD_ARG_TGT_ARCH%"=="x86" goto build
set "LHP_VS_DIR="
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "LHP_VS_DIR=%%I"
if not defined LHP_VS_DIR (
    echo Please install the Microsoft C++ Build Tools or use an x86 Native Tools Command Prompt.
    exit /b 1
)
call "%LHP_VS_DIR%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
:build
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /DUNICODE /D_UNICODE /LD %1 src\proxy.cpp src\game.cpp src\menu.cpp src\render.cpp src\pad.cpp src\bridge.cpp /Febuild\d3d9.dll /Fobuild\ /link /DEF:src\d3d9.def /MACHINE:X86 user32.lib gdi32.lib
exit /b %errorlevel%
