# hw5_b2_test.ps1 - End-to-end smoke test for HW5 Bai 2 (UDP file transfer).
#
# Test script for HoangKimVinh 20235876
# Assumes the server is NOT running. Starts it, uploads a sample file,
# downloads it back to a different name, and compares byte-for-byte.

Set-Location $PSScriptRoot
$ErrorActionPreference = 'Stop'
$port = 5600
$ip   = '127.0.0.1'

# ====== Thong tin sinh vien ======
$STUDENT_NAME = "HoangKimVinh"
$STUDENT_ID   = "20235876"

function Get-ByteDiff($a, $b) {
    if ($a.Length -ne $b.Length) { return -1 }
    $d = 0
    for ($i = 0; $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { $d++ } }
    return $d
}

Write-Host "============================================" -ForegroundColor Cyan
Write-Host "  HW5 B2 Test - $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
Write-Host "============================================" -ForegroundColor Cyan
Write-Host ""

# Make sure no leftovers
Get-Process server_b2, client_b2, b2_probe -ErrorAction SilentlyContinue | Stop-Process -Force

# Build a 100 KB random sample (forces 100 chunks -> exercises the
# sliding window on the upload path).
$remote_name = "HoangKimVinh20235876.bin"
$local_name  = "data/$remote_name"
$sample = $local_name  # backward compat var name used below
$buf = New-Object byte[] (100 * 1024)
(New-Object Random).NextBytes($buf)
[System.IO.File]::WriteAllBytes($sample, $buf)
Write-Host "Sample file: $sample ($($buf.Length) bytes)"

# Start the server
$proc = Start-Process -FilePath '.\bin\server_b2.exe' `
                       -ArgumentList $port `
                       -PassThru -WindowStyle Hidden `
                       -RedirectStandardError 'logs\srv_b2_test.err' `
                       -RedirectStandardOutput 'logs\srv_b2_test.out'
Start-Sleep -Seconds 2

# Upload (client_b2 strips path, stores as $remote_name on server)
Write-Host ""
Write-Host "--- Upload ---"
$rc = & '.\bin\client_b2.exe' $ip $port upload $sample
if ($LASTEXITCODE -ne 0) { throw "upload failed" }

# Download using the REMOTE name (what server stored, NOT local path)
$down = "data/HoangKimVinh20235876_downloaded.bin"
Remove-Item $down -ErrorAction SilentlyContinue
Write-Host ""
Write-Host "--- Download ---"
$rc = & '.\bin\client_b2.exe' $ip $port download $remote_name $down
if ($LASTEXITCODE -ne 0) { throw "download failed" }

# Compare
$orig = [System.IO.File]::ReadAllBytes($sample)
$recv = [System.IO.File]::ReadAllBytes($down)
$diff = Get-ByteDiff $orig $recv
Write-Host ""
if ($diff -eq 0) {
    Write-Host "PASS: upload+download roundtrip ($($orig.Length) bytes, 0 diffs)" -ForegroundColor Green
    Remove-Item $down -ErrorAction SilentlyContinue
} else {
    Write-Host "FAIL: roundtrip diff=$diff / $($orig.Length) bytes" -ForegroundColor Red
}

# Stop the server
$proc | Stop-Process -Force
Remove-Item $sample -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "============================================" -ForegroundColor Cyan
Write-Host "  HW5 B2 Test Complete" -ForegroundColor Cyan
Write-Host "  Student: $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
Write-Host "============================================" -ForegroundColor Cyan
