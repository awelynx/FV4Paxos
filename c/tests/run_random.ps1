param(
    [ValidateRange(2, 100000)]
    [int]$Count = 4096,
    [uint32]$Seed = 6863,
    [string]$OutputDirectory,
    [string]$Go,
    [string]$CC = 'gcc',
    [string[]]$CFlags = @()
)

$ErrorActionPreference = 'Stop'

function Get-CampaignByte {
    if ($rng.Offset -eq $rng.Block.Length) {
        $counter = $rng.Counter.ToString([Globalization.CultureInfo]::InvariantCulture)
        $message = [Text.Encoding]::ASCII.GetBytes("$randomPrefix/$counter")
        $rng.Block = $sha.ComputeHash($message)
        $rng.Offset = 0
        ++$rng.Counter
    }
    $byte = $rng.Block[$rng.Offset]
    ++$rng.Offset
    return $byte
}

function Get-CampaignIndex([int]$Limit) {
    $cutoff = 256 - (256 % $Limit)
    do { $byte = Get-CampaignByte } while ($byte -ge $cutoff)
    return $byte % $Limit
}

function New-CampaignPair {
    return (256 * (Get-CampaignByte)) + (Get-CampaignByte)
}

function New-FreshInput {
    $data = [byte[]]::new(2 * (1 + (Get-CampaignIndex 64)))
    for ($i = 0; $i -lt $data.Length; ++$i) {
        $data[$i] = Get-CampaignByte
    }
    return ,$data
}

function New-MutatedInput {
    $base = $seeds[(Get-CampaignIndex $seeds.Count)]
    $pairs = [Collections.Generic.List[int]]::new()
    for ($offset = 0; $offset -lt $base.Length; $offset += 2) {
        $pairs.Add((256 * [int]$base[$offset]) + $base[$offset + 1])
    }
    $edits = 1 + (Get-CampaignIndex 6)
    for ($edit = 0; $edit -lt $edits; ++$edit) {
        $index = Get-CampaignIndex $pairs.Count
        switch (Get-CampaignIndex 4) {
            0 { $pairs[$index] = New-CampaignPair }
            1 { $pairs.Insert((Get-CampaignIndex ($pairs.Count + 1)), (New-CampaignPair)) }
            2 { $pairs.RemoveAt($index) }
            3 {
                $other = Get-CampaignIndex ($pairs.Count - 1)
                if ($other -ge $index) { ++$other }
                $saved = $pairs[$index]
                $pairs[$index] = $pairs[$other]
                $pairs[$other] = $saved
            }
        }
    }
    $data = [byte[]]::new(2 * $pairs.Count)
    for ($i = 0; $i -lt $pairs.Count; ++$i) {
        $data[2 * $i] = $pairs[$i] -shr 8
        $data[2 * $i + 1] = $pairs[$i] -band 255
    }
    return ,$data
}

$cDirectory = Split-Path -Parent $PSScriptRoot
$repoDirectory = Split-Path -Parent $cDirectory
$workspaceDirectory = Split-Path -Parent $repoDirectory
$seedDirectory = Join-Path $cDirectory 'fuzz\corpus'
$seedNames = @('bfs1', 'competing', 'postdecision')
$seedHashes = [ordered]@{}
$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$seeds = @(
    foreach ($name in $seedNames) {
        $path = Join-Path $seedDirectory $name
        $data = [IO.File]::ReadAllBytes($path)
        if ($data.Length -lt 16 -or $data.Length -gt 116 -or $data.Length % 2 -ne 0) {
            throw "The mutation seed $name needs 8 to 58 complete instructions."
        }
        $seedHashes[$name] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
        [void]$seen.Add([Convert]::ToBase64String($data))
        ,$data
    }
)

if (!$OutputDirectory) {
    $name = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
    $OutputDirectory = Join-Path (Join-Path $workspaceDirectory '.tools\paxos-diff') $name
}
if (Test-Path -LiteralPath $OutputDirectory) {
    throw "The campaign destination already exists. $OutputDirectory"
}
$output = New-Item -ItemType Directory -Path $OutputDirectory
$inputs = New-Item -ItemType Directory -Path (Join-Path $output.FullName 'inputs')
$log = Join-Path $output.FullName 'replay.log'

$randomPrefix = 'fv4paxos-differential-v1/' + $Seed.ToString([Globalization.CultureInfo]::InvariantCulture)
$rng = @{ Counter = 0; Offset = 0; Block = [byte[]]::new(0) }
$sha = [Security.Cryptography.SHA256]::Create()
$freshCount = [int](($Count - ($Count % 2)) / 2)
$mutatedCount = $Count - $freshCount
$duplicates = 0
try {
    foreach ($group in @('fresh', 'mutant')) {
        $limit = if ($group -eq 'fresh') { $freshCount } else { $mutatedCount }
        for ($i = 0; $i -lt $limit;) {
            [byte[]]$data = if ($group -eq 'fresh') { New-FreshInput } else { New-MutatedInput }
            if (!$seen.Add([Convert]::ToBase64String($data))) {
                ++$duplicates
                continue
            }
            $file = Join-Path $inputs.FullName ('{0}-{1:D6}.bin' -f $group, $i)
            [IO.File]::WriteAllBytes($file, $data)
            ++$i
        }
    }
} finally {
    $sha.Dispose()
}

$metadata = [ordered]@{
    generator = 'fv4paxos-differential-v1'
    seed = $Seed
    fresh = $freshCount
    mutated = $mutatedCount
    duplicate_candidates_skipped = $duplicates
    seed_sha256 = $seedHashes
}
[IO.File]::WriteAllText((Join-Path $output.FullName 'campaign.json'), ($metadata | ConvertTo-Json))
Write-Output "Campaign directory $($output.FullName)"
$summary = "Generated $Count distinct inputs, $freshCount fresh and $mutatedCount mutated, seed $Seed, skipped $duplicates duplicate candidates."
[IO.File]::WriteAllText($log, $summary + [Environment]::NewLine)
Write-Output $summary

$compare = @{
    CC = $CC
    CFlags = $CFlags
    CorpusPath = @($inputs.FullName)
    ScratchDirectory = $output.FullName
}
if ($Go) { $compare.Go = $Go }
try {
    & (Join-Path $PSScriptRoot 'compare.ps1') @compare | ForEach-Object {
        [IO.File]::AppendAllText($log, $_ + [Environment]::NewLine)
        Write-Output $_
    }
} catch {
    [IO.File]::AppendAllText($log, $_.Exception.Message + [Environment]::NewLine)
    throw
}
