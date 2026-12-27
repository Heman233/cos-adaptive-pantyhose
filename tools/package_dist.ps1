param(
    [Parameter(Mandatory = $true)]
    [string]$Source,

    [Parameter(Mandatory = $true)]
    [string]$BuildDir,

    [string]$ReleaseLabel = ''
)

$ErrorActionPreference = 'Stop'

$cmakeConfig = Get-Content -LiteralPath (Join-Path $Source 'CMakeLists.txt') -Raw
if ($cmakeConfig -notmatch 'project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(?<version>\d+\.\d+\.\d+)') {
    throw 'Could not read project version from CMakeLists.txt'
}
$projectVersion = $Matches.version
$projectName = 'Adjustable Pantyhose'
$metaTemplatePath = Join-Path $Source 'packaging\meta.ini.in'
if ($ReleaseLabel -and
    $ReleaseLabel -notmatch '^[0-9A-Za-z][0-9A-Za-z0-9._-]*$') {
    throw "ReleaseLabel contains unsupported characters: $ReleaseLabel"
}
$releaseVersion = if ([string]::IsNullOrWhiteSpace($ReleaseLabel)) {
    $projectVersion
} else {
    "$projectVersion-$ReleaseLabel"
}

function Assert-DllVersion {
    param(
        [Parameter(Mandatory = $true)]
        [string]$DllPath,

        [Parameter(Mandatory = $true)]
        [string]$ExpectedVersion
    )

    if (-not (Test-Path -LiteralPath $DllPath)) {
        throw "DLL not found for version verification: $DllPath"
    }

    $bytes = [IO.File]::ReadAllBytes($DllPath)
    $marker = "CosAdaptivePantyhose version marker: $ExpectedVersion"
    $ascii = [Text.Encoding]::ASCII.GetString($bytes)
    $unicode = [Text.Encoding]::Unicode.GetString($bytes)
    if (-not $ascii.Contains($marker, [StringComparison]::Ordinal) -and
        -not $unicode.Contains($marker, [StringComparison]::Ordinal)) {
        throw "DLL does not contain the expected version marker '$marker': $DllPath"
    }
    $runtimeMarker = 'CosAdaptivePantyhose runtime family: SE+AE'
    if (-not $ascii.Contains($runtimeMarker, [StringComparison]::Ordinal) -and
        -not $unicode.Contains($runtimeMarker, [StringComparison]::Ordinal)) {
        throw "DLL does not contain the SE+AE runtime marker: $DllPath"
    }

    $versionInfo = [Diagnostics.FileVersionInfo]::GetVersionInfo($DllPath)
    if ([string]::IsNullOrWhiteSpace($versionInfo.FileVersion) -or
        -not $versionInfo.FileVersion.StartsWith($ExpectedVersion, [StringComparison]::Ordinal)) {
        throw "DLL FileVersion '$($versionInfo.FileVersion)' does not match ${ExpectedVersion}: $DllPath"
    }
    if ([string]::IsNullOrWhiteSpace($versionInfo.ProductVersion) -or
        -not $versionInfo.ProductVersion.StartsWith($ExpectedVersion, [StringComparison]::Ordinal)) {
        throw "DLL ProductVersion '$($versionInfo.ProductVersion)' does not match ${ExpectedVersion}: $DllPath"
    }
}

$metaTemplate = Get-Content -LiteralPath $metaTemplatePath -Raw
if (-not $metaTemplate.Contains('@PROJECT_VERSION@', [StringComparison]::Ordinal)) {
    throw "meta.ini template is missing the @PROJECT_VERSION@ placeholder: $metaTemplatePath"
}
$metaContent = $metaTemplate.Replace('@PROJECT_VERSION@', $releaseVersion)
$gameNameLines = @(
    [regex]::Matches($metaContent, '(?m)^gameName=.*$') |
        ForEach-Object { $_.Value.TrimEnd("`r") }
)
if ($gameNameLines.Count -ne 1 -or $gameNameLines[0] -ne 'gameName=SkyrimSE') {
    throw "meta.ini must contain exactly one gameName=SkyrimSE entry: $metaTemplatePath"
}

$distRoot = Join-Path $Source 'dist'
$distDir = Join-Path $distRoot $projectName
$pluginsDir = Join-Path $distDir 'SKSE\Plugins'
$configDir = Join-Path $pluginsDir 'CosAdaptivePantyhose'
$profilesDir = Join-Path $configDir 'profiles'
$localizationDir = Join-Path $configDir 'localization'

$distRootFull = [IO.Path]::GetFullPath($distRoot).TrimEnd('\')
$distDirFull = [IO.Path]::GetFullPath($distDir).TrimEnd('\')
if (-not $distDirFull.StartsWith(
        $distRootFull + '\',
        [StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to clean a dist directory outside the release root: $distDirFull"
}
if (Test-Path -LiteralPath $distDir) {
    Remove-Item -LiteralPath $distDir -Recurse -Force
}

New-Item -ItemType Directory -Force -Path $pluginsDir | Out-Null
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
New-Item -ItemType Directory -Force -Path $profilesDir | Out-Null
New-Item -ItemType Directory -Force -Path $localizationDir | Out-Null

$dll = Join-Path $BuildDir 'CosAdaptivePantyhose.dll'
if (-not (Test-Path -LiteralPath $dll)) {
    throw "Built DLL not found: $dll"
}
Assert-DllVersion -DllPath $dll -ExpectedVersion $projectVersion

Copy-Item -LiteralPath $dll -Destination (Join-Path $pluginsDir 'CosAdaptivePantyhose.dll') -Force
Assert-DllVersion -DllPath (Join-Path $pluginsDir 'CosAdaptivePantyhose.dll') -ExpectedVersion $projectVersion

Copy-Item -LiteralPath (Join-Path $Source 'data\baseline.json') -Destination (Join-Path $configDir 'baseline.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\foot-reference-cache.json') -Destination (Join-Path $configDir 'foot-reference-cache.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\overrides.json') -Destination (Join-Path $configDir 'overrides.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\settings.ini') -Destination (Join-Path $configDir 'settings.ini') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\asset-morph-index.json') -Destination (Join-Path $configDir 'asset-morph-index.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\profile-verification.json') -Destination (Join-Path $configDir 'profile-verification.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\profiles\cos-caenarvon.json') -Destination (Join-Path $profilesDir 'cos-caenarvon.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\profiles\cos-caenarvon-paired.json') -Destination (Join-Path $profilesDir 'cos-caenarvon-paired.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\localization\zh-CN.json') -Destination (Join-Path $localizationDir 'zh-CN.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\localization\en.json') -Destination (Join-Path $localizationDir 'en.json') -Force
Set-Content -LiteralPath (Join-Path $distDir 'meta.ini') -Value $metaContent -Encoding utf8NoBOM
Copy-Item -LiteralPath (Join-Path $Source 'packaging\THIRD-PARTY-NOTICES.md') -Destination (Join-Path $distDir 'THIRD-PARTY-NOTICES.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'LICENSE') -Destination (Join-Path $distDir 'LICENSE') -Force
Copy-Item -LiteralPath (Join-Path $Source 'LICENSE.txt') -Destination (Join-Path $distDir 'LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $Source 'licenses') -Destination (Join-Path $distDir 'LICENSES') -Recurse -Force

$expectedReleaseFiles = @(
    'LICENSE',
    'LICENSE.txt',
    'LICENSES/CommonLibSSE-NG/COPYING.txt',
    'LICENSES/CommonLibSSE-NG/EXCEPTIONS.md',
    'LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt',
    'LICENSES/CommonLibSSE-NG/README.md',
    'LICENSES/SKSEMenuFramework/LICENSE.txt',
    'LICENSES/vcpkg/directxmath.txt',
    'LICENSES/vcpkg/directxtk.txt',
    'LICENSES/vcpkg/fmt.txt',
    'LICENSES/vcpkg/nlohmann-json.txt',
    'LICENSES/vcpkg/rapidcsv.txt',
    'LICENSES/vcpkg/simpleini.txt',
    'LICENSES/vcpkg/spdlog.txt',
    'LICENSES/vcpkg/toml11.txt',
    'LICENSES/vcpkg/xbyak.txt',
    'SKSE/Plugins/CosAdaptivePantyhose.dll',
    'SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json',
    'SKSE/Plugins/CosAdaptivePantyhose/baseline.json',
    'SKSE/Plugins/CosAdaptivePantyhose/foot-reference-cache.json',
    'SKSE/Plugins/CosAdaptivePantyhose/localization/en.json',
    'SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json',
    'SKSE/Plugins/CosAdaptivePantyhose/overrides.json',
    'SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json',
    'SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json',
    'SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon-paired.json',
    'SKSE/Plugins/CosAdaptivePantyhose/settings.ini',
    'THIRD-PARTY-NOTICES.md',
    'meta.ini'
) | Sort-Object

$actualReleaseFiles = @(
    Get-ChildItem -LiteralPath $distDir -Recurse -File | ForEach-Object {
        $_.FullName.Substring($distDirFull.Length + 1).Replace('\', '/')
    }
) | Sort-Object

$fileDiff = Compare-Object -ReferenceObject $expectedReleaseFiles -DifferenceObject $actualReleaseFiles
if ($fileDiff) {
    $detail = $fileDiff | ForEach-Object {
        "$($_.SideIndicator) $($_.InputObject)"
    }
    throw "Release file set is not pure or incomplete:`n$($detail -join "`n")"
}

$allowedMarkdown = @(
    'LICENSES/CommonLibSSE-NG/EXCEPTIONS.md',
    'LICENSES/CommonLibSSE-NG/README.md',
    'THIRD-PARTY-NOTICES.md'
) | Sort-Object
$actualMarkdown = @(
    $actualReleaseFiles | Where-Object { $_.EndsWith('.md', [StringComparison]::OrdinalIgnoreCase) }
) | Sort-Object
$markdownDiff = Compare-Object -ReferenceObject $allowedMarkdown -DifferenceObject $actualMarkdown
if ($markdownDiff) {
    throw 'Release package contains Markdown outside the license/notice allowlist'
}

$licenseSourceRoot = Join-Path $Source 'licenses'
$licenseSourceFiles = @(Get-ChildItem -LiteralPath $licenseSourceRoot -Recurse -File)
foreach ($licenseSource in $licenseSourceFiles) {
    $relativeLicense = $licenseSource.FullName.Substring($licenseSourceRoot.Length + 1)
    $packagedLicense = Join-Path (Join-Path $distDir 'LICENSES') $relativeLicense
    if (-not (Test-Path -LiteralPath $packagedLicense)) {
        throw "Release is missing license file: LICENSES/$relativeLicense"
    }
    $sourceHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $licenseSource.FullName).Hash
    $packagedHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $packagedLicense).Hash
    if ($sourceHash -ne $packagedHash) {
        throw "Packaged license differs from source: LICENSES/$relativeLicense"
    }
}

$commonLibLicenseHashes = @{
    'COPYING.txt' = '72D2F09334F8B87DDED94A833BA7DA05E5280E77A037CA23B251F96EAE4CF719'
    'EXCEPTIONS.md' = 'D3A3EC90E21AE118D3653D0834A2F6D1E6D32B773CC185023824992AD4BDCFCE'
    'LICENSE-MIT.txt' = '253D41F9A66509071E71DEEAFAAD01D9CD5E1D0E235F38D988F33D4F54CB0FE2'
    'README.md' = '7C96926DD8593F2F857DFEE0A803A3FA27BBB8D7060396929DB0F0D9AF856E4E'
}
foreach ($licenseName in $commonLibLicenseHashes.Keys) {
    $licensePath = Join-Path $distDir "LICENSES\CommonLibSSE-NG\$licenseName"
    if (-not (Test-Path -LiteralPath $licensePath)) {
        throw "Release is missing CommonLibSSE-NG license file: $licenseName"
    }
    $actualLicenseHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $licensePath).Hash
    if ($actualLicenseHash -ne $commonLibLicenseHashes[$licenseName]) {
        throw "CommonLibSSE-NG license file is incomplete or unauthorized: $licenseName"
    }
}

$licenseText = Get-Content -LiteralPath (Join-Path $distDir 'LICENSE.txt') -Raw
if (-not $licenseText.Contains('GNU GENERAL PUBLIC LICENSE', [StringComparison]::Ordinal) -or
    -not $licenseText.Contains('Version 3, 29 June 2007', [StringComparison]::Ordinal)) {
    throw 'Release LICENSE.txt is not the complete GNU GPL version 3 text'
}
$licenseAliasHash = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $distDir 'LICENSE')).Hash
$licenseTextHash = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $distDir 'LICENSE.txt')).Hash
if ($licenseAliasHash -ne $licenseTextHash) {
    throw 'LICENSE and LICENSE.txt are not identical'
}

$thirdPartyNotice = Get-Content -LiteralPath (Join-Path $distDir 'THIRD-PARTY-NOTICES.md') -Raw
foreach ($requiredNotice in @(
    'GPL-3.0-or-later',
    'https://github.com/Heman233/cos-adaptive-pantyhose',
    'CommonLibSSE-NG',
    '7.5.4',
    'c5424463bba9af0d75cde8640ba7ddd4cacb9e39',
    'LICENSES/CommonLibSSE-NG/COPYING.txt',
    'LICENSES/CommonLibSSE-NG/EXCEPTIONS.md',
    'LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt',
    'LICENSES/CommonLibSSE-NG/README.md',
    'LICENSES/SKSEMenuFramework/LICENSE.txt'
)) {
    if (-not $thirdPartyNotice.Contains($requiredNotice, [StringComparison]::Ordinal)) {
        throw "Third-party notice is missing required text: $requiredNotice"
    }
}

$zipName = "$projectName-v$projectVersion.zip"
if (-not [string]::IsNullOrWhiteSpace($ReleaseLabel)) {
    $zipName = "$projectName-v$releaseVersion.zip"
}
$zipPath = Join-Path $distRoot $zipName
Compress-Archive -Path (Join-Path $distDir '*') -DestinationPath $zipPath -Force

$manifestLines = foreach ($relativeFile in $expectedReleaseFiles) {
    $fullPath = Join-Path $distDir $relativeFile.Replace('/', '\')
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $fullPath).Hash
    "$hash *$relativeFile"
}
$manifestPath = $zipPath + '.manifest.sha256'
Set-Content -LiteralPath $manifestPath -Value $manifestLines -Encoding utf8NoBOM

$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zipPath).Hash
Set-Content -LiteralPath ($zipPath + '.sha256') -Value "$hash *$zipName" -Encoding utf8NoBOM

Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($zipPath)
try {
    $zipFiles = @(
        $archive.Entries | ForEach-Object { $_.FullName.Replace('\', '/') }
    ) | Sort-Object
} finally {
    $archive.Dispose()
}
$zipDiff = Compare-Object -ReferenceObject $expectedReleaseFiles -DifferenceObject $zipFiles
if ($zipDiff) {
    throw 'Final ZIP entry set does not match the pure release manifest'
}

[pscustomobject]@{
    ok = $true
    version = $releaseVersion
    binary_version = $projectVersion
    release_label = $ReleaseLabel
    dist = $distDir
    zip = $zipPath
    sha256 = $hash
    manifest = $manifestPath
} | ConvertTo-Json -Depth 4
