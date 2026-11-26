#define AppVer GetEnv("KLIP_VERSION")
[Setup]
AppName=Klip
AppVersion={#AppVer}
AppPublisher=Loop Cult
AppPublisherURL=https://loopcult.com
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
Uninstallable=yes
OutputDir=..\out
OutputBaseFilename=Klip-{#AppVer}-Windows
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
Compression=lzma2
LicenseFile=..\LICENSE

[Files]
Source: "..\stage\Klip.vst3\*"; DestDir: "{commoncf64}\VST3\Klip.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion
