# Developer-only qualification. Windows PowerShell 5.1 and PowerShell 7 are supported.
# The product has no PowerShell or .NET dependency. Keep this source ASCII.
# The manifest has works[] and sequences[]. recipe_path is relative to this repository.
# Raw SHA256 verifies exact image bytes. pixel_fingerprint remains its recorded catalogue label.
# PNG pixels are qualified by existing WIC round-trip goldens; this script does not decode PNG.
# Example:
# powershell -NoProfile -File scripts/verify-curated-works.ps1 -Executable build/Release/ArtMiner.exe -Manifest evidence/curated-works.json -Output build/curated-exports
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Executable,
    [Parameter(Mandatory = $true)][string]$Manifest,
    [Parameter(Mandatory = $true)][string]$Output
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$script:Utf8 = New-Object System.Text.UTF8Encoding($false)
$script:RepositoryRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$script:ExecutablePath = (Resolve-Path -LiteralPath $Executable).ProviderPath
$manifestPath = (Resolve-Path -LiteralPath $Manifest).ProviderPath
$script:OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$script:OutputRoot = [IO.Path]::GetFullPath($script:OutputRoot)
$script:CommandCount = 0
$script:Verified = New-Object "System.Collections.Generic.List[object]"
$script:ActiveItem = $null

function Write-JsonFile([string]$Path, $Value) {
    $json = $Value | ConvertTo-Json -Depth 12
    [IO.File]::WriteAllText($Path, $json + [Environment]::NewLine, $script:Utf8)
}

function Required-Value($Item, [string]$Name) {
    if ($null -eq $Item) { throw "Missing object containing '$Name'." }
    $property = $Item.PSObject.Properties[$Name]
    if ($null -eq $property -or $null -eq $property.Value) { throw "Missing required field '$Name'." }
    return $property.Value
}

function Required-Text($Item, [string]$Name) {
    $value = [string](Required-Value $Item $Name)
    if ([string]::IsNullOrWhiteSpace($value)) { throw "Field '$Name' must contain text." }
    return $value
}

function Unsigned-Value($Item, [string]$Name, [UInt64]$Maximum) {
    $text = [Convert]::ToString((Required-Value $Item $Name), [Globalization.CultureInfo]::InvariantCulture)
    [UInt64]$value = 0
    if (![UInt64]::TryParse($text, [Globalization.NumberStyles]::None,
            [Globalization.CultureInfo]::InvariantCulture, [ref]$value) -or $value -gt $Maximum) {
        throw "Field '$Name' must be an unsigned integer no greater than $Maximum."
    }
    return $value
}

function Resolve-Recipe([string]$RelativePath) {
    if ([IO.Path]::IsPathRooted($RelativePath)) { throw "Recipe path must be relative to the repository: $RelativePath" }
    $path = [IO.Path]::GetFullPath((Join-Path $script:RepositoryRoot $RelativePath))
    $prefix = $script:RepositoryRoot.TrimEnd([char[]]@('\', '/')) + [IO.Path]::DirectorySeparatorChar
    if (!$path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Recipe path leaves the repository: $RelativePath"
    }
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Recipe does not exist: $RelativePath" }
    return $path
}

function Output-Relative([string]$Path) {
    return $Path.Substring($script:OutputRoot.TrimEnd([char[]]@('\', '/')).Length + 1).Replace('\', '/')
}

function Safe-Label([string]$Text) {
    $label = [regex]::Replace($Text, '[^A-Za-z0-9._-]', '-').Trim([char[]]@('.', '-'))
    if ($label.Length -eq 0) { $label = "untitled" }
    if ($label.Length -gt 60) { $label = $label.Substring(0, 60) }
    return $label
}

# Quote arguments for the Windows CRT parser, without involving a command shell.
function Native-Argument([string]$Text) {
    $quoted = [regex]::Replace($Text, '(\\*)"', '$1$1\"')
    $quoted = [regex]::Replace($quoted, '(\\+)$', '$1$1')
    return '"' + $quoted + '"'
}

function Invoke-ArtMiner([string[]]$Arguments, [string]$Purpose) {
    $script:CommandCount++
    $stem = Join-Path $script:OutputRoot ("commands/command-{0:D4}" -f $script:CommandCount)
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $script:ExecutablePath
    $start.Arguments = (($Arguments | ForEach-Object { Native-Argument $_ }) -join ' ')
    $start.WorkingDirectory = $script:RepositoryRoot
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $process = New-Object Diagnostics.Process
    $process.StartInfo = $start
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $exitCode = $null
    $timedOut = $false
    $stdout = ""
    $stderr = ""
    try {
        if (!$process.Start()) { throw "Could not start ArtMiner for $Purpose." }
        # Drain both pipes concurrently; even an error flood cannot fill a pipe and deadlock.
        $outTask = $process.StandardOutput.ReadToEndAsync()
        $errTask = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(900000)) {
            $timedOut = $true
            $process.Kill()
            $process.WaitForExit()
        }
        $stdout = $outTask.GetAwaiter().GetResult()
        $stderr = $errTask.GetAwaiter().GetResult()
        $exitCode = $process.ExitCode
    } finally {
        $clock.Stop()
        [IO.File]::WriteAllText($stem + ".stdout.txt", $stdout, $script:Utf8)
        [IO.File]::WriteAllText($stem + ".stderr.txt", $stderr, $script:Utf8)
        Write-JsonFile ($stem + ".json") ([ordered]@{
            purpose = $Purpose; executable = $script:ExecutablePath; arguments = @($Arguments)
            exit_code = $exitCode; timed_out = $timedOut; elapsed_ms = $clock.ElapsedMilliseconds
        })
        $process.Dispose()
    }
    if ($timedOut) { throw "ArtMiner exceeded 15 minutes for $Purpose. See $(Output-Relative ($stem + '.json'))." }
    if ($null -eq $exitCode -or $exitCode -ne 0) {
        throw "ArtMiner failed for $Purpose (exit $exitCode). See $(Output-Relative ($stem + '.stderr.txt'))."
    }
    return $stdout
}

function Header-Field([string]$Header, [string]$Name) {
    $matches = [regex]::Matches($Header, '(?m)^' + [regex]::Escape($Name) + ' ([^\r\n]+)\r?$')
    if ($matches.Count -ne 1) { throw "Expected exactly one '$Name' in native export provenance." }
    return $matches[0].Groups[1].Value
}

function Read-NativeHeader([string]$Path, [string]$Signature) {
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing native export record: $Path" }
    $text = [IO.File]::ReadAllText($Path, $script:Utf8)
    if (!$text.StartsWith($Signature + [char]10, [StringComparison]::Ordinal) -and
        !$text.StartsWith($Signature + [char]13 + [char]10, [StringComparison]::Ordinal)) {
        throw "Unexpected native export record header: $Path"
    }
    $parts = ([regex]'(?m)^recipe-begin\r?$').Split($text, 2)
    if ($parts.Count -ne 2 -or $parts[1] -notmatch '(?m)^recipe-end\r?$') {
        throw "Native export record does not retain its editable recipe: $Path"
    }
    return $parts[0]
}

function Inspect-Export([string]$Directory, [string]$Format, [string]$Kind,
        [UInt64]$Width, [UInt64]$Height, $Tick, [string]$RecipeFingerprint) {
    $extension = if ($Format -eq "rgba") { ".rgba" } else { ".png" }
    $assets = @(Get-ChildItem -LiteralPath $Directory -Recurse -File |
        Where-Object { $_.Extension -ieq $extension })
    if ($assets.Count -ne 1) { throw "Expected exactly one $extension image in $Directory; found $($assets.Count)." }
    $asset = $assets[0]
    $manifestFile = Join-Path $Directory "manifest.artminer.txt"
    $sidecarFile = $asset.FullName + ".artminer.txt"
    $header = Read-NativeHeader $manifestFile "ArtMiner-Export-Manifest 1"
    $sidecar = Read-NativeHeader $sidecarFile "ArtMiner-Provenance 2"
    $fingerprint = Header-Field $header "fingerprint"
    if (![string]::IsNullOrEmpty($RecipeFingerprint) -and $fingerprint -cne $RecipeFingerprint) {
        throw "Recipe fingerprint mismatch in $Directory; expected $RecipeFingerprint, got $fingerprint."
    }
    $expectedFormat = if ($Format -eq "rgba") { "raw-rgba" } else { "png" }
    $common = [ordered]@{
        fingerprint = $fingerprint; width = [string]$Width; height = [string]$Height
        "source-pixel-layout" = "RGBA8-row-major-tight"; "colour-space" = "sRGB-encoded"; alpha = "straight"
    }
    foreach ($key in $common.Keys) {
        if ((Header-Field $header $key) -cne $common[$key] -or
            (Header-Field $sidecar $key) -cne $common[$key]) {
            throw "Native export '$key' mismatch in $Directory."
        }
    }
    if ((Header-Field $header "kind") -cne $Kind -or
        (Header-Field $header "raster-format") -cne $expectedFormat -or
        (Header-Field $sidecar "asset-format") -cne $expectedFormat) {
        throw "Native export mode/format mismatch in $Directory."
    }
    if ($Kind -eq "frame") {
        if ((Header-Field $header "tick") -cne [string]$Tick -or
            (Header-Field $sidecar "tick") -cne [string]$Tick) { throw "Native frame tick mismatch in $Directory." }
    } elseif ($header -match '(?m)^tick ' -or $sidecar -match '(?m)^tick ') {
        throw "A stored-observation still export unexpectedly has an explicit tick."
    }
    if ($Format -eq "rgba") {
        if ((Header-Field $sidecar "raw-channel-order") -cne "RGBA" -or
            (Header-Field $sidecar "raw-row-order") -cne "top-to-bottom" -or
            (Header-Field $sidecar "raw-stride-bytes") -cne [string]($Width * 4)) {
            throw "Raw export layout mismatch in $Directory."
        }
    }
    return [ordered]@{
        image = Output-Relative $asset.FullName; bytes = $asset.Length
        sha256 = (Get-FileHash -LiteralPath $asset.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        recipe_fingerprint = $fingerprint
        manifest = Output-Relative $manifestFile; provenance = Output-Relative $sidecarFile
    }
}

function Verify-Image($Expected, [string]$Recipe, [string]$RelativeDirectory,
        [string]$Kind, $Tick, [string]$RecipeFingerprint, [string]$Id, [string]$Category) {
    [UInt64]$width = Unsigned-Value $Expected "width" ([UInt32]::MaxValue)
    [UInt64]$height = Unsigned-Value $Expected "height" ([UInt32]::MaxValue)
    if ($width -eq 0 -or $height -eq 0) { throw "Image dimensions must be positive for $Id." }
    [decimal]$bytes = [decimal]$width * [decimal]$height * 4
    if ($bytes -gt [Int64]::MaxValue) { throw "RGBA byte count overflows for $Id." }
    $expectedHash = (Required-Text $Expected "rgba_sha256").ToLowerInvariant()
    if ($expectedHash -notmatch '^[0-9a-f]{64}$') { throw "Invalid RGBA SHA256 for $Id." }
    $pixelFingerprint = Required-Text $Expected "pixel_fingerprint"
    $directory = Join-Path $script:OutputRoot $RelativeDirectory
    $null = [IO.Directory]::CreateDirectory($directory)
    $script:ActiveItem = [ordered]@{ id = $Id; category = $Category; kind = $Kind; tick = $Tick }
    $command = @("export", $Kind, $Recipe)
    if ($Kind -eq "frame") { $command += [string]$Tick }
    $rawDirectory = Join-Path $directory "rgba"
    $pngDirectory = Join-Path $directory "png"
    # Each final directory is absent: the native exporter publishes it transactionally.
    $null = Invoke-ArtMiner ($command + @($rawDirectory, "rgba")) ("RGBA " + $Id)
    $raw = Inspect-Export $rawDirectory "rgba" $Kind $width $height $Tick $RecipeFingerprint
    if ($raw.bytes -ne [Int64]$bytes) { throw "RGBA byte-count mismatch for $Id; expected $bytes, got $($raw.bytes)." }
    if ($raw.sha256 -cne $expectedHash) { throw "Canonical RGBA SHA256 mismatch for $Id; expected $expectedHash, got $($raw.sha256)." }
    $null = Invoke-ArtMiner ($command + @($pngDirectory, "png")) ("PNG " + $Id)
    $png = Inspect-Export $pngDirectory "png" $Kind $width $height $Tick $raw.recipe_fingerprint
    $receipt = [ordered]@{
        id = $Id; category = $Category; kind = $Kind; tick = $Tick
        width = $width; height = $height; expected_bytes = [Int64]$bytes
        expected_rgba_sha256 = $expectedHash; recorded_pixel_fingerprint = $pixelFingerprint
        recipe = Output-Relative $Recipe; recipe_fingerprint = $raw.recipe_fingerprint
        raw = $raw; png = $png; verified = $true
        png_qualification = "Native WIC export; codec round-trip is covered by the existing WIC golden tests."
    }
    Write-JsonFile (Join-Path $directory "verification.json") $receipt
    $script:Verified.Add($receipt)
    $script:ActiveItem = $null
    Write-Host ("VERIFIED_ART {0} {1}x{2} sha256={3}" -f $Id, $width, $height, $raw.sha256)
}

if (!(Test-Path -LiteralPath $script:ExecutablePath -PathType Leaf)) { throw "Executable is not a file." }
if (Test-Path -LiteralPath $script:OutputRoot) { throw "Output must be a new directory; existing evidence is never overwritten: $script:OutputRoot" }
$document = [IO.File]::ReadAllText($manifestPath, $script:Utf8) | ConvertFrom-Json
$works = @(Required-Value $document "works")
$sequences = @(Required-Value $document "sequences")
if ($works.Count -eq 0 -and $sequences.Count -eq 0) { throw "Manifest contains no works or sequences." }
$null = [IO.Directory]::CreateDirectory((Join-Path $script:OutputRoot "commands"))
Copy-Item -LiteralPath $manifestPath -Destination (Join-Path $script:OutputRoot "curation-manifest.json")
$report = [ordered]@{
    schema = 1; status = "running"; started_utc = [DateTime]::UtcNow.ToString("o")
    manifest_sha256 = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
    executable_sha256 = (Get-FileHash -LiteralPath $script:ExecutablePath -Algorithm SHA256).Hash.ToLowerInvariant()
    executable_version = ""; host_os = [Environment]::OSVersion.VersionString
    powershell_version = $PSVersionTable.PSVersion.ToString()
    work_count = $works.Count; sequence_count = $sequences.Count; polished_work_count = 0
    expected_image_count = $works.Count; verified_image_count = 0
    active_item = $null; command_count = 0; entries = @()
}
$reportPath = Join-Path $script:OutputRoot "verification.json"

try {
    $sourcePath = Join-Path (Split-Path -Parent $script:ExecutablePath) "SOURCE.txt"
    if (!(Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
        throw "The native evaluator requires an adjacent SOURCE.txt for independent source binding."
    }
    $sourceBytes = [IO.File]::ReadAllBytes($sourcePath)
    $sourceText = $script:Utf8.GetString($sourceBytes)
    $sourceFields = @{}
    foreach ($line in [regex]::Split($sourceText.TrimStart([char]0xfeff), '\r?\n')) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $record = [regex]::Match($line, '^([A-Za-z][A-Za-z0-9_-]*) (.+)$')
        if (!$record.Success) { throw "Malformed native SOURCE.txt record: $line" }
        $key = $record.Groups[1].Value
        if ($sourceFields.ContainsKey($key)) { throw "Duplicate native SOURCE.txt field: $key" }
        $sourceFields[$key] = $record.Groups[2].Value
    }
    $retainedSource = Join-Path $script:OutputRoot "SOURCE.txt"
    [IO.File]::WriteAllBytes($retainedSource, $sourceBytes)
    $report["build_source"] = $sourceFields
    $report["build_source_text"] = $sourceText
    $report["build_source_sha256"] = (Get-FileHash -LiteralPath $retainedSource -Algorithm SHA256).Hash.ToLowerInvariant()
    foreach ($key in @("algorithm_source", "floating_contract", "code_source")) {
        if ($null -ne $document.PSObject.Properties[$key]) {
            $expectedSource = Required-Text $document $key
            if (!$sourceFields.ContainsKey($key) -or $sourceFields[$key] -cne $expectedSource) {
                throw "Native evaluator $key does not match the verification manifest."
            }
        }
    }
    $report.executable_version = (Invoke-ArtMiner @("--version") "Executable source identity").Trim()
    if ($sourceFields.ContainsKey("git_head") -and !$report.executable_version.Contains($sourceFields["git_head"])) {
        throw "Executable version does not match the adjacent SOURCE.txt git_head."
    }
    $index = 0
    foreach ($work in $works) {
        $index++
        $id = Required-Text $work "id"
        $category = "selected"
        if ($null -ne $work.PSObject.Properties["category"]) { $category = Required-Text $work "category" }
        if ($category -eq "polished") { $report.polished_work_count++ }
        $relative = "works/work-{0:D3}-{1}" -f $index, (Safe-Label $id)
        $directory = Join-Path $script:OutputRoot $relative
        $null = [IO.Directory]::CreateDirectory($directory)
        $recipe = Join-Path $directory "recipe.amr"
        Copy-Item -LiteralPath (Resolve-Recipe (Required-Text $work "recipe_path")) -Destination $recipe
        Verify-Image $work $recipe $relative "still" $null (Required-Text $work "recipe_fingerprint") $id $category
        $report.verified_image_count = $script:Verified.Count
        $report.entries = @($script:Verified.ToArray())
        Write-JsonFile $reportPath $report
    }
    $index = 0
    foreach ($sequence in $sequences) {
        $index++
        $id = Required-Text $sequence "id"
        $frames = @(Required-Value $sequence "frames")
        if ($frames.Count -eq 0) { throw "Sequence '$id' contains no frames." }
        $report.expected_image_count += $frames.Count
        $relative = "sequences/sequence-{0:D3}-{1}" -f $index, (Safe-Label $id)
        $directory = Join-Path $script:OutputRoot $relative
        $null = [IO.Directory]::CreateDirectory($directory)
        $recipe = Join-Path $directory "recipe.amr"
        Copy-Item -LiteralPath (Resolve-Recipe (Required-Text $sequence "recipe_path")) -Destination $recipe
        $fingerprint = ""
        if ($null -ne $sequence.PSObject.Properties["recipe_fingerprint"]) {
            $fingerprint = Required-Text $sequence "recipe_fingerprint"
        }
        $seenTicks = @{}
        foreach ($frame in $frames) {
            [UInt64]$tick = Unsigned-Value $frame "tick" ([UInt64]::MaxValue)
            if ($seenTicks.ContainsKey([string]$tick)) { throw "Repeated tick $tick in sequence '$id'." }
            $seenTicks[[string]$tick] = $true
            $frameRelative = $relative + ("/tick-{0:D10}" -f $tick)
            Verify-Image $frame $recipe $frameRelative "frame" $tick $fingerprint ($id + "@" + $tick) "sequence-frame"
            $fingerprint = $script:Verified[$script:Verified.Count - 1].recipe_fingerprint
            $report.verified_image_count = $script:Verified.Count
            $report.entries = @($script:Verified.ToArray())
            Write-JsonFile $reportPath $report
        }
    }
    if ($script:Verified.Count -ne $report.expected_image_count) { throw "Verified image count does not match the manifest." }
    $report.status = "passed"
    Write-Host ("Verified {0} works ({1} polished variants) and {2} sequences; {3} exact RGBA images with native PNG exports." -f
        $works.Count, $report.polished_work_count, $sequences.Count, $script:Verified.Count)
} catch {
    $report.status = "failed"
    $report["error"] = $_.Exception.Message
    throw
} finally {
    $report["completed_utc"] = [DateTime]::UtcNow.ToString("o")
    $report.command_count = $script:CommandCount
    $report.verified_image_count = $script:Verified.Count
    $report.entries = @($script:Verified.ToArray())
    $report.active_item = $script:ActiveItem
    Write-JsonFile $reportPath $report
}
