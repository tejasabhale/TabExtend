#define MyAppName "TabExtend"
#ifndef MyAppVersion
  #define MyAppVersion "1.0.0"
#endif
#define MyAppPublisher "TabExtend"
#define MyAppURL "https://github.com/tejasabhale/TabExtend"
#define MyAppExeName "TabExtend.exe"

#ifndef StagingDir
  #define StagingDir "..\dist\staging"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist\release"
#endif

[Setup]
AppId={{7D5B9B5E-6D2C-4E6B-8C91-1C5E3F9A4401}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=TabExtendSetup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=force
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#StagingDir}\TabExtend.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\TabExtendDriverSetup.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\tools\adb.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#StagingDir}\tools\AdbWinApi.dll"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#StagingDir}\tools\AdbWinUsbApi.dll"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#StagingDir}\driver\TabExtendIdd.dll"; DestDir: "{app}\driver"; Flags: ignoreversion
Source: "{#StagingDir}\driver\TabExtendIdd.inf"; DestDir: "{app}\driver"; Flags: ignoreversion
Source: "{#StagingDir}\driver\TabExtendIdd.cat"; DestDir: "{app}\driver"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\TabExtendDriverSetup.exe"; Parameters: "--uninstall"; Flags: runhidden waituntilterminated; RunOnceId: "TabExtendDriverUninstall"

[Code]
var
  DriverInstallError: String;

function InstallVirtualDisplayDriver(): Boolean;
var
  ResultCode: Integer;
  HelperPath, InfPath: String;
begin
  Result := True;
  HelperPath := ExpandConstant('{app}\TabExtendDriverSetup.exe');
  InfPath := ExpandConstant('{app}\driver\TabExtendIdd.inf');

  if not Exec(HelperPath, '--install "' + InfPath + '"', ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    DriverInstallError := 'Failed to launch TabExtendDriverSetup.exe (system error ' + IntToStr(ResultCode) + ').';
    Result := False;
    exit;
  end;

  if ResultCode <> 0 then
  begin
    if ResultCode = 2 then
      DriverInstallError := 'Virtual display driver production signature verification failed. TabExtend will not install an untrusted or test-signed driver.'
    else
      DriverInstallError := 'Virtual display driver installation failed (exit code ' + IntToStr(ResultCode) + ').';
    Result := False;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    if not InstallVirtualDisplayDriver() then
    begin
      MsgBox(DriverInstallError + #13#10#13#10 + 'Installation cannot continue.', mbCriticalError, MB_OK);
      Abort;
    end;
  end;
end;
