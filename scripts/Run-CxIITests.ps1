# SPDX-License-Identifier: GPL-3.0-only
[CmdletBinding()]
param(
    [string]$CliPath,
    [string]$Backend = 'usb',
    [long]$SoakSeconds = 1800,
    [string]$OutputDirectory = (Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'nRemoteII\test-results')
)

$ErrorActionPreference = 'Stop'

function Test-DeviceSample {
    param($Device, [hashtable]$State, $Errors)

    $identityFields = @('osId', 'ndlessRevision', 'hardwareSubtype', 'agentBuild')
    $counterFields = @('requests', 'responses', 'uptimeSeconds')
    foreach ($field in ($identityFields + $counterFields)) {
        [long]$number = 0
        if ($null -eq $Device -or $null -eq $Device.PSObject.Properties[$field] -or
            [string]$Device.$field -notmatch '^\d+$' -or
            -not [long]::TryParse([string]$Device.$field, [ref]$number)) {
            $Errors.Add("设备信息缺少有效字段：$field")
            return
        }
    }
    if ($null -eq $State.identity) {
        $State.identity = $Device
    } else {
        foreach ($field in $identityFields) {
            if ($Device.$field -ne $State.identity.$field) {
                $Errors.Add("Agent 身份发生变化：$field")
            }
        }
    }
    if ($null -ne $State.lastDevice) {
        foreach ($field in $counterFields) {
            if ($Device.$field -lt $State.lastDevice.$field) {
                $Errors.Add("Agent 计数或运行时间回退：$field")
            }
        }
    }
    $State.lastDevice = $Device
}

function Read-CaseLogs {
    param($Case, $Spec, [hashtable]$State, $Errors, [long]$WallElapsedMs)

    $hello = $false
    $complete = $null
    foreach ($path in @($Case.stdoutLog, $Case.stderrLog)) {
        foreach ($line in [IO.File]::ReadLines($path)) {
            $text = $line.TrimStart()
            if (-not $text.StartsWith('{')) {
                continue
            }
            try {
                $event = ConvertFrom-Json -InputObject $text -ErrorAction Stop
            } catch {
                $Errors.Add("JSON 日志格式错误（$([IO.Path]::GetFileName($path))）：$($_.Exception.Message)")
                continue
            }
            if ($null -eq $event -or $event -is [array] -or
                $null -eq $event.PSObject.Properties['event'] -or $event.event -isnot [string]) {
                $Errors.Add('JSON 日志缺少 event 字段')
                continue
            }
            if ($event.event -eq 'error') {
                $Errors.Add("CLI 错误：$($event.message)")
            }
            if ($event.event -eq 'agent_hello') {
                $hello = $true
                Test-DeviceSample $event.device $State $Errors
            } elseif ($event.event -eq 'soak_progress' -or $event.event -eq 'probe_complete' -or
                      $event.event -eq 'soak_complete') {
                Test-DeviceSample $event.device $State $Errors
            }
            if ($event.event -eq $Spec.completion) {
                $complete = $event
            }
        }
    }
    if ($null -eq $complete) {
        $Errors.Add("未收到完成事件：$($Spec.completion)")
    }
    if ($Spec.name -eq 'discovery') {
        if ($null -ne $complete -and
            ($complete.devices -isnot [array] -or $complete.devices.Count -eq 0)) {
            $Errors.Add('未发现 USB 设备')
        }
        return
    }
    if (-not $hello) {
        $Errors.Add('未收到 agent_hello 事件')
    }
    if ($null -eq $complete) {
        return
    }
    foreach ($field in @('elapsedMs', 'pings')) {
        [long]$number = 0
        if ($null -eq $complete.PSObject.Properties[$field] -or
            [string]$complete.$field -notmatch '^\d+$' -or
            -not [long]::TryParse([string]$complete.$field, [ref]$number)) {
            $Errors.Add("完成事件缺少有效字段：$field")
        } else {
            $Case[$field] = $number
        }
    }
    if ($Spec.seconds -gt 0) {
        if ($Case.pings -le 5) {
            $Errors.Add('持续会话的 PING 数量必须大于 5')
        }
        if ([decimal]$Case.elapsedMs -lt ([decimal]$Spec.seconds * 1000)) {
            $Errors.Add('CLI 报告的持续会话时间不足')
        }
        if ([decimal]$WallElapsedMs -lt ([decimal]$Spec.seconds * 1000)) {
            $Errors.Add('CLI 进程实际运行时间不足')
        }
    } elseif ($Case.pings -lt 5) {
        $Errors.Add('探测的 PING 数量不足 5')
    }
}

function Invoke-CliCase {
    param($Case, $Spec, [hashtable]$State, [hashtable]$Run)

    $errors = New-Object 'System.Collections.Generic.List[string]'
    $process = $null
    $clock = [Diagnostics.Stopwatch]::StartNew()
    try {
        $process = Start-Process -FilePath $Run.cliPath -ArgumentList $Spec.arguments -PassThru -NoNewWindow `
            -RedirectStandardOutput $Case.stdoutLog -RedirectStandardError $Case.stderrLog
        $null = $process.Handle
        # WaitForExit accepts only Int32 milliseconds; long soaks use consecutive blocking waits.
        $deadlineMs = ([decimal]$Spec.seconds + 60) * 1000
        while ($true) {
            $remainingMs = $deadlineMs - [decimal]$clock.ElapsedMilliseconds
            if ($remainingMs -le 0) {
                if (-not $process.HasExited) {
                    $errors.Add('CLI 进程超过测试时限，已请求终止该进程树')
                    $killer = Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\taskkill.exe') `
                        -ArgumentList @('/PID', [string]$process.Id, '/T', '/F') -PassThru -NoNewWindow
                    try {
                        if (-not $killer.WaitForExit(10000)) {
                            throw '终止超时 CLI 进程树的命令未完成'
                        }
                        if (-not $process.WaitForExit(10000)) {
                            throw '超时 CLI 进程未退出'
                        }
                    } finally {
                        $killer.Dispose()
                    }
                }
                break
            }
            $waitMs = [int][Math]::Min([decimal][int]::MaxValue, [Math]::Ceiling($remainingMs))
            if ($process.WaitForExit($waitMs)) {
                break
            }
        }
        $clock.Stop()
        $Case.exitCode = $process.ExitCode
        if ($Case.exitCode -ne 0) {
            $errors.Add("CLI 退出码：$($Case.exitCode)")
        }
        Read-CaseLogs $Case $Spec $State $errors $clock.ElapsedMilliseconds
    } catch {
        $Run.runnerError = $true
        $errors.Add("运行器错误：$($_.Exception.Message)")
    } finally {
        $Case.wallElapsedMs = $clock.ElapsedMilliseconds
        if ($null -ne $process) {
            $process.Dispose()
        }
    }
    $Case.error = $errors -join '; '
    $Case.passed = ($errors.Count -eq 0)
}

$specs = @(
    @{ name = 'discovery'; title = 'USB 设备发现'; arguments = @('--list'); completion = 'usb_devices'; seconds = 0 },
    @{ name = 'probe_1'; title = '首次协议探测'; arguments = @('--probe', '--backend', $Backend); completion = 'probe_complete'; seconds = 0 },
    @{ name = 'burst'; title = '短时密集通信'; arguments = @('--soak-seconds', '3', '--interval-ms', '1', '--backend', $Backend); completion = 'soak_complete'; seconds = 3 },
    @{ name = 'probe_2'; title = '第二次协议探测'; arguments = @('--probe', '--backend', $Backend); completion = 'probe_complete'; seconds = 0 },
    @{ name = 'probe_3'; title = '第三次协议探测'; arguments = @('--probe', '--backend', $Backend); completion = 'probe_complete'; seconds = 0 },
    @{ name = 'stability'; title = '持续通信'; arguments = @('--soak-seconds', [string]$SoakSeconds, '--interval-ms', '1000', '--backend', $Backend); completion = 'soak_complete'; seconds = $SoakSeconds },
    @{ name = 'probe_after_soak'; title = '持续通信后协议探测'; arguments = @('--probe', '--backend', $Backend); completion = 'probe_complete'; seconds = 0 }
)
$summary = [ordered]@{
    schemaVersion = 1
    backend = $Backend
    cliPath = $CliPath
    requestedSoakSeconds = $SoakSeconds
    testKind = $(if ($SoakSeconds -lt 1800) { 'short_smoke' } else { 'stability_acceptance' })
    passed = $false
    stabilityAccepted = $false
    startedAt = [DateTime]::UtcNow.ToString('o')
    finishedAt = $null
    runDirectory = $null
    runnerError = $null
    baseline = [ordered]@{ device = $null; cliSha256 = $null; runnerSha256 = $null }
    cases = @()
}
$run = @{ cliPath = $CliPath; runnerError = $false }
$state = @{ identity = $null; lastDevice = $null }
$exitCode = 2
$previousExecutionState = [uint32]0
$previousLoggingRules = [Environment]::GetEnvironmentVariable('QT_LOGGING_RULES', 'Process')
$previousStderrLogging = [Environment]::GetEnvironmentVariable('QT_FORCE_STDERR_LOGGING', 'Process')
$runDirectory = $null

Write-Host '准备：连接计算器，在计算器上启动一次 nRemoteII Agent，并保持前台运行；测试期间不要退出 Agent 或插拔 USB。'
if ($Backend -eq 'usb') {
    Write-Host 'USB 后端需要独占设备：先断开其他宿主会话并关闭 TI 软件。运行器保持现有驱动。'
} else {
    Write-Host 'NavNet 后端需要已安装的 TI 学生软件与 NavNet 桥接组件。'
}
if ($SoakSeconds -lt 1800) {
    Write-Host "本次为 $SoakSeconds 秒短测；30 分钟稳定性验收保持待通过。"
} else {
    Write-Host "本次持续阶段 $SoakSeconds 秒；只有全部七项通过才计入至少 30 分钟的稳定性验收。"
}

try {
    $baseDirectory = [IO.Path]::GetFullPath($OutputDirectory)
    $runDirectory = Join-Path $baseDirectory ((Get-Date -Format 'yyyyMMdd-HHmmss-fffffff') + "-$PID")
    $null = New-Item -ItemType Directory -Path $runDirectory
    $summary.runDirectory = $runDirectory
    foreach ($spec in $specs) {
        $summary.cases += [ordered]@{
            name = $spec.name
            passed = $false
            error = '未运行'
            exitCode = $null
            elapsedMs = 0L
            pings = 0L
            stdoutLog = (Join-Path $runDirectory ($spec.name + '.stdout.log'))
            stderrLog = (Join-Path $runDirectory ($spec.name + '.stderr.log'))
            wallElapsedMs = 0L
        }
    }
    if ($Backend -ne 'usb' -and $Backend -ne 'navnet') {
        throw 'Backend 必须是 usb 或 navnet'
    }
    if ($SoakSeconds -le 0 -or [decimal]$SoakSeconds * 1000 -gt [decimal][long]::MaxValue) {
        throw 'SoakSeconds 必须为正数，且毫秒数可由 CLI 的 64 位整数表示'
    }
    if ([string]::IsNullOrEmpty($CliPath)) {
        $CliPath = Join-Path $PSScriptRoot 'bin\nRemoteII-cli.exe'
    }
    $cliFile = Get-Item -LiteralPath $CliPath
    if ($cliFile.PSIsContainer) {
        throw 'CliPath 必须指向 nRemoteII CLI 可执行文件'
    }
    $run.cliPath = $cliFile.FullName
    $summary.cliPath = $cliFile.FullName
    $hash = [Security.Cryptography.SHA256]::Create()
    try {
        $paths = @{ cliSha256 = $cliFile.FullName; runnerSha256 = $PSCommandPath }
        foreach ($entry in $paths.GetEnumerator()) {
            $stream = [IO.File]::OpenRead($entry.Value)
            try {
                $summary.baseline[$entry.Key] = [BitConverter]::ToString($hash.ComputeHash($stream)).Replace('-', '')
            } finally {
                $stream.Dispose()
            }
        }
    } finally {
        $hash.Dispose()
    }

    if ($null -eq ('CxIITests.Power' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace CxIITests {
    public static class Power {
        [DllImport("kernel32.dll", SetLastError = true)]
        public static extern uint SetThreadExecutionState(uint flags);
    }
}
'@
    }
    $previousExecutionState = [CxIITests.Power]::SetThreadExecutionState([uint32]2147483649)
    if ($previousExecutionState -eq 0) {
        throw "无法保持测试期间系统唤醒：$([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    $rules = 'nremote.usb.debug=true'
    if (-not [string]::IsNullOrEmpty($previousLoggingRules)) {
        $rules = $previousLoggingRules + "`n" + $rules
    }
    [Environment]::SetEnvironmentVariable('QT_LOGGING_RULES', $rules, 'Process')
    [Environment]::SetEnvironmentVariable('QT_FORCE_STDERR_LOGGING', '1', 'Process')

    for ($i = 0; $i -lt $specs.Count; ++$i) {
        $spec = $specs[$i]
        $case = $summary.cases[$i]
        Write-Host ("[{0}/7] {1}……" -f ($i + 1), $spec.title)
        Invoke-CliCase $case $spec $state $run
        if ($case.passed) {
            Write-Host ("[{0}/7] 通过：{1}" -f ($i + 1), $spec.title)
        } else {
            Write-Host ("[{0}/7] 失败：{1}；{2}" -f ($i + 1), $spec.title, $case.error)
        }
    }
    $summary.baseline.device = $state.identity
    $summary.passed = (-not $run.runnerError -and @($summary.cases | Where-Object { -not $_.passed }).Count -eq 0)
    $summary.stabilityAccepted = ($summary.passed -and $SoakSeconds -ge 1800)
    if ($run.runnerError) {
        $summary.runnerError = '一个或多个测试遇到运行器错误，详情见各项 error'
        $exitCode = 2
    } elseif ($summary.passed) {
        $exitCode = 0
    } else {
        $exitCode = 1
    }
} catch {
    $summary.runnerError = $_.Exception.Message
    Write-Host "运行器错误：$($summary.runnerError)"
    $exitCode = 2
} finally {
    [Environment]::SetEnvironmentVariable('QT_LOGGING_RULES', $previousLoggingRules, 'Process')
    [Environment]::SetEnvironmentVariable('QT_FORCE_STDERR_LOGGING', $previousStderrLogging, 'Process')
    if ($previousExecutionState -ne 0) {
        $restored = [CxIITests.Power]::SetThreadExecutionState($previousExecutionState)
        if ($restored -eq 0) {
            $summary.runnerError = '无法恢复线程原有的系统唤醒状态'
            $summary.passed = $false
            $summary.stabilityAccepted = $false
            $exitCode = 2
        }
    }
    $summary.finishedAt = [DateTime]::UtcNow.ToString('o')
    if ($null -ne $runDirectory -and [IO.Directory]::Exists($runDirectory)) {
        try {
            $jsonPath = Join-Path $runDirectory 'summary.json'
            $textPath = Join-Path $runDirectory 'summary.txt'
            $summary | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $jsonPath -Encoding UTF8
            $lines = New-Object 'System.Collections.Generic.List[string]'
            $lines.Add('nRemoteII CX II 批量测试报告')
            $lines.Add("后端：$Backend")
            $lines.Add("CLI：$($summary.cliPath)")
            $lines.Add("持续阶段请求时长：$SoakSeconds 秒")
            $lines.Add("全部通过：$($summary.passed)")
            $lines.Add("至少 30 分钟稳定性验收通过：$($summary.stabilityAccepted)")
            if ($SoakSeconds -lt 1800) {
                $lines.Add('本次为短测；30 分钟稳定性验收保持待通过。')
            }
            if ($null -ne $summary.runnerError) {
                $lines.Add("运行器错误：$($summary.runnerError)")
            }
            foreach ($case in $summary.cases) {
                $result = '失败'
                if ($case.passed) { $result = '通过' }
                $lines.Add(("{0}：{1}；退出码={2}；CLI耗时={3}ms；进程耗时={4}ms；PING={5}" -f
                    $case.name, $result, $case.exitCode, $case.elapsedMs, $case.wallElapsedMs, $case.pings))
                if ($case.error) { $lines.Add("  $($case.error)") }
                $lines.Add("  stdout：$($case.stdoutLog)")
                $lines.Add("  stderr：$($case.stderrLog)")
            }
            $lines | Set-Content -LiteralPath $textPath -Encoding UTF8
            Write-Host "测试结束：全部通过=$($summary.passed)；至少 30 分钟稳定性验收通过=$($summary.stabilityAccepted)"
            Write-Host "报告：$textPath"
            Write-Host "JSON：$jsonPath"
        } catch {
            Write-Host "写入测试报告失败：$($_.Exception.Message)"
            $exitCode = 2
        }
    }
}
exit $exitCode
