param(
    [Parameter(Mandatory = $true)]
    [string]$Source,

    [Parameter(Mandatory = $true)]
    [string]$BuildDir
)

$ErrorActionPreference = 'Stop'

$cmakeConfig = Get-Content -LiteralPath (Join-Path $Source 'CMakeLists.txt') -Raw
if ($cmakeConfig -notmatch 'project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(?<version>\d+\.\d+\.\d+)') {
    throw 'Could not read project version from CMakeLists.txt'
}
$projectVersion = $Matches.version
$metaTemplatePath = Join-Path $Source 'packaging\meta.ini.in'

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
$metaContent = $metaTemplate.Replace('@PROJECT_VERSION@', $projectVersion)

$distRoot = Join-Path $Source 'dist'
$distDir = Join-Path $distRoot 'Cos专属自适应丝袜'
$pluginsDir = Join-Path $distDir 'SKSE\Plugins'
$configDir = Join-Path $pluginsDir 'CosAdaptivePantyhose'
$profilesDir = Join-Path $configDir 'profiles'
$toolsDir = Join-Path $distDir 'Tools\HFAProfileTool'
$documentationDir = Join-Path $distDir 'Documentation\HFA'
$exampleProfileDir = Join-Path $documentationDir 'examples'

New-Item -ItemType Directory -Force -Path $pluginsDir | Out-Null
New-Item -ItemType Directory -Force -Path $configDir | Out-Null
New-Item -ItemType Directory -Force -Path $profilesDir | Out-Null
New-Item -ItemType Directory -Force -Path $toolsDir | Out-Null
New-Item -ItemType Directory -Force -Path $documentationDir | Out-Null
New-Item -ItemType Directory -Force -Path $exampleProfileDir | Out-Null

$dll = Join-Path $BuildDir 'CosAdaptivePantyhose.dll'
if (-not (Test-Path -LiteralPath $dll)) {
    throw "Built DLL not found: $dll"
}
Assert-DllVersion -DllPath $dll -ExpectedVersion $projectVersion

Copy-Item -LiteralPath $dll -Destination (Join-Path $pluginsDir 'CosAdaptivePantyhose.dll') -Force
Assert-DllVersion -DllPath (Join-Path $pluginsDir 'CosAdaptivePantyhose.dll') -ExpectedVersion $projectVersion
$pdb = Join-Path $BuildDir 'CosAdaptivePantyhose.pdb'
if (Test-Path -LiteralPath $pdb) {
    Copy-Item -LiteralPath $pdb -Destination (Join-Path $pluginsDir 'CosAdaptivePantyhose.pdb') -Force
}

Copy-Item -LiteralPath (Join-Path $Source 'data\baseline.json') -Destination (Join-Path $configDir 'baseline.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\overrides.json') -Destination (Join-Path $configDir 'overrides.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\settings.ini') -Destination (Join-Path $configDir 'settings.ini') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\asset-morph-index.json') -Destination (Join-Path $configDir 'asset-morph-index.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\profile-verification.json') -Destination (Join-Path $configDir 'profile-verification.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'data\profiles\cos-caenarvon.json') -Destination (Join-Path $profilesDir 'cos-caenarvon.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'tools\hfa_profile_tool.py') -Destination (Join-Path $toolsDir 'hfa_profile_tool.py') -Force
Copy-Item -LiteralPath (Join-Path $Source 'packaging\HFA-PROFILE-TOOL.md') -Destination (Join-Path $toolsDir 'README.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'schemas\profile.schema.json') -Destination (Join-Path $documentationDir 'profile.schema.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'schemas\overrides.schema.json') -Destination (Join-Path $documentationDir 'overrides.schema.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'schemas\state.schema.json') -Destination (Join-Path $documentationDir 'state.schema.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'schemas\profile-verification.schema.json') -Destination (Join-Path $documentationDir 'profile-verification.schema.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\asset-morph-index.json') -Destination (Join-Path $documentationDir 'asset-morph-index.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\profile-verification.json') -Destination (Join-Path $documentationDir 'profile-verification.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\rayzar-endpoint-evaluation.json') -Destination (Join-Path $documentationDir 'rayzar-endpoint-evaluation.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'evidence\stage-a-static-gate.json') -Destination (Join-Path $documentationDir 'stage-a-static-gate.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\V2-RELEASE-REPORT.md') -Destination (Join-Path $documentationDir 'V2-RELEASE-REPORT.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\V2-COMPATIBILITY-MATRIX.md') -Destination (Join-Path $documentationDir 'V2-COMPATIBILITY-MATRIX.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\UNINSTALL-SAFETY.md') -Destination (Join-Path $documentationDir 'UNINSTALL-SAFETY.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\USER-MANUAL.md') -Destination (Join-Path $documentationDir 'USER-MANUAL.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\LIFECYCLE-TEST-MATRIX.md') -Destination (Join-Path $documentationDir 'LIFECYCLE-TEST-MATRIX.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'docs\STAGE-A-REPORT.md') -Destination (Join-Path $documentationDir 'STAGE-A-REPORT.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'packaging\examples\generic-profile.example.json') -Destination (Join-Path $exampleProfileDir 'generic-profile.example.json') -Force
Copy-Item -LiteralPath (Join-Path $Source 'packaging\README.md') -Destination (Join-Path $distDir 'README.md') -Force
Set-Content -LiteralPath (Join-Path $distDir 'meta.ini') -Value $metaContent -Encoding utf8NoBOM
Copy-Item -LiteralPath (Join-Path $Source 'packaging\THIRD-PARTY-NOTICES.md') -Destination (Join-Path $distDir 'THIRD-PARTY-NOTICES.md') -Force
Copy-Item -LiteralPath (Join-Path $Source 'LICENSE') -Destination (Join-Path $distDir 'LICENSE') -Force

$zipName = "Cos专属自适应丝袜-v$projectVersion.zip"
$zipPath = Join-Path $distRoot $zipName
Compress-Archive -Path (Join-Path $distDir '*') -DestinationPath $zipPath -Force
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zipPath).Hash
Set-Content -LiteralPath ($zipPath + '.sha256') -Value "$hash *$zipName" -Encoding utf8NoBOM

[pscustomobject]@{
    ok = $true
    version = $projectVersion
    dist = $distDir
    zip = $zipPath
    sha256 = $hash
} | ConvertTo-Json -Depth 4
