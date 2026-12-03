; Inno Setup 6.3.x (Unicode). Build BOTH x64 and x86 Release first.
; ISCC.exe HKey.iss
; Override /DSourceDirX64=... and /DSourceDirX86=... for custom output directories.
; Read the installer identity from the project manifest, also for standalone ISCC builds.
#define ManifestFile FileOpen(SourcePath + "..\manifest.json")
#if !ManifestFile
  #error Cannot open manifest.json.
#endif
#define ManifestText ""
#sub ReadManifestLine
  #expr ManifestText = ManifestText + FileRead(ManifestFile) + " "
#endsub
#for {0; !FileEof(ManifestFile); 0} ReadManifestLine
#expr FileClose(ManifestFile)

; These manifest fields are plain strings without JSON escape sequences.
#define ManifestString(str Key) \
  Local[0] = Pos('"' + Key + '"', ManifestText), \
  Local[0] ? Local[1] = Trim(Copy(ManifestText, Local[0] + Len(Key) + 2)) : Error("Missing manifest field: " + Key), \
  Copy(Local[1], 1, 1) == ":" ? Local[1] = Trim(Copy(Local[1], 2)) : Error("Invalid manifest field: " + Key), \
  Copy(Local[1], 1, 1) == '"' ? Local[1] = Copy(Local[1], 2) : Error("Manifest field must be a string: " + Key), \
  Local[2] = Pos('"', Local[1]), \
  Local[2] > 1 ? Copy(Local[1], 1, Local[2] - 1) : Error("Empty or invalid manifest field: " + Key)
#define AppApplicationId ManifestString("applicationId")
#define AppVersion ManifestString("version")
; Only the executable resource comparison needs the fourth numeric component.
#define AppBinaryVersion AppVersion + ".0"

#ifndef SourceDirX64
  #define SourceDirX64 "..\bin\x64\Release"
#endif
#ifndef SourceDirX86
  #define SourceDirX86 "..\bin\Win32\Release"
#endif
#define AppExeX64 SourceDirX64 + "\HKey.exe"
#define AppExeX86 SourceDirX86 + "\HKey.exe"
#if GetVersionNumbersString(AppExeX64) != AppBinaryVersion || GetVersionNumbersString(AppExeX86) != AppBinaryVersion
  #error Both HKey executable versions must match manifest.json. Rebuild x64 and x86 Release.
#endif

[Setup]
AppId={{38C42493-6D1D-48C6-88E3-256CBF593947}
AppName=HKey
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
VersionInfoProductVersion={#AppVersion}
AppPublisher=HKey
AppPublisherURL=https://apps.vnapps.com/desktop?q=windows.hkey
DefaultDirName={autopf}\HKey
DefaultGroupName=HKey
DisableProgramGroupPage=yes
PrivilegesRequired=admin
MinVersion=6.1sp1
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename={#AppApplicationId}-{#AppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ShowLanguageDialog=yes
UsePreviousLanguage=yes
UninstallDisplayIcon={app}\HKey.exe,0

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "vi"; MessagesFile: "Languages\Vietnamese.isl"

[Files]
Source: "{#AppExeX64}"; DestDir: "{app}"; Flags: ignoreversion; Check: Is64BitInstallMode
Source: "{#AppExeX86}"; DestDir: "{app}"; Flags: ignoreversion; Check: not Is64BitInstallMode

[CustomMessages]
en.RuntimeMissing=HKey requires Microsoft Visual C++ v14 Runtime (%1). Download and install vc_redist.%1.exe from Microsoft, then click Install again to recheck.
vi.RuntimeMissing=HKey cần Microsoft Visual C++ v14 Runtime (%1). Hãy tải và cài vc_redist.%1.exe từ Microsoft, sau đó bấm Cài đặt lần nữa để kiểm tra lại.
en.RuntimeDownloadPrompt=Would you like to open the official Microsoft download page?
vi.RuntimeDownloadPrompt=Bạn có muốn mở trang tải chính thức của Microsoft không?
en.RuntimeBrowserError=Unable to open the browser. Please open the Microsoft link shown in Setup manually.
vi.RuntimeBrowserError=Không thể mở trình duyệt. Vui lòng tự mở liên kết Microsoft hiển thị trong bộ cài.
en.CloseHKey=Please exit HKey before continuing.
vi.CloseHKey=Vui lòng thoát HKey trước khi tiếp tục.

[INI]
Filename: "{app}\lang.ini"; Section: "Language"; Key: "Code"; String: "{language}"; Flags: uninsdeleteentry uninsdeletesectionifempty

[UninstallDelete]
Type: files; Name: "{app}\lang.ini"

[Icons]
Name: "{group}\HKey"; Filename: "{app}\HKey.exe"; IconFilename: "{app}\HKey.exe"; IconIndex: 0

[Run]
Filename: "{app}\HKey.exe"; Description: "{cm:LaunchProgram,HKey}"; Flags: nowait postinstall skipifsilent

[Code]
function RuntimeDownloadPage: String;
var
  Version: TWindowsVersion;
begin
  GetWindowsVersionEx(Version);
  { Current v14 packages require Windows 10; VS 2015 Update 3 supports Windows 7 SP1. }
  if Version.Major < 10 then
    Result := 'https://www.microsoft.com/en-us/download/details.aspx?id=53587'
  else
    Result := 'https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/';
end;

function RuntimeArchitecture: String;
begin
  if Is64BitInstallMode then Result := 'x64'
  else Result := 'x86';
end;

function RuntimeInstalledInView(RootKey: Integer): Boolean;
var
  Key: String;
  Installed, Major, Minor, Build: Cardinal;
begin
  Key := 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\' + RuntimeArchitecture;
  Result := False;
  if not RegQueryDWordValue(RootKey, Key, 'Installed', Installed) then Exit;
  if Installed <> 1 then Exit;
  if not RegQueryDWordValue(RootKey, Key, 'Major', Major) then Exit;
  if not RegQueryDWordValue(RootKey, Key, 'Minor', Minor) then Exit;
  if not RegQueryDWordValue(RootKey, Key, 'Bld', Build) then Exit;
  { HKey uses the VS 2015 Update 3 (v140) runtime or a compatible newer v14. }
  Result := (Major = 14) and ((Minor > 0) or (Build >= 24210));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ErrorCode: Integer;
begin
  Result := '';
  { Kiểm tra lúc bắt đầu cài, cho phép HKey mở setup GUI rồi tự thoát trước đó. }
  if CheckForMutexes('Local\HKey.Telex.Singleton') then begin
    Result := CustomMessage('CloseHKey');
    Exit;
  end;
  if RuntimeInstalledInView(HKLM32) then Exit;
  if IsWin64 then
    if RuntimeInstalledInView(HKLM64) then Exit;
  Result := FmtMessage(CustomMessage('RuntimeMissing'), [RuntimeArchitecture]) + #13#10 +
    RuntimeDownloadPage;
  Log(Result);
  { Silent installs fail with instructions, without opening UI or a browser. }
  if WizardSilent then Exit;
  if MsgBox(Result + #13#10 + #13#10 + CustomMessage('RuntimeDownloadPrompt'),
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    if not ShellExecAsOriginalUser('open', RuntimeDownloadPage, '', '', SW_SHOWNORMAL,
        ewNoWait, ErrorCode) then
      MsgBox(CustomMessage('RuntimeBrowserError'), mbError, MB_OK);
end;

function InitializeUninstall: Boolean;
begin
  Result := not CheckForMutexes('Local\HKey.Telex.Singleton');
  if not Result then MsgBox(CustomMessage('CloseHKey'), mbError, MB_OK);
end;
