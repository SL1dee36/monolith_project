<#
.SYNOPSIS
    MonolithOS Native Windows Build & Run Script (PowerShell)
.DESCRIPTION
    Compiles kernel sources without requiring 'make', links kernel.elf, and optionally launches QEMU.
.PARAMETER Run
    If specified, launches QEMU after successful build.
.PARAMETER Clean
    Cleans build artifacts (bin/ directory and .o files).
#>
param (
    [switch]$Run,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"

$ProjectRoot = Resolve-Path "$PSScriptRoot\.."
Set-Location $ProjectRoot

if ($Clean) {
    Write-Host "[*] Cleaning build artifacts..." -ForegroundColor Yellow
    if (Test-Path "bin") { Remove-Item -Recurse -Force "bin" }
    Get-ChildItem -Path "kernel\src" -Filter "*.o" -Recurse | Remove-Item -Force
    Write-Host "[OK] Clean complete." -ForegroundColor Green
    exit 0
}

# 1. Locate GCC
$GCC = "gcc"
if (-not (Get-Command $GCC -ErrorAction SilentlyContinue)) {
    if (Test-Path "C:\msys64\ucrt64\bin\gcc.exe") {
        $GCC = "C:\msys64\ucrt64\bin\gcc.exe"
    } elseif (Test-Path "C:\msys64\mingw64\bin\gcc.exe") {
        $GCC = "C:\msys64\mingw64\bin\gcc.exe"
    } else {
        Write-Error "[ERROR] gcc not found in PATH or MSYS2! Please install GCC."
        exit 1
    }
}

# 2. Locate LD
$LD = "ld"
if (-not (Get-Command $LD -ErrorAction SilentlyContinue)) {
    if (Test-Path "C:\msys64\ucrt64\bin\ld.exe") {
        $LD = "C:\msys64\ucrt64\bin\ld.exe"
    } elseif (Test-Path "C:\msys64\mingw64\bin\ld.exe") {
        $LD = "C:\msys64\mingw64\bin\ld.exe"
    } else {
        Write-Error "[ERROR] ld not found in PATH or MSYS2!"
        exit 1
    }
}

Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "  MonolithOS Native Windows Build System  " -ForegroundColor Cyan
Write-Host "==========================================" -ForegroundColor Cyan
Write-Host "[*] Using Compiler: $GCC"
Write-Host "[*] Using Linker:   $LD"

# Ensure output directory exists
if (-not (Test-Path "bin")) {
    New-Item -ItemType Directory -Path "bin" | Out-Null
}

$CFLAGS = @(
    "-Wall", "-Wextra", "-std=c11", "-ffreestanding",
    "-fno-stack-protector", "-fno-stack-check", "-fno-lto",
    "-m64", "-march=x86-64", "-mno-80387", "-mno-mmx", "-mno-sse", "-mno-sse2", "-mno-red-zone",
    "-Ikernel/include"
)

$SourceFiles = @(
    "kernel\src\main.c",
    "kernel\src\serial.c",
    "kernel\src\framebuffer.c"
)

$ObjectFiles = @()

foreach ($src in $SourceFiles) {
    $obj = $src -replace "\.c$", ".o"
    $ObjectFiles += $obj
    Write-Host "[CC] Compiling $src -> $obj" -ForegroundColor Gray
    & $GCC $CFLAGS -c $src -o $obj
    if ($LASTEXITCODE -ne 0) {
        Write-Error "[ERROR] Compilation failed for $src"
        exit 1
    }
}

$KernelElf = "bin\kernel.elf"
Write-Host "[LD] Linking $KernelElf..." -ForegroundColor Gray

$LDFLAGS = @(
    "-m", "elf_x86_64",
    "-nostdlib",
    "-static",
    "-z", "max-page-size=0x1000",
    "-T", "linker.ld",
    "-o", $KernelElf
)

& $LD $LDFLAGS $ObjectFiles
if ($LASTEXITCODE -ne 0) {
    Write-Error "[ERROR] Linking failed!"
    exit 1
}

Write-Host "[OK] Kernel built successfully: $KernelElf" -ForegroundColor Green

if ($Run) {
    & "$PSScriptRoot\run_qemu.bat"
}
