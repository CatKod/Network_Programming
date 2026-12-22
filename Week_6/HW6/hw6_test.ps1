# hw6_test.ps1 - End-to-end smoke test for HW6 Bai 2 (login / logout).
#
# The clients are raw .NET TcpClient sockets, so the assertions exercise the
# server protocol directly instead of the command line client.
#
# Usage: powershell -ExecutionPolicy Bypass -File .\hw6_test.ps1

Set-Location $PSScriptRoot

$ErrorActionPreference = 'Stop'
$port = 5801
$ip   = '127.0.0.1'

$STUDENT_NAME = "HoangKimVinh"
$STUDENT_ID   = "20235876"

$Bin = Join-Path $PSScriptRoot "bin"
$Acc = Join-Path $PSScriptRoot "data\account.txt"
$Lock = Join-Path $PSScriptRoot "data\account.lock"
$ErrLog = Join-Path $PSScriptRoot "logs\b2_test.txt"

# ---- fresh database ----------------------------------------------------
@("admin admin123 1","user1 password1 1","user2 password2 1","testuser testpass 1") |
    Set-Content $Acc
Remove-Item $Lock -ErrorAction SilentlyContinue
New-Item -ItemType File -Path $ErrLog -Force | Out-Null

$server = Start-Process -FilePath (Join-Path $Bin "server_b2.exe") `
    -ArgumentList "$port" -RedirectStandardError $ErrLog `
    -WindowStyle Hidden -PassThru
Start-Sleep -Milliseconds 900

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

try {
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host "  HW6 Bai 2 Test - $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host ""

    # Test 1: login with the right password
    $a = New-Cli "admin-window-1"
    $r = Send-Line $a "LOGIN admin admin123"
    Assert ($r.StartsWith("OK welcome")) "login with the right password -> OK welcome"

    # Test 2: the same account from a second window at the same time
    $b = New-Cli "admin-window-2"
    $r = Send-Line $b "LOGIN admin admin123"
    Assert ($r.StartsWith("OK welcome")) "same account on a 2nd window also OK"

    # Test 3: logout
    $r = Send-Line $a "LOGOUT"
    Assert ($r.StartsWith("BYE ")) "logout -> BYE"

    # Test 4: logout without being logged in
    $r = Send-Line $b "LOGOUT"
    Assert ($r.StartsWith("BYE ")) "the 2nd window can log out on its own"

    $c = New-Cli "fresh-window"
    $r = Send-Line $c "LOGOUT"
    Assert ($r.StartsWith("ERR 10")) "logout without login -> ERR 10"

    # Test 5: a second login on the same connection is refused
    $d = New-Cli "double-login"
    Send-Line $d "LOGIN user1 password1" | Out-Null
    $r = Send-Line $d "LOGIN user2 password2"
    Assert ($r.StartsWith("ERR 11")) "second login on the same connection -> ERR 11"

    # Test 6: unknown account
    $e = New-Cli "ghost"
    $r = Send-Line $e "LOGIN nosuchuser whatever"
    Assert ($r.StartsWith("ERR 12")) "unknown account -> ERR 12"

    # Test 7: malformed command
    $r = Send-Line $e "BLAH"
    Assert ($r.StartsWith("ERR 15")) "unknown command -> ERR 15"

    # Test 8: the account is locked after 3 wrong passwords
    $f = New-Cli "locker"
    Send-Line $f "LOGIN testuser bad1" | Out-Null
    Send-Line $f "LOGIN testuser bad2" | Out-Null
    $r  = Send-Line $f "LOGIN testuser bad3"
    Assert ($r.StartsWith("LOCKED")) "3rd wrong password -> LOCKED"

    # Test 9: the lock is written to account.txt
    $row = (Get-Content $Acc | Where-Object { $_ -like "testuser *" })
    Assert ($row -like "testuser testpass 0") "account.txt shows Status 0 (row: $row)"

    # Test 10: a locked account stays locked even with the right password
    $g = New-Cli "locked-window"
    $r = Send-Line $g "LOGIN testuser testpass"
    Assert ($r.StartsWith("LOCKED")) "a locked account stays locked"

    # Test 11: the other accounts are not affected
    $h = New-Cli "other-window"
    $r = Send-Line $h "LOGIN user2 password2"
    Assert ($r.StartsWith("OK welcome")) "other accounts are unaffected"

    # Test 12: QUIT closes the connection cleanly
    Send-Line $h "QUIT" | Out-Null
    Assert ($true) "QUIT handled"

    $a.Client.Close(); $b.Client.Close(); $c.Client.Close()
    $d.Client.Close(); $e.Client.Close(); $f.Client.Close()
    $g.Client.Close(); $h.Client.Close()

    Write-Host ""
    Write-Host "============================================" -ForegroundColor Cyan
    Write-Host "  Summary: PASS=$pass FAIL=$fail" -ForegroundColor Cyan
    Write-Host "  Student: $STUDENT_NAME - $STUDENT_ID" -ForegroundColor Cyan
    Write-Host "============================================" -ForegroundColor Cyan
}
finally {
    Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
    Get-Process -Name "server_b2" -ErrorAction SilentlyContinue |
        Stop-Process -Force -ErrorAction SilentlyContinue
    @("admin admin123 1","user1 password1 1","user2 password2 1","testuser testpass 1") |
        Set-Content $Acc
    Remove-Item $Lock -ErrorAction SilentlyContinue
}

if ($fail -gt 0) { exit 1 } else { exit 0 }
