# VA_CombatPlugins

Unreal Engine 5 plugins for melee combat.

## Plugins

| Plugin | What it holds |
|---|---|
| VA_Tracer | Melee hit traces. Trace windows sweep shapes along a weapon's sockets every frame and report each hit. Works without the combo sequencer. |
| VA_ComboSequencer | Graph-driven combo sequencer: combo graph assets, input, tag and event transitions, targeting, motion warping and a server-validated step protocol for online play. Works without GAS. |
| VA_ComboSequencerGAS | Runs combo nodes as locally predicted gameplay abilities. |
| VA_ComboSequencerTracer | Sends VA_Tracer hits to a combo node's Hit payloads and raises the trace window's tag as a combo event. |
| VA_ComboSequencerAI | Behavior Tree and StateTree nodes that run combo graphs. |
| VA_ComboSequencerMCP | Editor-only MCP tools that create and edit combo graphs. See its README. |
| VA_StressScene | A stress scene for a packaged Development build, started with -VAStressScene. |
| VA_TracerTests, VA_ComboSequencerTests, VA_ComboSequencerGASTests, VA_ComboSequencerTracerTests, VA_ComboSequencerAITests | Automation tests, fixtures and test content for the plugin with the same name. |

VA_Tracer and VA_ComboSequencer are enabled by default. A project enables the other plugins it uses in its .uproject file. VA_TracerTests and VA_StressScene use the mannequin content of the project they run in.

VA_ComboSequencer and VA_ComboSequencerGAS are inspired by SlasherCore by Labrintine Ltd.

## Mount it in a project

Add the repository as a submodule in the project's Plugins folder. Unreal finds plugins in subfolders, so each plugin loads from Plugins/VA_CombatPlugins/<plugin>.

```
git submodule add https://github.com/rezonated/VA_CombatPlugins Plugins/VA_CombatPlugins
```

Clone a project that mounts it with `git clone --recurse-submodules`, or run `git submodule update --init` after a plain clone.

## Run the automation tests

Enable the test plugins in the project's .uproject file, then run:

```
UnrealEditor-Cmd.exe <project>.uproject -ExecCmds="Automation RunTests VA_; Quit" -unattended -nullrhi
```