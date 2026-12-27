; SPDX-License-Identifier: Apache-2.0
;
; Installeur Windows d'OpenStitch Studio (Inno Setup). Empaquette le
; contenu déjà déployé par windeployqt (build/msvc/apps/desktop_v2/studio/Release/,
; produit par `cmake --build --preset msvc-release`) en un unique .exe
; d'installation, publié comme pièce jointe de chaque release GitHub
; (.github/workflows/release.yml) -- objectif : pouvoir télécharger et
; installer l'application depuis n'importe quel PC Windows, sans
; recompiler ni installer Qt/vcpkg manuellement.
;
; MyAppVersion est passé par la ligne de commande (/DMyAppVersion=X.Y.Z)
; depuis le workflow, dérivé du tag git -- ne PAS confondre avec
; `openstitch::kAppVersion` (libs/core/include/openstitch/core/app_info.hpp),
; la version affichée par l'application ; release.yml refuse un tag qui en diffère.
#ifndef MyAppVersion
  #define MyAppVersion "0.0.0-dev"
#endif
#define MyAppName "OpenStitch Studio"
#define MyAppExeName "openstitch.exe"
#define MyAppPublisher "OpenStitch"
#define MyAppURL "https://github.com/ElZacho200a/OpenStitch"
#ifndef SourceDir
  #define SourceDir "..\..\build\msvc\apps\desktop_v2\studio\Release"
#endif
; Serveur MCP (mode autonome et `--live`, relais vers le pont IA local) : livré à côté de
; l'application, sans environnement développeur. Aucun agent externe n'est embarqué.

#ifndef McpDir
  #define McpDir "..\..\build\msvc\apps\mcp\Release"
#endif

; Vignettes de l'Explorateur : DLL et dépendances dans leur propre dossier {app}\apercu. Windows les
; garde chargées un moment ; séparées, elles ne verrouillent aucun fichier de l'application.
#ifndef ThumbnailDir
  #define ThumbnailDir "..\..\build\msvc\apps\shell_thumbnails\Release"
#endif
; CLSID de apps/shell_thumbnails/dll.cpp, puis interface IThumbnailProvider (fixée par Windows).
#define ThumbnailClsid "{66E00D3F-1688-44BF-B49D-1B6DFEE15FB0}"
#define ThumbnailHandler "ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}"

[Setup]
; GUID FIXE (ne jamais régénérer) : identifie cette application à travers
; les versions pour la mise à jour/désinstallation propre par Windows.
AppId={{C6AC61F8-6E6F-4CA9-A695-7F385F45F8B6}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Utilisateur courant par défaut (aucun droit administrateur requis) --
; bascule "machine entière" proposée mais jamais imposée.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
ChangesAssociations=yes
OutputDir=dist
OutputBaseFilename=OpenStitchStudio-Setup-{#MyAppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\..\resources\brand\exports\openstitch.ico
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

; HP-FILE-005 : association des projets .osp (double-clic = ouverture ; le chemin est passé en
; argument de ligne de commande, lu par main.cpp). Case cochée par défaut ; les formats machine
; (.dst, .pes...) ne sont jamais associés d'office -- ils appartiennent souvent à un autre logiciel.
Name: "associatefiles"; Description: "Associer les projets OpenStitch (.osp) à {#MyAppName}"; GroupDescription: "Associations de fichiers :"

[Registry]
Root: HKA; Subkey: "Software\Classes\.osp"; ValueType: string; ValueName: ""; ValueData: "OpenStitchStudio.Project"; Flags: uninsdeletevalue; Tasks: associatefiles
Root: HKA; Subkey: "Software\Classes\OpenStitchStudio.Project"; ValueType: string; ValueName: ""; ValueData: "Projet OpenStitch Studio"; Flags: uninsdeletekey; Tasks: associatefiles
Root: HKA; Subkey: "Software\Classes\OpenStitchStudio.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#MyAppExeName},-102"; Tasks: associatefiles
Root: HKA; Subkey: "Software\Classes\OpenStitchStudio.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""; Tasks: associatefiles

; Vignettes : le dessin brodé remplace l'icône dans l'Explorateur et les boîtes Ouvrir. L'ouverture
; des fichiers machine n'est pas touchée, et la vignette d'un autre logiciel est conservée
; (OffersThumbnail). La valeur est retirée par CurUninstallStepChanged, si elle est encore la nôtre.
Root: HKA; Subkey: "Software\Classes\CLSID\{{#ThumbnailClsid}"; ValueType: string; ValueName: ""; ValueData: "OpenStitch Studio - vignettes"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\CLSID\{{#ThumbnailClsid}\InprocServer32"; ValueType: string; ValueName: ""; ValueData: "{app}\apercu\openstitch_thumbnails.dll"
Root: HKA; Subkey: "Software\Classes\CLSID\{{#ThumbnailClsid}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
#define Extension
#sub ThumbnailKeys
Root: HKA; Subkey: "Software\Classes\{#Extension}"; Flags: uninsdeletekeyifempty; Check: OffersThumbnail('{#Extension}')
Root: HKA; Subkey: "Software\Classes\{#Extension}\ShellEx"; Flags: uninsdeletekeyifempty; Check: OffersThumbnail('{#Extension}')
Root: HKA; Subkey: "Software\Classes\{#Extension}\{#StringChange(ThumbnailHandler, '{', '{{')}"; ValueType: string; ValueName: ""; ValueData: "{{#ThumbnailClsid}"; Flags: uninsdeletekeyifempty; Check: OffersThumbnail('{#Extension}')
#endsub
#define Extensions ".osp.dst.pes.jef.vp3.exp"
#define Position
#for {Position = 1; Position < Len(Extensions); Position = Position + 4} \
  Extension = Copy(Extensions, Position, 4), ThumbnailKeys

[Files]
; Tout le contenu déployé par windeployqt (exe + DLL Qt/plugins) --
; recursif, jamais une liste de fichiers maintenue à la main (fragile dès
; qu'une dépendance Qt change).
; Le runtime Visual C++ et les licences y sont déjà (cmake/OpenStitchRuntime.cmake). Exclus : restes de
; compilation et exécutables renommés d'un poste de développement.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "*.lib,*.exp,*.pdb,*.ilk,openstitch.old-*.exe,openstitch.running-*.exe"; Flags: recursesubdirs createallsubdirs ignoreversion


; Compagnon IA : serveur MCP et notice (données transmises, licences). Optionnels côté usage : sans
; eux, OpenStitch Studio fonctionne à l'identique.
Source: "{#McpDir}\openstitch-mcp.exe"; DestDir: "{app}\mcp"; Flags: ignoreversion
Source: "..\..\LICENSE"; DestDir: "{app}\mcp"; Flags: ignoreversion skipifsourcedoesntexist
Source: "ai-companion-readme.txt"; DestDir: "{app}\mcp"; Flags: ignoreversion

Source: "{#ThumbnailDir}\*.dll"; DestDir: "{app}\apercu"; Flags: ignoreversion

[UninstallDelete]
; Suppression propre : fichiers de découverte du pont IA local (jeton) laissés par l'application.
Type: filesandordirs; Name: "{localappdata}\OpenStitch\live"
Type: files; Name: "{app}\apercu\*.old"

[UninstallRun]
; La clé API Anthropic vit dans le Gestionnaire d'identifiants Windows : retirée à la désinstallation.
Filename: "{sys}\cmdkey.exe"; Parameters: "/delete:OpenStitch/anthropic-api-key"; Flags: runhidden; RunOnceId: "RemoveAnthropicKey"

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

[Code]
// Un gestionnaire de vignettes n'est vivant que si sa classe 64 bits existe encore.
function IsOtherThumbnail(ClassKey: String): Boolean;
var
  Handler: String;
begin
  // IThumbnailProvider, puis l'ancienne interface IExtractImage.
  if not RegQueryStringValue(HKCR, ClassKey + '\{#ThumbnailHandler}', '', Handler) then
    if not RegQueryStringValue(HKCR, ClassKey + '\ShellEx\{BB2E617C-0920-11D1-9A0B-00C04FC2D6C1}', '', Handler) then
      Handler := '';
  Result := (Handler <> '') and (CompareText(Handler, '{#ThumbnailClsid}') <> 0)
    and RegKeyExists(HKCR, 'CLSID\' + Handler + '\InprocServer32');
end;

// Faux si un autre logiciel (Hatch, Embrilliance...) dessine déjà les vignettes de ce type : notre
// valeur, plus proche de l'utilisateur, masquerait la sienne.
function OffersThumbnail(Extension: String): Boolean;
var
  ProgId: String;
begin
  Result := not IsOtherThumbnail(Extension) and not IsOtherThumbnail('SystemFileAssociations\' + Extension);
  if RegQueryStringValue(HKCR, Extension, '', ProgId) and (ProgId <> '') then
    Result := Result and not IsOtherThumbnail(ProgId);
  if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\' + Extension + '\UserChoice',
    'ProgId', ProgId) and (ProgId <> '') then
    Result := Result and not IsOtherThumbnail(ProgId);
end;

function IsLocked(Path: String): Boolean;
begin
  Result := False;
  try
    TFileStream.Create(Path, fmOpenReadWrite or fmShareDenyNone).Free;
  except
    Result := True;
  end;
end;

// dllhost.exe garde la DLL chargée quelque temps après une vignette. Un fichier chargé ne peut être
// ni remplacé ni supprimé, mais il peut être renommé : il est écarté sous TargetPrefix. KeepCopy
// remet une copie, libre, à sa place : une installation annulée ensuite ne casse rien.
procedure SetLockedFilesAside(Pattern, TargetPrefix: String; KeepCopy: Boolean);
var
  Found: TFindRec;
  Folder, Path, Aside: String;
  Number: Integer;
begin
  Folder := ExpandConstant('{app}\apercu\');
  if not FindFirst(Folder + Pattern, Found) then
    exit;
  try
    repeat
      Path := Folder + Found.Name;
      if ((Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) = 0) and IsLocked(Path) then
      begin
        Number := 1;
        repeat
          Aside := TargetPrefix + Found.Name + '.' + IntToStr(Number) + '.old';
          Number := Number + 1;
        until not FileExists(Aside);
        if RenameFile(Path, Aside) and KeepCopy then
          FileCopy(Aside, Path, False);
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

// Appelé avant la recherche des fichiers verrouillés par Setup.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  DelTree(ExpandConstant('{app}\apercu\*.old'), False, True, False);
  SetLockedFilesAside('*.dll', ExpandConstant('{app}\apercu\'), True);
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Extensions, Key, Handler: String;
begin
  if CurUninstallStep <> usUninstall then
    exit;
  Extensions := '{#Extensions}';
  while Extensions <> '' do
  begin
    Key := 'Software\Classes\' + Copy(Extensions, 1, 4) + '\{#ThumbnailHandler}';
    if RegQueryStringValue(HKA, Key, '', Handler) and (CompareText(Handler, '{#ThumbnailClsid}') = 0) then
      RegDeleteValue(HKA, Key, '');
    Delete(Extensions, 1, 4);
  end;
  SetLockedFilesAside('*', AddBackslash(GetTempDir) + 'openstitch-', False);
end;
