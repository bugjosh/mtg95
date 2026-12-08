@echo off
rem Build mtg95.dll (32-bit) with the Visual Studio x86 compiler, static CRT, no other DLL needed.
rem Visual Studio (any edition, or the Build Tools) with the C++ x86/x64 tools is found by vcvars.cmd.
setlocal
call "%~dp0vcvars.cmd" || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
rem version information (product name and version) for Windows and for code signing
rc /nologo /fo out\mtg95.res mtg95.rc || exit /b 1
rem the Indeo 4 decoder: FFmpeg's files unchanged (iv41\ffmpeg, LGPL 2.1+) over our stand-in headers.
rem Two warnings are off for FFmpeg's files only, where the code means it: C4146 for IVI_TOSIGNED's
rem minus on an unsigned value, C4244 for FFSWAP(int16_t, ...) swapping two int8_t table entries.
cl /nologo /Brepro /c /O2 /W3 /wd4146 /wd4244 /MT /GS- /std:c17 /I iv41\compat /D_CRT_SECURE_NO_WARNINGS /Foout\ iv41\ffmpeg\indeo4.c iv41\ffmpeg\ivi.c iv41\ffmpeg\ivi_dsp.c || exit /b 1
rem our own C files: the decoder's interface, its Video for Windows codec, and the help converter
cl /nologo /Brepro /c /O2 /W4 /MT /GS- /std:c17 /I iv41\compat /D_CRT_SECURE_NO_WARNINGS /Foout\ iv41\iv4dec.c iv41\iv41vfw.c hlp\hlp.c || exit /b 1
cl /nologo /Brepro /O1 /W4 /MT /GS- /LD /D_WIN32_WINNT=0x0601 /Foout\ mtg95.c out\iv4dec.obj out\iv41vfw.obj out\indeo4.obj out\ivi.obj out\ivi_dsp.obj out\hlp.obj out\mtg95.res /link /Brepro /OUT:out\mtg95.dll /IMPLIB:out\mtg95.lib user32.lib gdi32.lib kernel32.lib vfw32.lib shell32.lib advapi32.lib winmm.lib || exit /b 1
dumpbin /nologo /exports /dependents out\mtg95.dll | findstr /i "mtg95_init \.dll"
