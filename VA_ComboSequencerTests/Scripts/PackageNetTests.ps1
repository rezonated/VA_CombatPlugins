# Copyright (c) 2026 Vanan Andreas.
#
# Packages the roles of the VA_Combo Gauntlet nodes as a Development or Shipping game of a small host project, so that the multiplayer
# scenarios run in a packaged game: RunComboTests.ps1 -Suite Packaged runs them on Windows, and RunPackagedNetTests.sh on Linux.
#   .\PackageNetTests.ps1                                    # Windows Development build without the GAS plugins in
#                                                            # <project>\Saved\NetTests\GASOff\Development\Windows
#   .\PackageNetTests.ps1 -GAS On -Configuration Shipping    # Windows Shipping build with the GAS bridge and its test plugin
#   .\PackageNetTests.ps1 -Platform Linux                    # Linux build in <project>\Saved\NetTests\GAS<Off|On>\<Configuration>\Linux. Needs
#                                                            # the engine's Linux libraries and the clang toolchain that LINUX_MULTIARCH_ROOT names
# A packaged game cannot turn plugins on or off, so the GAS plugins are in the package exactly when -GAS On, and the game is VA_NetHost in
# both. The host project in -HostDir gets copies of the test plugins and of the sandbox's mannequin content, so the sandbox's own project and
# packaging settings stay as they are.
# It runs in Windows PowerShell 5.1 and in PowerShell 7. From Command Prompt, PackageNetTests.cmd runs it with the same arguments.
param(
    [ValidateSet("Win64", "Linux")][string]$Platform = "Win64",
    [ValidateSet("Development", "Shipping")][string]$Configuration = "Development",
    [ValidateSet("Off", "On")][string]$GAS = "Off",
    [string]$HostDir = "$env:TEMP\VA_NetHost_GAS$GAS",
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
if (-not $OutDir) { $OutDir = "$projectDir\Saved\NetTests" }

if ($Platform -eq "Linux") {
    # An installed engine builds Linux games only with its Linux libraries, which the Epic Games Launcher installs as a target platform
    if ((Test-Path "$engine\Engine\Build\InstalledBuild.txt") -and -not (Test-Path "$engine\Engine\Intermediate\Build\Linux")) {
        throw "The engine in $engine has no Linux libraries. The Epic Games Launcher installs them: the engine version's Options, Target Platforms, Linux."
    }
    if (-not $env:LINUX_MULTIARCH_ROOT) { $env:LINUX_MULTIARCH_ROOT = [Environment]::GetEnvironmentVariable("LINUX_MULTIARCH_ROOT", "User") }
    if (-not $env:LINUX_MULTIARCH_ROOT) { throw "LINUX_MULTIARCH_ROOT is not set. It names the clang cross toolchain for this engine version." }
}

# The plugins of the Gauntlet roles with their sources and content, without build products, and the mannequin content they load
$plugins = @("VA_ComboSequencer", "VA_ComboSequencerTests", "VA_ComboSequencerAI", "VA_ComboSequencerAITests")
if ($GAS -eq "On") { $plugins += @("VA_ComboSequencerGAS", "VA_ComboSequencerGASTests") }
foreach ($plugin in $plugins) {
    robocopy "$PSScriptRoot\..\..\$plugin" "$HostDir\Plugins\$plugin" /MIR /XD Binaries Intermediate Saved Catalog Build Scripts /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying $plugin failed, robocopy exit code $LASTEXITCODE" }
}
Get-ChildItem "$HostDir\Plugins" -Directory | Where-Object { $_.Name -notin $plugins } | Remove-Item -Recurse -Force
robocopy "$projectDir\Content\Characters\Mannequins" "$HostDir\Content\Characters\Mannequins" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "Copying the mannequin content failed, robocopy exit code $LASTEXITCODE" }

# The sandbox's engine plugins, its engine settings, its input settings, whose Enhanced Input classes the combo input needs, the test plugins,
# and the engine's empty map, where the server's URL selects the test game mode. The cook takes the generated test content, which references the mannequin animations it plays, and the mannequin's meshes and the
# engine's basic shapes, which the constructors of the test pawn and the game mode load by path.
$hostProject = "$HostDir\VA_NetHost.uproject"
New-Item -ItemType Directory -Force "$HostDir\Config" | Out-Null
$descriptor.Plugins += @($plugins | Where-Object { $_ -ne "VA_ComboSequencer" } | ForEach-Object { [pscustomobject]@{ Name = $_; Enabled = $true } })
$descriptor.TargetPlatforms = @(if ($Platform -eq "Win64") { "Windows" } else { "Linux" })
$descriptor | ConvertTo-Json -Depth 5 | Set-Content $hostProject
(Get-Content "$projectDir\Config\DefaultEngine.ini" -Raw) + @"

[/Script/EngineSettings.GameMapsSettings]
GameDefaultMap=/Engine/Maps/Entry
EditorStartupMap=/Engine/Maps/Entry
"@ | Set-Content "$HostDir\Config\DefaultEngine.ini"
Copy-Item "$projectDir\Config\DefaultInput.ini" "$HostDir\Config"
@"
[/Script/EngineSettings.GeneralProjectSettings]
ProjectName=VA Net Tests

[/Script/UnrealEd.ProjectPackagingSettings]
BuildConfiguration=PPBC_$Configuration
+DirectoriesToAlwaysCook=(Path="/VA_ComboSequencerTests/Generated")
+DirectoriesToAlwaysCook=(Path="/VA_ComboSequencerAITests/Generated")
+DirectoriesToAlwaysCook=(Path="/Game/Characters/Mannequins/Meshes")
+DirectoriesToAlwaysCook=(Path="/Engine/BasicShapes")
"@ | Set-Content "$HostDir\Config\DefaultGame.ini"

# The cook runs the host's editor, so its plugin modules are built first
$logs = "$OutDir\Logs"
New-Item -ItemType Directory -Force $logs | Out-Null
$editorLog = "$logs\EditorBuild_GAS$GAS.log"
Invoke-Logged $editorLog { & "$engine\Engine\Build\BatchFiles\Build.bat" Development Win64 "-Project=$hostProject" -TargetType=Editor -WaitMutex -NoHotReloadFromIDE }
if ($LASTEXITCODE -ne 0) { throw "The host editor build failed, see $editorLog" }

$archive = "$OutDir\GAS$GAS\$Configuration"
$log = "$logs\BuildCookRun_GAS$($GAS)_$($Platform)_$Configuration.log"
Invoke-Logged $log {
    & "$engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$hostProject" "-platform=$Platform" "-clientconfig=$Configuration" -build -cook -stage `
        -pak -archive "-archivedirectory=$archive" "-map=/Engine/Maps/Entry" -nop4 -utf8output -unattended
}
if ($LASTEXITCODE -ne 0) { throw "BuildCookRun failed, see $log" }
"Packaged in $archive\$(if ($Platform -eq "Win64") { "Windows" } else { "Linux" })"
