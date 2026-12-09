param(
    [string]$Archive = "dist/ArtMiner-Discovery-001-win-x64.zip",
    [string]$Report = "build/portable-extraction-evidence.json"
)
$ErrorActionPreference = "Stop"
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class ArtMinerLaunchWindow {
    public delegate bool WindowCallback(IntPtr window, IntPtr state);
    [DllImport("user32.dll")] public static extern bool EnumWindows(WindowCallback callback, IntPtr state);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr window, StringBuilder text, int count);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window, StringBuilder text, int count);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("kernel32.dll", SetLastError=true)] public static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    public static IntPtr Find(int processId) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((window,state) => {
            uint pid; GetWindowThreadProcessId(window,out pid);
            if (pid==(uint)processId) {
                var name=new StringBuilder(256);GetClassName(window,name,name.Capacity);
                if (name.ToString()=="ArtMinerSpecimenBrowserWindow") { found=window;return false; }
            }
            return true;
        },IntPtr.Zero);
        return found;
    }
    public static string Title(IntPtr window) {
        var text=new StringBuilder(1024);GetWindowText(window,text,text.Capacity);return text.ToString();
    }
}
"@
$repo = (Resolve-Path ".").Path
$zip = (Resolve-Path $Archive).Path
$expected = (& git rev-parse HEAD).Trim()
$unicodeTag = ([string][char]0x767C) + ([string][char]0x73FE) + "-" + ([string][char]0x0394)
$base = Join-Path $env:RUNNER_TEMP ("ArtMiner-extract-" + $unicodeTag + "-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $base | Out-Null
Expand-Archive -LiteralPath $zip -DestinationPath $base
$package = Join-Path $base "ArtMiner-Discovery-001-win-x64"
$exe = Join-Path $package "ArtMiner.exe"
foreach ($item in @("ArtMiner.exe","000PLAY.bat","SOURCE.txt","OWNER-WORKFLOW.md","recipes/examples/discovery/architectural-recursion.amr")) {
    if (!(Test-Path (Join-Path $package $item))) { throw "Missing extracted item: $item" }
}
$source = Get-Content -LiteralPath (Join-Path $package "SOURCE.txt") -Raw
if (!$source.Contains("git_head $expected")) { throw "Package source does not match exact checkout" }
$inventory = @(Get-ChildItem -LiteralPath $package -Recurse -File | ForEach-Object {
    [ordered]@{path=$_.FullName.Substring($package.Length+1); bytes=$_.Length; sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
})
if (@($inventory | Where-Object { $_.path -like "*.dll" }).Count -ne 0) { throw "Unexpected runtime DLL shipment" }
$elsewhere = Join-Path $base "unrelated-working-directory"
New-Item -ItemType Directory -Path $elsewhere | Out-Null
Move-Item -LiteralPath (Join-Path $package "output") -Destination (Join-Path $package "output-from-zip")
Move-Item -LiteralPath (Join-Path $package "cache") -Destination (Join-Path $package "cache-from-zip")
Push-Location $elsewhere
try {
    $version = (& $exe --version 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0 -or !$version.Contains($expected)) { throw "Executable version/source identity failed" }
    $workspace = (& $exe --check-workspace 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0) { throw "Executable-relative workspace check failed" }
    foreach ($name in @("output","cache")) {
        if (!(Test-Path (Join-Path $package $name)) -or (Test-Path (Join-Path $elsewhere $name))) { throw "Workspace resolved relative to working directory" }
    }
    $recipeCount=0
    Get-ChildItem -LiteralPath (Join-Path $package "recipes") -Recurse -Filter "*.amr" | ForEach-Object {
        & $exe recipe validate $_.FullName | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Extracted recipe validation failed: $($_.FullName)" }
        $recipeCount++
    }
    $seed = Join-Path $package "recipes/examples/discovery/filament-delta.amr"
    & $exe render $seed (Join-Path $base "extracted-full-output.png")
    if ($LASTEXITCODE -ne 0) { throw "Extracted canonical render failed" }
    $temporal = Join-Path $package "recipes/examples/discovery/excitable-islands.amr"
    & $exe render-range $temporal 0 2 (Join-Path $base "extracted-sequence")
    if ($LASTEXITCODE -ne 0) { throw "Extracted temporal export failed" }
    & $env:ComSpec /d /c (Join-Path $package "000PLAY.bat")
    if ($LASTEXITCODE -ne 0) { throw "Launcher failed" }
    $deadline = [DateTime]::UtcNow.AddSeconds(30)
    $launched = $null
    $browserWindow = [IntPtr]::Zero
    do {
        $launched = Get-Process -Name ArtMiner -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe } | Select-Object -First 1
        if ($launched) {
            $processHandle = $launched.Handle
            $browserWindow = [ArtMinerLaunchWindow]::Find($launched.Id)
            if ($browserWindow -ne [IntPtr]::Zero) { break }
        }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    if (!$launched -or $browserWindow -eq [IntPtr]::Zero) { throw "Launcher did not create ArtMinerSpecimenBrowserWindow" }
    $windowTitle = [ArtMinerLaunchWindow]::Title($browserWindow)
    Write-Output ("LAUNCH_WINDOW class=ArtMinerSpecimenBrowserWindow title=" + $windowTitle + " pid=" + $launched.Id + " hwnd=" + $browserWindow)
    if (![ArtMinerLaunchWindow]::PostMessage($browserWindow,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)) { throw "Could not close native browser window" }
    if (!$launched.WaitForExit(10000)) { Stop-Process -Id $launched.Id; throw "Launched application did not close normally" }
    [uint32]$nativeExitCode = 0
    if (![ArtMinerLaunchWindow]::GetExitCodeProcess($processHandle,[ref]$nativeExitCode)) { throw "Could not read retained process exit code" }
    Write-Output ("LAUNCH_EXIT code=" + $nativeExitCode)
    if ($nativeExitCode -ne 0) { throw ("Launched application exited with code " + $nativeExitCode) }
} finally { Pop-Location }
$evidence = [ordered]@{
    source_commit=$expected; archive_sha256=(Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    extracted_path=$package; working_directory=$elsewhere; unicode_path=$true
    workspace_output=$workspace.Trim(); executable_version=$version.Trim(); recipe_count=$recipeCount
    launcher_window_title=$windowTitle; launcher_window_class="ArtMinerSpecimenBrowserWindow"; launcher_exit_code=$nativeExitCode; launcher_closed_normally=$true
    canonical_still_render=$true; temporal_frames=3; inventory=$inventory
    limitation="Hosted Windows native startup and controls; no physical GPU, display calibration or owner artistic admission."
}
$target=Join-Path $repo $Report
$evidence | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $target -Encoding UTF8
Write-Output ("Verified actual ZIP extraction, " + $recipeCount + " recipes, executable-relative startup and launcher window: " + $windowTitle)
