# SPDX-License-Identifier: Apache-2.0
# Construit l'installateur Windows depuis build/msvc (Release). La version vient de app_info.hpp.
[CmdletBinding()]
param([string]$Iscc)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$header = Get-Content -Raw (Join-Path $root 'libs/core/include/openstitch/core/app_info.hpp')
if ($header -notmatch 'kAppVersion = "([^"]+)"') { throw 'kAppVersion introuvable' }
$version = $Matches[1]
if (-not $Iscc) {
    $Iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Iscc) { throw 'Inno Setup 6 introuvable (ISCC.exe)' }
$dist = Join-Path $PSScriptRoot 'dist'
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
& $Iscc /Qp "/DMyAppVersion=$version" (Join-Path $PSScriptRoot 'installer.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC a echoue ($LASTEXITCODE)" }
$setup = Join-Path $dist "OpenStitchStudio-Setup-$version.exe"
if (-not (Test-Path $setup)) { throw "Installateur absent : $setup" }
$name = Split-Path $setup -Leaf
$hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$setup.sha256", "$hash  $name`n", (New-Object Text.UTF8Encoding $false))
Write-Host "$name : $([math]::Round((Get-Item $setup).Length / 1MB, 1)) Mo, SHA-256 $hash"