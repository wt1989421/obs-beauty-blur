; Inno Setup Script for OBS Beauty & Background Blur Plugin (Windows x64)
#define MyAppName "OBS 美颜与背景虚化插件 (Beauty & Blur)"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "OBS Beauty Blur"

[Setup]
AppId={{7D9E4A21-8C12-4F5A-9B3E-21F6A8C4D910}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\obs-studio
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=OBS-Beauty-Blur-{#MyAppVersion}-Windows-x64-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
DirExistsWarning=no

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Default.isl"

[Messages]
WelcomeLabel1=欢迎安装 {#MyAppName}
WelcomeLabel2=本程序将在您的电脑上安装 OBS 美颜、高级质感调色与 AI 背景虚化插件（支持 AMD / NVIDIA / Intel 显卡）。%n%n安装前建议先关闭正在运行的 OBS Studio。
SelectDirLabel3=请选择您的 OBS Studio 安装目录（默认 C:\Program Files\obs-studio）：
FinishedLabel=插件安装已完成！请重新打开 OBS Studio，右键点击摄像头来源 → 滤镜 → 添加「美颜与背景虚化 (Beauty & Blur)」。

[Files]
Source: "..\..\dist\obs-beauty-blur-windows-x64\obs-plugins\64bit\*"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\dist\obs-beauty-blur-windows-x64\data\obs-plugins\obs-beauty-blur\*"; DestDir: "{app}\data\obs-plugins\obs-beauty-blur"; Flags: ignoreversion recursesubdirs createallsubdirs
