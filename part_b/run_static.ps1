[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Clang,
    [string]$OutDir = "runs/part-b/static"
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

if (-not (Test-Path -LiteralPath $Clang -PathType Leaf)) {
    throw "Clang not found: $Clang"
}

$out = Join-Path $repo $OutDir
New-Item -ItemType Directory -Force -Path $out | Out-Null

$targets = @(
    @{ Name = "c0-core"; Include = "c0"; Sources = @("c0/paxos.c", "c0/hash.c") },
    @{ Name = "c1-core"; Include = "c1"; Sources = @("c1/paxos.c", "c1/hash.c") },
    @{ Name = "c0-snapshot"; Include = "c0"; Sources = @("part_b/static/c0_snapshot.c") },
    @{ Name = "c1-snapshot"; Include = "c1"; Sources = @("part_b/static/c1_snapshot.c") },
    @{ Name = "mutant-k4"; Include = "c1"; Sources = @("verify/cbmc/mutants/k4_paxos.c") },
    @{ Name = "mutant-accept-strict"; Include = "c1"; Sources = @("verify/cbmc/mutants/m23a_strict.c") },
    @{ Name = "mutant-decide-no-va"; Include = "c1"; Sources = @("verify/cbmc/mutants/m23b_no_va.c") },
    @{ Name = "mutant-no-dedupe"; Include = "c1"; Sources = @("verify/cbmc/mutants/m24_no_dedupe.c") },
    @{ Name = "mutant-majority"; Include = "c1"; Sources = @("verify/cbmc/mutants/m24_majority.c") },
    @{ Name = "mutant-same-ballot"; Include = "c1"; Sources = @("verify/cbmc/mutants/m25_same_n.c") }
)

$version = ((& $Clang --version 2>&1) | Where-Object { $_ -notmatch "^(InstalledDir|Configuration file):" }) -join "`n"
Set-Content -LiteralPath (Join-Path $out "clang-version.txt") -Value $version -Encoding utf8

$rows = @()
foreach ($target in $targets) {
    $arguments = @(
        "--analyze", "-std=c11", "-I", $target.Include,
        "-Xanalyzer", "-analyzer-output=text",
        "-Xanalyzer", "-analyzer-checker=core,unix,security,deadcode"
    ) + $target.Sources

    $raw = & $Clang @arguments 2>&1
    $exitCode = $LASTEXITCODE
    $logPath = Join-Path $out ($target.Name + ".log")
    $raw | Set-Content -LiteralPath $logPath -Encoding utf8
    $text = $raw -join "`n"
    $warningCount = ([regex]::Matches($text, "(?m)^.*warning:")).Count
    $uafCount = ([regex]::Matches($text, "(?m)^.*warning: Use of memory after it is (?:freed|released)")).Count
    $rows += [pscustomobject]@{
        target = $target.Name
        exit = $exitCode
        warnings = $warningCount
        use_after_free = $uafCount
        log = Split-Path -Leaf $logPath
    }
    Write-Host ("{0,-24} exit={1} warnings={2} uaf={3}" -f
        $target.Name, $exitCode, $warningCount, $uafCount)
}

$rows | Export-Csv -LiteralPath (Join-Path $out "summary.tsv") -Delimiter "`t" -NoTypeInformation
if ($rows | Where-Object { $_.exit -ne 0 }) {
    throw "At least one analyzer invocation failed; see $out"
}
