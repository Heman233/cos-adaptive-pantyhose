param(
    [Parameter(Mandatory = $true)]
    [string]$Source,

    [Parameter(Mandatory = $true)]
    [string]$BuildDir,

    [Parameter(Mandatory = $true)]
    [string]$PreserveConfigFrom,

    [string]$ExperimentLabel = 'shapefit-cleanup-exp6'
)

$ErrorActionPreference = 'Stop'

$projectVersion = '2.5.2'
$experimentLabel = $ExperimentLabel
$packageName = "Adjustable Pantyhose-v$projectVersion-$experimentLabel"
$distRoot = Join-Path $Source 'experimental-dist'
$distDir = Join-Path $distRoot $packageName
$zipPath = Join-Path $distRoot "$packageName.zip"
$pluginsDir = Join-Path $distDir 'SKSE\Plugins'
$configDir = Join-Path $pluginsDir 'CosAdaptivePantyhose'
$profilesDir = Join-Path $configDir 'profiles'
$localizationDir = Join-Path $configDir 'localization'

$distRootFull = [IO.Path]::GetFullPath($distRoot).TrimEnd('\')
$distDirFull = [IO.Path]::GetFullPath($distDir).TrimEnd('\')
if (-not $distDirFull.StartsWith(
        $distRootFull + '\',
        [StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to clean an experimental output outside its root: $distDirFull"
}

$dll = Join-Path $BuildDir 'CosAdaptivePantyhose.dll'
$pdb = Join-Path $BuildDir 'CosAdaptivePantyhose.pdb'
foreach ($requiredPath in @(
    $dll,
    $pdb,
    (Join-Path $PreserveConfigFrom 'overrides.json'),
    (Join-Path $PreserveConfigFrom 'settings.ini')
)) {
    if (-not (Test-Path -LiteralPath $requiredPath)) {
        throw "Required experimental input is missing: $requiredPath"
    }
}

$dllBytes = [IO.File]::ReadAllBytes($dll)
$dllText =
    [Text.Encoding]::ASCII.GetString($dllBytes) +
    [Text.Encoding]::Unicode.GetString($dllBytes)
foreach ($marker in @(
    "CosAdaptivePantyhose version marker: $projectVersion",
    'CosAdaptivePantyhose runtime family: SE+AE',
    '[UnknownShoeClipping] experiment runtime registered',
    '[UnknownShoeShapeFit]'
)) {
    if (-not $dllText.Contains($marker, [StringComparison]::Ordinal)) {
        throw "Experimental DLL is missing required marker '$marker': $dll"
    }
}

if (Test-Path -LiteralPath $distDir) {
    Remove-Item -LiteralPath $distDir -Recurse -Force
}
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}

New-Item -ItemType Directory -Force -Path $pluginsDir | Out-Null
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
New-Item -ItemType Directory -Force -Path $profilesDir | Out-Null
New-Item -ItemType Directory -Force -Path $localizationDir | Out-Null

Copy-Item -LiteralPath $dll -Destination (Join-Path $pluginsDir 'CosAdaptivePantyhose.dll') -Force
Copy-Item -LiteralPath $pdb -Destination (Join-Path $pluginsDir 'CosAdaptivePantyhose.pdb') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\baseline.json') -Destination (Join-Path $configDir 'baseline.json') -Force
Copy-Item -LiteralPath (Join-Path $PreserveConfigFrom 'overrides.json') -Destination (Join-Path $configDir 'overrides.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\asset-morph-index.json') -Destination (Join-Path $configDir 'asset-morph-index.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\profile-verification.json') -Destination (Join-Path $configDir 'profile-verification.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\profiles\cos-caenarvon.json') -Destination (Join-Path $profilesDir 'cos-caenarvon.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\profiles\cos-caenarvon-paired.json') -Destination (Join-Path $profilesDir 'cos-caenarvon-paired.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\localization\zh-CN.json') -Destination (Join-Path $localizationDir 'zh-CN.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\localization\en.json') -Destination (Join-Path $localizationDir 'en.json') -Force

$settings = Get-Content -LiteralPath (Join-Path $PreserveConfigFrom 'settings.ini') -Raw
$settings = [regex]::Replace($settings, '\r?\n', "`r`n")
foreach ($key in @(
    'EnableUnknownShoeShapeFit',
    'EnableUnknownShoeClipping'
)) {
    if ($settings -notmatch "(?m)^[ \t]*$key[ \t]*=") {
        if ($settings -notmatch '(?m)^[ \t]*\[Experimental\][ \t]*\r?$') {
            $settings = $settings.TrimEnd() + "`r`n`r`n[Experimental]`r`n"
        }
        $settings += "$key = false`r`n"
    }
    else {
        $settings = [regex]::Replace(
            $settings,
            "(?m)^([ \t]*$key[ \t]*=[ \t]*)[^\r\n]*",
            '${1}false')
    }
}
$surfaceCurveVersion = if (
    $settings -match '(?m)^[ \t]*UnknownShoeClippingSurfaceStrength[ \t]*=' -and
    $settings -notmatch '(?m)^[ \t]*UnknownShoeClippingSurfaceCurveVersion[ \t]*='
) { '1' } else { '2' }
if ($settings -notmatch '(?m)^[ \t]*\[Experimental\][ \t]*\r?$') {
    $settings = $settings.TrimEnd() + "`r`n`r`n[Experimental]`r`n"
}
foreach ($entry in @(
    @{ Key = 'UnknownShoeClippingSurfaceStrength'; Value = '0' },
    @{ Key = 'UnknownShoeClippingToeStrength'; Value = '50' },
    @{ Key = 'UnknownShoeClippingSurfaceCurveVersion'; Value = $surfaceCurveVersion },
    @{ Key = 'CleanUnknownShoeIslands'; Value = 'false' },
    @{ Key = 'FitUnknownShoeShape'; Value = 'true' },
    @{ Key = 'UnknownShoeShapeFitStrength'; Value = '50' }
)) {
    if ($settings -notmatch "(?m)^[ \t]*$($entry.Key)[ \t]*=") {
        $settings = $settings.TrimEnd() +
            "`r`n$($entry.Key) = $($entry.Value)`r`n"
    }
}
$settings = [regex]::Replace(
    $settings,
    '(?m)^([ \t]*SafeUninstallPending[ \t]*=[ \t]*)[^\r\n]*',
    '${1}false')
$settings = [regex]::Replace(
    $settings,
    '(?m)^([ \t]*DebugLogging[ \t]*=[ \t]*)[^\r\n]*',
    '${1}true')
$settings = [regex]::Replace(
    $settings,
    '(?m)^([ \t]*Language[ \t]*=[ \t]*)[^\r\n]*',
    '${1}en')
$settings = [regex]::Replace(
    $settings,
    '(?m)^([ \t]*PreferredProfile[ \t]*=[ \t]*)[^\r\n]*',
    '${1}')
[IO.File]::WriteAllText(
    (Join-Path $configDir 'settings.ini'),
    $settings,
    [Text.UTF8Encoding]::new($false))

$metaTemplate = Get-Content -LiteralPath (Join-Path $Source 'packaging\meta.ini.in') -Raw
$meta = $metaTemplate.Replace(
    '@PROJECT_VERSION@',
    "$projectVersion-$experimentLabel")
$meta = [regex]::Replace(
    $meta,
    '(?m)^(name=).*$',
    '${1}Adjustable Pantyhose - Shoe Clipping Experiment')
[IO.File]::WriteAllText(
    (Join-Path $distDir 'meta.ini'),
    $meta,
    [Text.UTF8Encoding]::new($false))

Copy-Item -LiteralPath (Join-Path $Source 'packaging\THIRD-PARTY-NOTICES.md') -Destination (Join-Path $distDir 'THIRD-PARTY-NOTICES.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'LICENSE') -Destination (Join-Path $distDir 'LICENSE') -Force
Copy-Item -LiteralPath (Join-Path $Source 'LICENSE.txt') -Destination (Join-Path $distDir 'LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $Source 'licenses') -Destination (Join-Path $distDir 'LICENSES') -Recurse -Force

$readme = @'
Adjustable Pantyhose - Unknown Shoe Runtime Shape Fit and Clipping Experiment

This is a local experimental package. It is not a public release.

Scope:
- Skyrim SE 1.5.97 and the explicit AE versions allowed by the v2.5.2
  runtime policy, using the same single SE+AE flatrim DLL
- Unsupported/unlisted game versions remain rejected by the existing
  runtime policy; Skyrim VR remains unsupported
- Player only
- All verified built-in Cos hosiery in the selected profile, including
  kCalves and kModMisc1 Bodystocking slots
- Opaque solid skinned shoe shapes attached to the current Feet item are
  auto-detected; no FormKey allowlist or shoe-type classification is used
- The embedded Feet target, when available as a skinned single partition, is
  captured separately without shoe-material requirements

Runtime behavior:
- Runtime shape fitting and mesh clipping are disabled by default in this package's settings.ini.
- Its module is on the first equipment page next to the heel controls.
- The clipping runtime follows the already loaded SE/AE runtime policy
  instead of stopping on AE. AE is build- and static-validated; its
  in-game clipping behavior remains unverified until tested on AE.
- The runtime section has separate cards for automatic foot-shape fitting and
  manual mesh clipping.
- Shape fitting moves only nearby foot-area stocking vertices toward or away
  from the current shoe's real Feet surface. Displacement is bounded, fades
  above the foot, never crosses left/right sides, and rejects flipped or
  excessively stretched triangles. It is triggered only by its own explicit
  Apply action.
- Mesh clipping is manual-only. The game never classifies or hides hosiery
  triangles on its own. Open the 3D manual canvas and save a mask per
  stocking/shoe pair in clipping-masks.json.
- The manual canvas uses red hide and green restore brushes, undo, reset view,
  and a collapsible display section. Every edit remains a draft until Save and
  apply is clicked.
- "Calculate clipping hints" is an optional explicit button. Its orange result
  is only a suggestion and never hides, saves, or applies mesh. "Adopt hints"
  copies the current Shape's orange suggestions into the red manual draft
  without saving or overwriting green restored triangles.
- Legacy clipping-tuning.json values remain on disk for compatibility but no
  longer affect runtime clipping.
- The canvas explicitly remains in whole-triangle mode. Runtime midpoint
  subdivision was not enabled because the current NiSkinPartition interface
  exposes fixed-size buffers and no supported safe vertex/index reallocation
  path; the experimental build does not present it as a polished brush.
- Verified paired Caenarvon stockings use a higher-priority profile with only
  the user-facing NoHeel channel. Heel is no longer shown or saved; it is
  cleared internally as legacy contamination before NoHeel is applied.
- The current-equipment page includes "Refresh foot angle", which forces the
  current stocking angle to be recalculated, clears legacy Heel keys, and
  directly reapplies RaceMenu body morphs without clearing unrelated values.
- Barefoot stocking angles can be edited on the same page and are saved per
  stocking/profile in barefoot-angle.json.
- Slider changes are saved and recalculated only after clicking Apply.
- Normal-alignment, stretch, partition-identity, and index safety guards
  remain fixed.
- It creates one private NiSkinPartition copy and changes vertex positions and
  index data only in that runtime copy. Both are restored by swapping back
  the original partition.
- Disabling "Runtime foot-shape fit and clipping (experimental)" in the mod menu
  restores the original partition for the current player immediately.
- Safe Uninstall also restores the partition before morph cleanup.
- No NIF, TRI, OSD, ESP/ESL, save, or MO2 configuration is edited by the
  experiment.

Installation:
- Do not enable the normal Adjustable Pantyhose v2.5.2 mod and this
  experiment at the same time.
- Install this package as a new MO2 mod and enable it in place of v2.5.2.
- The package preserves the current local overrides and debug settings used
  when it was produced.
- The public-facing package defaults the menu language to English; users can
  switch languages in the Settings page.

If the game crashes or the appearance becomes unsafe:
- Exit the game.
- Disable this experimental mod and re-enable the normal v2.5.2 mod.
- Report the latest CosAdaptivePantyhose.log, skse64.log, crash log, current
  equipment, and what visual change occurred.
'@
[IO.File]::WriteAllText(
    (Join-Path $distDir 'EXPERIMENTAL-README.txt'),
    $readme,
    [Text.UTF8Encoding]::new($false))

$files = @(
    Get-ChildItem -LiteralPath $distDir -Recurse -File |
        ForEach-Object {
            $_.FullName.Substring($distDirFull.Length + 1).Replace('\', '/')
        }
) | Sort-Object

Compress-Archive -Path (Join-Path $distDir '*') -DestinationPath $zipPath -Force
$manifestLines = foreach ($relativeFile in $files) {
    $fullPath = Join-Path $distDir $relativeFile.Replace('/', '\')
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $fullPath).Hash
    "$hash *$relativeFile"
}
$manifestPath = "$zipPath.manifest.sha256"
[IO.File]::WriteAllText(
    $manifestPath,
    ($manifestLines -join "`n") + "`n",
    [Text.UTF8Encoding]::new($false))
$zipHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zipPath).Hash
$hashPath = "$zipPath.sha256"
[IO.File]::WriteAllText(
    $hashPath,
    "$zipHash *$packageName.zip`n",
    [Text.UTF8Encoding]::new($false))

[pscustomobject]@{
    ok = $true
    experimental = $true
    version = "$projectVersion-$experimentLabel"
    dist = $distDir
    zip = $zipPath
    zip_sha256 = $zipHash
    manifest = $manifestPath
    runtime_enabled_in_packaged_settings = $false
    manual_only_clipping = $true
    default_language = 'en'
    preserved_overrides_from = $PreserveConfigFrom
} | ConvertTo-Json -Depth 4
