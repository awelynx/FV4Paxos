[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Executable,
    [Parameter(Mandatory = $true)]
    [string[]]$Arguments,
    [Parameter(Mandatory = $true)]
    [string]$Stdout,
    [Parameter(Mandatory = $true)]
    [string]$Stderr,
    [int]$TimeoutSeconds = 300,
    [double]$MemoryLimitGB = 4
)

$ErrorActionPreference = "Stop"
$mutex = [Threading.Mutex]::new($false, "Local\FV4PaxosPartBHeavyRun")
$locked = $false
$process = $null

try {
    $locked = $mutex.WaitOne()
    if (-not $locked) {
        throw "Could not acquire the heavy-run lock"
    }

    $stdoutPath = [IO.Path]::GetFullPath($Stdout)
    $stderrPath = [IO.Path]::GetFullPath($Stderr)
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $stdoutPath) | Out-Null
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $stderrPath) | Out-Null

    $process = Start-Process -FilePath $Executable -ArgumentList $Arguments `
        -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath `
        -WindowStyle Hidden -PassThru

    $watch = [Diagnostics.Stopwatch]::StartNew()
    $peak = 0L
    $verdict = "FINISHED"
    while (-not $process.WaitForExit(200)) {
        $process.Refresh()
        $peak = [Math]::Max($peak, $process.WorkingSet64)
        if ($process.WorkingSet64 -gt ($MemoryLimitGB * 1GB)) {
            $verdict = "MEMORY-LIMIT"
            if (-not $process.HasExited) { $process.Kill($true) }
            break
        }
        if ($watch.Elapsed.TotalSeconds -gt $TimeoutSeconds) {
            $verdict = "TIME-LIMIT"
            if (-not $process.HasExited) { $process.Kill($true) }
            break
        }
    }
    if (-not $process.WaitForExit(5000)) {
        throw "CBMC process did not exit after cancellation"
    }
    $process.Refresh()
    $peak = [Math]::Max($peak, $process.PeakWorkingSet64)

    [pscustomobject]@{
        verdict = $verdict
        exit = if ($verdict -eq "MEMORY-LIMIT") { 137 } elseif ($verdict -eq "TIME-LIMIT") { 124 } else { $process.ExitCode }
        wall_s = [Math]::Round($watch.Elapsed.TotalSeconds, 2)
        peak_rss_mb = [Math]::Round($peak / 1MB, 1)
    }
}
finally {
    if ($process -and -not $process.HasExited) {
        $process.Kill($true)
    }
    if ($locked) {
        $mutex.ReleaseMutex()
    }
    $mutex.Dispose()
}
