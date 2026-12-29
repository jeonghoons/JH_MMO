# 노트북 봇 실행기. 서버 PC가 내려주는 지시를 받아 DummyClient를 돌리고 결과를 서버 PC로 보낸다(같은 공유기 안에서만).
# 끝내기: 서버 PC가 끝났다고 알리면 저절로 끝난다. 도중에 멈추려면 Ctrl+C.
param([string]$ServerIp = "", [int]$ControlPort = 8899, [switch]$NoPull)
$ErrorActionPreference = "Stop"
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Here
[Net.WebRequest]::DefaultWebProxy = $null
$ProgressPreference = "SilentlyContinue"

# 1) 새 버전 받기
if (-not $NoPull) {
    $before = git rev-parse HEAD
    git pull --ff-only
    if ($LASTEXITCODE -ne 0) { Write-Host "[봇] Pull을 하지 못해 지금 있는 버전으로 계속합니다." }
    elseif ((git rev-parse HEAD) -ne $before) {
        $again = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "$Here\run_bots.ps1", "-ControlPort", $ControlPort, "-NoPull")
        if ($ServerIp) { $again += @("-ServerIp", $ServerIp) }
        & powershell @again
        exit $LASTEXITCODE
    }
}

# 2) 서버 PC 주소(처음 한 번만 묻고 이 PC에만 저장)
$IpFile = Join-Path $Here "server_ip.txt"
if (-not $ServerIp -and (Test-Path $IpFile)) { $ServerIp = (Get-Content $IpFile -TotalCount 1).Trim() }
while ($ServerIp -notmatch '^\d{1,3}(\.\d{1,3}){3}$') { $ServerIp = (Read-Host "서버 PC의 IP 주소").Trim() }
if ($ServerIp -ne "127.0.0.1") { Set-Content $IpFile $ServerIp -Encoding ascii }
$Base = "http://${ServerIp}:$ControlPort"

# 3) 도는 동안 절전으로 들어가지 않게(창을 닫으면 원래대로)
Add-Type -Namespace JH -Name Power -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);'
[void][JH.Power]::SetThreadExecutionState([uint32]2147483651)

$Exe = Join-Path $Here "Server\Binaries\Release\DummyClient.exe"
$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
$Cores = [int]$cpu.NumberOfLogicalProcessors
function NowMs { [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() }
function Send($id, $file) {
    foreach ($try in 1..5) {
        try { Invoke-WebRequest "$Base/result/$id/$(Split-Path -Leaf $file)" -Method Put -InFile $file -UseBasicParsing -TimeoutSec 60 | Out-Null; return $true }
        catch { Start-Sleep -Seconds 3 }
    }
    return $false
}

Write-Host "[봇] 준비됐습니다. 서버 PC의 지시를 기다립니다. 이 창을 닫지 마세요."
$quiet = $false
while ($true) {
    try { $r = Invoke-WebRequest "$Base/job?t=$(NowMs)" -UseBasicParsing -TimeoutSec 10; $quiet = $false }
    catch { if (-not $quiet) { Write-Host "[봇] 서버 PC가 아직 응답하지 않습니다. 계속 기다립니다."; $quiet = $true }; Start-Sleep -Seconds 3; continue }
    if ($r.StatusCode -eq 204) { Start-Sleep -Seconds 1; continue }
    $body = if ($r.Content -is [byte[]]) { [Text.Encoding]::UTF8.GetString($r.Content) } else { $r.Content }
    $job = $body | ConvertFrom-Json
    if ($job.stop) { Write-Host "[봇] 모든 측정이 끝났습니다. 창을 닫아도 됩니다."; break }
    # 봇 실행 인자만 받는다(다른 명령·경로는 거부)
    $groups = @($job.args)   # 봇 무리마다 인자 한 줄(보통 하나, 몰림 상황은 둘)
    $bad = $groups.Count -lt 1 -or $groups.Count -gt 4 -or @($groups | Where-Object { $_ -notmatch '^[A-Za-z0-9=,. \-]+$' -or $_ -match '--(host|out|map|nav-dir|data-dir|dungeon-map|server-proc|view)\b' }).Count -gt 0
    if ($job.id -notmatch '^[A-Za-z0-9_]{1,60}$' -or $bad) {
        Write-Host "[봇] 잘못된 지시라 실행하지 않습니다."
        if ($job.id -match '^[A-Za-z0-9_]{1,60}$') { try { Invoke-WebRequest "$Base/done/$($job.id)?exit=-99" -Method Post -Body "" -UseBasicParsing -TimeoutSec 10 | Out-Null } catch { } }
        Start-Sleep -Seconds 2; continue
    }
    $out = Join-Path $Here "results\$($job.id)"
    New-Item -ItemType Directory -Force $out | Out-Null
    $wifi = (netsh wlan show interfaces | Select-String "Signal|신호|Receive rate|수신 속도|Transmit rate|전송 속도|Radio type|송수신 장치|무선 유형" | ForEach-Object { $_.Line.Trim() }) -join "; "
    $bat = Get-CimInstance Win32_Battery -ErrorAction SilentlyContinue | Select-Object -First 1
    @("time=$(Get-Date -Format s)", "cpu=$($cpu.Name)", "cores=$($cpu.NumberOfCores) threads=$Cores", "memoryGB=$([math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1GB,1))",
      "battery=$($bat.BatteryStatus) $($bat.EstimatedChargeRemaining)%", "wifi=$wifi", "args=$($groups -join ' | ')") | Set-Content "$out\env.txt" -Encoding utf8
    Write-Host "[봇] $($job.id) 시작: $($groups -join ' | ')"
    $ps = @()
    for ($i = 0; $i -lt $groups.Count; $i++) {
        $n = if ($i) { $i + 1 } else { "" }
        $a = "--host $ServerIp $($groups[$i]) --server-proc none.exe --out `"$out\loadtest$n.csv`""
        $p = Start-Process $Exe -ArgumentList $a -NoNewWindow -PassThru -RedirectStandardOutput "$out\console$n.txt" -RedirectStandardError "$out\console_err$n.txt"
        $null = $p.Handle
        $ps += $p
    }
    $rows = New-Object System.Collections.Generic.List[string]
    $rows.Add("epoch_ms,bot_pct_of_all,system_pct,mem_mb")
    $sys = New-Object System.Diagnostics.PerformanceCounter("Processor", "% Processor Time", "_Total"); [void]$sys.NextValue()
    $pc = 0.0; $pt = Get-Date
    while (@($ps | Where-Object { -not $_.HasExited }).Count) {
        Start-Sleep -Seconds 1
        try {
            $n = Get-Date; $c = 0.0; $m = 0
            foreach ($p in $ps) { $p.Refresh(); $c += $p.TotalProcessorTime.TotalSeconds; if (-not $p.HasExited) { $m += $p.WorkingSet64 } }
            $rows.Add(("{0},{1:F1},{2:F1},{3:F0}" -f (NowMs), (($c - $pc) / ($n - $pt).TotalSeconds * 100 / $Cores), $sys.NextValue(), ($m / 1MB)))
            $pc = $c; $pt = $n
        } catch { }
    }
    $rows | Set-Content "$out\bot_cpu.csv" -Encoding ascii
    $exit = 0; foreach ($p in $ps) { if ($p.ExitCode -ne 0) { $exit = $p.ExitCode } }
    "exit=$(($ps | ForEach-Object { $_.ExitCode }) -join ',')" | Add-Content "$out\env.txt" -Encoding utf8
    $ok = $true
    foreach ($f in (Get-ChildItem $out -File).Name) { if ( -not (Send $job.id "$out\$f")) { $ok = $false } }
    try { Invoke-WebRequest "$Base/done/$($job.id)?exit=$exit" -Method Post -Body "" -UseBasicParsing -TimeoutSec 10 | Out-Null } catch { $ok = $false }
    Write-Host "[봇] $($job.id) 끝(exit $exit), 결과 보내기 $(if ($ok) { '성공' } else { "실패: results\$($job.id) 폴더에 남아 있습니다" })"
    # 봇이 쓴 연결 포트가 풀릴 때까지
    while (@(Get-NetTCPConnection -State TimeWait -ErrorAction SilentlyContinue).Count -gt 3000) { Start-Sleep -Seconds 5 }
}
