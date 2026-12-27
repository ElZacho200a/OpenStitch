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

# Vignettes de l'Explorateur : cles par utilisateur, puis vraie image demandee a Windows.
$classes = 'HKCU:\Software\Classes'
$clsid = '{66E00D3F-1688-44BF-B49D-1B6DFEE15FB0}'
$handler = 'ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}'
$otherClsid = '{0D9C2A51-7E0B-4E57-9C55-5B1C3F0A7E11}' # faux logiciel concurrent, sur .pes
$ours = '.osp', '.dst', '.jef', '.vp3', '.exp'
function Get-Default([string]$Key) { if (Test-Path -LiteralPath $Key) { (Get-Item -LiteralPath $Key).GetValue('') } }

Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Threading;
public static class ShellThumbnail {
    [StructLayout(LayoutKind.Sequential)] public struct Size { public int Width, Height; }
    [ComImport, Guid("bcc18b79-ba16-442f-80c4-8a59c30c463b"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IShellItemImageFactory { [PreserveSig] int GetImage(Size size, int flags, out IntPtr bitmap); }
    [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
    static extern void SHCreateItemFromParsingName(string path, IntPtr context, [In] ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out IShellItemImageFactory item);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr handle);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr LoadLibraryExW(string path, IntPtr file, uint flags);
    // SIIGBF_THUMBNAILONLY : echec plutot que l'icone si aucune vignette n'est produite.
    public static Bitmap Get(string path, int side) {
        Guid iid = typeof(IShellItemImageFactory).GUID;
        IShellItemImageFactory item;
        SHCreateItemFromParsingName(path, IntPtr.Zero, ref iid, out item);
        int result = 0;
        for (int i = 0; i < 60; i++) {
            IntPtr bitmap;
            result = item.GetImage(new Size { Width = side, Height = side }, 0x8, out bitmap);
            if (result == 0) {
                try { return Image.FromHbitmap(bitmap); } finally { DeleteObject(bitmap); }
            }
            // E_PENDING, WTS_E_EXTRACTIONPENDING : calcul encore en cours.
            if (result != unchecked((int)0x8000000A) && result != unchecked((int)0x8004B205)) break;
            Thread.Sleep(1000);
        }
        throw new COMException("Pas de vignette (0x" + result.ToString("X8") + ") : " + path, result);
    }
}
'@

# Motif DST de 40 x 36 mm : une moitie par bloc de couleur.
function New-Dst([string]$Path) {
    $bytes = New-Object System.Collections.Generic.List[byte]
    $bytes.AddRange([Text.Encoding]::ASCII.GetBytes('LA:ESSAI'.PadRight(512)))
    for ($row = 0; $row -lt 40; $row++) {
        if ($row -eq 20) { $bytes.AddRange([byte[]](0, 0, 0xC3)) }
        $x = if ($row % 2) { 0x0B } else { 0x07 } # -8,1 mm ou +8,1 mm
        for ($i = 0; $i -lt 5; $i++) { $bytes.AddRange([byte[]](0, 0, $x)) }
        $bytes.AddRange([byte[]](0x20, 0, 0x03)) # +0,9 mm en Y
    }
    $bytes.AddRange([byte[]](0, 0, 0xF3))
    [IO.File]::WriteAllBytes($Path, $bytes.ToArray())
}

# Nouveau nom a chaque essai : Windows garde les vignettes deja vues en cache.
function Test-Thumbnail([string]$Source, [string]$Name) {
    $copy = Join-Path $OutputDir ([guid]::NewGuid().ToString('N') + [IO.Path]::GetExtension($Source))
    Copy-Item $Source $copy
    try {
        $image = [ShellThumbnail]::Get((Resolve-Path $copy).Path, 256)
        $colors = @{}
        for ($y = 0; $y -lt $image.Height; $y += 8) {
            for ($x = 0; $x -lt $image.Width; $x += 8) { $colors[$image.GetPixel($x, $y).ToArgb()] = 1 }
        }
        $image.Save((Join-Path (Resolve-Path $OutputDir).Path "$Name.png"), [Drawing.Imaging.ImageFormat]::Png)
        if ([math]::Max($image.Width, $image.Height) -lt 200 -or $colors.Count -lt 8) {
            throw "Vignette vide : $Name ($($image.Width) x $($image.Height), $($colors.Count) couleurs)"
        }
        $image.Dispose()
        Write-Host "ok vignette $Name ($($colors.Count) couleurs)"
    } finally { Remove-Item $copy -ErrorAction SilentlyContinue }
}
function Test-Thumbnails([string]$Suffix) {
    # COM ignore les classes de HKCU dans un processus eleve : l'essai les copie alors dans HKLM.
    # Un Explorateur ordinaire n'est pas eleve et lit celles de l'installateur (verifie avec un compte
    # standard). Dans Windows Sandbox, l'UAC est coupe : l'Explorateur y est eleve et sans vignette.
    $identity = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
    $elevated = $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    $machine = "HKLM:\Software\Classes\CLSID\$clsid"
    if ($elevated) {
        Write-Host 'processus eleve : classe copiee dans HKLM pour cet essai'
        Copy-Item -LiteralPath "$classes\CLSID\$clsid" -Destination $machine -Recurse
    }
    try {
        Test-Thumbnail $dst "vignette-dst$Suffix"
        if ($Project) { Test-Thumbnail $Project "vignette-osp$Suffix" }
        else { Write-Host 'vignette .osp non essayee : aucun -Project' }
    } finally { if ($elevated) { Remove-Item -LiteralPath $machine -Recurse -ErrorAction SilentlyContinue } }
}
$dst = Join-Path (Resolve-Path $OutputDir).Path 'essai.dst'
New-Dst $dst
New-Item -Force "$classes\CLSID\$otherClsid\InprocServer32" -Value 'C:\autre\logiciel.dll' | Out-Null
New-Item -Force "$classes\.pes\$handler" -Value $otherClsid | Out-Null

Install
foreach ($f in 'openstitch.exe', 'vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll', 'Qt6Core.dll',
    'platforms\qwindows.dll', 'themes', 'fonts', 'licenses\LICENSE', 'licenses\THIRD_PARTY_LICENSES.md',
    'licenses\qt\lgpl-3.0.txt', 'licenses\opencv4.txt', 'mcp\openstitch-mcp.exe', 'mcp\vcruntime140.dll',
    'apercu\openstitch_thumbnails.dll', 'apercu\opencv_core4.dll', 'apercu\msvcp140.dll') {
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

$dll = Join-Path $app 'apercu\openstitch_thumbnails.dll'
$server = "$classes\CLSID\$clsid\InprocServer32"
if ((Get-Default $server) -ne $dll) { throw "DLL de vignettes : $(Get-Default $server)" }
if ((Get-Item -LiteralPath $server).GetValue('ThreadingModel') -ne 'Apartment') { throw 'ThreadingModel incorrect' }
foreach ($extension in $ours) {
    if ((Get-Default "$classes\$extension\$handler") -ne $clsid) { throw "Vignettes $extension non inscrites" }
}
if (Get-Default "$classes\.dst") { throw 'Association .dst modifiee' }
if ((Get-Default "$classes\.pes\$handler") -ne $otherClsid) { throw "Vignettes .pes d'un autre logiciel ecrasees" }
Write-Host 'ok cles des vignettes'
Test-Thumbnails ''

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

# Mise a jour par-dessus la meme version, DLL de vignettes chargee (ici par ce processus) : elle ne
# doit pas echouer.
if ([ShellThumbnail]::LoadLibraryExW($dll, [IntPtr]::Zero, 8) -eq [IntPtr]::Zero) { throw "DLL impossible a charger : $dll" }
Install
if (-not (Get-ChildItem (Join-Path $app 'apercu') -Filter '*.old')) { throw 'La DLL chargee aurait du etre mise de cote' }
Write-Host 'ok mise a jour avec la DLL de vignettes chargee'
Test-Thumbnails '-apres-mise-a-jour'
Capture 'apres-mise-a-jour.png' @()

Invoke-Checked (Join-Path $app 'unins000.exe') @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
for ($i = 0; $i -lt 30 -and (Test-Path (Join-Path $app 'openstitch.exe')); $i++) { Start-Sleep 1 }
if (Test-Path (Join-Path $app 'openstitch.exe')) { throw 'openstitch.exe reste apres la desinstallation' }
if (Test-Path 'HKCU:\Software\Classes\OpenStitchStudio.Project') { throw 'Association .osp restante' }
if (Test-Path (Join-Path $app 'apercu')) { throw 'Dossier des vignettes restant' }
if (Test-Path -LiteralPath "$classes\CLSID\$clsid") { throw 'Classe des vignettes restante' }
foreach ($extension in $ours) {
    if (Test-Path -LiteralPath "$classes\$extension\ShellEx") { throw "Vignettes $extension restantes" }
}
if ((Get-Default "$classes\.pes\$handler") -ne $otherClsid) { throw "Vignettes .pes d'un autre logiciel retirees" }
Write-Host 'ok desinstallation'
Write-Host 'INSTALLATEUR VALIDE'