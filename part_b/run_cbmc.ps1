[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$CBMC,
    [Parameter(Mandatory = $true)]
    [string]$GCCBin,
    [ValidateSet("smoke", "contracts", "mutants", "bounded", "split-k2", "alloc-failure", "post-decision")]
    [string[]]$Groups = @("smoke", "contracts", "mutants", "bounded"),
    [string]$OutDir = "runs/part-b/cbmc",
    [ValidateRange(1, 600)]
    [int]$TimeoutSeconds = 120,
    [ValidateRange(0.1, 8)]
    [double]$MemoryLimitGB = 4
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
if (-not (Test-Path -LiteralPath $CBMC -PathType Leaf)) {
    throw "CBMC not found: $CBMC"
}
if (-not (Test-Path -LiteralPath (Join-Path $GCCBin "gcc.exe") -PathType Leaf)) {
    throw "gcc.exe not found in: $GCCBin"
}
$env:PATH = ([IO.Path]::GetFullPath($GCCBin)) + ";" + $env:PATH

$out = Join-Path $repo $OutDir
New-Item -ItemType Directory -Force -Path $out | Out-Null
(& $CBMC --version 2>&1) | Set-Content -LiteralPath (Join-Path $out "cbmc-version.txt") -Encoding utf8

$checks = @(
    "--gcc", "-I", "part_b/cbmc_include",
    "--bounds-check", "--pointer-check", "--pointer-primitive-check",
    "--pointer-overflow-check", "--signed-overflow-check", "--div-by-zero-check",
    "--undefined-shift-check", "--memory-leak-check", "--memory-cleanup-check",
    "--unwinding-assertions", "--drop-unused-functions", "--verbosity", "8"
)
$noFail = @("--no-malloc-may-fail")
$mayFail = @("--malloc-may-fail", "--malloc-fail-null")
$unwind = @("--unwind", "4")

$runs = @()
function Add-Run([string]$Name, [string]$Group, [string]$Expected, [string[]]$RunArguments) {
    $script:runs += [pscustomobject]@{
        Name = $Name
        Group = $Group
        Expected = $Expected
        RunArguments = $RunArguments
    }
}

Add-Run "smoke-pass" "smoke" "PASS" @("--gcc", "verify/cbmc/r20_smoke.c")
Add-Run "smoke-fail" "smoke" "FAIL" @("--gcc", "-DSMOKE_FAIL", "verify/cbmc/r20_smoke.c", "--trace")

Add-Run "prepare-baseline" "contracts" "PASS" (@("-DR21_NO_ALLOC_FAIL", "-I", "c1", "verify/cbmc/r21_prepare.c", "c1/paxos.c") + $checks + $noFail)
Add-Run "accept-baseline" "contracts" "PASS" (@("-DCONTRACT_NO_ALLOC_FAIL", "-I", "c1", "verify/cbmc/r23a_accept.c", "c1/paxos.c") + $checks + $noFail + $unwind)
Add-Run "decide-baseline" "contracts" "PASS" (@("-DCONTRACT_NO_ALLOC_FAIL", "-I", "c1", "verify/cbmc/r23b_decide.c", "c1/paxos.c") + $checks + $noFail + $unwind)
Add-Run "reply-baseline" "contracts" "PASS" (@("-DCONTRACT_NO_ALLOC_FAIL", "-DR24_INVARIANTS", "-DR24_NARRATIVE", "-I", "c1", "verify/cbmc/r24_reply.c", "c1/paxos.c") + $checks + $noFail + $unwind)
Add-Run "propose-baseline" "contracts" "PASS" (@("-DCONTRACT_NO_ALLOC_FAIL", "-I", "c1", "verify/cbmc/r25_propose.c", "c1/paxos.c") + $checks + $noFail + $unwind)

Add-Run "prepare-alloc-failure" "alloc-failure" "PASS" (@("-I", "c1", "verify/cbmc/r21_prepare.c", "c1/paxos.c") + $checks + $mayFail)
Add-Run "accept-alloc-failure" "alloc-failure" "PASS" (@("-I", "c1", "verify/cbmc/r23a_accept.c", "c1/paxos.c") + $checks + $mayFail + $unwind)
Add-Run "decide-alloc-failure" "alloc-failure" "PASS" (@("-I", "c1", "verify/cbmc/r23b_decide.c", "c1/paxos.c") + $checks + $mayFail + $unwind)
Add-Run "reply-alloc-failure" "alloc-failure" "PASS" (@("-DR24_INVARIANTS", "-DR24_NARRATIVE", "-I", "c1", "verify/cbmc/r24_reply.c", "c1/paxos.c") + $checks + $mayFail + $unwind)
Add-Run "propose-alloc-failure" "alloc-failure" "PASS" (@("-I", "c1", "verify/cbmc/r25_propose.c", "c1/paxos.c") + $checks + $mayFail + $unwind)
Add-Run "reply-without-counter-invariants" "alloc-failure" "FAIL" (@("-DR24_NARRATIVE", "-I", "c1", "verify/cbmc/r24_reply.c", "c1/paxos.c") + $checks + $mayFail + $unwind + @("--trace", "--compact-trace"))

Add-Run "prepare-k4-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r21_prepare.c", "verify/cbmc/mutants/k4_paxos.c") + $checks + $mayFail)
Add-Run "accept-strict-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r23a_accept.c", "verify/cbmc/mutants/m23a_strict.c") + $checks + $mayFail + $unwind)
Add-Run "decide-no-va-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r23b_decide.c", "verify/cbmc/mutants/m23b_no_va.c") + $checks + $mayFail + $unwind)
Add-Run "reply-majority-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r24_reply.c", "verify/cbmc/mutants/m24_majority.c") + $checks + $mayFail + $unwind)
Add-Run "reply-no-dedupe-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r24_reply.c", "verify/cbmc/mutants/m24_no_dedupe.c") + $checks + $mayFail + $unwind)
Add-Run "propose-ballot-mutant" "mutants" "FAIL" (@("-I", "c1", "verify/cbmc/r25_propose.c", "verify/cbmc/mutants/m25_same_n.c") + $checks + $mayFail + $unwind)

function Bounded-Args([int]$K, [string]$Target, [int]$Prefix = 0) {
    $pool = 3 * $K + 1
    $harness = [Math]::Max(7, 3 * $K + 1)
    $unwindSet = "paxos_schedule_decode.0:$pool,paxos_schedule_decode.1:$pool,paxos_schedule_consistent.2:$pool,main.0:$($K + 1)"
    $driver = "verify/cbmc/r22_schedule.c"
    $split = 1
    if ($Prefix -ge 12) {
        $driver = "part_b/monitor_schedule.c"
        if ($Prefix -eq $K) { $split = 0 }
    }
    if ($split -eq 1) {
        $unwindSet += ",r22_step.0:$harness,r22_step.1:$harness,r22_step.2:$harness"
    }
    return @(
        "-DR22_STEPS=$K", "-DR22_SPLIT=$split", "-DR22_SCHEDULE_STEPS=$K",
        "-DR22_PREFIX_LEN=$Prefix", "-I", $Target, "-I", "verify/cbmc/sched_small",
        $driver, "verify/cbmc/sched_small/schedule.c", "$Target/paxos.c"
    ) + $checks + $noFail + @(
        "--object-bits", "16", "--unwind", "4", "--unwindset", $unwindSet,
        "--slice-formula", "--symex-cache-dereferences"
    )
}
foreach ($target in @("c0", "c1")) {
    Add-Run "$target-bounded-k1" "bounded" "PASS" (Bounded-Args 1 $target)
    Add-Run "$target-decision-replay" "bounded" "PASS" (Bounded-Args 12 $target 12)
}
foreach ($target in @("c0", "c1")) {
    Add-Run "$target-bounded-k2" "bounded" "PASS" (Bounded-Args 2 $target)
}
Add-Run "c1-post-decision" "post-decision" "PASS" (Bounded-Args 13 "c1" 12)

Add-Run "first-event-partition" "split-k2" "PASS" (@(
    "-I", "c1", "-I", "verify/cbmc/sched_small", "-DR22_SCHEDULE_STEPS=1",
    "verify/cbmc/r22_first_cases.c", "verify/cbmc/sched_small/schedule.c", "c1/paxos.c"
) + $checks + $noFail + @("--object-bits", "16") + $unwind)
foreach ($target in @("c0", "c1")) {
    foreach ($opcode in 3..5) {
        foreach ($node in 0..2) {
            Add-Run "$target-k2-op$opcode-node$node" "split-k2" "PASS" (
                (Bounded-Args 2 $target 1) + @("-DR22_P0_OP=$opcode", "-DR22_P0_SEL=$node")
            )
        }
    }
}

$summary = @()
foreach ($run in $runs | Where-Object { $Groups -contains $_.Group }) {
    $stdout = Join-Path $out ($run.Name + ".stdout.log")
    $stderr = Join-Path $out ($run.Name + ".stderr.log")
    $arguments = $run.RunArguments
    if ($run.Group -eq "mutants") { $arguments += @("--trace", "--compact-trace") }
    $command = @("cbmc") + $arguments
    $command -join " " | Set-Content -LiteralPath (Join-Path $out ($run.Name + ".cmd")) -Encoding utf8
    Write-Host ("Running {0}..." -f $run.Name)
    $cap = & (Join-Path $PSScriptRoot "run_capped.ps1") -Executable $CBMC -Arguments $arguments `
        -Stdout $stdout -Stderr $stderr -TimeoutSeconds $TimeoutSeconds -MemoryLimitGB $MemoryLimitGB

    $text = ((Get-Content -LiteralPath $stdout -Raw -ErrorAction SilentlyContinue) + "`n" +
             (Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue))
    $verdict = if ($cap.verdict -ne "FINISHED") {
        $cap.verdict
    } elseif ($cap.exit -eq 0 -and $text -match "(?m)^VERIFICATION SUCCESSFUL\r?$") {
        "PASS"
    } elseif ($cap.exit -eq 10 -and $text -match "(?m)^VERIFICATION FAILED\r?$") {
        "FAIL"
    } else {
        "ERROR"
    }
    $matchesExpected = $verdict -eq $run.Expected
    $summary += [pscustomobject]@{
        run = $run.Name
        group = $run.Group
        verdict = $verdict
        expected = $run.Expected
        matches_expected = $matchesExpected
        exit = $cap.exit
        wall_s = $cap.wall_s
        peak_rss_mb = $cap.peak_rss_mb
    }
    $summary | Export-Csv -LiteralPath (Join-Path $out "summary.tsv") -Delimiter "`t" -NoTypeInformation
    Write-Host ("  {0} expected={1} wall={2}s peak={3}MB" -f $verdict, $run.Expected, $cap.wall_s, $cap.peak_rss_mb)
}

if ($summary.matches_expected -contains $false) {
    throw "At least one CBMC result differed from its expectation; see $out"
}
