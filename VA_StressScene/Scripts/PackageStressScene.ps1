# Copyright (c) 2026 Vanan Andreas.
#
# Packages the VA_StressScene plugin as a Development or Shipping build of a small host project, to measure the combo sequencer and VA_Tracer on
# another machine, such as a Steam Deck.
#   .\PackageStressScene.ps1                            # Windows Development build in <project>\Saved\StressScene\Development\Windows
#   .\PackageStressScene.ps1 -Configuration Shipping    # Windows Shipping build in <project>\Saved\StressScene\Shipping\Windows
#   .\PackageStressScene.ps1 -Platform Linux            # Linux build in <project>\Saved\StressScene\<Configuration>\Linux. Needs the engine's Linux
#                                                       # libraries and the clang toolchain that LINUX_MULTIARCH_ROOT names
# Shipping compiles out the combo plugin's profiling, so the Shipping build defines VA_COMBO_PROFILING=1 for the project's modules, which keeps the
# plugin's timers, and leaves the engine as it ships. Shipping builds have no log: the scene's Scene.csv and SceneFailures.csv give the results.
# The host project in -HostDir gets copies of the plugins the scene needs and of the sandbox's mannequin content, so the sandbox's own project and
# packaging settings stay as they are, and the cook takes only the scene's content.
# Run the build with -VAStressScene. -nullrhi leaves out rendering, as in the editor stress tests:
#   <Configuration>\Windows\VA_StressHost.exe -VAStressScene -nullrhi -unattended -nosplash -VAStressDir=<directory for the CSV files>
#   <Configuration>/Linux/VA_StressHost.sh -VAStressScene -nullrhi -nosound -unattended -VAStressDir=<directory for the CSV files>
# It writes AIScale.csv, AIScaleScopes.csv and Tracer*.csv with the columns of RunComboTests.ps1 -Suite Stress, logs VA_STRESS_SCENE lines, and
# quits with exit code 0 when every check passed and 1 otherwise. A Steam Deck runs the Windows build through Proton and the Linux build natively.
# This script runs in Windows PowerShell 5.1 and in PowerShell 7. From Command Prompt, PackageStressScene.cmd runs it with the same arguments.
param(
    [ValidateSet("Win64", "Linux")][string]$Platform = "Win64",
    [ValidateSet("Development", "Shipping")][string]$Configuration = "Development",
    [string]$HostDir = "$env:TEMP\VA_StressHost",
    [string]$OutDir
)

$ErrorActionPreference = "Stop"

# Runs the native command in $Command with its output in $LogPath. Windows PowerShell 5.1 turns each line that a native command writes to a
# redirected error stream into an error, which "Stop" makes fatal, so the command runs with "Continue" and fails through its exit code.
function Invoke-Logged([string]$LogPath, [scriptblock]$Command) {
    $ErrorActionPreference = "Continue"
    & $Command 2>&1 | ForEach-Object { "$_" } | Out-File $LogPath
}

# The project is the nearest folder above this script that holds a .uproject, so the script works when the plugins sit in the
# project's Plugins folder and when they sit one level deeper in a submodule
$projectDir = $PSScriptRoot
while ($projectDir -and -not (Get-ChildItem "$projectDir\*.uproject" -ErrorAction SilentlyContinue)) { $projectDir = Split-Path -Parent $projectDir }
if (-not $projectDir) { throw "No .uproject in a folder above $PSScriptRoot" }
$project = Get-ChildItem "$projectDir\*.uproject" | Select-Object -First 1 -ExpandProperty FullName
$descriptor = Get-Content $project -Raw | ConvertFrom-Json
$association = $descriptor.EngineAssociation
$engine = (Get-ItemProperty "HKLM:\SOFTWARE\EpicGames\Unreal Engine\$association" -ErrorAction SilentlyContinue).InstalledDirectory
if (-not $engine) { $engine = (Get-ItemProperty "HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds" -ErrorAction SilentlyContinue).$association }
# The Launcher records UE 5.9 only in its manifest, not in the registry
if (-not $engine) {
    $launcherFile = Join-Path ([Environment]::GetFolderPath("CommonApplicationData")) "Epic\UnrealEngineLauncher\LauncherInstalled.dat"
    if (Test-Path $launcherFile) {
        $engine = ((Get-Content $launcherFile -Raw | ConvertFrom-Json).InstallationList | Where-Object { $_.AppName -eq "UE_$association" } | Select-Object -First 1).InstallLocation
    }
}
if (-not $engine) { throw "No engine is registered for EngineAssociation '$association'" }
if (-not $OutDir) { $OutDir = "$projectDir\Saved\StressScene" }

if ($Platform -eq "Linux") {
    # An installed engine builds Linux games only with its Linux libraries, which the Epic Games Launcher installs as a target platform
    if ((Test-Path "$engine\Engine\Build\InstalledBuild.txt") -and -not (Test-Path "$engine\Engine\Intermediate\Build\Linux")) {
        throw "The engine in $engine has no Linux libraries. The Epic Games Launcher installs them: the engine version's Options, Target Platforms, Linux."
    }
    if (-not $env:LINUX_MULTIARCH_ROOT) { $env:LINUX_MULTIARCH_ROOT = [Environment]::GetEnvironmentVariable("LINUX_MULTIARCH_ROOT", "User") }
    if (-not $env:LINUX_MULTIARCH_ROOT) { throw "LINUX_MULTIARCH_ROOT is not set. It names the clang cross toolchain for this engine version." }
}

# The scene's plugins with their sources and content, without build products, and the mannequin content they load
foreach ($plugin in "VA_ComboSequencer", "VA_ComboSequencerGAS", "VA_ComboSequencerTests", "VA_ComboSequencerGASTests", "VA_Tracer", "VA_TracerTests", "VA_StressScene") {
    robocopy "$PSScriptRoot\..\..\$plugin" "$HostDir\Plugins\$plugin" /MIR /XD Binaries Intermediate Saved Catalog Build Scripts /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying $plugin failed, robocopy exit code $LASTEXITCODE" }
}
robocopy "$projectDir\Content\Characters\Mannequins" "$HostDir\Content\Characters\Mannequins" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "Copying the mannequin content failed, robocopy exit code $LASTEXITCODE" }

# The sandbox's engine plugins and engine settings, the scene's plugins, and the engine's empty map. The cook takes the generated test content,
# the mannequin's meshes and jog animations, which the scene loads by path, and the engine's basic shapes.
$hostProject = "$HostDir\VA_StressHost.uproject"
New-Item -ItemType Directory -Force "$HostDir\Config" | Out-Null
$descriptor.Plugins += @("VA_StressScene", "VA_ComboSequencerGAS", "VA_ComboSequencerGASTests" | ForEach-Object { [pscustomobject]@{ Name = $_; Enabled = $true } })
$descriptor.TargetPlatforms = @(if ($Platform -eq "Win64") { "Windows" } else { "Linux" })
$descriptor | ConvertTo-Json -Depth 5 | Set-Content $hostProject
(Get-Content "$projectDir\Config\DefaultEngine.ini" -Raw) + @"

[/Script/EngineSettings.GameMapsSettings]
GameDefaultMap=/Engine/Maps/Entry
EditorStartupMap=/Engine/Maps/Entry
"@ | Set-Content "$HostDir\Config\DefaultEngine.ini"
@"
[/Script/EngineSettings.GeneralProjectSettings]
ProjectName=VA Stress Scene

[/Script/UnrealEd.ProjectPackagingSettings]
BuildConfiguration=PPBC_$Configuration
+DirectoriesToAlwaysCook=(Path="/VA_ComboSequencerTests/Generated")
+DirectoriesToAlwaysCook=(Path="/Game/Characters/Mannequins/Meshes")
+DirectoriesToAlwaysCook=(Path="/Game/Characters/Mannequins/Anims/Unarmed/Jog")
+DirectoriesToAlwaysCook=(Path="/Engine/BasicShapes")
"@ | Set-Content "$HostDir\Config\DefaultGame.ini"

# The cook runs the host's editor, so its plugin modules are built first
$logs = "$OutDir\Logs"
New-Item -ItemType Directory -Force $logs | Out-Null
Invoke-Logged "$logs\EditorBuild.log" { & "$engine\Engine\Build\BatchFiles\Build.bat" Development Win64 "-Project=$hostProject" -TargetType=Editor -WaitMutex -NoHotReloadFromIDE }
if ($LASTEXITCODE -ne 0) { throw "The host editor build failed, see $logs\EditorBuild.log" }

$ubtArgs = @(if ($Configuration -eq "Shipping") { "-ubtargs=-ProjectDefine:VA_COMBO_PROFILING=1" })
$log = "$logs\BuildCookRun_$($Platform)_$Configuration.log"
Invoke-Logged $log {
    & "$engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$hostProject" "-platform=$Platform" "-clientconfig=$Configuration" -build -cook -stage `
        -pak -archive "-archivedirectory=$OutDir\$Configuration" "-map=/Engine/Maps/Entry" -nop4 -utf8output -unattended @ubtArgs
}
if ($LASTEXITCODE -ne 0) { throw "BuildCookRun failed, see $log" }
"Packaged in $OutDir\$Configuration\$(if ($Platform -eq "Win64") { "Windows" } else { "Linux" })"
