# VA Combo Sequencer MCP

MCP tools for VA Combo Sequencer. With this plugin and the engine's Unreal MCP server, an MCP client such as Claude Code can list, describe, create, edit, validate and save combo graphs in the running editor.

Both engine plugins it uses are experimental in UE 5.8: Unreal MCP (ModelContextProtocol) and Toolset Registry. Their behaviour and settings can change between engine versions.

## Enable the plugins

Enable VA Combo Sequencer MCP in Edit > Plugins, or add it to the .uproject:

```json
{ "Name": "VA_ComboSequencerMCP", "Enabled": true }
```

It enables what it needs: VA_ComboSequencer, ToolsetRegistry and ModelContextProtocol, and through ToolsetRegistry also PythonScriptPlugin, EditorScriptingUtilities and FileSandbox. Restart the editor. The plugin is editor only and off by default.

## Start the server

The server is off by default. Start it in one of these ways:

- Console: `ModelContextProtocol.StartServer`, or `ModelContextProtocol.StartServer 8001` for another port. `ModelContextProtocol.StopServer` stops it.
- Command line: `-ModelContextProtocolStartServer`, with `-ModelContextProtocolPort=8001` for another port.
- Editor Preferences > General > Model Context Protocol: turn on Auto Start Server. Server Port Number (8000) and Server Url Path (/mcp) are there too.

The server speaks MCP over streamable HTTP at `http://127.0.0.1:8000/mcp` by default.

## Connect Claude Code

```
claude mcp add --transport http unreal-mcp http://127.0.0.1:8000/mcp
```

Or run `ModelContextProtocol.GenerateClientConfig ClaudeCode` in the editor console. It writes `.mcp.json` in the project folder with the same server entry.

## How the tools appear

By default the server has tool search on (Enable Tool Search in the same preferences). The client then sees three tools: `list_toolsets`, `describe_toolset` and `call_tool`. The combo graph tools are the toolset `VA_ComboSequencerMCP.VA_ComboGraphToolset`, called like this:

```
call_tool(toolset_name="VA_ComboSequencerMCP.VA_ComboGraphToolset", tool_name="describe_graph", arguments={"asset": "/Game/Combos/CG_Light"})
```

With tool search off, every tool is listed on its own, as `VA_ComboSequencerMCP.VA_ComboGraphToolset.describe_graph` and so on.

## Tools

| Tool | Arguments | Result |
|---|---|---|
| list_graphs | path | `{"graphs": [...]}` for the folder and its subfolders, /Game when empty |
| describe_graph | asset | the graph as va-combo-graph JSON |
| apply_graph | asset, json, remap | replaces the graph with the JSON, and creates the asset when missing |
| create_graph | asset | a new graph with only its Start node |
| add_node | asset, type, name, fields_json | the new node's id |
| remove_node | asset, id | |
| add_transition | asset, from_id, to_id, rule_json | the 1-based rule number |
| remove_transition | asset, id, rule | |
| set_node_fields | asset, id, fields_json | the node's id, which a new name changes |
| set_rule_fields | asset, id, rule, fields_json | |
| set_breakpoint | asset, id, enabled | the breakpoint state |
| auto_layout | asset | |
| validate_graph | asset | errors and warnings with node ids and rule numbers |
| save_graph | asset, force | the saved asset |

Every editing tool also returns `importWarnings` (unknown fields, missing assets) and the validation of the result: `errors`, `warnings` and `issues`, each issue with `severity`, `node`, `rule` and `message`.

Conventions:

- `asset` is a long package path under a mounted content root, such as `/Game/Combos/CG_Light`. `/Temp/...` also works and saves under the project's Saved folder.
- Node ids are the snake_case of the node name, made unique with _2, _3, as describe_graph shows them. `start` names the Start node in add_transition and remove_transition.
- Rule numbers start at 1, as in the graph editor.
- `type` is combo, transition or end.
- `fields_json` and `rule_json` are JSON objects with the field names describe_graph uses, for example `{"montage": "/Game/Anims/AM_Light.AM_Light", "speed": 1.2}` or `{"inputAction": "/Game/Input/IA_Light.IA_Light", "holdTime": 0.5}`. A null value puts a field back to its default.
- `remap` is a list of from=to path pairs separated by commas, empty for none. `name` is empty for an unnamed node.
- `save_graph` refuses a graph with errors unless `force` is true, as the editor's Save anyway does.
- Each result is a JSON object, which the toolset registry sends as `{"returnValue": {...}}`. A failed call comes back as an MCP error with the reason.

Every editing tool exports the graph as JSON, changes it and imports it back. That is one undo transaction per call, it validates the graph, and an open asset editor rebuilds its graph. Breakpoints are an editor setting, so set_breakpoint changes no asset.

## Safety

- Tools act only on combo graph assets, under mounted content roots.
- No tool deletes an asset. remove_node removes a node from a graph.
- save_graph saves only the named package.
- No tool reads or writes other files.

## Example session

A request to Claude Code: "Make a light combo in /Game/Combos/CG_Light: Light, then a tap to Heavy or a 0.5 s hold to Charged."

1. `create_graph(asset="/Game/Combos/CG_Light")`
2. `add_node(asset, type="combo", name="Light", fields_json={"montage": ".../AM_Light.AM_Light"})` gives id `light`. The same for `heavy` and `charged`.
3. `add_transition(asset, from_id="start", to_id="light")`
4. `add_transition(asset, from_id="light", to_id="heavy", rule_json={"inputAction": ".../IA_Attack.IA_Attack"})` gives rule 1.
5. `add_transition(asset, from_id="light", to_id="charged", rule_json={"inputAction": ".../IA_Attack.IA_Attack", "holdTime": 0.5, "bTransitionInterrupts": true})` gives rule 2.
6. `validate_graph(asset)`, then `save_graph(asset)`.
7. `describe_graph(asset)` shows the result.

## Tests

The plugin's own test module runs with `Plugins\VA_ComboSequencerTests\Scripts\RunComboTests.cmd -Suite MCP`. It calls every tool through the toolset registry, builds and checks a graph, and runs one MCP session over HTTP on port 18731: initialize, tools/list, then tools/call create_graph and describe_graph.
