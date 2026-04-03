@echo off
REM build.bat — Simple batch build script for nexus (Windows native)
REM Requires gcc on PATH (e.g. from MSYS2/MinGW-w64 or WinLibs).
REM Usage:
REM   build.bat          — release build
REM   build.bat debug    — debug build (enables LOG() tracing)
REM   build.bat clean    — delete artifacts

setlocal

set CC=gcc
set TARGET=nexus.exe
set SRCS=main.c terminal.c buffer.c syntax.c history.c input.c editor.c render.c
set CFLAGS=-std=c99 -Wall -Wextra -O2
set LDFLAGS=-lkernel32

if "%1"=="clean" goto :CLEAN
if "%1"=="debug" goto :DEBUG

:RELEASE
echo [nexus] Building release...
%CC% %CFLAGS% -o %TARGET% %SRCS% %LDFLAGS%
if errorlevel 1 (
    echo [nexus] BUILD FAILED.
    exit /b 1
)
echo [nexus] Done: %TARGET%
goto :EOF

:DEBUG
echo [nexus] Building debug (LOG enabled)...
%CC% %CFLAGS% -g -DDEBUG_LOG -O0 -o %TARGET% %SRCS% %LDFLAGS%
if errorlevel 1 (
    echo [nexus] BUILD FAILED.
    exit /b 1
)
echo [nexus] Done (debug): %TARGET%
goto :EOF

:CLEAN
echo [nexus] Cleaning...
del /Q /F nexus.exe *.o nexus_debug.log 2>nul
echo [nexus] Clean complete.
goto :EOF
