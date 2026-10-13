# hw5_test.ps1 - End-to-end smoke test for HW5 Bài 1.
#
# Khởi chạy 2 client "ảo" bằng .NET TcpClient, gửi vài lệnh LOGIN/LOGOUT,
# kiểm tra phản hồi rồi in PASS/FAIL.

Set-Location $PSScriptRoot

$ErrorActionPreference = 'Stop'
$port = 5500
$ip   = '127.0.0.1'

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

# Test 1: login đúng
$a = New-Cli "alice-window-1"
$r = Send-Line $a "LOGIN alice alicepw"
Assert ($r.StartsWith("OK welcome")) "alice login ok"

# Test 2: login sai mật khẩu
$b = New-Cli "bob-wrong"
$r = Send-Line $b "LOGIN bob wrongpass"
Assert ($r.StartsWith("ERR 13")) "wrong password -> ERR 13"

# Test 3: login trên cùng connection 2 lần
$r = Send-Line $a "LOGIN bob bob2024"
Assert ($r.StartsWith("ERR 11")) "second login on same conn refused"

# Test 4: nhiều client cùng đăng nhập alice
$c = New-Cli "alice-window-2"
$r = Send-Line $c "LOGIN alice alicepw"
Assert ($r.StartsWith("OK welcome")) "second window for alice also OK"

# Test 5: LOGOUT
$r = Send-Line $a "LOGOUT"
Assert ($r.StartsWith("BYE ")) "alice-w1 logout -> BYE"

# Test 6: LOGOUT khi chưa login
$r = Send-Line $b "LOGOUT"
Assert ($r.StartsWith("ERR 10")) "logout without login -> ERR 10"

# Test 7: khóa sau 3 lần sai
$d = New-Cli "carol-locker"
Send-Line $d "LOGIN carol wrong1" | Out-Null
Send-Line $d "LOGIN carol wrong2" | Out-Null
$r = Send-Line $d "LOGIN carol wrong3"
Assert ($r.StartsWith("LOCKED")) "carol locked after 3 fails"

# Test 8: account không tồn tại
$e = New-Cli "ghost"
$r = Send-Line $e "LOGIN ghostuser hello"
Assert ($r.StartsWith("ERR 12")) "unknown user -> ERR 12"

# Test 9: account bị khóa từ file
$f = New-Cli "locked"
$r = Send-Line $f "LOGIN locked lockedpw"
Assert ($r.StartsWith("LOCKED")) "pre-locked account -> LOCKED"

$a.Client.Close(); $b.Client.Close(); $c.Client.Close()
$d.Client.Close(); $e.Client.Close(); $f.Client.Close()

Write-Host ""
Write-Host "Summary: PASS=$pass FAIL=$fail"
if ($fail -gt 0) { exit 1 } else { exit 0 }
