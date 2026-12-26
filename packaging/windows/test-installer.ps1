# SPDX-License-Identifier: Apache-2.0
# Installe, lance, met a jour puis desinstalle OpenStitch Studio sans interaction.
# A lancer sur une machine jetable (runner CI, Windows Sandbox) : la desinstallation retire aussi la
# cle API enregistree dans le Gestionnaire d'identifiants. Compatible Windows PowerShell 5.1.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Setup,
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OutputDir,
    [string]$Project,
    [switch]$Disposable
)
$ErrorActionPreference = 'Stop'
if (-not ($Disposable -or $env:CI)) { throw 'Machine jetable seulement : ajoutez -Disposable.' }
New-Item -ItemType Directory -Force $OutputDir | Out-Null
$app = Join-Path $env:LOCALAPPDATA 'OpenStitchSetupTest'

function Invoke-Checked([string]$Exe, [string[]]$Arguments, [int]$Seconds = 300) {
    $p = Start-Process -FilePath $Exe -ArgumentList $Arguments -PassThru
    $null = $p.Handle # sans cela ExitCode reste vide sous PowerShell 5.1
    if (-not $p.WaitForExit($Seconds * 1000)) { $p.Kill(); throw "Delai depasse : $Exe $Arguments" }
    if ($p.ExitCode -ne 0) { throw "Code $($p.ExitCode) : $Exe $Arguments" }
}
function Assert-File([string]$Relative) {
    if (-not (Test-Path (Join-Path $app $Relative))) { throw "Fichier absent de l'installation : $Relative" }
}
function Install { Invoke-Checked $Setup @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER', "/DIR=`"$app`"") }
function Capture([string]$Name, [string[]]$Extra) {
    $png = Join-Path $OutputDir $Name
    if (Test-Path $png) { Remove-Item $png }
    Invoke-Checked (Join-Path $app 'openstitch.exe') (@($Extra) + @('--software', '--screenshot', "`"$png`"")) 180
    if (-not (Test-Path $png) -or (Get-Item $png).Length -lt 10000) { throw "Capture absente ou vide : $Name" }
    Write-Host "ok capture $Name"
}

Install
foreach ($f in 'openstitch.exe', 'vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll', 'Qt6Core.dll',
    'platforms\qwindows.dll', 'themes', 'fonts', 'licenses\LICENSE', 'licenses\THIRD_PARTY_LICENSES.md',
    'licenses\qt\lgpl-3.0.txt', 'licenses\opencv4.txt', 'mcp\openstitch-mcp.exe', 'mcp\vcruntime140.dll') {
    Assert-File $f
}
$junk = @(Get-ChildItem $app -Recurse -File | Where-Object { $_.Extension -in '.lib', '.pdb', '.exp', '.ilk' })
if ($junk) { throw "Restes de compilation installes : $($junk.Name -join ', ')" }
$file = (Get-Item (Join-Path $app 'openstitch.exe')).VersionInfo.FileVersion
if ($file -ne $Version) { throw "Version de l'executable : $file, attendu $Version" }
$mcp = & (Join-Path $app 'mcp\openstitch-mcp.exe') --version
if ($LASTEXITCODE -ne 0) { throw 'openstitch-mcp --version a echoue' }
Write-Host "ok installation $file, mcp : $mcp"
$command = (Get-Item 'HKCU:\Software\Classes\OpenStitchStudio.Project\shell\open\command').GetValue('')
if ($command -notlike "*$app*openstitch.exe*%1*") { throw "Association .osp incorrecte : $command" }
Write-Host 'ok association .osp'

# Lancement ordinaire (sans option) : la fenetre doit apparaitre et rester ouverte.
$studio = Start-Process -FilePath (Join-Path $app 'openstitch.exe') -PassThru
$null = $studio.Handle
for ($i = 0; $i -lt 60 -and -not $studio.HasExited -and -not $studio.MainWindowTitle; $i++) { Start-Sleep 1; $studio.Refresh() }
Start-Sleep 5
if ($studio.HasExited) { throw "openstitch.exe s'est arrete au lancement (code $($studio.ExitCode))" }
if (-not $studio.MainWindowTitle) { throw 'openstitch.exe : aucune fenetre apres 60 s' }
Write-Host "ok lancement : $($studio.MainWindowTitle)"
Stop-Process -Id $studio.Id -Force
$studio.WaitForExit()
Capture 'demarrage.png' @()
if ($Project) { Capture 'projet.png' @("`"$Project`"") }

Install # mise a jour par-dessus la meme version
Capture 'apres-mise-a-jour.png' @()

Invoke-Checked (Join-Path $app 'unins000.exe') @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
for ($i = 0; $i -lt 30 -and (Test-Path (Join-Path $app 'openstitch.exe')); $i++) { Start-Sleep 1 }
if (Test-Path (Join-Path $app 'openstitch.exe')) { throw 'openstitch.exe reste apres la desinstallation' }
if (Test-Path 'HKCU:\Software\Classes\OpenStitchStudio.Project') { throw 'Association .osp restante' }
Write-Host 'ok desinstallation'
Write-Host 'INSTALLATEUR VALIDE'