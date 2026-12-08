@echo off
rem Build mtg95setup.exe with the C# compiler that comes with Windows (.NET Framework 4.x), with
rem mtg95.dll (built by ..\mtg95helper\build.cmd) inside it.
setlocal
cd /d "%~dp0"
set CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe
if not exist ..\mtg95helper\out\mtg95.dll (echo build ..\mtg95helper first & exit /b 1)
if not exist out mkdir out
"%CSC%" /nologo /target:winexe /optimize+ /platform:anycpu /out:out\mtg95setup.exe /win32manifest:app.manifest ^
  /resource:..\mtg95helper\out\mtg95.dll,mtg95.dll ^
  /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.IO.Compression.dll ^
  Formats.cs Setup.cs Ui.cs || exit /b 1
echo built out\mtg95setup.exe
