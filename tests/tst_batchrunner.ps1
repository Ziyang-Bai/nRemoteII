# SPDX-License-Identifier: GPL-3.0-only
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Runner,
    [Parameter(Mandatory = $true)][string]$CliPath,
    [Parameter(Mandatory = $true)][string]$PowerShell
)

Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'

function Assert-True {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) {
        throw $Message
    }
}

$Runner = (Resolve-Path -LiteralPath $Runner).Path
$CliPath = (Resolve-Path -LiteralPath $CliPath).Path
$PowerShell = (Resolve-Path -LiteralPath $PowerShell).Path
$oldState = [Environment]::GetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_STATE', 'Process')
$oldMode = [Environment]::GetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_MODE', 'Process')
$root = Join-Path ([IO.Path]::GetTempPath()) ('nRemoteII batch tests ' + [Guid]::NewGuid().ToString('N'))
$names = @('discovery', 'probe_1', 'burst', 'probe_2', 'probe_3', 'stability', 'probe_after_soak')
$modes = @('success', 'default_cli_path', 'nonzero_exit', 'missing_completion', 'error_event', 'short_duration')

try {
    $null = New-Item -ItemType Directory -Path $root
    foreach ($mode in $modes) {
        $state = Join-Path $root ($mode + ' state.txt')
        $outputBase = Join-Path $root ($mode + ' output with spaces')
        [Environment]::SetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_STATE', $state, 'Process')
        $shouldPass = ($mode -eq 'success' -or $mode -eq 'default_cli_path')
        $fixtureMode = if ($mode -eq 'default_cli_path') { 'success' } else { $mode }
        [Environment]::SetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_MODE', $fixtureMode, 'Process')
        $invokedRunner = $Runner
        $expectedCliPath = $CliPath
        if ($mode -eq 'default_cli_path') {
            $layout = Join-Path $root 'default CLI layout'
            $null = New-Item -ItemType Directory -Path (Join-Path $layout 'bin')
            $invokedRunner = Join-Path $layout 'Run-CxIITests.ps1'
            $expectedCliPath = Join-Path $layout 'bin\nRemoteII-cli.exe'
            Copy-Item -LiteralPath $Runner -Destination $invokedRunner
            Copy-Item -LiteralPath $CliPath -Destination $expectedCliPath
        }
        $runnerArgs = @('-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
            '-File', $invokedRunner, '-Backend', 'usb', '-SoakSeconds', '1', '-OutputDirectory', $outputBase)
        if ($mode -ne 'default_cli_path') {
            $runnerArgs += @('-CliPath', $CliPath)
        }
        $runnerOutput = & $PowerShell @runnerArgs 2>&1
        $runnerExit = $LASTEXITCODE
        $expectedExit = if ($shouldPass) { 0 } else { 1 }
        Assert-True ($runnerExit -eq $expectedExit) "$mode returned $runnerExit instead of ${expectedExit}: $runnerOutput"
        Assert-True ((Get-Content -LiteralPath $state -Raw).Trim() -eq '7') "$mode did not run exactly seven CLI processes"
        $runDirs = @(Get-ChildItem -LiteralPath $outputBase -Directory)
        Assert-True ($runDirs.Count -eq 1) "$mode did not create one isolated result directory"
        $summaryPath = Join-Path $runDirs[0].FullName 'summary.json'
        $summary = Get-Content -LiteralPath $summaryPath -Raw | ConvertFrom-Json
        Assert-True ($summary.schemaVersion -eq 1) "$mode has an unsupported summary schema"
        Assert-True ($summary.backend -eq 'usb') "$mode reported the wrong backend"
        Assert-True ($summary.cliPath -eq $expectedCliPath) "$mode reported the wrong CLI"
        Assert-True ($summary.requestedSoakSeconds -eq 1) "$mode reported the wrong selected duration"
        Assert-True ($summary.passed -is [bool]) "$mode did not report a boolean pass result"
        Assert-True ($summary.passed -eq $shouldPass) "$mode reported a false overall result"
        Assert-True (($summary.stabilityAccepted -is [bool]) -and -not $summary.stabilityAccepted) "$mode accepted a one-second smoke as stability acceptance"
        Assert-True (Test-Path -LiteralPath (Join-Path $runDirs[0].FullName 'summary.txt') -PathType Leaf) "$mode omitted the text report"
        $cases = @($summary.cases)
        Assert-True ($cases.Count -eq $names.Count) "$mode did not retain all seven case results"
        $failedIndex = if ($shouldPass) { -1 } elseif ($mode -eq 'short_duration') { 5 } else { 3 }
        for ($i = 0; $i -lt $names.Count; ++$i) {
            $case = $cases[$i]
            $label = "$mode/$($names[$i])"
            Assert-True ($case.name -eq $names[$i]) "$label is missing or out of order"
            Assert-True ($case.passed -is [bool]) "$label did not report a boolean pass result"
            Assert-True ($case.passed -eq ($i -ne $failedIndex)) "$label reported the wrong pass result"
            if ($i -eq $failedIndex) {
                Assert-True (-not [string]::IsNullOrWhiteSpace([string]$case.error)) "$label omitted its failure reason"
            }
            $expectedCliExit = if ($mode -eq 'nonzero_exit' -and $i -eq 3) { 7 } else { 0 }
            Assert-True ($case.exitCode -eq $expectedCliExit) "$label lost the actual process exit code"
            foreach ($property in @('stdoutLog', 'stderrLog')) {
                $log = [string]$case.$property
                Assert-True (-not [string]::IsNullOrWhiteSpace($log)) "$label omitted $property"
                if (-not [IO.Path]::IsPathRooted($log)) {
                    $log = Join-Path $runDirs[0].FullName $log
                }
                Assert-True (Test-Path -LiteralPath $log -PathType Leaf) "$label did not preserve $property"
                $text = Get-Content -LiteralPath $log -Raw
                $diagnostic = if ($property -eq 'stdoutLog') { 'fixture diagnostic' } else { 'fixture stderr diagnostic' }
                Assert-True ($text.Contains($diagnostic)) "$label did not preserve raw $property diagnostics"
            }
            if ($i -ne 0 -and $i -ne $failedIndex) {
                $minimumPings = if ($i -eq 2 -or $i -eq 5) { 6 } else { 5 }
                Assert-True ($case.pings -ge $minimumPings) "$label lost the completed PING count"
            }
        }
        Write-Output "$mode passed"
    }
}
finally {
    [Environment]::SetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_STATE', $oldState, 'Process')
    [Environment]::SetEnvironmentVariable('NREMOTE_BATCH_FIXTURE_MODE', $oldMode, 'Process')
    if (Test-Path -LiteralPath $root) {
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
