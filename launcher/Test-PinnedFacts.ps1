# Fails the release build when a fact duplicated across the repo stops agreeing with the copy
# that owns it (each projects/*/recomp.yml). Scripts read pinned facts through Get-OpuaProjectPins
# or build-cache.sh's opua_project_pin, but some consumers can't read YAML (the C++ runtime header,
# the C# product constants, and hand-written lists on both sides of the C#/PowerShell boundary),
# so those are checked here instead.
[CmdletBinding()]
param([string]$RepositoryRoot)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0

. (Join-Path $PSScriptRoot 'NativeBuildFlags.ps1')

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Join-Path $PSScriptRoot '..'
}
$repoRoot = [IO.Path]::GetFullPath($RepositoryRoot)
$launcher = Join-Path $repoRoot 'launcher'
$setup = Join-Path $launcher 'OpuaRecomp.Setup.Windows'
$common = Join-Path $launcher 'OpuaRecomp.Setup.Common'

$failures = [Collections.Generic.List[string]]::new()
function Add-Failure([string]$Message) { $failures.Add($Message) }

function Read-SourceFile([string]$Path, [string]$Description) {
    Assert-File $Path $Description
    return [IO.File]::ReadAllText($Path)
}

function Get-CapturedValue([string]$Text, [string]$Pattern, [string]$Description) {
    $match = [regex]::Match($Text, $Pattern)
    if (-not $match.Success) { throw "$Description could not be located; update Test-PinnedFacts.ps1." }
    return $match.Groups[1].Value
}

function Get-QuotedList([string]$Text, [string]$BlockPattern, [string]$ItemPattern, [string]$Description) {
    $block = Get-CapturedValue $Text $BlockPattern $Description
    $items = [regex]::Matches($block, $ItemPattern) | ForEach-Object { $_.Groups[1].Value }
    if (@($items).Count -eq 0) { throw "$Description is empty; update Test-PinnedFacts.ps1." }
    return [string[]]@($items)
}

function Compare-Set([string[]]$Expected, [string[]]$Actual, [string]$ExpectedName, [string]$ActualName) {
    $missing = @($Expected | Where-Object { $Actual -notcontains $_ })
    $extra = @($Actual | Where-Object { $Expected -notcontains $_ })
    if ($missing.Count -gt 0) { Add-Failure "$ActualName is missing: $($missing -join ', ') (present in $ExpectedName)." }
    if ($extra.Count -gt 0) { Add-Failure "$ActualName has entries $ExpectedName does not: $($extra -join ', ')." }
}

# Every supported release is one projects/<name>/recomp.yml, the same set Build-Installer.ps1 ships.
$releases = @(Get-ChildItem -LiteralPath (Join-Path $repoRoot 'projects') -Directory | Sort-Object Name |
    ForEach-Object { Join-Path $_.FullName 'recomp.yml' } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
    ForEach-Object { $pins = Get-OpuaProjectPins $_; $pins.Project = $_; [pscustomobject]$pins })
if ($releases.Count -eq 0) { throw 'No projects/*/recomp.yml was found; update Test-PinnedFacts.ps1.' }
# A release is a game id and disc revision (recomp.yml project.disc_revision, 0 when absent); each pins its own main.dol.
foreach ($key in @('GameId and DiscRevision', 'DolSha256')) {
    $grouping = if ($key -eq 'DolSha256') { { $_.DolSha256 } } else { { "$($_.GameId) revision $($_.DiscRevision)" } }
    foreach ($duplicate in @($releases | Group-Object $grouping | Where-Object Count -gt 1)) {
        Add-Failure "Several projects pin the same $($key) $($duplicate.Name)."
    }
}

# --- The game the setup hosts accept: the C# product constants name it for disc validation and
# --- messages, while the project file owns it.
$productNames = Read-SourceFile (Join-Path $common 'ProductNames.cs') 'ProductNames.cs'
$hostGameIdList = Get-CapturedValue $productNames 'SupportedGameIds\s*=\s*\[([^\]]*)\]' 'ProductNames.SupportedGameIds'
$hostGameIds = [string[]]@([regex]::Matches($hostGameIdList, '"([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
Compare-Set ([string[]]@($releases.GameId | Sort-Object -Unique)) $hostGameIds 'projects/*/recomp.yml' 'ProductNames.SupportedGameIds'

# --- The runtime's per-release facts (guest_abi/guest_region.h kReleases): one Facts per game id and disc revision,
# --- the key GuestRegion::CurrentFacts looks the translated release up by; a missing one aborts the game at start.
$guestRegion = Read-SourceFile (Join-Path $repoRoot 'runtime\include\guest_abi\guest_region.h') 'guest_region.h'
$runtimeReleases = [string[]]@([regex]::Matches($guestRegion,
        'inline constexpr Facts \w+\s*=\s*\{\s*"([^"]+)",\s*(\d+)u,') |
    ForEach-Object { "$($_.Groups[1].Value) revision $($_.Groups[2].Value)" })
if ($runtimeReleases.Count -eq 0) { throw 'guest_region.h Facts could not be located; update Test-PinnedFacts.ps1.' }
Compare-Set ([string[]]@($releases | ForEach-Object { "$($_.GameId) revision $($_.DiscRevision)" })) $runtimeReleases `
    'projects/*/recomp.yml' 'guest_region.h Facts'

# --- The translation entry point: the translator is told it by LocalBuild.ps1 (which reads
# --- recomp.yml), while the runtime enters the translated image at its own constant.
$systemBridge = Read-SourceFile (Join-Path $repoRoot 'runtime\include\system_bridge.h') 'system_bridge.h'
$runtimeEntry = (Get-CapturedValue $systemBridge 'kDefaultEntryAddress\s*=\s*(0[xX][0-9a-fA-F]+)' `
    'The runtime default entry address').ToLowerInvariant()
foreach ($release in $releases) {
    if ($runtimeEntry -ne $release.EntryPoint) {
        Add-Failure "system_bridge.h enters at $runtimeEntry but $($release.Project) translates from $($release.EntryPoint)."
    }
}

# --- The pinned dependency set: Build-Installer.ps1 stages it, the installed host requires it.
$installedLayout = Read-SourceFile (Join-Path $setup 'InstalledLayout.cs') 'InstalledLayout.cs'
$buildInstaller = Read-SourceFile (Join-Path $launcher 'Build-Installer.ps1') 'Build-Installer.ps1'
Compare-Set (Get-QuotedList $installedLayout '(?s)DependencyNames\s*=\s*\[(.*?)\]' '"([^"]+)"' `
        'InstalledLayout.DependencyNames') `
    (Get-QuotedList $buildInstaller '(?s)\$requiredDependencies\s*=\s*@\((.*?)\)' "'([^']+)'" `
        'Build-Installer.ps1 $requiredDependencies') `
    'InstalledLayout.DependencyNames' 'Build-Installer.ps1 $requiredDependencies'

# --- The runtime assets copied beside the product: the host hashes exactly these names, so the
# --- build script must publish every one of them or the product reports its support files as stale.
$localBuild = Read-SourceFile (Join-Path $launcher 'LocalBuild.ps1') 'LocalBuild.ps1'
$productAssets = @(Get-QuotedList $installedLayout '(?s)ProductFileName\)\[\]\s*Files\s*=\s*\[(.*?)\n\s*\];' `
    '\]\s*,\s*"([^"]+)"\s*\)' 'ProductRuntimeAssets.Files')
$bootstrap = [regex]::Match($installedLayout, 'ProductBootstrapDirectoryName\s*=\s*"([^"]+)"')
if ($bootstrap.Success) { $productAssets += $bootstrap.Groups[1].Value }
foreach ($asset in $productAssets) {
    if ($localBuild.IndexOf("'$asset'", [StringComparison]::Ordinal) -lt 0) {
        Add-Failure "LocalBuild.ps1 never publishes the product runtime asset '$asset'."
    }
}

# --- The command-line contract between the host and the build script.
$localBuildService = Read-SourceFile (Join-Path $setup 'LocalBuildService.cs') 'LocalBuildService.cs'
$parameterBlock = Get-CapturedValue $localBuild '(?sm)^param\((.*?)\r?\n\)' 'The LocalBuild.ps1 param block'
$scriptParameters = [regex]::Matches($parameterBlock, '\$(\w+)') | ForEach-Object { $_.Groups[1].Value }
# powershell.exe's own switches travel in the same argument list and are not script parameters.
$hostSwitches = @('NoLogo', 'NoProfile', 'NonInteractive', 'ExecutionPolicy', 'File')
$passedSwitches = [regex]::Matches($localBuildService, '"-([A-Za-z]\w*)"') |
    ForEach-Object { $_.Groups[1].Value } | Where-Object { $hostSwitches -notcontains $_ } |
    Sort-Object -Unique
foreach ($switch in $passedSwitches) {
    if ($scriptParameters -notcontains $switch) {
        Add-Failure "LocalBuildService.cs passes -$switch, which LocalBuild.ps1 does not declare."
    }
}
foreach ($mandatory in ([regex]::Matches($parameterBlock,
        '\[Parameter\(Mandatory\)\][^$]*\$(\w+)') | ForEach-Object { $_.Groups[1].Value })) {
    if ($passedSwitches -notcontains $mandatory) {
        Add-Failure "LocalBuild.ps1 requires -$mandatory, which LocalBuildService.cs never passes."
    }
}

# --- The build steps the installer's progress bar acts on.
$installProgress = Read-SourceFile (Join-Path $common 'InstallProgress.cs') 'InstallProgress.cs'
$knownSteps = Get-QuotedList $installProgress '(?s)class BuildStepIds\s*\{(.*?)\n\}' `
    'const string \w+ = "([^"]+)";' 'BuildStepIds'
$emittedSteps = @([regex]::Matches($localBuild, "(?:-StepId|Write-OpuaBuildStep)\s+'([^']+)'") |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
Compare-Set $knownSteps $emittedSteps 'BuildStepIds' 'the steps LocalBuild.ps1 emits'

if ($failures.Count -gt 0) {
    throw "Pinned facts disagree between their copies:`n  $($failures -join "`n  ")"
}
Write-Host ("Pinned-fact audit passed: games {0}, entry {1}; game id, dependency, runtime-asset, " -f
    (($releases | ForEach-Object { if ($_.DiscRevision -eq '0') { $_.GameId } else { "$($_.GameId) revision $($_.DiscRevision)" } }) -join ', '),
    $runtimeEntry) -NoNewline
Write-Host 'build-step, and build-script parameter contracts all agree.'
