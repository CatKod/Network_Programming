# run_demo.ps1 - HW6 : capture real terminal screenshots of the running
# server + client so the report shows the actual programs, not only the
# automated test output.
#
#   powershell -ExecutionPolicy Bypass -File .\run_demo.ps1
#
# Output:
#   logs/screenshots/demo_bai1_server.png
#   logs/screenshots/demo_bai1_client.png
#   logs/screenshots/demo_bai2_server.png
#   logs/screenshots/demo_bai2_client.png

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$ShotDir = Join-Path $PSScriptRoot "logs\screenshots"
if (-not (Test-Path $ShotDir)) { New-Item -ItemType Directory -Path $ShotDir -Force | Out-Null }

$STUDENT = "HoangKimVinh - 20235876"
$Work    = Join-Path $PSScriptRoot "build\demo"
if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
New-Item -ItemType Directory -Path $Work -Force | Out-Null

# ---------------------------------------------------------------------
function Render-TextToPng {
    param(
        [Parameter(Mandatory=$true)][string]$InputPath,
        [Parameter(Mandatory=$true)][string]$OutputPath,
        [string]$Title = "HW6"
    )
    Add-Type -AssemblyName System.Drawing

    $lines = [System.IO.File]::ReadAllLines($InputPath, [System.Text.Encoding]::UTF8)
    if ($lines.Count -eq 0) { $lines = @("(no output)") }

    $font      = New-Object System.Drawing.Font("Consolas", 13, [System.Drawing.FontStyle]::Regular)
    $fontTitle = New-Object System.Drawing.Font("Consolas", 15, [System.Drawing.FontStyle]::Bold)
    $fontHead  = New-Object System.Drawing.Font("Consolas", 14, [System.Drawing.FontStyle]::Bold)

    $probe = New-Object System.Drawing.Bitmap 10, 10
    $gp    = [System.Drawing.Graphics]::FromImage($probe)
    $gp.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $maxW = 0
    foreach ($l in $lines) {
        $w = $gp.MeasureString($l, $font).Width
        if ($w -gt $maxW) { $maxW = $w }
    }
    $gp.Dispose(); $probe.Dispose()

    $padX = 22; $padTop = 18; $barH = 46; $lineH = $font.Height + 3
    $imgW = [int]([Math]::Ceiling($maxW)) + 2 * $padX
    $imgH = $padTop + $barH + ($lines.Count * $lineH) + 34
    if ($imgW -lt 900) { $imgW = 900 }

    $bmp = New-Object System.Drawing.Bitmap $imgW, $imgH
    $g   = [System.Drawing.Graphics]::FromImage($bmp)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit

    $bg = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(12, 12, 12))
    $g.FillRectangle($bg, 0, 0, $imgW, $imgH)
    $bar = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(31, 31, 31))
    $g.FillRectangle($bar, 0, 0, $imgW, $barH)
    $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(70, 70, 70)), 1
    $g.DrawLine($pen, 0, $barH, $imgW, $barH)

    $dotColors = @(
        [System.Drawing.Color]::FromArgb(237, 106,  94),
        [System.Drawing.Color]::FromArgb(244, 191,  79),
        [System.Drawing.Color]::FromArgb( 97, 195,  80))
    $dx = 18
    foreach ($dc in $dotColors) {
        $d = New-Object System.Drawing.SolidBrush $dc
        $g.FillEllipse($d, $dx, 17, 11, 11); $d.Dispose(); $dx += 17
    }

    $white = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(235, 235, 235))
    $g.DrawString($Title, $fontTitle, $white, $dx + 8, 12)
    $g.DrawString($STUDENT, $font, $white, $imgW - 200, 15)

    $y = $barH + $padTop
    $br = @{
        "pass" = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb( 78, 201, 176))
        "fail" = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(244,  71,  71))
        "head" = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb( 86, 156, 214))
        "info" = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(156, 220, 254))
        "norm" = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(204, 204, 204))
        "dim"  = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(128, 128, 128))
        "grn"  = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(126, 211, 135))
    }
    foreach ($l in $lines) {
        $b = $br["norm"]; $f = $font
        if ($l.StartsWith("PASS:")) { $b = $br["pass"] }
        elseif ($l.StartsWith("FAIL:")) { $b = $br["fail"]; $f = $fontHead }
        elseif ($l.StartsWith("===") -or $l.StartsWith("---") -or $l.StartsWith("###")) {
            $b = $br["head"]; $f = $fontHead
        } elseif ($l.StartsWith(">")) { $b = $br["grn"] }
        elseif ($l.StartsWith("  Summary:") -or $l.StartsWith("  Student:")) {
            $b = $br["info"]; $f = $fontHead
        } elseif ($l.StartsWith("  [") -or $l.StartsWith("[") -or
                  $l.StartsWith("server>") -or $l.StartsWith("login>") -or
                  $l.StartsWith("hw6-b2>") -or $l.StartsWith("[srv")) {
            $b = $br["dim"]
        }
        $g.DrawString($l, $f, $b, $padX, $y)
        $y += $lineH
    }
    $g.DrawString("HW6 - Network Programming - $STUDENT", $font, $br["dim"], $padX, $imgH - 24)

    $g.Dispose()
    $bmp.Save($OutputPath, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    foreach ($k in $br.Keys) { $br[$k].Dispose() }
    $font.Dispose(); $fontTitle.Dispose(); $fontHead.Dispose()
}

function Save-Png {
    param([string]$Lines, [string]$File, [string]$Title)
    $txt = Join-Path $Work "$File.txt"
    [System.IO.File]::WriteAllText($txt, $Lines, (New-Object System.Text.UTF8Encoding($false)))
    $png = Join-Path $ShotDir "$File.png"
    Render-TextToPng -InputPath $txt -OutputPath $png -Title $Title
    Write-Host "  -> $png"
}

function Run-Client {
    param([string]$Exe, [string[]]$ArgList, [string[]]$Stdin, [int]$TimeoutMs = 6000)
    $in  = Join-Path $Work ("in_" + [guid]::NewGuid().ToString("N") + ".txt")
    $out = "$in.out"; $err = "$in.err"
    $Stdin | Out-File -Encoding ASCII $in
    $p = Start-Process -FilePath $Exe -ArgumentList $ArgList `
        -RedirectStandardInput $in -RedirectStandardOutput $out `
        -RedirectStandardError $err -WindowStyle Hidden -PassThru
    if ($p.WaitForExit($TimeoutMs) -eq $false) { $p.Kill() }
    $text = (Get-Content $out -Raw -ErrorAction SilentlyContinue) +
            (Get-Content $err -Raw -ErrorAction SilentlyContinue)
    Remove-Item $in,$out,$err -ErrorAction SilentlyContinue
    return $text
}

$Bin = Join-Path $PSScriptRoot "bin"

# =====================================================================
# Bài 1
# =====================================================================
Write-Host "=== Bai 1 demo ===" -ForegroundColor Cyan

$src = Join-Path $Work "demo.txt"
Set-Content -Path $src -Value @(
    "Hello World! This is HW6.",
    "The quick brown fox jumps over the lazy dog.",
    "Network Programming - Week 6"
) -Encoding ASCII

$srvOut = Join-Path $Work "b1_server.txt"
$srvErr = Join-Path $Work "b1_server.err"
$srv = Start-Process -FilePath (Join-Path $Bin "server.exe") -ArgumentList "5720" `
    -RedirectStandardOutput $srvOut -RedirectStandardError $srvErr `
    -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 800
try {
    $cli = Run-Client -Exe (Join-Path $Bin "client.exe") `
                      -ArgList @("127.0.0.1","5720") `
                      -Stdin @("ENCRYPT","3",$src)
    $srvLog = (Get-Content $srvErr -Raw -ErrorAction SilentlyContinue)
    Start-Sleep -Milliseconds 300
    $srvLog = (Get-Content $srvErr -Raw -ErrorAction SilentlyContinue)
} finally {
    Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue
}

Save-Png -File "demo_bai1_client" -Title "HW6 - Bai 1 : Client (ENCRYPT key=3)" -Lines $cli
Save-Png -File "demo_bai1_server" -Title "HW6 - Bai 1 : Server log" -Lines $srvLog

# =====================================================================
# Bài 2
# =====================================================================
Write-Host ""
Write-Host "=== Bai 2 demo ===" -ForegroundColor Cyan

@("admin admin123 1","user1 password1 1","user2 password2 1","testuser testpass 1") |
    Set-Content (Join-Path $PSScriptRoot "data\account.txt")

$srv2Err = Join-Path $Work "b2_server.err"
$srv2 = Start-Process -FilePath (Join-Path $Bin "server_b2.exe") -ArgumentList "5820" `
    -RedirectStandardError $srv2Err -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 800
try {
    $cli2 = Run-Client -Exe (Join-Path $Bin "client_b2.exe") `
                       -ArgList @("127.0.0.1","5820") `
                       -Stdin @("LOGIN admin admin123","LOGOUT","QUIT")
    Start-Sleep -Milliseconds 500
    # read the log while the server is still alive (stderr is buffered)
    $srv2Log = (Get-Content $srv2Err -Raw -ErrorAction SilentlyContinue)
    if ([string]::IsNullOrWhiteSpace($srv2Log)) { $srv2Log = "(server log empty)" }
} finally {
    Stop-Process -Id $srv2.Id -Force -ErrorAction SilentlyContinue
    Get-Process -Name "server_b2" -ErrorAction SilentlyContinue |
        Stop-Process -Force -ErrorAction SilentlyContinue
}

Save-Png -File "demo_bai2_client" -Title "HW6 - Bai 2 : Client (LOGIN / LOGOUT)" -Lines $cli2
Save-Png -File "demo_bai2_server" -Title "HW6 - Bai 2 : Server log (process per client)" -Lines $srv2Log

# restore
@("admin admin123 1","user1 password1 1","user2 password2 1","testuser testpass 1") |
    Set-Content (Join-Path $PSScriptRoot "data\account.txt")
Remove-Item (Join-Path $PSScriptRoot "data\account.lock") -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "All demo screenshots are in $ShotDir" -ForegroundColor Green
