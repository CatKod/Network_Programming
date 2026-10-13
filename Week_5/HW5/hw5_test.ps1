# hw5_test.ps1 - End-to-end smoke test for HW5 Bai 1.
#
# Test script for HoangKimVinh 20235876
# Khoi chay 6 client "ao" bang .NET TcpClient, gui vai lenh LOGIN/LOGOUT,
# kiem tra phan hoi roi in PASS/FAIL.

Set-Location $PSScriptRoot

$ErrorActionPreference = 'Stop'
$port = 5500
$ip   = '127.0.0.1'

# ====== Thong tin sinh vien ======
$STUDENT_NAME = "HoangKimVinh"
$STUDENT_ID   = "20235876"

function New-Cli($name) {
    $c = New-Object System.Net.Sockets.TcpClient($ip, $port)
    $s = $c.GetStream()
    $r = New-Object System.IO.StreamReader($s)
    return [pscustomobject]@{ Name = $name; Client = $c; Stream = $s; Reader = $r }
}

function Send-Line($cli, $line) {
    $bytes = [System.Text.Encoding]::ASCII.GetBytes("$line`n")
    $cli.Stream.Write($bytes, 0, $bytes.Length)
    $cli.Stream.Flush()
    $resp = $cli.Reader.ReadLine()
    Write-Host ("[{0}] -> {1}" -f $cli.Name, $line)
    Write-Host ("[{0}] <- {1}" -f $cli.Name, $resp)
    return $resp
}

$pass = 0; $fail = 0
function Assert($cond, $msg) {
    if ($cond) { Write-Host "PASS: $msg" -ForegroundColor Green; $script:pass++ }
    else       { Write-Host "FAIL: $msg" -ForegroundColor Red;   $script:fail++ }
}

Write-Host "============================================" -ForegroundColor Cyan
Write-Host "  HW5 Test - $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
Write-Host "============================================" -ForegroundColor Cyan
Write-Host ""

# Test 1: login dung (hoang / kimvinh)
$a = New-Cli "hoang-window-1"
$r = Send-Line $a "LOGIN hoang kimvinh"
Assert ($r.StartsWith("OK welcome")) "hoang login ok"

# Test 2: login sai mat khau (vinh / sai)
$b = New-Cli "vinh-wrong"
$r = Send-Line $b "LOGIN vinh sai"
Assert ($r.StartsWith("ERR 13")) "wrong password -> ERR 13"

# Test 3: login 2 lan tren cung connection
$r = Send-Line $a "LOGIN vinh 20235876"
Assert ($r.StartsWith("ERR 11")) "second login on same conn refused"

# Test 4: nhieu client cung dang nhap hoang
$c = New-Cli "hoang-window-2"
$r = Send-Line $c "LOGIN hoang kimvinh"
Assert ($r.StartsWith("OK welcome")) "second window for hoang also OK"

# Test 5: LOGOUT
$r = Send-Line $a "LOGOUT"
Assert ($r.StartsWith("BYE ")) "hoang-w1 logout -> BYE"

# Test 6: LOGOUT khi chua login
$r = Send-Line $b "LOGOUT"
Assert ($r.StartsWith("ERR 10")) "logout without login -> ERR 10"

# Test 7: khoa sau 3 lan sai (kim)
$d = New-Cli "kim-locker"
Send-Line $d "LOGIN kim sai1" | Out-Null
Send-Line $d "LOGIN kim sai2" | Out-Null
$r = Send-Line $d "LOGIN kim sai3"
Assert ($r.StartsWith("LOCKED")) "kim locked after 3 fails"

# Test 8: account khong ton tai
$e = New-Cli "ghost"
$r = Send-Line $e "LOGIN testuser hello"
Assert ($r.StartsWith("ERR 12")) "unknown user -> ERR 12"

# Test 9: account bi khoa tu file (kimvinh)
$f = New-Cli "locked"
$r = Send-Line $f "LOGIN kimvinh hvpass"
Assert ($r.StartsWith("LOCKED")) "pre-locked account -> LOCKED"

$a.Client.Close(); $b.Client.Close(); $c.Client.Close()
$d.Client.Close(); $e.Client.Close(); $f.Client.Close()

Write-Host ""
Write-Host "============================================" -ForegroundColor Cyan
Write-Host "  Summary: PASS=$pass FAIL=$fail" -ForegroundColor Cyan
Write-Host "  Student: $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
Write-Host "============================================" -ForegroundColor Cyan

if ($fail -gt 0) { exit 1 } else { exit 0 }
