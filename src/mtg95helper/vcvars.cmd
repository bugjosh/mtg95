@echo off
rem Set up the Visual Studio x86 compiler for build.cmd and the test builds: Visual Studio (any
rem edition, or the Build Tools) with the C++ x86/x64 tools, found with vswhere. Use it with call,
rem after setlocal: it sets the caller's environment.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo vswhere.exe not found: install Visual Studio with the C++ tools & exit /b 1)
set VS=
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Visual Studio with the C++ x86/x64 tools was not found & exit /b 1)
rem VsDevCmd.bat runs vswhere.exe by name from vswhere's own folder. Where cmd doesn't run programs
rem from the current folder (NoDefaultCurrentDirectoryInExePath), that printed "'vswhere.exe' is not
rem recognized": the folder on PATH lets it find the program without that.
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
exit /b 0
