// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphToolset.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "Graph/VA_GraphValidation.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/FeedbackContext.h"
#include "Misc/PackageName.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/ValueOrError.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboGraphJson.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_GraphAssetEditorApp.h"

namespace VA_ComboGraphToolsetPrivate
{
	using FResult = TValueOrError<TSharedRef<FJsonObject>, FString>;

	// Runs a tool and turns its error into a script error, which the toolset registry returns to the MCP client as a failed call. The registry
	// writes the wrapped object as a JSON object, not as text.
	FJsonObjectWrapper Run(TFunctionRef<FResult()> Tool)
	{
		FJsonObjectWrapper Wrapper;
		FResult Result = Tool();
		if (Result.HasError())
		{
			UKismetSystemLibrary::RaiseScriptError(Result.GetError());
			return Wrapper;
		}
		Wrapper.JsonObject = Result.GetValue();
		return Wrapper;
	}

	FString WriteJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Json;
		FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
		return Json;
	}

	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
		return Object;
	}

	// An empty text is an empty object
	TValueOrError<TSharedRef<FJsonObject>, FString> ParseFields(const FString& Json, const TCHAR* ParamName)
	{
		if (Json.TrimStartAndEnd().IsEmpty())
		{
			return MakeValue(MakeShared<FJsonObject>());
		}
		const TSharedPtr<FJsonObject> Object = ParseObject(Json);
		if (!Object)
		{
			return MakeError(FString::Printf(TEXT("%s is not a JSON object."), ParamName));
		}
		return MakeValue(Object.ToSharedRef());
	}

	// Copies Fields into Target. A null value removes the field, which the import reads as its default.
	void MergeFields(FJsonObject& Target, const FJsonObject& Fields)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Fields.Values)
		{
			if (Field.Value->IsNull())
			{
				Target.RemoveField(Field.Key);
			}
			else
			{
				Target.SetField(Field.Key, Field.Value);
			}
		}
	}

	TValueOrError<FString, FString> ToPackageName(const FString& Asset)
	{
		const FString PackageName = FPackageName::ObjectPathToPackageName(Asset.TrimStartAndEnd());

		// /Temp is the editor's scratch root, saved under the project's Saved folder
		if (!FPackageName::IsValidLongPackageName(PackageName)
			&& !(PackageName.StartsWith(TEXT("/Temp/")) && FPackageName::IsValidLongPackageName(PackageName, true)))
		{
			return MakeError(
				FString::Printf(TEXT("\"%s\" is not a long package path under a mounted content root, for example /Game/Combos/CG_Light."), *Asset));
		}
		return MakeValue(PackageName);
	}

	bool AssetExists(const FString& PackageName)
	{
		return FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName);
	}

	TValueOrError<UVA_GraphAsset*, FString> LoadGraph(const FString& Asset)
	{
		TValueOrError<FString, FString> PackageName = ToPackageName(Asset);
		if (PackageName.HasError())
		{
			return MakeError(PackageName.StealError());
		}

		const FString ObjectPath = PackageName.GetValue() + TEXT(".") + FPackageName::GetShortName(PackageName.GetValue());
		UObject* Object = FindObject<UObject>(nullptr, *ObjectPath);
		if (!Object && FPackageName::DoesPackageExist(PackageName.GetValue()))
		{
			Object = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (!Object)
		{
			return MakeError(FString::Printf(TEXT("There is no asset at %s."), *PackageName.GetValue()));
		}

		UVA_GraphAsset* Graph = Cast<UVA_GraphAsset>(Object);
		if (!Graph)
		{
			return MakeError(FString::Printf(TEXT("%s is a %s, not a combo graph asset."), *PackageName.GetValue(), *Object->GetClass()->GetName()));
		}
		return MakeValue(Graph);
	}

	UVA_GraphAsset* CreateGraphAsset(const FString& PackageName)
	{
		UPackage* Package = CreatePackage(*PackageName);
		Package->MarkAsFullyLoaded();
		UVA_GraphAsset* Graph = NewObject<UVA_GraphAsset>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Graph);
		return Graph;
	}

	// The id of the node whose node info has Guid
	FString FindId(const UVA_GraphAsset& Graph, const FGuid& Guid)
	{
		const int32 NodeIndex = Graph.Nodes.IndexOfByPredicate([&Guid](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeGuid == Guid; });
		const TArray<FString> Ids = VA_ComboGraphJson::MakeNodeIds(Graph);
		return Ids.IsValidIndex(NodeIndex) ? Ids[NodeIndex] : FString();
	}

	// Result fields first, then the import warnings when there was an import, then the validation issues
	TSharedRef<FJsonObject> MakeResult(
		const UVA_GraphAsset& Graph, const TSharedRef<FJsonObject>& Result, const TArray<FText>* ImportWarnings, TConstArrayView<FVA_GraphIssue> Issues)
	{
		if (ImportWarnings)
		{
			TArray<TSharedPtr<FJsonValue>> Warnings;
			for (const FText& Warning : *ImportWarnings)
			{
				Warnings.Add(MakeShared<FJsonValueString>(Warning.ToString()));
			}
			Result->SetArrayField(TEXT("importWarnings"), Warnings);
		}

		const TArray<FString> Ids = VA_ComboGraphJson::MakeNodeIds(Graph);
		const int32 NumErrors = VA_GraphValidation::CountErrors(Issues);
		Result->SetNumberField(TEXT("errors"), NumErrors);
		Result->SetNumberField(TEXT("warnings"), Issues.Num() - NumErrors);

		TArray<TSharedPtr<FJsonValue>> IssueValues;
		for (const FVA_GraphIssue& Issue : Issues)
		{
			const TSharedRef<FJsonObject> IssueObject = MakeShared<FJsonObject>();
			IssueObject->SetStringField(TEXT("severity"), Issue.Severity == EVA_GraphIssueSeverity::Error ? TEXT("error") : TEXT("warning"));
			IssueObject->SetStringField(TEXT("node"), Issue.NodeIndex == Graph.StartNodeIndex ? FString(TEXT("start"))
													  : Ids.IsValidIndex(Issue.NodeIndex)     ? Ids[Issue.NodeIndex]
																							  : FString());
			if (Issue.RuleIndex != INDEX_NONE)
			{
				IssueObject->SetNumberField(TEXT("rule"), Issue.RuleIndex + 1);
			}
			IssueObject->SetStringField(TEXT("message"), Issue.Message.ToString());
			IssueValues.Add(MakeShared<FJsonValueObject>(IssueObject));
		}
		Result->SetArrayField(TEXT("issues"), IssueValues);
		return Result;
	}

	// The graph's JSON for one edit. Nodes is the "nodes" array, written back by Commit.
	struct FGraphEdit
	{
		UVA_GraphAsset* Graph = nullptr;
		TSharedPtr<FJsonObject> Root;
		TArray<TSharedPtr<FJsonValue>> Nodes;

		int32 FindNodeIndex(const FString& Id) const
		{
			return Nodes.IndexOfByPredicate([&Id](const TSharedPtr<FJsonValue>& Node) { return Node->AsObject()->GetStringField(TEXT("id")) == Id; });
		}

		TValueOrError<TSharedRef<FJsonObject>, FString> FindNode(const FString& Id) const
		{
			const int32 NodeIndex = FindNodeIndex(Id);
			if (NodeIndex == INDEX_NONE)
			{
				TArray<FString> Ids;
				for (const TSharedPtr<FJsonValue>& Node : Nodes)
				{
					Ids.Add(Node->AsObject()->GetStringField(TEXT("id")));
				}
				return MakeError(FString::Printf(TEXT("No node has the id \"%s\". The node ids are: %s."), *Id, *FString::Join(Ids, TEXT(", "))));
			}
			return MakeValue(Nodes[NodeIndex]->AsObject().ToSharedRef());
		}

		// The rules of a combo node, error for other node types and rule numbers out of range unless bCheckRule is false.
		TValueOrError<TArray<TSharedPtr<FJsonValue>>, FString> GetRules(const FJsonObject& Node, const FString& Id, int32 Rule, bool bCheckRule = true) const
		{
			if (Node.GetStringField(TEXT("type")) != TEXT("combo"))
			{
				return MakeError(FString::Printf(TEXT("%s is a %s node. Only combo nodes have rules."), *Id, *Node.GetStringField(TEXT("type"))));
			}

			const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
			TArray<TSharedPtr<FJsonValue>> Result = Node.TryGetArrayField(TEXT("transitions"), Rules) ? *Rules : TArray<TSharedPtr<FJsonValue>>();
			if (bCheckRule && (Rule < 1 || Rule > Result.Num()))
			{
				return MakeError(FString::Printf(TEXT("%s has %d %s. Rule numbers start at 1, so rule %d does not exist."), *Id, Result.Num(),
					Result.Num() == 1 ? TEXT("rule") : TEXT("rules"), Rule));
			}
			return MakeValue(MoveTemp(Result));
		}
	};

	TValueOrError<FGraphEdit, FString> BeginEdit(const FString& Asset)
	{
		TValueOrError<UVA_GraphAsset*, FString> Graph = LoadGraph(Asset);
		if (Graph.HasError())
		{
			return MakeError(Graph.StealError());
		}

		FGraphEdit Edit;
		Edit.Graph = Graph.GetValue();
		Edit.Root = ParseObject(VA_ComboGraphJson::ExportGraph(*Edit.Graph));
		Edit.Nodes = Edit.Root->GetArrayField(TEXT("nodes"));
		return MakeValue(MoveTemp(Edit));
	}

	// Imports the changed JSON, in one undo transaction. Result holds the tool's own fields.
	FResult CommitEdit(FGraphEdit& Edit, const TSharedRef<FJsonObject>& Result)
	{
		Edit.Root->SetArrayField(TEXT("nodes"), Edit.Nodes);
		FVA_ComboGraphJsonImportReport Report;
		if (!VA_ComboGraphJson::ImportGraph(*Edit.Graph, WriteJson(Edit.Root.ToSharedRef()), {}, Report))
		{
			return MakeError(Report.Error.ToString());
		}
		return MakeValue(MakeResult(*Edit.Graph, Result, &Report.Warnings, Report.Issues));
	}

	TValueOrError<TSharedRef<FJsonObject>, FString> ParseNodeFields(const FString& Json)
	{
		TValueOrError<TSharedRef<FJsonObject>, FString> Fields = ParseFields(Json, TEXT("fields_json"));
		if (Fields.HasValue()
			&& (Fields.GetValue()->HasField(TEXT("id")) || Fields.GetValue()->HasField(TEXT("guid")) || Fields.GetValue()->HasField(TEXT("type"))))
		{
			return MakeError(FString(TEXT("fields_json cannot set id, guid or type.")));
		}
		return Fields;
	}

	// An open asset editor shows breakpoints on its own nodes
	void ShowBreakpoint(const UVA_GraphAsset& Graph, const FGuid& NodeGuid, bool bEnabled)
	{
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		IAssetEditorInstance* Instance = Subsystem ? Subsystem->FindEditorForAsset(const_cast<UVA_GraphAsset*>(&Graph), false) : nullptr;
		const FVA_GraphAssetEditorApp* App =
			Instance && Instance->GetEditorName() == FVA_GraphAssetEditorApp::ToolkitName ? static_cast<FVA_GraphAssetEditorApp*>(Instance) : nullptr;
		const UEdGraph* WorkingGraph = App ? App->GetWorkingGraph() : nullptr;
		if (!WorkingGraph)
		{
			return;
		}
		for (UEdGraphNode* Node : WorkingGraph->Nodes)
		{
			UVA_EdGraphNodeBase* EdNode = Cast<UVA_EdGraphNodeBase>(Node);
			if (EdNode && EdNode->GetNodeInfo() && EdNode->GetNodeInfo()->NodeGuid == NodeGuid)
			{
				EdNode->bHasBreakpoint = bEnabled;
			}
		}
	}
} // namespace VA_ComboGraphToolsetPrivate

FJsonObjectWrapper UVA_ComboGraphToolset::list_graphs(const FString& path)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&path]() -> FResult
		{
			FString Folder = path.TrimStartAndEnd();
			Folder = Folder.IsEmpty() ? FString(TEXT("/Game")) : Folder;
			Folder.RemoveFromEnd(TEXT("/"));
			if (!FPackageName::IsValidPath(Folder) && Folder != TEXT("/Temp") && !Folder.StartsWith(TEXT("/Temp/")))
			{
				return MakeError(FString::Printf(TEXT("\"%s\" is not a content folder under a mounted content root, for example /Game/Combos."), *path));
			}

			FARFilter Filter;
			Filter.PackagePaths.Add(FName(*Folder));
			Filter.bRecursivePaths = true;
			Filter.ClassPaths.Add(UVA_GraphAsset::StaticClass()->GetClassPathName());
			Filter.bRecursiveClasses = true;
			TArray<FAssetData> Assets;
			IAssetRegistry::GetChecked().GetAssets(Filter, Assets);
			Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });

			TArray<TSharedPtr<FJsonValue>> Graphs;
			for (const FAssetData& Asset : Assets)
			{
				Graphs.Add(MakeShared<FJsonValueString>(Asset.PackageName.ToString()));
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("graphs"), Graphs);
			return MakeValue(Result);
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::describe_graph(const FString& asset)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset]() -> FResult
		{
			TValueOrError<UVA_GraphAsset*, FString> Graph = LoadGraph(asset);
			if (Graph.HasError())
			{
				return MakeError(Graph.StealError());
			}
			// Numbers keep their text, so 0.1 stays 0.1
			TSharedPtr<FJsonObject> Root;
			FJsonSerializer::Deserialize(
				TJsonReaderFactory<>::Create(VA_ComboGraphJson::ExportGraph(*Graph.GetValue())), Root, FJsonSerializer::EFlags::StoreNumbersAsStrings);
			return MakeValue(Root.ToSharedRef());
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::apply_graph(const FString& asset, const FString& json, const FString& remap)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &json, &remap]() -> FResult
		{
			FVA_ComboGraphJsonImportOptions Options;
			TArray<FString> Pairs;
			remap.ParseIntoArray(Pairs, TEXT(","));
			for (const FString& Pair : Pairs)
			{
				FString From;
				FString To;
				if (!Pair.TrimStartAndEnd().Split(TEXT("="), &From, &To) || From.IsEmpty())
				{
					return MakeError(FString::Printf(TEXT("remap takes from=to pairs separated by commas, not \"%s\"."), *Pair));
				}
				Options.Remaps.Emplace(From, To);
			}

			TValueOrError<FString, FString> PackageName = ToPackageName(asset);
			if (PackageName.HasError())
			{
				return MakeError(PackageName.StealError());
			}
			const bool bCreate = !AssetExists(PackageName.GetValue());
			TValueOrError<UVA_GraphAsset*, FString> Graph =
				bCreate ? TValueOrError<UVA_GraphAsset*, FString>(MakeValue(CreateGraphAsset(PackageName.GetValue()))) : LoadGraph(asset);
			if (Graph.HasError())
			{
				return MakeError(Graph.StealError());
			}

			FVA_ComboGraphJsonImportReport Report;
			if (!VA_ComboGraphJson::ImportGraph(*Graph.GetValue(), json, Options, Report))
			{
				return MakeError(FString::Printf(TEXT("The JSON was not imported. %s"), *Report.Error.ToString()));
			}

			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("asset"), PackageName.GetValue());
			Result->SetBoolField(TEXT("created"), bCreate);
			return MakeValue(MakeResult(*Graph.GetValue(), Result, &Report.Warnings, Report.Issues));
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::create_graph(const FString& asset)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset]() -> FResult
		{
			TValueOrError<FString, FString> PackageName = ToPackageName(asset);
			if (PackageName.HasError())
			{
				return MakeError(PackageName.StealError());
			}
			if (AssetExists(PackageName.GetValue()))
			{
				return MakeError(FString::Printf(TEXT("An asset already exists at %s."), *PackageName.GetValue()));
			}

			// An empty graph JSON gives the Start node
			UVA_GraphAsset* Graph = CreateGraphAsset(PackageName.GetValue());
			FVA_ComboGraphJsonImportReport Report;
			const FString EmptyGraph = FString::Printf(TEXT("{\"schema\":\"%s\",\"version\":%d}"), VA_ComboGraphJson::Schema, VA_ComboGraphJson::Version);
			if (!VA_ComboGraphJson::ImportGraph(*Graph, EmptyGraph, {}, Report))
			{
				return MakeError(Report.Error.ToString());
			}

			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("asset"), PackageName.GetValue());
			return MakeValue(MakeResult(*Graph, Result, nullptr, Report.Issues));
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::add_node(const FString& asset, const FString& type, const FString& name, const FString& fields_json)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &type, &name, &fields_json]() -> FResult
		{
			if (type != TEXT("combo") && type != TEXT("transition") && type != TEXT("end"))
			{
				return MakeError(FString::Printf(TEXT("type is \"%s\". It must be combo, transition or end."), *type));
			}
			TValueOrError<TSharedRef<FJsonObject>, FString> Fields = ParseNodeFields(fields_json);
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Fields.HasError() || Edit.HasError())
			{
				return MakeError(Edit.HasError() ? Edit.StealError() : Fields.StealError());
			}

			// The guid finds the new node after the import, whatever id its name gives
			const FGuid Guid = FGuid::NewGuid();
			const TSharedRef<FJsonObject> Node = MakeShared<FJsonObject>();
			Node->SetStringField(TEXT("guid"), Guid.ToString());
			Node->SetStringField(TEXT("type"), type);
			if (!name.IsEmpty())
			{
				Node->SetStringField(TEXT("name"), name);
			}
			MergeFields(*Node, *Fields.GetValue());
			Edit.GetValue().Nodes.Add(MakeShared<FJsonValueObject>(Node));

			// The id goes first in the result and is known after the import
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("id"), FString());
			FResult Committed = CommitEdit(Edit.GetValue(), Result);
			if (Committed.HasValue())
			{
				Result->SetStringField(TEXT("id"), FindId(*Edit.GetValue().Graph, Guid));
			}
			return Committed;
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::remove_node(const FString& asset, const FString& id)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &id]() -> FResult
		{
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Edit.HasError())
			{
				return MakeError(Edit.StealError());
			}
			FGraphEdit& Graph = Edit.GetValue();
			TValueOrError<TSharedRef<FJsonObject>, FString> Node = Graph.FindNode(id);
			if (Node.HasError())
			{
				return MakeError(Node.StealError());
			}
			Graph.Nodes.RemoveAt(Graph.FindNodeIndex(id));

			// Every output that pointed at the node becomes unconnected
			FString Target;
			if (Graph.Root->TryGetStringField(TEXT("start"), Target) && Target == id)
			{
				Graph.Root->RemoveField(TEXT("start"));
			}
			for (const TSharedPtr<FJsonValue>& Other : Graph.Nodes)
			{
				// The "to" of a link names a node of the graph it links to
				if (!Other->AsObject()->HasField(TEXT("targetGraph")) && Other->AsObject()->TryGetStringField(TEXT("to"), Target) && Target == id)
				{
					Other->AsObject()->RemoveField(TEXT("to"));
				}
				const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
				for (int32 RuleIndex = 0; Other->AsObject()->TryGetArrayField(TEXT("transitions"), Rules) && RuleIndex < Rules->Num(); ++RuleIndex)
				{
					if ((*Rules)[RuleIndex]->AsObject()->TryGetStringField(TEXT("to"), Target) && Target == id)
					{
						(*Rules)[RuleIndex]->AsObject()->RemoveField(TEXT("to"));
					}
				}
			}
			return CommitEdit(Graph, MakeShared<FJsonObject>());
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::add_transition(const FString& asset, const FString& from_id, const FString& to_id, const FString& rule_json)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &from_id, &to_id, &rule_json]() -> FResult
		{
			TValueOrError<TSharedRef<FJsonObject>, FString> Fields = ParseFields(rule_json, TEXT("rule_json"));
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Fields.HasError() || Edit.HasError())
			{
				return MakeError(Edit.HasError() ? Edit.StealError() : Fields.StealError());
			}
			FGraphEdit& Graph = Edit.GetValue();
			if (TValueOrError<TSharedRef<FJsonObject>, FString> Target = Graph.FindNode(to_id); Target.HasError())
			{
				return MakeError(Target.StealError());
			}

			const bool bHasFields = !Fields.GetValue()->Values.IsEmpty();
			int32 Rule = 1;
			if (from_id == TEXT("start"))
			{
				if (bHasFields)
				{
					return MakeError(FString(TEXT("The Start node's output has no rule fields, so rule_json must be empty.")));
				}
				Graph.Root->SetStringField(TEXT("start"), to_id);
			}
			else
			{
				TValueOrError<TSharedRef<FJsonObject>, FString> FromNode = Graph.FindNode(from_id);
				if (FromNode.HasError())
				{
					return MakeError(FromNode.StealError());
				}
				const TSharedRef<FJsonObject> From = FromNode.GetValue();
				const FString FromType = From->GetStringField(TEXT("type"));
				if (FromType == TEXT("combo"))
				{
					if (Fields.GetValue()->HasField(TEXT("to")))
					{
						return MakeError(FString(TEXT("rule_json cannot set to, to_id names the target.")));
					}
					const TSharedRef<FJsonObject> NewRule = MakeShared<FJsonObject>();
					NewRule->SetStringField(TEXT("to"), to_id);
					MergeFields(*NewRule, *Fields.GetValue());
					TArray<TSharedPtr<FJsonValue>> Rules = Graph.GetRules(*From, from_id, 0, false).GetValue();
					Rules.Add(MakeShared<FJsonValueObject>(NewRule));
					From->SetArrayField(TEXT("transitions"), Rules);
					Rule = Rules.Num();
				}
				else if (FromType == TEXT("transition"))
				{
					if (bHasFields)
					{
						return MakeError(FString(TEXT("A transition node's output has no rule fields, so rule_json must be empty.")));
					}
					// As linking it in the graph editor does. to_id names a node of this graph, so a link to another graph ends.
					From->SetStringField(TEXT("to"), to_id);
					From->SetStringField(TEXT("transitionType"), TEXT("NamedNode"));
					From->RemoveField(TEXT("targetGraph"));
				}
				else
				{
					return MakeError(FString::Printf(TEXT("%s is an end node, which has no outputs."), *from_id));
				}
			}

			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetNumberField(TEXT("rule"), Rule);
			return CommitEdit(Graph, Result);
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::remove_transition(const FString& asset, const FString& id, int32 rule)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &id, rule]() -> FResult
		{
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Edit.HasError())
			{
				return MakeError(Edit.StealError());
			}
			FGraphEdit& Graph = Edit.GetValue();

			if (id == TEXT("start"))
			{
				if (rule != 1)
				{
					return MakeError(FString::Printf(TEXT("The Start node has one output, rule 1, so rule %d does not exist."), rule));
				}
				Graph.Root->RemoveField(TEXT("start"));
				return CommitEdit(Graph, MakeShared<FJsonObject>());
			}

			TValueOrError<TSharedRef<FJsonObject>, FString> Node = Graph.FindNode(id);
			if (Node.HasError())
			{
				return MakeError(Node.StealError());
			}
			if (Node.GetValue()->GetStringField(TEXT("type")) == TEXT("transition"))
			{
				if (rule != 1)
				{
					return MakeError(FString::Printf(TEXT("%s is a transition node with one output, rule 1, so rule %d does not exist."), *id, rule));
				}
				Node.GetValue()->RemoveField(TEXT("to"));
				return CommitEdit(Graph, MakeShared<FJsonObject>());
			}

			TValueOrError<TArray<TSharedPtr<FJsonValue>>, FString> Rules = Graph.GetRules(*Node.GetValue(), id, rule);
			if (Rules.HasError())
			{
				return MakeError(Rules.StealError());
			}
			Rules.GetValue().RemoveAt(rule - 1);
			Node.GetValue()->SetArrayField(TEXT("transitions"), Rules.GetValue());
			return CommitEdit(Graph, MakeShared<FJsonObject>());
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::set_node_fields(const FString& asset, const FString& id, const FString& fields_json)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &id, &fields_json]() -> FResult
		{
			TValueOrError<TSharedRef<FJsonObject>, FString> Fields = ParseNodeFields(fields_json);
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Fields.HasError() || Edit.HasError())
			{
				return MakeError(Edit.HasError() ? Edit.StealError() : Fields.StealError());
			}
			FGraphEdit& Graph = Edit.GetValue();
			TValueOrError<TSharedRef<FJsonObject>, FString> Node = Graph.FindNode(id);
			if (Node.HasError())
			{
				return MakeError(Node.StealError());
			}

			FGuid Guid;
			FGuid::Parse(Node.GetValue()->GetStringField(TEXT("guid")), Guid);
			MergeFields(*Node.GetValue(), *Fields.GetValue());

			// A new name gives a new id, which goes first in the result
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("id"), FString());
			FResult Committed = CommitEdit(Graph, Result);
			if (Committed.HasValue())
			{
				Result->SetStringField(TEXT("id"), FindId(*Graph.Graph, Guid));
			}
			return Committed;
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::set_rule_fields(const FString& asset, const FString& id, int32 rule, const FString& fields_json)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &id, rule, &fields_json]() -> FResult
		{
			TValueOrError<TSharedRef<FJsonObject>, FString> Fields = ParseFields(fields_json, TEXT("fields_json"));
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Fields.HasError() || Edit.HasError())
			{
				return MakeError(Edit.HasError() ? Edit.StealError() : Fields.StealError());
			}
			FGraphEdit& Graph = Edit.GetValue();
			TValueOrError<TSharedRef<FJsonObject>, FString> Node = Graph.FindNode(id);
			if (Node.HasError())
			{
				return MakeError(Node.StealError());
			}
			TValueOrError<TArray<TSharedPtr<FJsonValue>>, FString> Rules = Graph.GetRules(*Node.GetValue(), id, rule);
			if (Rules.HasError())
			{
				return MakeError(Rules.StealError());
			}

			MergeFields(*Rules.GetValue()[rule - 1]->AsObject(), *Fields.GetValue());
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetNumberField(TEXT("rule"), rule);
			return CommitEdit(Graph, Result);
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::set_breakpoint(const FString& asset, const FString& id, bool enabled)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, &id, enabled]() -> FResult
		{
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Edit.HasError())
			{
				return MakeError(Edit.StealError());
			}
			TValueOrError<TSharedRef<FJsonObject>, FString> Node = Edit.GetValue().FindNode(id);
			if (Node.HasError())
			{
				return MakeError(Node.StealError());
			}
			if (Node.GetValue()->GetStringField(TEXT("type")) != TEXT("combo"))
			{
				return MakeError(
					FString::Printf(TEXT("Breakpoints stop on combo nodes, and %s is a %s node."), *id, *Node.GetValue()->GetStringField(TEXT("type"))));
			}

			// Breakpoints live in the editor settings, not in the asset
			const UVA_GraphAsset& Graph = *Edit.GetValue().Graph;
			FGuid Guid;
			FGuid::Parse(Node.GetValue()->GetStringField(TEXT("guid")), Guid);
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			if (Settings->HasBreakpoint(Graph, Guid) != enabled)
			{
				Settings->ToggleBreakpoint(Graph, Guid);
			}
			ShowBreakpoint(Graph, Guid, enabled);

			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("id"), id);
			Result->SetBoolField(TEXT("breakpoint"), Settings->HasBreakpoint(Graph, Guid));
			return MakeValue(Result);
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::auto_layout(const FString& asset)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset]() -> FResult
		{
			TValueOrError<FGraphEdit, FString> Edit = BeginEdit(asset);
			if (Edit.HasError())
			{
				return MakeError(Edit.StealError());
			}

			// The import places every node that has no position
			for (const TSharedPtr<FJsonValue>& Node : Edit.GetValue().Nodes)
			{
				Node->AsObject()->RemoveField(TEXT("position"));
			}
			const TSharedPtr<FJsonObject>* Editor = nullptr;
			if (Edit.GetValue().Root->TryGetObjectField(TEXT("editor"), Editor))
			{
				(*Editor)->RemoveField(TEXT("startPosition"));
			}
			return CommitEdit(Edit.GetValue(), MakeShared<FJsonObject>());
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::validate_graph(const FString& asset)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset]() -> FResult
		{
			TValueOrError<UVA_GraphAsset*, FString> Graph = LoadGraph(asset);
			if (Graph.HasError())
			{
				return MakeError(Graph.StealError());
			}

			// ExportGraph writes an open asset editor's graph into the asset first
			VA_ComboGraphJson::ExportGraph(*Graph.GetValue());
			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(*Graph.GetValue(), Issues);
			return MakeValue(MakeResult(*Graph.GetValue(), MakeShared<FJsonObject>(), nullptr, Issues));
		});
}

FJsonObjectWrapper UVA_ComboGraphToolset::save_graph(const FString& asset, bool force)
{
	using namespace VA_ComboGraphToolsetPrivate;

	return Run(
		[&asset, force]() -> FResult
		{
			TValueOrError<UVA_GraphAsset*, FString> LoadedGraph = LoadGraph(asset);
			if (LoadedGraph.HasError())
			{
				return MakeError(LoadedGraph.StealError());
			}
			UVA_GraphAsset& Graph = *LoadedGraph.GetValue();

			// ExportGraph writes an open asset editor's graph into the asset first
			VA_ComboGraphJson::ExportGraph(Graph);
			TArray<FVA_GraphIssue> Issues;
			VA_GraphValidation::Validate(Graph, Issues);
			const int32 NumErrors = VA_GraphValidation::CountErrors(Issues);
			const FString PackageName = Graph.GetPackage()->GetName();
			if (NumErrors > 0 && !force)
			{
				TArray<FString> Lines;
				for (const FVA_GraphIssue& Issue : Issues)
				{
					if (Issue.Severity == EVA_GraphIssueSeverity::Error)
					{
						Lines.Add(FString::Printf(
							TEXT("%s: %s"), *VA_GraphValidation::GetNodeLabel(Graph.Nodes, Issue.NodeIndex).ToString(), *Issue.Message.ToString()));
					}
				}
				return MakeError(FString::Printf(TEXT("%s has %d %s and was not saved: %s Fix them, or call save_graph with force true to save anyway."),
					*PackageName, NumErrors, NumErrors == 1 ? TEXT("error") : TEXT("errors"), *FString::Join(Lines, TEXT(" "))));
			}

			// The issues are in the result, so the save shows no toast for them
			const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.Error = GWarn;
			bool bSaved = false;
			FVA_ComboGraphSaveChecks::SaveAnyway([&]() { bSaved = UPackage::SavePackage(Graph.GetPackage(), &Graph, *Filename, SaveArgs); });
			if (!bSaved)
			{
				return MakeError(FString::Printf(TEXT("%s could not be saved."), *PackageName));
			}

			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("saved"), PackageName);
			return MakeValue(MakeResult(Graph, Result, nullptr, Issues));
		});
}
