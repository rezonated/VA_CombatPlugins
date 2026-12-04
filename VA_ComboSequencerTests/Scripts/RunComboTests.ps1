# Copyright (c) 2026 Vanan Andreas.
#
# Builds the editor with the test plugins, runs the VA_ComboSequencer automation suites and the Gauntlet matrix, prints a summary
# table and exits 1 when any run fails. Logs go to <project>\Saved\RunComboTests\<time>.
#
#   .\RunComboTests.ps1                                    # everything: automation with GAS off and on, Gauntlet on Legacy and Iris
#   .\RunComboTests.ps1 -Suite Net -GAS Off                # the network suites without the GAS bridge
#   .\RunComboTests.ps1 -Suite Gauntlet -Net Iris -GAS On  # the eight Gauntlet nodes in one matrix cell, then UE.EditorAutomation
#   .\RunComboTests.ps1 -Suite Editor -UI                  # adds the UI suite in a windowed editor
#   .\RunComboTests.ps1 -Suite Catalog                     # the UI state catalog: Saved\Design\Catalog and Saved\Design\VA_ComboUI_Catalog.zip
#   .\RunComboTests.ps1 -Suite MCP                         # the VA_ComboSequencerMCP tools and one MCP session over HTTP, with GAS off and on
#   .\RunComboTests.ps1 -Suite AI                          # the VA_ComboSequencerAI Behavior Tree and StateTree nodes, with GAS off and on
#   .\RunComboTests.ps1 -Suite Stress                      # the VA.ComboStress measurements with GAS off and on, then the VA.TracerStress
#                                                          # measurements once, as CSV files in <log dir>\Stress
#   .\RunComboTests.ps1 -Suite Tracer                      # the VA_Tracer tests: shapes, hit filters, backends and frame rates, then the
#                                                          # VA_ComboSequencerTracer bridge tests with GAS off and on
#   .\RunComboTests.ps1 -Suite Packaged                    # the Gauntlet nodes in packaged Windows games, Development and Shipping, which
#                                                          # PackageNetTests.ps1 makes first. -SkipPackage reuses the last packages.
#
# Headless runs skip the [UI] tests, because under -nullrhi the graph editor's node and pin widgets do not exist.
# Runs without GAS pass -DisablePlugins for the bridge, because the editor enables every plugin in the last build's receipt.
# It runs in Windows PowerShell 5.1 and in PowerShell 7. From Command Prompt, RunComboTests.cmd runs it with the same arguments.

param(
    [ValidateSet("Unit", "Editor", "Net", "GAS", "Gauntlet", "Catalog", "MCP", "AI", "Stress", "Tracer", "Packaged", "All")][string]$Suite = "All",
    [ValidateSet("Legacy", "Iris", "Both")][string]$Net = "Both",
    [ValidateSet("Off", "On", "Both")][string]$GAS = "Both",
    [ValidateSet("Development", "Shipping", "Both")][string]$Configuration = "Both",
    [switch]$UI,
    [switch]$SkipPackage
)

# The project is the nearest folder above this script that holds a .uproject, so the script works when the plugins sit in the
# project's Plugins folder and when they sit one level deeper in a submodule
$projectDir = $PSScriptRoot
while ($projectDir -and -not (Get-ChildItem "$projectDir\*.uproject" -ErrorAction SilentlyContinue)) { $projectDir = Split-Path -Parent $projectDir }
if (-not $projectDir) { throw "No .uproject in a folder above $PSScriptRoot" }
$project = Get-ChildItem "$projectDir\*.uproject" | Select-Object -First 1 -ExpandProperty FullName
$association = (Get-Content $project -Raw | ConvertFrom-Json).EngineAssociation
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

$runDir = Join-Path $projectDir ("Saved\RunComboTests\" + (Get-Date -Format "yyyyMMdd_HHmmss"))
New-Item -ItemType Directory -Force $runDir | Out-Null

$gasModes = if ($GAS -eq "Both") { @("Off", "On") } else { @($GAS) }
$netModes = if ($Net -eq "Both") { @("Legacy", "Iris") } else { @($Net) }
$pluginArgs = @{
    Off = @("-EnablePlugins=VA_ComboSequencerTests", "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests")
    On  = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerGAS,VA_ComboSequencerGASTests")
}
# -Suite MCP adds the opt-in MCP plugin, which brings the engine's ToolsetRegistry and ModelContextProtocol plugins. Only its build includes it.
$mcpPluginArgs = @{
    Off = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerMCP", "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests")
    On  = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerGAS,VA_ComboSequencerGASTests,VA_ComboSequencerMCP")
}
# -Suite AI adds the opt-in AI plugin's tests, which bring the AI plugin and the engine's StateTree plugins. Only its build includes them.
$aiPluginArgs = @{
    Off = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerAITests", "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests")
    On  = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerGAS,VA_ComboSequencerGASTests,VA_ComboSequencerAITests")
}
# -Suite Tracer adds the bridge between VA_Tracer and the combo sequencer, with its tests. Only its build and the full build include them.
$tracerPluginArgs = @{
    Off = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerTracer,VA_ComboSequencerTracerTests", "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests")
    On  = @("-EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerGAS,VA_ComboSequencerGASTests,VA_ComboSequencerTracer,VA_ComboSequencerTracerTests")
}

# Engine lines the log check ignores: the sandbox has no GameplayCue setup, every Iris PIE session's server player controllers log the
# second one once at teardown, and the editor home screen's internet check (SHomeScreen.cpp) logs the third when google.com does not
# answer within 3 seconds. The UE 5.9 MCP server logs the fourth each time it starts (ModelContextProtocolServer.cpp:585)
$ignoredLines = @(
    "LogAbilitySystem: Warning: No GameplayCueNotifyPaths were specified",
    "LogIris: Warning: SendRPC ClientSetViewTarget .* This root object is not yet replicated",
    "LogHttp: Warning: HTTP request timed out after [\d.]+ seconds URL=https://www\.google\.com/generate_204",
    "LogModelContextProtocol: Warning: Data transmitted via this plugin to your connected LLM service is Licensed Technology under the UE EULA"
)

$results = New-Object System.Collections.Generic.List[object]
function Add-Result([string]$Run, [bool]$Passed, [string]$Detail, [string]$Log) {
    $results.Add([pscustomobject]@{ Run = $Run; Result = $(if ($Passed) { "pass" } else { "FAIL" }); Detail = $Detail; Log = $Log })
    "{0}: {1} {2}" -f $Run, $(if ($Passed) { "pass" } else { "FAIL" }), $Detail
}

function Write-Summary {
    $table = $results | Format-Table -AutoSize -Wrap | Out-String -Width 400
    $table | Set-Content "$runDir\Summary.txt"
    "=== Summary ($runDir)"
    $table
}

# Runs the native command in $Command with its output in $LogPath. Windows PowerShell 5.1 turns each line that a native command writes to a
# redirected error stream into an error record, which a file redirect writes with PowerShell's error details, so the lines go in as text.
function Invoke-Logged([string]$LogPath, [scriptblock]$Command) {
    $ErrorActionPreference = "Continue"
    & $Command 2>&1 | ForEach-Object { "$_" } | Out-File $LogPath
}

function Invoke-Automation([string]$Name, [string]$Filters, [string[]]$Plugins, [switch]$Windowed) {
    $log = "$runDir\$Name.log"
    $commands = if ($Windowed) { "Automation RunTests $Filters;Quit" } else { "Automation SetTagFilter NOT [UI];RunTests $Filters;Quit" }
    $editorArgs = @($project, "-unattended", "-nosplash", "-stdout", "-ExecCmds=$commands", "-abslog=$log") + $Plugins
    if (-not $Windowed) { $editorArgs += "-nullrhi" }

    "Running $Name ($Filters)"
    & "$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" @editorArgs *> $null
    $exit = $LASTEXITCODE

    $tests = @(Select-String -Path $log -Pattern "Test Completed\. Result=\{(\w+)\} Name=\{[^}]*\} Path=\{([^}]*)\}" |
        ForEach-Object { [pscustomobject]@{ Result = $_.Matches[0].Groups[1].Value; Path = $_.Matches[0].Groups[2].Value } })
    $failed = @($tests | Where-Object { $_.Result -ne "Success" })

    # Expected messages are logged at Verbose, so a remaining Warning or Error line is unexpected. The automation controller repeats test
    # errors, which the results above already count. When the home screen's internet check cannot connect, for example through a proxy
    # that refuses it, libcurl logs warnings that name only the request's address, so every LogHttp line of that request is ignored too.
    $homeScreenRequests = @(Select-String -Path $log -Pattern "LogHttp: Warning: ([0-9A-Fa-f]+) GET https://www\.google\.com/generate_204 completed" |
        ForEach-Object { "LogHttp: Warning: $($_.Matches[0].Groups[1].Value)[: ]" })
    $unexpected = @(Select-String -Path $log -Pattern "^\[[^\]]*\]\[\s*\d+\]\w+: (Warning|Error): " | Where-Object {
            $line = $_.Line
            $line -notmatch "LogAutomationController" -and -not (($ignoredLines + $homeScreenRequests) | Where-Object { $line -match $_ })
        })

    $detail = "exit $exit, $($tests.Count) tests, $($tests.Count - $failed.Count) passed, $($unexpected.Count) unexpected log lines"
    foreach ($test in $failed) { $detail += "; $($test.Result) $($test.Path)" }
    foreach ($match in ($unexpected | Select-Object -First 5)) { $detail += "; " + ($match.Line -replace "^\[[^\]]*\]\[\s*\d+\]", "") }
    Add-Result $Name ($exit -eq 0 -and $tests.Count -gt 0 -and $failed.Count -eq 0 -and $unexpected.Count -eq 0) $detail $log
}

# Runs the tests through RunUnreal on the editor build, or on the packaged game in $Build, a staged directory of $UnrealProject
function Invoke-Gauntlet([string]$Name, [string[]]$Tests, [string[]]$Arguments, [string]$UnrealProject = $project, [string]$Build = "editor",
    [string]$BuildConfiguration = "Development") {
    $logDir = "$runDir\$Name"
    $uatLog = "$runDir\$Name.log"
    "Running $Name ($($Tests -join ','))"
    Invoke-Logged $uatLog {
        & "$engine\Engine\Build\BatchFiles\RunUAT.bat" "-ScriptsForProject=$project" RunUnreal "-project=$UnrealProject" -platform=Win64 `
            "-configuration=$BuildConfiguration" "-build=$Build" "-test=$($Tests -join ',')" "-logdir=$logDir" "-tempdir=$projectDir\Saved\GauntletTemp" @Arguments
    }
    $exit = $LASTEXITCODE

    foreach ($test in $Tests) {
        $pattern = [regex]::Escape($test) + "\S* \(.*\) result=(\w+)"
        $line = Select-String -Path $uatLog -Pattern $pattern | Select-Object -Last 1
        $result = if ($line) { $line.Matches[0].Groups[1].Value } else { "NotRun" }

        # One VA_COMBO_ROLE line per role of the VA_Combo nodes: node, role, exit code, log and the controller's results
        $detail = "$result (UAT exit $exit)"
        Select-String -Path $uatLog -Pattern "VA_COMBO_ROLE $([regex]::Escape($test)) (\S+) exit=(-?\d+) log=(.*?) \| (.*)$" | ForEach-Object {
            $values = $_.Matches[0].Groups[4].Value -split " \| " | Where-Object { $_ -match "^(runs_finished|runs_complete|steps_started|rejected|graph_running|montage_starts|first_start_position|first_start_joined|join_played_time|accepted|accepted_early|errors|ensures|charge_role|wrong_levels|event_role|payload_runs|ai_runs|ai_montage_starts)=" }
            $detail += "; $($_.Matches[0].Groups[1].Value) exit $($_.Matches[0].Groups[2].Value): $($values -join ' ')"
        }
        $testDir = Get-ChildItem $logDir -Directory -Filter "*$test*" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
        if ($testDir -and $test -like "UE.*") {
            $completed = @(Get-ChildItem $testDir -Recurse -Filter "*.log" | Select-String -Pattern "Test Completed\. Result=\{(\w+)\}")
            $passed = @($completed | Where-Object { $_.Matches[0].Groups[1].Value -eq "Success" })
            $detail += "; $($completed.Count) tests, $($passed.Count) passed"
        }
        Add-Result "$test $Name" ($result -eq "Passed") $detail $(if ($testDir) { $testDir } else { $uatLog })
    }
}

# One build of the editor target with every test plugin. The packaged suite builds its host projects instead.
if ($Suite -ne "Packaged") {
    $target = [IO.Path]::GetFileNameWithoutExtension($project) + "Editor"
    $buildLog = "$runDir\Build.log"
    "Building $target"
    Invoke-Logged $buildLog {
        & "$engine\Engine\Build\BatchFiles\Build.bat" $target Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE `
            "-EnablePlugin=VA_ComboSequencerTests+VA_ComboSequencerGAS+VA_ComboSequencerGASTests$(if ($Suite -eq "MCP") { "+VA_ComboSequencerMCP" })$(if ($Suite -in "AI", "Gauntlet", "All") { "+VA_ComboSequencerAITests" })$(if ($Suite -in "Tracer", "Stress", "All") { "+VA_Tracer+VA_TracerTests+VA_ComboSequencerTracer+VA_ComboSequencerTracerTests" })"
    }
    $buildExit = $LASTEXITCODE
    $buildWarnings = @(Select-String -Path $buildLog -Pattern ": warning |^Warning: ")
    Add-Result "Build $target" ($buildExit -eq 0 -and $buildWarnings.Count -eq 0) "exit $buildExit, $($buildWarnings.Count) warnings" $buildLog
    if ($buildExit -ne 0) {
        Write-Summary
        exit 1
    }
}

# Automation suites, once per GAS mode
$coreSuites = switch ($Suite) {
    "All" { @("Unit", "Editor", "Net") }
    "GAS" { @() }
    "Gauntlet" { @() }
    "Catalog" { @() }
    "MCP" { @() }
    "AI" { @() }
    "Stress" { @() }
    "Tracer" { @() }
    "Packaged" { @() }
    default { @($Suite) }
}
foreach ($gasMode in $gasModes) {
    $filters = @($coreSuites | ForEach-Object { "VA.ComboSequencer.$_" })
    if ($gasMode -eq "On" -and ($Suite -eq "All" -or $Suite -eq "GAS")) { $filters += "VA.ComboSequencer.GAS" }
    if ($filters.Count -gt 0) { Invoke-Automation "Automation_GAS$gasMode" ($filters -join "+") $pluginArgs[$gasMode] }
    elseif ($Suite -eq "GAS") { Write-Warning "-Suite GAS needs -GAS On or Both" }
}
if ($UI) { Invoke-Automation "Automation_UI" "VA.ComboSequencer.Editor.UI" $pluginArgs["Off"] -Windowed }
if ($Suite -eq "MCP") {
    foreach ($gasMode in $gasModes) { Invoke-Automation "MCP_GAS$gasMode" "VA.ComboSequencer.MCP" $mcpPluginArgs[$gasMode] }
}
if ($Suite -eq "AI") {
    foreach ($gasMode in $gasModes) { Invoke-Automation "AI_GAS$gasMode" "VA.ComboSequencer.AI" $aiPluginArgs[$gasMode] }
}
# VA_Tracer works without the combo sequencer, so its tests run once, without the bridges. The bridge to the combo sequencer runs its tests
# with GAS off and on.
if ($Suite -in "Tracer", "All") {
    Invoke-Automation "Tracer" "VA.Tracer." @("-EnablePlugins=VA_TracerTests",
        "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests,VA_ComboSequencerTracer,VA_ComboSequencerTracerTests")
    foreach ($gasMode in $gasModes) { Invoke-Automation "ComboTracer_GAS$gasMode" "VA.ComboSequencerTracer." $tracerPluginArgs[$gasMode] }
}
# The measurements behind the decision on threading and Mass. Each run appends its rows to the CSV files, and its log repeats them in
# VA_COMBO_STRESS lines.
if ($Suite -eq "Stress") {
    $stressDir = "$runDir\Stress"
    foreach ($gasMode in $gasModes) { Invoke-Automation "Stress_GAS$gasMode" "VA.ComboStress" ($pluginArgs[$gasMode] + "-VAStressDir=$stressDir") }
    # VA_Tracer works without the combo sequencer and GAS, so its measurements run once
    Invoke-Automation "TracerStress" "VA.TracerStress" @("-EnablePlugins=VA_TracerTests",
        "-DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests,VA_ComboSequencerTracer,VA_ComboSequencerTracerTests", "-VAStressDir=$stressDir")
    Get-ChildItem $stressDir -Filter "*.csv" -ErrorAction SilentlyContinue | ForEach-Object { "=== $($_.Name)"; Get-Content $_.FullName }
}

# The UI state catalog for the designer: the captures in a windowed editor, then the page and the mockups next to them, and the folder as a zip
if ($Suite -eq "Catalog") {
    $designDir = "$projectDir\Saved\Design"
    $catalogDir = "$designDir\Catalog"
    Remove-Item $catalogDir -Recurse -Force -ErrorAction SilentlyContinue
    Invoke-Automation "Automation_Catalog" "VA.ComboSequencer.Catalog" $pluginArgs["Off"] -Windowed

    New-Item -ItemType Directory -Force "$catalogDir\mockups" | Out-Null
    Copy-Item "$PSScriptRoot\..\Catalog\index.html" $catalogDir
    foreach ($mockup in @("VA_ComboNodeStyle_A1Wire", "VA_ComboNodeTooltip")) { Copy-Item "$designDir\$mockup.png", "$designDir\$mockup.html" "$catalogDir\mockups" }
    # The page loads the engine's own fonts from here, so the zip shows them on a machine without the engine
    New-Item -ItemType Directory -Force "$catalogDir\fonts" | Out-Null
    foreach ($font in @("Roboto-Regular", "Roboto-Medium", "Roboto-BoldCondensed", "DroidSansMono")) { Copy-Item "$engine\Engine\Content\Slate\Fonts\$font.ttf" "$catalogDir\fonts" }
    $images = @([regex]::Matches((Get-Content "$catalogDir\index.html" -Raw), 'src="([^"]+)"') | ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique)
    $missing = @($images | Where-Object { -not (Test-Path "$catalogDir\$_") })
    # Entry names with / separators. The zip code of Windows PowerShell 5.1 writes \, which unzip tools outside Windows keep in file names.
    $zip = "$designDir\VA_ComboUI_Catalog.zip"
    Remove-Item $zip -ErrorAction SilentlyContinue
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::Open($zip, "Create")
    try {
        foreach ($file in [IO.Directory]::EnumerateFiles($catalogDir, "*", "AllDirectories")) {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file, $file.Substring($catalogDir.Length).TrimStart("\").Replace("\", "/"))
        }
    }
    finally { $archive.Dispose() }
    $detail = "$($images.Count) images on the page, $($missing.Count) missing $($missing -join ' '), $zip"
    Add-Result "Catalog" ($missing.Count -eq 0 -and (Test-Path $zip)) $detail $catalogDir
}

# Gauntlet matrix: the eight nodes per Net and GAS cell, then the automation suites inside a Gauntlet editor session per GAS mode
$nodes = @("VA_ComboSmoke", "VA_ComboCheat", "VA_ComboLateJoin", "VA_ComboLatency", "VA_ComboSoak", "VA_ComboCharge", "VA_ComboEvent", "VA_ComboAI")
if ($Suite -eq "Gauntlet" -or $Suite -eq "All") {
    foreach ($gasMode in $gasModes) {
        foreach ($netMode in $netModes) {
            Invoke-Gauntlet "Gauntlet_$($netMode)_GAS$gasMode" $nodes @("-VAComboNet=$netMode", "-VAComboGAS=$gasMode")
        }
    }
    foreach ($gasMode in $gasModes) {
        $automationArgs = @("-RunTest=StartsWith:VA.ComboSequencer", "-nullrhi", "-TagFilter=NOT [UI]") + ($pluginArgs[$gasMode] | ForEach-Object { "-Args=$_" })
        Invoke-Gauntlet "EditorAutomation_GAS$gasMode" @("UE.EditorAutomation") $automationArgs
    }
}

# The same nodes in packaged Windows games, with a listen server, per configuration, GAS and Net cell. A Shipping game has no
# VA.ComboSequencer.Debug variables, which the cheating attackers of VA_ComboCheat and VA_ComboCharge need, so those two run only in Development.
if ($Suite -eq "Packaged") {
    $configurations = if ($Configuration -eq "Both") { @("Development", "Shipping") } else { @($Configuration) }
    foreach ($buildConfiguration in $configurations) {
        foreach ($gasMode in $gasModes) {
            $hostDir = "$env:TEMP\VA_NetHost_GAS$gasMode"
            $staged = "$projectDir\Saved\NetTests\GAS$gasMode\$buildConfiguration"
            if (-not $SkipPackage) {
                $packageLog = "$runDir\Package_GAS$($gasMode)_$buildConfiguration.log"
                "Packaging GAS $gasMode $buildConfiguration"
                # The script throws when a step fails
                $packaged = $true
                try { & "$PSScriptRoot\PackageNetTests.ps1" -Platform Win64 -Configuration $buildConfiguration -GAS $gasMode -HostDir $hostDir *> $packageLog }
                catch { $packaged = $false; "$_" >> $packageLog }
                Add-Result "Package GAS$gasMode $buildConfiguration" $packaged $(if ($packaged) { $staged } else { "see the log" }) $packageLog
                if (-not $packaged) { continue }
            }
            $packagedNodes = if ($buildConfiguration -eq "Shipping") { @($nodes | Where-Object { $_ -notin "VA_ComboCheat", "VA_ComboCharge" }) } else { $nodes }
            foreach ($netMode in $netModes) {
                Invoke-Gauntlet "Packaged_$($buildConfiguration)_$($netMode)_GAS$gasMode" $packagedNodes @("-VAComboNet=$netMode", "-VAComboGAS=$gasMode", "-VAComboPackaged") `
                    "$hostDir\VA_NetHost.uproject" $staged $buildConfiguration
            }
        }
    }
}

Write-Summary
if ($results | Where-Object { $_.Result -ne "pass" }) { exit 1 }
exit 0
