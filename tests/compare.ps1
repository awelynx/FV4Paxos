param(
    [string]$Go,
    [string]$CC = 'gcc',
    [string[]]$CFlags = @(),
    [string[]]$CorpusPath,
    [string]$BatchPath,
    [string]$ScratchDirectory = $PSScriptRoot
)

$ErrorActionPreference = 'Stop'

function Write-CorpusBatch($Files, [string]$Destination) {
    $writer = [IO.File]::CreateText($Destination)
    $steps = 0
    try {
        # The fuzzer consumes at most 64 two-byte instructions per input.
        $buffer = [byte[]]::new(128)
        foreach ($file in $Files) {
            $inputStream = [IO.File]::OpenRead($file.FullName)
            try {
                $size = 0
                while ($size -lt $buffer.Length) {
                    $read = $inputStream.Read($buffer, $size, $buffer.Length - $size)
                    if ($read -eq 0) { break }
                    $size += $read
                }
            } finally {
                $inputStream.Dispose()
            }
            $steps += ($size - $size % 2) / 2
            if ($size -eq 0) {
                $writer.WriteLine()
            } else {
                $writer.WriteLine([BitConverter]::ToString($buffer, 0, $size).Replace('-', ''))
            }
        }
    } finally {
        $writer.Dispose()
    }
    return $steps
}

function Compare-CorpusTraces([string]$GoTrace, [string]$CTrace, $Files) {
    $expected = [IO.File]::OpenText($GoTrace)
    try {
        $actual = [IO.File]::OpenText($CTrace)
        try {
            $line = 0
            $steps = 0
            $cases = 0
            $inputIndex = -1
            $step = 'initial'
            $eventCounts = [int[]]::new(6)
            $branchCounts = [int[]]::new(2)
            while ($true) {
                $goLine = $expected.ReadLine()
                $cLine = $actual.ReadLine()
                if ($null -eq $goLine -and $null -eq $cLine) { break }
                ++$line
                if ($goLine -cmatch '^PAXOS_TRACE CASE (\d+) ') {
                    $inputIndex = [int]$Matches[1]
                    $step = 'initial'
                    ++$cases
                }
                if ($goLine -cmatch '^PAXOS_TRACE STEP (\d+) opcode=\d+ selector=\d+ kind=([0-5]) ') {
                    $step = $Matches[1]
                    ++$steps
                    ++$eventCounts[[int]$Matches[2]]
                }
                if ($goLine -cmatch '^PAXOS_TRACE SUCCESSORS 2/false chosen=([01])$') {
                    ++$branchCounts[[int]$Matches[1]]
                }
                if (![string]::Equals($goLine, $cLine, [StringComparison]::Ordinal)) {
                    $inputFile = if ($inputIndex -ge 0 -and $inputIndex -lt $Files.Count) {
                        $Files[$inputIndex].FullName
                    } else { '(unknown input)' }
                    if ($null -eq $goLine) { $goLine = '(end of trace)' }
                    if ($null -eq $cLine) { $cLine = '(end of trace)' }
                    throw "Trace differs for `"$inputFile`" at step $step, line $line.`nGo: $goLine`n C: $cLine"
                }
            }
            if ($cases -ne $Files.Count) {
                throw "Expected $($Files.Count) inputs, but the traces contain $cases."
            }
            return @{
                Cases = $cases; Steps = $steps; Lines = $line
                EventCounts = $eventCounts; BranchCounts = $branchCounts
            }
        } finally {
            $actual.Dispose()
        }
    } finally {
        $expected.Dispose()
    }
}

$clock = [Diagnostics.Stopwatch]::StartNew()
$corpusMode = $PSBoundParameters.ContainsKey('CorpusPath') -or $PSBoundParameters.ContainsKey('BatchPath')
if ($PSBoundParameters.ContainsKey('CorpusPath') -and $PSBoundParameters.ContainsKey('BatchPath')) {
    throw 'Use either CorpusPath or BatchPath.'
}
$repoDir = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $repoDir 'c1'
$workspaceDir = Split-Path -Parent $repoDir
$baseDir = Join-Path $repoDir 'go_original'
if (!$Go) {
    $portableGo = Join-Path $workspaceDir '.tools\go\bin\go.exe'
    if (Test-Path -LiteralPath $portableGo) {
        $Go = $portableGo
    } else {
        $Go = 'go'
    }
}

$runId = [guid]::NewGuid().ToString('N')
$scratch = Get-Item -LiteralPath $ScratchDirectory
if (!$scratch.PSIsContainer) { throw 'ScratchDirectory must be a directory.' }
$ScratchDirectory = $scratch.FullName
$overlayFile = Join-Path $ScratchDirectory ".trace-$runId.json"
$cExe = Join-Path $ScratchDirectory ".trace-$runId.exe"
$snapshotExe = Join-Path $ScratchDirectory ".snapshot-$runId.exe"
$oracleTarget = Join-Path $baseDir 'pkg\paxos\translation_trace_test.go'
$oracleSource = Join-Path $PSScriptRoot 'go_oracle_test.go'
$fixture = Join-Path $PSScriptRoot 'scenarios.txt'
$batchFile = Join-Path $ScratchDirectory ".trace-$runId-inputs.txt"
$goTrace = Join-Path $ScratchDirectory ".trace-$runId-go.txt"
$cTrace = Join-Path $ScratchDirectory ".trace-$runId-c.txt"
$oldFixture = $env:PAXOS_TRACE_FIXTURE
$oldCorpusTrace = $env:PAXOS_CORPUS_TRACE
$oldCache = $env:GOCACHE
try {
    $overlayFiles = @{ $oracleTarget = $oracleSource }
    $goTest = '^TestPaxos(TranslationTrace|SnapshotLifetime)$'
    $cSources = @(
        (Join-Path $sourceDir 'paxos.c')
        (Join-Path $sourceDir 'hash.c')
        (Join-Path $PSScriptRoot 'trace_format.c')
    )
    if ($corpusMode) {
        if ($PSBoundParameters.ContainsKey('BatchPath')) {
            $batch = Get-Item -LiteralPath $BatchPath
            if ($batch.PSIsContainer) { throw 'BatchPath must be a file.' }
            $lines = [IO.File]::ReadAllLines($batch.FullName)
            $expectedSteps = 0
            $inputs = @(
                for ($i = 0; $i -lt $lines.Length; ++$i) {
                    $line = $lines[$i]
                    if ($line.Length -gt 256 -or $line.Length % 2 -ne 0 -or $line -cmatch '[^0-9a-fA-F]') {
                        throw "Invalid hex input at $($batch.FullName):$($i + 1)."
                    }
                    $expectedSteps += [Math]::Floor($line.Length / 4)
                    [pscustomobject]@{ FullName = "$($batch.FullName):$($i + 1)" }
                }
            )
            [IO.File]::WriteAllLines($batchFile, $lines, [Text.Encoding]::ASCII)
        } else {
            $inputs = foreach ($path in $CorpusPath) {
                $entry = Get-Item -LiteralPath $path -Force
                if ($entry.PSIsContainer) {
                    Get-ChildItem -LiteralPath $entry.FullName -File
                } else {
                    $entry
                }
            }
            $inputs = @($inputs | Sort-Object -Property FullName -Unique)
            $expectedSteps = Write-CorpusBatch $inputs $batchFile
        }
        if ($inputs.Count -eq 0) { throw 'The selected corpus contains no files.' }
        $fixture = $batchFile
        $env:PAXOS_CORPUS_TRACE = $goTrace
        $corpusTarget = Join-Path $baseDir 'pkg\paxos\translation_corpus_test.go'
        $overlayFiles[$corpusTarget] = Join-Path $PSScriptRoot 'go_corpus_test.go'
        $goTest = '^TestPaxosCorpusTrace$'
        $cSources += (Join-Path $repoDir 'fuzzing\schedule.c'), (Join-Path $PSScriptRoot 'corpus.c')
    } else {
        $cSources += Join-Path $PSScriptRoot 'trace.c'
    }
    $overlay = @{ Replace = $overlayFiles } | ConvertTo-Json
    [IO.File]::WriteAllText($overlayFile, $overlay)
    $env:PAXOS_TRACE_FIXTURE = $fixture
    $portableCache = Join-Path $workspaceDir '.tools\go-cache'
    if (!$oldCache -and (Test-Path -LiteralPath $portableCache)) {
        $env:GOCACHE = $portableCache
    }

    Push-Location -LiteralPath $baseDir
    try {
        $goOutput = & $Go test -overlay $overlayFile ./pkg/paxos -run $goTest -count=1 -v
        if ($LASTEXITCODE -ne 0) { throw ($goOutput -join [Environment]::NewLine) }
    } finally {
        Pop-Location
    }
    & $CC -std=c11 -Wall -Wextra -Werror -pedantic @CFlags -I $sourceDir @cSources -o $cExe
    if ($LASTEXITCODE -ne 0) { throw "C compilation failed with exit code $LASTEXITCODE." }

    if ($corpusMode) {
        & $cExe $fixture $cTrace
        $replayExitCode = $LASTEXITCODE
        if (!(Test-Path -LiteralPath $cTrace)) {
            throw "C corpus replay produced no trace. Exit code $replayExitCode."
        }
        $result = Compare-CorpusTraces $goTrace $cTrace $inputs
        if ($replayExitCode -ne 0) { throw "C corpus replay failed with exit code $replayExitCode." }
        if ($result.Steps -ne $expectedSteps) {
            throw "Expected $expectedSteps corpus steps, but the traces contain $($result.Steps)."
        }
        $seconds = [Math]::Round($clock.Elapsed.TotalSeconds, 2)
        Write-Output "Go/C corpus traces match for $($result.Cases) inputs, $($result.Steps) steps and $($result.Lines) trace lines ($seconds s)."
        $counts = $result.EventCounts
        $branches = $result.BranchCounts
        Write-Output "Events: deliver=$($counts[0]), duplicate=$($counts[1]), drop=$($counts[2]), timeout=$($counts[3]), propose-v1=$($counts[4]), propose-v2=$($counts[5])."
        Write-Output "Two-successor choices: first=$($branches[0]), second=$($branches[1])."
        return
    }

    $expected = @($goOutput | Where-Object { $_.StartsWith('PAXOS_TRACE ') })
    if ($expected.Count -eq 0) { throw 'Go produced an empty trace.' }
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

    & $CC -std=c11 -Wall -Wextra -Werror -pedantic @CFlags -I $sourceDir `
        (Join-Path $sourceDir 'paxos.c') (Join-Path $PSScriptRoot 'snapshot.c') -o $snapshotExe
    if ($LASTEXITCODE -ne 0) { throw "Snapshot regression compilation failed with exit code $LASTEXITCODE." }
    & $snapshotExe
    if ($LASTEXITCODE -ne 0) { throw "Snapshot regressions failed with exit code $LASTEXITCODE." }
} finally {
    $env:PAXOS_TRACE_FIXTURE = $oldFixture
    $env:PAXOS_CORPUS_TRACE = $oldCorpusTrace
    $env:GOCACHE = $oldCache
    Remove-Item -LiteralPath $overlayFile,$cExe,$snapshotExe,$batchFile,$goTrace,$cTrace -ErrorAction SilentlyContinue
}
