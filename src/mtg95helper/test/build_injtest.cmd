@echo off
setlocal
call "%~dp0..\vcvars.cmd" || exit /b 1
cd /d "%~dp0"
cl /nologo /W4 /MT /D_CRT_SECURE_NO_WARNINGS /Fe..\out\injtest.exe /Fo..\out\ injtest.c || exit /b 1
