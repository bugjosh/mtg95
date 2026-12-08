@echo off
setlocal
call "%~dp0..\vcvars.cmd" || exit /b 1
cd /d "%~dp0"
cl /nologo /W4 /LD /MT /Fe..\out\probe.dll /Fo..\out\ probe.c || exit /b 1
