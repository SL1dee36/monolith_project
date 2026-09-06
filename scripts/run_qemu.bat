@echo off
setlocal enabledelayedexpansion

REM MonolithOS QEMU Windows Launcher

set QEMU=qemu-system-x86_64.exe
set ISO=bin\monolith.iso

REM Check if QEMU is directly in PATH
where %QEMU% >nul 2>nul
if %errorlevel% equ 0 (
    set QEMU_BIN=%QEMU%
    goto FOUND_QEMU
)

REM Check typical installation directories on Windows
if exist "C:\Program Files\qemu\qemu-system-x86_64.exe" (
    set QEMU_BIN="C:\Program Files\qemu\qemu-system-x86_64.exe"
    goto FOUND_QEMU
)

if exist "C:\qemu\qemu-system-x86_64.exe" (
    set QEMU_BIN="C:\qemu\qemu-system-x86_64.exe"
    goto FOUND_QEMU
)

if exist "%LOCALAPPDATA%\Programs\qemu\qemu-system-x86_64.exe" (
    set QEMU_BIN="%LOCALAPPDATA%\Programs\qemu\qemu-system-x86_64.exe"
    goto FOUND_QEMU
)

echo [ERROR] qemu-system-x86_64 is not found in PATH or standard directories!
echo.
echo To install QEMU on Windows, run the following command in PowerShell:
echo     winget install SoftwareFreedomConservancy.QEMU
echo.
echo After installation, restart your terminal or rerun this script.
echo Alternatively, run via Docker or WSL2.
echo.
pause
exit /b 1

:FOUND_QEMU
if not exist "%ISO%" (
    echo [ERROR] %ISO% not found!
    echo Please build the kernel first using 'make iso' or 'make'.
    echo.
    pause
    exit /b 1
)

echo [*] Launching MonolithOS in QEMU using %QEMU_BIN%...
%QEMU_BIN% -cdrom "%ISO%" -m 512M -serial stdio -no-reboot -no-shutdown
pause
