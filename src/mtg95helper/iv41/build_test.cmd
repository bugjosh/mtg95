@echo off
rem Build the decoder's test programs (iv4yuv, iv4vfw, iv4ex, iv4leak), 32-bit like the DLL.
rem "build_test vfw" leaves out iv4yuv. The decoder is compiled as in ..\build.cmd: FFmpeg's files
rem with its two warnings off, our own at /W4.
setlocal
call "%~dp0..\vcvars.cmd" || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
cl /nologo /c /O2 /W3 /wd4146 /wd4244 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ ffmpeg\indeo4.c ffmpeg\ivi.c ffmpeg\ivi_dsp.c || exit /b 1
cl /nologo /c /O2 /W4 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ iv4dec.c iv41vfw.c || exit /b 1
set DEC=out\iv4dec.obj out\indeo4.obj out\ivi.obj out\ivi_dsp.obj
if not "%1"=="vfw" cl /nologo /O2 /W4 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ /Feout\iv4yuv.exe test\iv4yuv.c %DEC% /link vfw32.lib user32.lib || exit /b 1
cl /nologo /O2 /W4 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ /Feout\iv4vfw.exe test\iv4vfw.c out\iv41vfw.obj %DEC% /link vfw32.lib user32.lib || exit /b 1
cl /nologo /O2 /W4 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ /Feout\iv4ex.exe test\iv4ex.c out\iv41vfw.obj %DEC% /link vfw32.lib user32.lib || exit /b 1
cl /nologo /O2 /W4 /MT /std:c17 /I compat /D_CRT_SECURE_NO_WARNINGS /Foout\ /Feout\iv4leak.exe test\iv4leak.c out\iv41vfw.obj %DEC% /link vfw32.lib user32.lib psapi.lib || exit /b 1
