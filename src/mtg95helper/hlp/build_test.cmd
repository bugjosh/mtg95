@echo off
rem Build hlptest.exe (the .hlp to HTML converter with a test driver), 32-bit like the DLL.
setlocal
call "%~dp0..\vcvars.cmd" || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /O2 /W4 /MT /std:c17 /D_CRT_SECURE_NO_WARNINGS /Foout\ hlp.c hlptest.c /link /OUT:out\hlptest.exe || exit /b 1
