param(
    [string]$Go,
    [string]$CC = 'gcc',
    [string[]]$CFlags = @()
)

$ErrorActionPreference = 'Stop'
$sourceDir = Split-Path -Parent $PSScriptRoot
$repoDir = Split-Path -Parent $sourceDir
$workspaceDir = Split-Path -Parent $repoDir
$baseDir = Join-Path $repoDir 'base'
if (!$Go) {
    $portableGo = Join-Path $workspaceDir '.tools\go\bin\go.exe'
    if (Test-Path -LiteralPath $portableGo) {
        $Go = $portableGo
    } else {
        $Go = 'go'
    }
}

$runId = [guid]::NewGuid().ToString('N')
$overlayFile = Join-Path $PSScriptRoot ".trace-$runId.json"
$cExe = Join-Path $PSScriptRoot ".trace-$runId.exe"
$oracleTarget = Join-Path $baseDir 'pkg\paxos\translation_trace_test.go'
$oracleSource = Join-Path $PSScriptRoot 'go_oracle_test.go'
$fixture = Join-Path $PSScriptRoot 'scenarios.txt'
$oldFixture = $env:PAXOS_TRACE_FIXTURE
$oldCache = $env:GOCACHE
try {
    $overlay = @{ Replace = @{ $oracleTarget = $oracleSource } } | ConvertTo-Json
    [IO.File]::WriteAllText($overlayFile, $overlay)
    $env:PAXOS_TRACE_FIXTURE = $fixture
    $portableCache = Join-Path $workspaceDir '.tools\go-cache'
    if (!$oldCache -and (Test-Path -LiteralPath $portableCache)) {
        $env:GOCACHE = $portableCache
    }

    Push-Location -LiteralPath $baseDir
    try {
        $goOutput = & $Go test -overlay $overlayFile ./pkg/paxos -run '^TestPaxosTranslationTrace$' -count=1 -v
        if ($LASTEXITCODE -ne 0) { throw ($goOutput -join [Environment]::NewLine) }
    } finally {
        Pop-Location
    }
    $expected = @($goOutput | Where-Object { $_.StartsWith('PAXOS_TRACE ') })
    if ($expected.Count -eq 0) { throw 'Go produced an empty trace.' }

    & $CC -std=c11 -Wall -Wextra -Werror -pedantic @CFlags -I $sourceDir `
        (Join-Path $sourceDir 'paxos.c') (Join-Path $sourceDir 'hash.c') `
        (Join-Path $PSScriptRoot 'trace.c') -o $cExe
    if ($LASTEXITCODE -ne 0) { throw "C compilation failed with exit code $LASTEXITCODE." }

    $actual = @(& $cExe $fixture)
    if ($LASTEXITCODE -ne 0) { throw "C replay failed with exit code $LASTEXITCODE." }
    $common = [Math]::Min($expected.Count, $actual.Count)
    for ($i = 0; $i -lt $common; ++$i) {
        if (![string]::Equals($expected[$i], $actual[$i], [StringComparison]::Ordinal)) {
            $line = $i + 1
            throw "Trace differs at line $line.`nGo: $($expected[$i])`n C: $($actual[$i])"
        }
    }
    if ($expected.Count -ne $actual.Count) {
        throw "Trace length differs. Go has $($expected.Count) lines and C has $($actual.Count)."
    }
    $steps = @($expected | Where-Object { $_.StartsWith('PAXOS_TRACE STEP ') })
    $cases = @($expected | Where-Object { $_.StartsWith('PAXOS_TRACE CASE ') })
    Write-Output "Go/C traces match for $($cases.Count) scenarios, $($steps.Count) steps and $($expected.Count) trace lines."
} finally {
    $env:PAXOS_TRACE_FIXTURE = $oldFixture
    $env:GOCACHE = $oldCache
    Remove-Item -LiteralPath $overlayFile,$cExe -ErrorAction SilentlyContinue
}
