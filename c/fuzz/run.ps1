param(
    [ValidateRange(1, 2147483647)]
    [int]$Runs = 100000,
    [uint32]$Seed = 1,
    [string]$InputFile,
    [string]$LlvmBin
)

$ErrorActionPreference = 'Stop'
$cDirectory = Split-Path -Parent $PSScriptRoot
$repoDirectory = Split-Path -Parent $cDirectory
$workspace = Split-Path -Parent $repoDirectory
if (!$LlvmBin) {
    $LlvmBin = Join-Path $workspace '.tools\llvm-mingw-20261104-ucrt-x86_64\bin'
}
$llvm = (Resolve-Path -LiteralPath $LlvmBin).Path
$clang = Join-Path $llvm 'clang.exe'
$clangxx = Join-Path $llvm 'clang++.exe'
$resource = & $clang --print-resource-dir
if ($LASTEXITCODE -ne 0) { throw 'Failed to locate Clang resource directory.' }
$fuzzerRuntime = Join-Path $resource 'lib\windows\libclang_rt.fuzzer-x86_64.a'
if (!(Test-Path -LiteralPath $fuzzerRuntime)) {
    throw "Missing libFuzzer runtime at $fuzzerRuntime"
}
if ($InputFile) {
    $InputFile = (Resolve-Path -LiteralPath $InputFile).Path
}

$runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$runDirectory = Join-Path $workspace ".tools\paxos-fuzz\$runId"
$workCorpus = Join-Path $runDirectory 'corpus'
$artifactDirectory = Join-Path $runDirectory 'artifacts'
New-Item -ItemType Directory -Path $workCorpus, $artifactDirectory -Force | Out-Null
Write-Output "Run directory: $runDirectory"

$previousPath = $env:Path
$previousAsan = $env:ASAN_OPTIONS
$previousUbsan = $env:UBSAN_OPTIONS
$env:Path = "$llvm;$env:Path"
$env:ASAN_OPTIONS = 'halt_on_error=1'
$env:UBSAN_OPTIONS = 'halt_on_error=1:print_stacktrace=1'
try {
    $sanitizerFlags = @('-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                        '-fno-omit-frame-pointer', '-O1', '-g')
    if (!$InputFile) {
        & (Join-Path $cDirectory 'tests\compare.ps1') -CC $clang -CFlags $sanitizerFlags |
            Tee-Object -FilePath (Join-Path $runDirectory 'scenarios.log')
    }

    # This GNU Windows driver does not accept -fsanitize=fuzzer. Compile with
    # Clang's libFuzzer coverage flags and link its runtime explicitly.
    $coverage = '-fsanitize-coverage=inline-8bit-counters,indirect-calls,trace-cmp,pc-table'
    $sources = @((Join-Path $cDirectory 'paxos.c'), (Join-Path $cDirectory 'hash.c'),
                 (Join-Path $PSScriptRoot 'schedule.c'), (Join-Path $PSScriptRoot 'fuzz.c'))
    $objects = foreach ($source in $sources) {
        $object = Join-Path $runDirectory (([IO.Path]::GetFileNameWithoutExtension($source)) + '.o')
        & $clang -std=c11 -Wall -Wextra -Werror -pedantic @sanitizerFlags $coverage -c $source -o $object
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $source" }
        $object
    }
    $executable = Join-Path $runDirectory 'paxos-fuzz.exe'
    # The LLVM-MinGW ASan DLL also provides the UBSan handlers.
    & $clangxx -fsanitize=address @objects $fuzzerRuntime -lpsapi -o $executable
    if ($LASTEXITCODE -ne 0) { throw 'Failed to link the instrumented fuzzer.' }

    $artifactPrefix = $artifactDirectory.Replace('\', '/') + '/'
    $options = "-artifact_prefix=`"$artifactPrefix`" -print_final_stats=1 -timeout=5 -rss_limit_mb=1024"
    if ($InputFile) {
        $arguments = "`"$InputFile`" $options"
    } else {
        $seedCorpus = Join-Path $PSScriptRoot 'corpus'
        $arguments = "`"$workCorpus`" `"$seedCorpus`" -max_len=128 -runs=$Runs -seed=$Seed $options"
    }
    $stdout = Join-Path $runDirectory 'stdout.log'
    $stderr = Join-Path $runDirectory 'fuzzer.log'
    $process = Start-Process -FilePath $executable -ArgumentList $arguments -WorkingDirectory $runDirectory `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr -WindowStyle Hidden -Wait -PassThru
    Get-Content -LiteralPath $stderr | Select-Object -Last 15
    if ($process.ExitCode -ne 0) {
        throw "libFuzzer exited with code $($process.ExitCode). See $stderr and $artifactDirectory"
    }
} finally {
    $env:Path = $previousPath
    $env:ASAN_OPTIONS = $previousAsan
    $env:UBSAN_OPTIONS = $previousUbsan
}
