; Open Office installer script for Inno Setup 6.7.4.
; Build with scripts/build_installer.py, which passes the defines below and records the inputs.
; Packs the gold runtime, plus the Visual C++ runtime DLLs from the
; local Visual Studio VC\Redist folder (redistributable per Microsoft's Distributable Code list)
; next to the executables that import them.

#ifndef SourceDir
  #error SourceDir must be defined (the runtime folder to install)
#endif
#ifndef CrtDir
  #error CrtDir must be defined (VC\Redist\MSVC\<version>\x64\Microsoft.VC145.CRT)
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif
#ifndef BuildDate
  #error BuildDate must be defined (yyyymmdd)
#endif
#define AppVersion "0.1.0"

[Setup]
SetupIconFile=..\app\resources\openoffice.ico
AppId={code:SetupId}
AppName=Open Office
AppVersion={#AppVersion}
AppVerName=Open Office {#AppVersion} 开发版（{#BuildDate}）
AppPublisher=Open Office Project
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName=Open Office
VersionInfoDescription=Open Office 安装程序
VersionInfoCopyright=Open Office Project；ONLYOFFICE 组件版权归 Ascensio System SIA
; Per-user install: the application writes its profile next to its executable, so the
; install folder must stay writable by the user. {autopf} resolves to %LOCALAPPDATA%\Programs.
PrivilegesRequired=lowest
DefaultDirName={autopf}\OpenOffice
DefaultGroupName=Open Office
DisableProgramGroupPage=yes
; Lets /NOICONS (used by the automated install test) skip the Start Menu shortcuts.
AllowNoIcons=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
ShowLanguageDialog=no
UsePreviousLanguage=no
InfoBeforeFile=安装前说明.txt
UninstallDisplayName=Open Office（开发版）
UninstallDisplayIcon={app}\OpenOffice.exe
CloseApplications=yes
RestartApplications=no
SetupLogging=yes
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=4
OutputDir={#OutputDir}
OutputBaseFilename=OpenOffice-Setup-{#AppVersion}-dev-{#BuildDate}-win64

[Languages]
Name: "chs"; MessagesFile: "ChineseSimplified.isl"

[Tasks]
Name: "addtopath"; Description: "将命令行工具（openoffice-cli）加入当前用户环境变量 PATH"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
#ifdef FilesManifest
  #include FilesManifest
#else
; Direct ISCC builds (including the relocation check) use the same gold exclusions.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "\openoffice-profile,\openoffice-full-source-stage.json,\editors\web-apps\apps\*\help\de,\editors\web-apps\apps\*\help\es,\editors\web-apps\apps\*\help\fr,\editors\web-apps\apps\*\help\it,\editors\web-apps\apps\*\help\pt,\editors\web-apps\apps\*\help\ru,\editors\web-apps\apps\*\help\sr-Latn,\editors\web-apps\apps\*\help\tr,\editors\web-apps\apps\*\main\resources\help\de,\editors\web-apps\apps\*\main\resources\help\es,\editors\web-apps\apps\*\main\resources\help\fr,\editors\web-apps\apps\*\main\resources\help\it,\editors\web-apps\apps\*\main\resources\help\pt,\editors\web-apps\apps\*\main\resources\help\ru,\editors\web-apps\apps\*\main\resources\help\sr-Latn,\editors\web-apps\apps\*\main\resources\help\tr"; Flags: ignoreversion recursesubdirs createallsubdirs
; Visual C++ runtime, app-local: OpenOffice.exe/editors_helper.exe load from {app}, the
; converter tools (x2t.exe and others) from {app}\converter.
Source: "{#CrtDir}\msvcp140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140_1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140_2.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140_1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140.dll"; DestDir: "{app}\converter"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140_1.dll"; DestDir: "{app}\converter"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140_2.dll"; DestDir: "{app}\converter"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140.dll"; DestDir: "{app}\converter"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140_1.dll"; DestDir: "{app}\converter"; Flags: ignoreversion
#if DirExists(SourceDir + "\ai-engine")
; The built-in AI engine's licences (MIT and others), which must travel with it.
Source: "third-party\llama.cpp-LICENSES.txt"; DestDir: "{app}\ai-engine"; Flags: ignoreversion
#endif
#endif

[Icons]
Name: "{group}\Open Office"; Filename: "{app}\OpenOffice.exe"; WorkingDir: "{app}"
Name: "{group}\{cm:UninstallProgram,Open Office}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Open Office"; Filename: "{app}\OpenOffice.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\OpenOffice.exe"; Description: "{cm:LaunchProgram,Open Office}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; What the program adds next to itself later: the editor profile and the AI models downloaded in 设置.
Type: filesandordirs; Name: "{app}\openoffice-profile"
Type: filesandordirs; Name: "{app}\models"

[Code]
// 设置 → 迁移 moves the whole program folder and points this uninstall entry at the new
// place (Inno Setup: App Path). The uninstall log still names the files at the old place,
// so after a move the program is still there when the logged files are gone: remove it.
var
  MovedApp, PathState: String;
  OwnPath, HadPath: Boolean;

const
  ProductId = '{ABE6780B-54BF-4D7B-B666-31FA29478AAA}';
  CheckId = '{1B556D2B-E56A-44A2-9658-DC1A1B5BEED4}';
  UninstallRoot = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\';

function SetupId(Param: String): String;
begin
  Result := ProductId;
  if ExpandConstant('{param:OfficeInstallCheck|}') = '1' then Result := CheckId;
end;

function InitializeSetup(): Boolean;
var
  Folder: String;
begin
  Result := True;
  if SetupId('') <> CheckId then exit;
  Folder := ExpandConstant('{param:DIR|}');
  Result := WizardSilent and (Folder <> '') and not DirExists(Folder)
    and not RegKeyExists(HKCU, UninstallRoot + CheckId + '_is1');
end;

function StateKey(Id: String): String;
begin
  Result := 'Software\Open Office Project\CliPath';
  if Id = CheckId then Result := Result + 'Check';
end;

function OpenEnv(Root: LongWord; SubKey: String; Options, Access: LongWord; var Key: LongWord): Integer;
  external 'RegOpenKeyExW@advapi32.dll stdcall';
function QueryType(Key: LongWord; Name: String; Reserved: Integer; var Kind: LongWord; Data, Size: Integer): Integer;
  external 'RegQueryValueExW@advapi32.dll stdcall';
function CloseEnv(Key: LongWord): Integer;
  external 'RegCloseKey@advapi32.dll stdcall';
function NotifyEnvironment(Window, Msg, Param: LongWord; Value: String; Flags, Timeout: LongWord; var Reply: LongWord): LongWord;
  external 'SendMessageTimeoutW@user32.dll stdcall';

function ReadPath(var Value: String; var Kind: LongWord): Boolean;
var
  Key: LongWord;
begin
  Value := '';
  Kind := 2;
  Result := not RegValueExists(HKCU, 'Environment', 'Path');
  if Result then exit;
  if OpenEnv($80000001, 'Environment', 0, 1, Key) <> 0 then exit;
  Result := QueryType(Key, 'Path', 0, Kind, 0, 0) = 0;
  CloseEnv(Key);
  Result := Result and ((Kind = 1) or (Kind = 2)) and RegQueryStringValue(HKCU, 'Environment', 'Path', Value);
end;

function WritePath(Value: String; Kind: LongWord; Erase: Boolean): Boolean;
var
  Reply: LongWord;
begin
  if Erase then Result := RegDeleteValue(HKCU, 'Environment', 'Path')
  else if Kind = 1 then Result := RegWriteStringValue(HKCU, 'Environment', 'Path', Value)
  else Result := RegWriteExpandStringValue(HKCU, 'Environment', 'Path', Value);
  if Result then NotifyEnvironment($FFFF, $1A, 0, 'Environment', 2, 2000, Reply);
end;

function SameFolder(Entry, Folder: String): Boolean;
begin
  Result := (Folder <> '') and (CompareText(RemoveBackslashUnlessRoot(RemoveQuotes(Trim(Entry))), Folder) = 0);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Old, Folder, Next: String;
  Items: TArrayOfString;
  I: Integer;
  Kind, Present: LongWord;
begin
  if (CurStep <> ssPostInstall) or not WizardIsTaskSelected('addtopath') then exit;
  PathState := StateKey(SetupId(''));
  Folder := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if (Pos(';', Folder) <> 0) or not ReadPath(Old, Kind) then
    RaiseException('无法安全更新当前用户 PATH。');
  Items := StringSplit(Old, [';'], stAll);
  for I := 0 to GetArrayLength(Items)-1 do
    if SameFolder(Items[I], Folder) then exit;
  Present := 0;
  if RegValueExists(HKCU, 'Environment', 'Path') then Present := 1;
  Next := Old;
  if Next <> '' then Next := Next + ';';
  if not RegWriteDWordValue(HKCU, PathState, 'HadPath', Present) or
     not RegWriteStringValue(HKCU, PathState, 'Folder', Folder) or
     not WritePath(Next + Folder, Kind, False) then
    RaiseException('无法写入当前用户 PATH。');
end;

procedure RemoveCliPath();
var
  Old, Next, Folder: String;
  Items: TArrayOfString;
  I: Integer;
  Kind: LongWord;
  Removed: Boolean;
begin
  if not OwnPath then exit;
  if not ReadPath(Old, Kind) then exit;
  RegQueryStringValue(HKCU, PathState, 'Folder', Folder);
  Items := StringSplit(Old, [';'], stAll);
  Removed := False;
  Next := '';
  for I := GetArrayLength(Items)-1 downto 0 do begin
    if not Removed and (SameFolder(Items[I], MovedApp) or SameFolder(Items[I], Folder)) then
      Removed := True
    else begin
      if I < GetArrayLength(Items)-1-Ord(Removed) then Next := ';' + Next;
      Next := Items[I] + Next;
    end;
  end;
  if Removed then WritePath(Next, Kind, (Next = '') and not HadPath);
  RegDeleteKeyIncludingSubkeys(HKCU, PathState);
end;

function InitializeUninstall(): Boolean;
var
  Key: String;
  Present: LongWord;
begin
  // 只处理指向正在执行的卸载器的登记，避免触碰其他安装。
  Key := UninstallRoot + CheckId + '_is1';
  PathState := StateKey(CheckId);
  if not RegQueryStringValue(HKCU, Key, 'Inno Setup: App Path', MovedApp) or
     not SameFolder(MovedApp, ExtractFileDir(ExpandConstant('{uninstallexe}'))) then begin
    Key := UninstallRoot + ProductId + '_is1';
    PathState := StateKey(ProductId);
    if not RegQueryStringValue(HKCU, Key, 'Inno Setup: App Path', MovedApp) or
       not SameFolder(MovedApp, ExtractFileDir(ExpandConstant('{uninstallexe}'))) then begin
      MovedApp := '';
      Result := True;
      exit;
    end;
  end;
  MovedApp := RemoveBackslashUnlessRoot(MovedApp);
  OwnPath := RegQueryDWordValue(HKCU, PathState, 'HadPath', Present);
  HadPath := Present <> 0;
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then RemoveCliPath();
  if (CurUninstallStep = usPostUninstall) and (Length(MovedApp) > 3)
     and FileExists(AddBackslash(MovedApp) + 'OpenOffice.exe') then
    DelTree(MovedApp, True, True, True);
end;
