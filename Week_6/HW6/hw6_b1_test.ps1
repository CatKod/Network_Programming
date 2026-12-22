# hw6_b1_test.ps1 - End-to-end smoke test for HW6 Bai 1 (file encryption).
#
# The client is a raw .NET socket so the assertions check the binary
# protocol (Opcode 1 byte + Length 2 bytes big endian + Payload) directly.
#
# Usage: powershell -ExecutionPolicy Bypass -File .\hw6_b1_test.ps1

Set-Location $PSScriptRoot

$ErrorActionPreference = 'Stop'
$port = 5701
$ip   = '127.0.0.1'

$STUDENT_NAME = "HoangKimVinh"
$STUDENT_ID   = "20235876"

$Bin  = Join-Path $PSScriptRoot "bin"
$Work = Join-Path $PSScriptRoot "build\test_b1"
$Store = Join-Path $PSScriptRoot "server_storage"

if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
New-Item -ItemType Directory -Path $Work -Force | Out-Null

$src = Join-Path $Work "plain.txt"
$body = @(
  "Hello World! This is a Caesar cipher test.",
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
  "abcdefghijklmnopqrstuvwxyz",
  "0123456789 !@#$%^&*()",
  ("x" * 3000)
) -join "`r`n"
[System.IO.File]::WriteAllText($src, $body, [System.Text.Encoding]::ASCII)

$ErrLog = Join-Path $PSScriptRoot "logs\b1_test.txt"
New-Item -ItemType File -Path $ErrLog -Force | Out-Null

$server = Start-Process -FilePath (Join-Path $Bin "server.exe") `
    -ArgumentList "$port" -RedirectStandardError $ErrLog `
    -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 800

$pass = 0; $fail = 0
function Assert($cond, $msg) {
    if ($cond) { Write-Host "PASS: $msg" -ForegroundColor Green; $script:pass++ }
    else       { Write-Host "FAIL: $msg" -ForegroundColor Red;   $script:fail++ }
}

# ---- minimal protocol client ------------------------------------------
function New-Proto([int]$opcode, [string]$key) {
    $c = New-Object System.Net.Sockets.TcpClient($ip, $port)
    $s = $c.GetStream()
    $keyBytes = [System.Text.Encoding]::ASCII.GetBytes($key)
    $s.WriteByte([byte]$opcode)
    $s.WriteByte([byte](($keyBytes.Length -shr 8) -band 0xFF))
    $s.WriteByte([byte]($keyBytes.Length -band 0xFF))
    if ($keyBytes.Length -gt 0) { $s.Write($keyBytes, 0, $keyBytes.Length) }
    $s.Flush()
    return (New-Object psobject -Property @{ Client = $c; Stream = $s })
}

function Send-FileChunk($p, [byte[]]$data) {
    $len = $data.Length
    $p.Stream.WriteByte([byte]2)
    $p.Stream.WriteByte([byte](($len -shr 8) -band 0xFF))
    $p.Stream.WriteByte([byte]($len -band 0xFF))
    if ($len -gt 0) { $p.Stream.Write($data, 0, $len) }
    $p.Stream.Flush()
}

function Send-EndOfFile($p) {
    $p.Stream.WriteByte([byte]2)
    $p.Stream.WriteByte([byte]0)
    $p.Stream.WriteByte([byte]0)
    $p.Stream.Flush()
}

# Reads exactly $n bytes into the given buffer.
function Read-Into($stream, [byte[]]$buf, [int]$n) {
    $read = 0
    while ($read -lt $n) {
        $r = $stream.Read($buf, $read, $n - $read)
        if ($r -le 0) { throw "connection closed after $read/$n bytes" }
        $read += $r
    }
    # no return value on purpose: any stray output would corrupt the caller
}

function Read-ResultFile($p) {
    $ms = New-Object System.IO.MemoryStream
    $hdr = New-Object byte[] 3
    $st  = $p.Stream          # keep the stream in a local variable
    while ($true) {
        Read-Into $st $hdr 3 | Out-Null
        $op  = [int]$hdr[0]
        $len = ([int]$hdr[1] * 256) + [int]$hdr[2]
        if ($op -eq 3) {
            $errBuf = New-Object byte[] $len
            if ($len -gt 0) { Read-Into $st $errBuf $len | Out-Null }
            $errText = [System.Text.Encoding]::ASCII.GetString($errBuf)
            $ms.Dispose()
            $empty = New-Object byte[] 0
            return [pscustomobject]@{ Error = $true;  Text = $errText; Data = $empty }
        }
        if ($op -ne 2) { throw "unexpected opcode $op" }
        if ($len -eq 0) {
            [byte[]]$arr = $ms.ToArray()
            $ms.Dispose()
            return [pscustomobject]@{ Error = $false; Text = ""; Data = $arr }
        }
        $buf = New-Object byte[] $len
        Read-Into $st $buf $len | Out-Null
        $ms.Write($buf, 0, $len)
    }
}

try {
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host "  HW6 Bai 1 Test - $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host ""

    $plain = [System.IO.File]::ReadAllBytes($src)

    Write-Host "=== Test 1 : encrypt with key 3 ==="
    $p = New-Proto 0 "3"
    Send-FileChunk $p $plain
    Send-EndOfFile   $p
    $res = Read-ResultFile $p
    $p.Client.Close()

    Assert (-not $res.Error) "the server answered with file data, not an error"
    $enc = [byte[]]$res.Data
    Assert ($enc.Length -eq $plain.Length) "the result has the same length ($($enc.Length) vs $($plain.Length))"

    $diff = 0
    for ($i = 0; $i -lt [Math]::Min($enc.Length, $plain.Length); $i++) {
        if ($plain[$i] -ne $enc[$i]) { $diff++ }
    }
    Assert ($diff -gt 0) "the content was transformed ($diff bytes differ)"

    # H (0x48) + 3 -> K (0x4B)
    Assert ($enc[0] -eq 0x4B) "the first byte 'H' became 'K'"

    # a -> d
    $idx = [System.Text.Encoding]::ASCII.GetString($plain).IndexOf("abcdef")
    Assert ($enc[$idx] -eq 0x64) "the 'a' of 'abcdef' became 'd'"

    Write-Host ""
    Write-Host "=== Test 2 : decrypt with the same key gives the original ==="
    $p = New-Proto 1 "3"
    Send-FileChunk $p $enc
    Send-EndOfFile   $p
    $res2 = Read-ResultFile $p
    $p.Client.Close()

    Assert (-not $res2.Error) "no error on decrypt"
    $dec = [byte[]]$res2.Data
    $same = ($dec.Length -eq $plain.Length)
    if ($same) {
        for ($i = 0; $i -lt $plain.Length; $i++) {
            if ($dec[$i] -ne $plain[$i]) { $same = $false; break }
        }
    }
    Assert $same "the round-trip is byte identical"

    Write-Host ""
    Write-Host "=== Test 3 : the server removed its temporary files ==="
    # The worker thread removes the files right after the last packet, so
    # give it a moment to catch up before looking at the directory.
    Start-Sleep -Milliseconds 400
    $left = @(Get-ChildItem $Store -Filter "*.dat" -ErrorAction SilentlyContinue)
    Assert ($left.Count -eq 0) "no *.dat left in server_storage ($($left.Count) found)"

    Write-Host ""
    Write-Host "=== Test 4 : an empty file is accepted ==="
    $p = New-Proto 0 "5"
    Send-EndOfFile $p
    $res3 = Read-ResultFile $p
    $p.Client.Close()
    Assert ((-not $res3.Error) -and $res3.Data.Length -eq 0) "an empty file round-trips"

    Write-Host ""
    Write-Host "=== Test 5 : two clients are served at the same time ==="
    $jobs = @()
    1..2 | ForEach-Object {
        $jobs += Start-Job -ScriptBlock {
            param($ip,$port,$tag)
            $c = New-Object System.Net.Sockets.TcpClient($ip,$port)
            $s = $c.GetStream()
            $kb = [System.Text.Encoding]::ASCII.GetBytes("9")
            $s.WriteByte([byte]0); $s.WriteByte([byte]0); $s.WriteByte([byte]1)
            $s.Write($kb,0,1)
            $s.Flush()
            $payload = [System.Text.Encoding]::ASCII.GetBytes("concurrent-$tag")
            $plen = $payload.Length
            $s.WriteByte([byte]2)
            $s.WriteByte([byte](($plen -shr 8) -band 0xFF))
            $s.WriteByte([byte]($plen -band 0xFF))
            $s.Write($payload,0,$plen)
            $s.WriteByte([byte]2); $s.WriteByte([byte]0); $s.WriteByte([byte]0)
            $s.Flush()
            $ms = New-Object System.IO.MemoryStream
            $h = New-Object byte[] 3
            while ($true) {
                $off = 0
                while ($off -lt 3) {
                    $r = $s.Read($h,$off,3-$off)
                    if ($r -le 0) { break }
                    $off += $r
                }
                if ($off -lt 3) { break }
                $len = ([int]$h[1] * 256) + [int]$h[2]
                if ($len -eq 0) { break }
                $b = New-Object byte[] $len
                $off = 0
                while ($off -lt $len) {
                    $r = $s.Read($b,$off,$len-$off)
                    if ($r -le 0) { break }
                    $off += $r
                }
                $ms.Write($b,0,$len)
            }
            $c.Close()
            # return a hex string: byte arrays get unrolled by the job channel
            [System.BitConverter]::ToString($ms.ToArray())
        } -ArgumentList $ip,$port,$_
    }
    $outs = $jobs | Wait-Job | Receive-Job
    $jobs | Remove-Job -Force
    $allOk = $true
    $seen = 0
    foreach ($o in $outs) {
        if ($o -is [string] -and $o.Length -gt 0) {
            $seen++
            $bytes = @()
            foreach ($part in ($o -split "-")) { $bytes += [System.Convert]::ToByte($part, 16) }
            $txt = [System.Text.Encoding]::ASCII.GetString([byte[]]$bytes)
            # the payload is ciphered, so only the length and the trailing
            # digit (unchanged by the cipher) are checked
            if ($txt.Length -ne 12 -or $txt[11] -notin @("1","2")) { $allOk = $false }
        } else { $allOk = $false }
    }
    Assert ($allOk -and $seen -eq 2) "both concurrent clients got their data back ($seen of 2)"

    Write-Host ""
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host "  Summary: PASS=$pass FAIL=$fail" -ForegroundColor Cyan
    Write-Host "  Student: $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
    Write-Host "============================================" -ForegroundColor Cyan
}
finally {
    Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
    Get-Process -Name "server" -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -like "*HW6*" } |
        Stop-Process -Force -ErrorAction SilentlyContinue
}

if ($fail -gt 0) { exit 1 } else { exit 0 }
