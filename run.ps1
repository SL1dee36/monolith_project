$qemuPath = "C:\Program Files\qemu\qemu-system-x86_64.exe"
$isoPath = Join-Path $PSScriptRoot "build\bin\myos.iso"

if (-not (Test-Path $isoPath)) {
    Write-Host "ISO not found. Building kernel first..." -ForegroundColor Yellow
    wsl -e bash -c "cd /mnt/e/PRJCT/monolith_project && make IN_DOCKER=1 CC=gcc LD=ld"
}

if (-not (Test-Path $qemuPath)) {
    Write-Error "QEMU not found at $qemuPath"
    exit 1
}

Write-Host "Starting Monolith OS in QEMU GUI..." -ForegroundColor Green
& $qemuPath -cdrom $isoPath -M q35 -m 2G -serial stdio -no-reboot -no-shutdown
