# hw5_b2_test.ps1 - End-to-end smoke test for HW5 Bài 2 (UDP file transfer).
#
# Assumes the server is NOT running. Starts it, uploads a sample file,
# downloads it back to a different name, and compares byte-for-byte.

Set-Location $PSScriptRoot
$ErrorActionPreference = 'Stop'
$port = 5600
$ip   = '127.0.0.1'

function Get-ByteDiff($a, $b) {
    if ($a.Length -ne $b.Length) { return -1 }
    $d = 0
    for ($i = 0; $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { $d++ } }
    return $d
}

# Make sure no leftovers
Get-Process server_b2, client_b2, b2_probe -ErrorAction SilentlyContinue | Stop-Process -Force

# Build a 100 KB random sample (forces 100 chunks -> exercises the
# sliding window on the upload path).
$sample = 'data/sample.bin'
$buf = New-Object byte[] (100 * 1024)
(New-Object Random).NextBytes($buf)
[System.IO.File]::WriteAllBytes($sample, $buf)
Write-Host "Sample $sample : $($buf.Length) bytes"

# Start the server
$proc = Start-Process -FilePath '.\bin\server_b2.exe' `
                       -ArgumentList $port `
                       -PassThru -WindowStyle Hidden `
                       -RedirectStandardError 'logs\srv_b2_test.err' `
                       -RedirectStandardOutput 'logs\srv_b2_test.out'
Start-Sleep -Seconds 2

# Upload
$rc = & '.\bin\client_b2.exe' $ip $port upload $sample
if ($LASTEXITCODE -ne 0) { throw "upload failed" }

# Download to a different local path
$down = 'data\sample_downloaded.bin'
Remove-Item $down -ErrorAction SilentlyContinue
$rc = & '.\bin\client_b2.exe' $ip $port download 'sample.bin' $down
if ($LASTEXITCODE -ne 0) { throw "download failed" }

# Compare
$orig = [System.IO.File]::ReadAllBytes($sample)
$recv = [System.IO.File]::ReadAllBytes($down)
$diff = Get-ByteDiff $orig $recv
if ($diff -eq 0) {
    Write-Host "PASS: upload+download roundtrip ($($orig.Length) bytes, 0 diffs)" -ForegroundColor Green
    Remove-Item $down -ErrorAction SilentlyContinue
} else {
    Write-Host "FAIL: roundtrip diff=$diff / $($orig.Length) bytes" -ForegroundColor Red
}

# Stop the server
$proc | Stop-Process -Force
Remove-Item $sample -ErrorAction SilentlyContinue
