// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "JsonObjectWrapper.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "VA_ComboGraphToolset.generated.h"

// The comments of this class, its functions and their parameters are the descriptions an MCP client reads. The function and parameter names are
// the MCP tool and argument names, so they are snake_case.

/**
 * Tools for VA Combo Sequencer combo graph assets in the running Unreal editor: list, describe, create, edit, validate and save them. A graph
 * is va-combo-graph JSON, as describe_graph returns it. An asset is a long package path under a mounted content root, such as
 * /Game/Combos/CG_Light, or /Temp/... for scratch graphs. Nodes are addressed by id, the snake_case of the node name, and start names the
 * graph's Start node in add_transition and remove_transition. Rule numbers are 1-based. Times such as holdTime are in seconds. Each edit is
 * one undo step in the editor and returns the validation of the result. Nothing is written to disk until save_graph, which refuses a graph
 * with errors unless force is true. Every result is a JSON object under returnValue. A failed call returns an error with the reason.
 */
UCLASS(Hidden)
class VA_COMBOSEQUENCERMCP_API UVA_ComboGraphToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Lists the combo graph assets in a content folder and its subfolders. Returns {"graphs": [package paths, sorted]}.
	 * @param path Content folder under a mounted content root, for example /Game or /Game/Combos. An empty path means /Game.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper list_graphs(const FString& path);

	/**
	 * Describes a combo graph. Returns the graph as va-combo-graph JSON, version 1. "start" is the id of the first node. "nodes" lists the other
	 * nodes, each with id (snake_case of the name, made unique), guid, type, name and position [x, y]. A combo node plays a montage and lists its
	 * rules under "transitions" in order, rule 1 first, each with "to" (the target node id). A transition node jumps to the node in "to". A
	 * transition node with "targetGraph", the path of another combo graph, links to that graph: its "to" is a node id of that graph, and without
	 * "to" it enters that graph's first node. Nodes that several combos share, such as finishers, can live in one graph that way. An end
	 * node stops the combo. All other fields are node or rule properties under their own names, for example montage, speed, inputAction, holdTime
	 * (seconds), bTransitionInterrupts. Fields at their default value are left out.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper describe_graph(const FString& asset);

	/**
	 * Replaces a whole combo graph with va-combo-graph JSON, as describe_graph returns it, and creates the asset when it does not exist. Nodes
	 * match the existing nodes by guid, then by id, and keep their guid. Existing nodes that the JSON leaves out are removed. Nodes without a
	 * position are placed by the auto-layout. One undo step, not saved. Returns {"asset", "created" (true for a new asset), "importWarnings"
	 * (unknown fields, missing assets), "errors", "warnings", "issues"}, where the last three are the validation as validate_graph returns it.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param json The graph as va-combo-graph JSON text.
	 * @param remap Asset path replacements applied before assets are looked up, as from=to pairs separated by commas, for example
	 * /OldProject/=/Game/. An empty string for none.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper apply_graph(const FString& asset, const FString& json, const FString& remap);

	/**
	 * Creates a new combo graph asset that has only its Start node. Fails when any asset exists at the path. Not saved. Returns {"asset",
	 * "errors", "warnings", "issues"}.
	 * @param asset Long package path of the new graph under a mounted content root, for example /Game/Combos/CG_Light.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper create_graph(const FString& asset);

	/**
	 * Adds a node to a combo graph. The auto-layout places it unless fields_json has a position. Connect it with add_transition. One undo step,
	 * not saved. Returns {"id" (the new node's id), "importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param type combo (plays a montage and has rules), transition (jumps to another node) or end (stops the combo).
	 * @param name The node name. The node id is its snake_case form, made unique. An empty string for none, and the id becomes the type and a
	 * count, for example combo_2.
	 * @param fields_json Optional JSON object of node fields under their describe_graph names, for example {"montage":
	 * "/Game/Anims/AM_Light.AM_Light", "speed": 1.2}. It cannot set id, guid or type.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper add_node(const FString& asset, const FString& type, const FString& name, const FString& fields_json = TEXT("{}"));

	/**
	 * Removes a node from a combo graph. Rules, transition nodes and the Start node that pointed at it become unconnected. The asset itself is
	 * never deleted. One undo step, not saved. Returns {"importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param id The node id, as describe_graph shows it.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper remove_node(const FString& asset, const FString& id);

	/**
	 * Connects two nodes. From a combo node it adds a rule at the end of its transitions. A rule fires on a press of its inputAction, on its
	 * gameplayEvent, or with neither when the node ends. It can also require a movement direction, "direction" (Neutral for no movement input,
	 * Forward, Back, Left or Right) relative to the camera, or to the target with "directionSpace": "Target", and a held "modifierAction". It can
	 * start the node it enters at a montage section, "startSection", and blend that node in over "blendInTime" seconds with "bOverrideBlendIn": true,
	 * which also blends the node it leaves out over that time. From a transition node, or from start, it sets the single output, and a transition
	 * node that linked to another graph jumps inside this graph from then on. One undo step, not saved.
	 * Returns {"rule" (the 1-based rule number, 1 for start and transition nodes), "importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param from_id The id of the node the transition leaves, or start for the graph's Start node.
	 * @param to_id The id of the node the transition goes to.
	 * @param rule_json Optional JSON object of rule fields, for a combo node only, for example {"inputAction": "/Game/Input/IA_Light.IA_Light",
	 * "holdTime": 0.5, "bTransitionInterrupts": true}. holdTime is in seconds, 0 for a tap.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper add_transition(const FString& asset, const FString& from_id, const FString& to_id, const FString& rule_json = TEXT("{}"));

	/**
	 * Removes a rule from a combo node, and the later rules move up by one. On a transition node or start, rule 1 removes the single output. One
	 * undo step, not saved. Returns {"importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param id The node id, or start for the graph's Start node.
	 * @param rule The 1-based rule number, as describe_graph lists the rules and as the graph editor numbers them.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper remove_transition(const FString& asset, const FString& id, int32 rule);

	/**
	 * Sets fields of a node. Fields that are not given keep their value, and a null value puts a field back to its default. One undo step, not
	 * saved. Returns {"id" (the node's id after the change), "importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param id The node id.
	 * @param fields_json JSON object of node fields under their describe_graph names, for example {"speed": 1.25, "name": "Heavy"}. It cannot set
	 * id, guid or type. A new name changes the id. On a transition node, {"targetGraph": "/Game/Combos/CG_Finishers.CG_Finishers", "to": "finisher"}
	 * links it to a node of another graph, and "to": null enters that graph's first node.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper set_node_fields(const FString& asset, const FString& id, const FString& fields_json);

	/**
	 * Sets fields of one rule of a combo node. Fields that are not given keep their value, a null value puts a field back to its default, and "to"
	 * changes the target node. One undo step, not saved. Returns {"rule", "importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param id The combo node id.
	 * @param rule The 1-based rule number.
	 * @param fields_json JSON object of rule fields, for example {"bTransitionInterrupts": true, "holdTime": 0.5}, {"direction": "Back",
	 * "modifierAction": "/Game/Input/IA_Guard.IA_Guard"} or {"startSection": "Recovery", "bOverrideBlendIn": true, "blendInTime": 0.05}. holdTime
	 * and blendInTime are in seconds.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper set_rule_fields(const FString& asset, const FString& id, int32 rule, const FString& fields_json);

	/**
	 * Sets or clears the editor breakpoint of a combo node. A breakpoint pauses Play In Editor when the node starts. Breakpoints are an editor
	 * setting, not part of the asset, so this changes no asset and is not an undo step. Returns {"id", "breakpoint" (the state after the call)}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param id The combo node id.
	 * @param enabled true to set the breakpoint, false to clear it.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper set_breakpoint(const FString& asset, const FString& id, bool enabled);

	/**
	 * Places every node of a combo graph again: one column per depth from the Start node, rules in order down each column, no overlaps, Start
	 * leftmost. One undo step, not saved. Returns {"importWarnings", "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper auto_layout(const FString& asset);

	/**
	 * Validates a combo graph. An error means the runtime cannot do what the graph shows, and save_graph refuses the graph. A warning means it
	 * runs as drawn but is probably a mistake. Returns {"errors" (count), "warnings" (count), "issues": [{"severity" (error or warning), "node"
	 * (the node id, or start), "rule" (the 1-based rule number, only when the issue is about a rule), "message"}]}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper validate_graph(const FString& asset);

	/**
	 * Saves a combo graph asset to disk, and only that package. A graph with validation errors is refused unless force is true, as the editor's
	 * "Save anyway" does, and the error lists the errors. Returns {"saved" (the package path), "errors", "warnings", "issues"}.
	 * @param asset Long package path of the graph under a mounted content root, for example /Game/Combos/CG_Light.
	 * @param force true to save even when the graph has errors. Optional, false by default.
	 */
	UFUNCTION(meta = (AICallable), Category = "Combo Graph")
	static FJsonObjectWrapper save_graph(const FString& asset, bool force = false);
};
