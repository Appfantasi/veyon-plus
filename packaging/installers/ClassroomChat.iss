#define AppVersion "1.0.0"

[Setup]
AppId={{F4A8B1E2-CA1C-4D75-A18A-1B4F7A6E2001}
AppName=Veyon Plus Classroom Chat
AppVersion={#AppVersion}
AppPublisher=Appfantasi
DefaultDirName={autopf}\Veyon
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
CloseApplications=yes
UninstallFilesDir={app}\uninstall-classroomchat
OutputDir=.
OutputBaseFilename=VeyonPlus-ClassroomChat-{#AppVersion}-win64-setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
WizardImageFile=ClassroomChatWizard.png
WizardSmallImageFile=ClassroomChatWizardSmall.png
UninstallDisplayName=Veyon Plus Classroom Chat
VersionInfoVersion=1.0.0.0
VersionInfoDescription=Veyon Plus Classroom Chat plugin installer
VersionInfoProductName=Veyon Plus Classroom Chat

[Files]
Source: "ClassroomChat.dll"; DestDir: "{app}\\plugins"; Flags: ignoreversion
