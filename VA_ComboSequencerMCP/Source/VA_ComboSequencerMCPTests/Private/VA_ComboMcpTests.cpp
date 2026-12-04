// Copyright (c) 2026 Vanan Andreas.

#include "CQTest.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HttpModule.h"
#include "IModelContextProtocolModule.h"
#include "InputAction.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/PackageName.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Misc/EngineVersionComparison.h"
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
#include "ToolsetRegistry/ToolsetRegistry.h"
#else
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"
#endif
#include "UObject/Package.h"
#include "VA_ComboBreakpointSettings.h"

namespace VA_ComboMcpTests
{
	constexpr EAutomationTestFlags McpTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const TCHAR* ToolsetName = TEXT("VA_ComboSequencerMCP.VA_ComboGraphToolset");
	const TCHAR* TestRoot = TEXT("/Temp/VA_ComboSequencerMCPTests");
	const TCHAR* InputActionPackage = TEXT("/Temp/VA_ComboSequencerMCPTests/IA_McpTest");
	const TCHAR* InputActionPath = TEXT("/Temp/VA_ComboSequencerMCPTests/IA_McpTest.IA_McpTest");

	// UE 5.9 replaced the toolset registry editor subsystem with the FToolsetRegistry singleton
	UE::ToolsetRegistry::FToolsetRegistry* GetToolsetRegistry()
	{
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
		return UE::ToolsetRegistry::FToolsetRegistry::Get();
#else
		UToolsetRegistrySubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UToolsetRegistrySubsystem>() : nullptr;
		return Subsystem ? &Subsystem->ToolsetRegistry : nullptr;
#endif
	}

	FString WriteJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Json;
		FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
		return Json;
	}

	TSharedPtr<FJsonObject> ParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
		return Object;
	}

	struct FArg
	{
		const TCHAR* Name;
		TSharedPtr<FJsonValue> Value;
	};

	TSharedPtr<FJsonValue> Str(const FString& Value)
	{
		return MakeShared<FJsonValueString>(Value);
	}

	TSharedPtr<FJsonValue> Num(double Value)
	{
		return MakeShared<FJsonValueNumber>(Value);
	}

	TSharedPtr<FJsonValue> Bool(bool bValue)
	{
		return MakeShared<FJsonValueBoolean>(bValue);
	}

	TSharedRef<FJsonObject> MakeArgs(std::initializer_list<FArg> Args)
	{
		const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
		for (const FArg& Arg : Args)
		{
			Arguments->SetField(Arg.Name, Arg.Value);
		}
		return Arguments;
	}

	// On success Text is the tool's JSON text, on failure the error
	struct FToolResult
	{
		bool bSucceeded = false;
		FString Text;

		TSharedPtr<FJsonObject> Json() const { return ParseJson(Text); }

		int32 GetNumber(const TCHAR* Field) const
		{
			int32 Number = INDEX_NONE;
			const TSharedPtr<FJsonObject> Object = Json();
			return Object && Object->TryGetNumberField(Field, Number) ? Number : INDEX_NONE;
		}
	};

	// A tool call through the toolset registry, the path the MCP server takes
	FToolResult CallTool(const TCHAR* Tool, std::initializer_list<FArg> Args)
	{
		FToolResult Result;
		UE::ToolsetRegistry::FToolsetRegistry* Registry = GetToolsetRegistry();
		if (!Registry)
		{
			Result.Text = TEXT("no toolset registry");
			return Result;
		}

		const TFuture<TValueOrError<FString, FString>> Future =
			Registry->ExecuteTool(UE::ToolsetRegistry::FToolDescriptor{ToolsetName, Tool}, WriteJson(MakeArgs(Args)));
		if (!Future.IsReady())
		{
			Result.Text = TEXT("the tool did not finish within the call");
			return Result;
		}
		const TValueOrError<FString, FString>& Value = Future.Get();
		if (Value.HasError())
		{
			Result.Text = Value.GetError();
			return Result;
		}

		// The registry wraps the tool's JSON object as {"returnValue": {...}}
		const TSharedPtr<FJsonObject> Wrapper = ParseJson(Value.GetValue());
		const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
		Result.bSucceeded = Wrapper && Wrapper->TryGetObjectField(TEXT("returnValue"), ReturnValue);
		Result.Text = Result.bSucceeded ? WriteJson(ReturnValue->ToSharedRef()) : Value.GetValue();
		return Result;
	}

	UVA_GraphAsset* FindGraph(const FString& PackageName)
	{
		return FindObject<UVA_GraphAsset>(nullptr, *(PackageName + TEXT(".") + FPackageName::GetShortName(PackageName)));
	}

	FString GetSavedFilename(const FString& PackageName)
	{
		return FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	}

	// The graph JSON without the asset path and the node guids, which change from run to run
	FString WithoutRunFields(const FString& Json)
	{
		const TSharedPtr<FJsonObject> Root = ParseJson(Json);
		if (!Root)
		{
			return Json;
		}
		Root->RemoveField(TEXT("asset"));
		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		for (int32 NodeIndex = 0; Root->TryGetArrayField(TEXT("nodes"), Nodes) && NodeIndex < Nodes->Num(); ++NodeIndex)
		{
			(*Nodes)[NodeIndex]->AsObject()->RemoveField(TEXT("guid"));
		}
		return WriteJson(Root.ToSharedRef());
	}

	// The input action of the test rules, in memory only
	void EnsureInputAction()
	{
		if (!FindObject<UInputAction>(nullptr, InputActionPath))
		{
			NewObject<UInputAction>(CreatePackage(InputActionPackage), TEXT("IA_McpTest"), RF_Public | RF_Standalone);
		}
	}

	void ResetUndoBuffer()
	{
		if (GEditor && GEditor->Trans)
		{
			GEditor->Trans->Reset(FText::FromString(TEXT("VA_ComboSequencerMCPTests")));
		}
	}

	TEST_CLASS_WITH_FLAGS(Tools, "VA.ComboSequencer.MCP", McpTestFlags)
	{
		// This test's folder under TestRoot, and the graphs it made there
		FString Folder;
		TArray<FString> Graphs;

		BEFORE_EACH()
		{
			Folder = FString::Printf(TEXT("%s/T%s"), TestRoot, *FGuid::NewGuid().ToString());

			EnsureInputAction();
		}

		AFTER_EACH()
		{
			UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			for (const FString& PackageName : Graphs)
			{
				if (UVA_GraphAsset* Graph = FindGraph(PackageName))
				{
					AssetEditors->CloseAllEditorsForAsset(Graph);
					if (Settings->BreakpointMap.Remove(Graph->GetPathName()) > 0)
					{
						Settings->SaveConfig();
					}
					Graph->ClearFlags(RF_Standalone);
				}
			}
			IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(Folder), false, true);
			ResetUndoBuffer();
		}

		FString GraphPath(const TCHAR* Name)
		{
			const FString PackageName = Folder / Name;
			Graphs.AddUnique(PackageName);
			return PackageName;
		}

		// A failed call returns the error and logs it as a script warning, which the test expects
		bool ExpectFailure(const TCHAR* Tool, std::initializer_list<FArg> Args, const FString& Message)
		{
			TestRunner->AddExpectedMessagePlain(Message, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			const FToolResult Result = CallTool(Tool, Args);
			if (Result.bSucceeded || !Result.Text.Contains(Message))
			{
				TestRunner->AddError(FString::Printf(TEXT("%s: expected an error with \"%s\", got \"%s\""), Tool, *Message, *Result.Text));
				return false;
			}
			return true;
		}

		bool Succeeds(const FToolResult& Result)
		{
			if (!Result.bSucceeded)
			{
				TestRunner->AddError(FString::Printf(TEXT("the tool failed: %s"), *Result.Text));
			}
			return Result.bSucceeded;
		}

		FString RuleJson(const TCHAR* Extra = TEXT("")) const
		{
			return FString::Printf(TEXT("{\"inputAction\": \"%s\", \"bInterruptRequiresTransitionWindow\": false%s}"), InputActionPath, Extra);
		}

		TEST_METHOD(ToolsetIsRegistered)
		{
			const TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = GetToolsetRegistry()->Find(ToolsetName);
			ASSERT_THAT(IsTrue(Toolset.IsValid(), TEXT("the toolset is registered")));

#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
			const TSharedPtr<FJsonObject> Schema = Toolset->GetJsonSchema().GetJsonObject();
#else
			const TSharedPtr<FJsonObject> Schema = ParseJson(Toolset->GetJsonSchema());
#endif
			ASSERT_THAT(IsTrue(Schema.IsValid()));
			TArray<FString> Names;
			for (const TSharedPtr<FJsonValue>& Tool : Schema->GetArrayField(TEXT("tools")))
			{
				Names.Add(Tool->AsObject()->GetStringField(TEXT("name")));
			}
			for (const TCHAR* Tool : {TEXT("list_graphs"), TEXT("describe_graph"), TEXT("apply_graph"), TEXT("create_graph"), TEXT("add_node"),
					 TEXT("remove_node"), TEXT("add_transition"), TEXT("remove_transition"), TEXT("set_node_fields"), TEXT("set_rule_fields"),
					 TEXT("set_breakpoint"), TEXT("auto_layout"), TEXT("validate_graph"), TEXT("save_graph")})
			{
				ASSERT_THAT(IsTrue(Names.Contains(FString::Printf(TEXT("%s.%s"), ToolsetName, Tool)), FString::Printf(TEXT("the toolset has %s"), Tool)));
			}
			ASSERT_THAT(AreEqual(14, Names.Num()));
		}

		TEST_METHOD(ScenarioBuildsTheExpectedGraph)
		{
			const FString Asset = GraphPath(TEXT("CG_Scenario"));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("create_graph"), {
																		   {TEXT("asset"), Str(Asset)}
            }))));
			for (const TCHAR* Name : {TEXT("Light"), TEXT("Heavy"), TEXT("Charged")})
			{
				const FToolResult Added =
					CallTool(TEXT("add_node"), {
												   {TEXT("asset"),         Str(Asset)},
                                                   { TEXT("type"), Str(TEXT("combo"))},
                                                   { TEXT("name"),          Str(Name)}
                });
				ASSERT_THAT(IsTrue(Succeeds(Added)));
				ASSERT_THAT(AreEqual(FString(Name).ToLower(), Added.Json()->GetStringField(TEXT("id")), TEXT("add_node returns the id")));
			}

			// Start to Light, then a tap to Heavy and a 0.5 s hold to Charged
			const FToolResult StartRule =
				CallTool(TEXT("add_transition"), {
													 {  TEXT("asset"),         Str(Asset)},
                                                     {TEXT("from_id"), Str(TEXT("start"))},
                                                     {  TEXT("to_id"), Str(TEXT("light"))}
            });
			ASSERT_THAT(IsTrue(Succeeds(StartRule) && StartRule.GetNumber(TEXT("rule")) == 1));
			const FToolResult Tap = CallTool(TEXT("add_transition"), {
																		 {    TEXT("asset"),         Str(Asset)},
                                                                         {  TEXT("from_id"), Str(TEXT("light"))},
																		 {    TEXT("to_id"), Str(TEXT("heavy"))},
                                                                         {TEXT("rule_json"),    Str(RuleJson())}
            });
			ASSERT_THAT(IsTrue(Succeeds(Tap) && Tap.GetNumber(TEXT("rule")) == 1, TEXT("the tap is rule 1")));
			const FToolResult Hold =
				CallTool(TEXT("add_transition"), {
													 {    TEXT("asset"),                                 Str(Asset)},
                                                     {  TEXT("from_id"),                         Str(TEXT("light"))},
                                                     {    TEXT("to_id"),                       Str(TEXT("charged"))},
													 {TEXT("rule_json"), Str(RuleJson(TEXT(", \"holdTime\": 0.5")))}
            });
			ASSERT_THAT(IsTrue(Succeeds(Hold) && Hold.GetNumber(TEXT("rule")) == 2, TEXT("the hold is rule 2")));

			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("set_node_fields"),
				{
					{      TEXT("asset"),                     Str(Asset)},
                    {         TEXT("id"),             Str(TEXT("heavy"))},
                    {TEXT("fields_json"), Str(TEXT("{\"speed\": 1.25}"))}
            }))));
			ASSERT_THAT(
				IsTrue(Succeeds(CallTool(TEXT("set_rule_fields"), {
																	  {      TEXT("asset"),                                     Str(Asset)},
                                                                      {         TEXT("id"),                             Str(TEXT("light"))},
                                                                      {       TEXT("rule"),                                         Num(2)},
																	  {TEXT("fields_json"), Str(TEXT("{\"bTransitionInterrupts\": true}"))}
            }))));

			const FToolResult Validated = CallTool(TEXT("validate_graph"), {
																			   {TEXT("asset"), Str(Asset)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Validated) && Validated.GetNumber(TEXT("errors")) == 0, Validated.Text));
			const FToolResult Saved = CallTool(TEXT("save_graph"), {
																	   {TEXT("asset"), Str(Asset)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Saved) && Saved.Json()->GetStringField(TEXT("saved")) == Asset));
			ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*GetSavedFilename(Asset)), TEXT("the package file exists")));

			const TCHAR* Expected = TEXT(R"json({
	"schema": "va-combo-graph",
	"version": 1,
	"start": "light",
	"nodes": [
		{
			"id": "light",
			"type": "combo",
			"name": "Light",
			"position": [440, 0],
			"transitions": [
				{
					"to": "heavy",
					"inputAction": "/Temp/VA_ComboSequencerMCPTests/IA_McpTest.IA_McpTest",
					"bInterruptRequiresTransitionWindow": false
				},
				{
					"to": "charged",
					"inputAction": "/Temp/VA_ComboSequencerMCPTests/IA_McpTest.IA_McpTest",
					"bTransitionInterrupts": true,
					"bInterruptRequiresTransitionWindow": false,
					"holdTime": 0.5
				}
			]
		},
		{
			"id": "heavy",
			"type": "combo",
			"name": "Heavy",
			"position": [440, 190],
			"speed": 1.25
		},
		{
			"id": "charged",
			"type": "combo",
			"name": "Charged",
			"position": [440, 380]
		}
	],
	"editor": {
		"startPosition": [0, 0]
	}
}
)json");
			const FToolResult Described = CallTool(TEXT("describe_graph"), {
																			   {TEXT("asset"), Str(Asset)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Described)));
			ASSERT_THAT(AreEqual(WithoutRunFields(Expected), WithoutRunFields(Described.Text)));
		}

		TEST_METHOD(FailuresAreReported)
		{
			const FString Asset = GraphPath(TEXT("CG_Failures"));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("create_graph"), {
																		   {TEXT("asset"), Str(Asset)}
            }))));
			ASSERT_THAT(IsTrue(
				Succeeds(CallTool(TEXT("add_node"), {
														{TEXT("asset"),         Str(Asset)},
                                                        { TEXT("type"), Str(TEXT("combo"))},
                                                        { TEXT("name"),     Str(TEXT("A"))}
            }))));
			ASSERT_THAT(IsTrue(
				Succeeds(CallTool(TEXT("add_node"), {
														{TEXT("asset"),       Str(Asset)},
                                                        { TEXT("type"), Str(TEXT("end"))},
                                                        { TEXT("name"), Str(TEXT("End"))}
            }))));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("add_transition"), {
																			 {    TEXT("asset"),       Str(Asset)},
                                                                             {  TEXT("from_id"),   Str(TEXT("a"))},
																			 {    TEXT("to_id"), Str(TEXT("end"))},
                                                                             {TEXT("rule_json"),  Str(RuleJson())}
            }))));
			const FString JsonBefore = CallTool(TEXT("describe_graph"),
				{
					{TEXT("asset"),
                     Str(Asset)}
            }).Text;

			// Paths
			for (const TCHAR* BadPath : {TEXT("Game/NoSlash"), TEXT("/NotMounted/CG_X"), TEXT("C:/Windows/notepad")})
			{
				ASSERT_THAT(IsTrue(ExpectFailure(TEXT("describe_graph"),
					{
						{TEXT("asset"), Str(BadPath)}
                },
					FString::Printf(TEXT("\"%s\" is not a long package path under a mounted content root"), BadPath))));
			}
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("describe_graph"),
				{
					{TEXT("asset"), Str(InputActionPackage)}
            },
				TEXT("not a combo graph asset"))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_node_fields"),
				{
					{      TEXT("asset"), Str(Folder / TEXT("CG_Missing"))},
                    {         TEXT("id"),                   Str(TEXT("a"))},
                    {TEXT("fields_json"),                  Str(TEXT("{}"))}
            },
				TEXT("There is no asset at"))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("create_graph"),
				{
					{TEXT("asset"), Str(Asset)}
            },
				TEXT("An asset already exists at"))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("list_graphs"),
				{
					{TEXT("path"), Str(TEXT("NoRoot"))}
            },
				TEXT("is not a content folder"))));

			// Ids, node types and rule numbers
			const FString UnknownId = TEXT("No node has the id \"nope\". The node ids are: a, end.");
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("remove_node"),
				{
					{TEXT("asset"),        Str(Asset)},
                    {   TEXT("id"), Str(TEXT("nope"))}
            },
				UnknownId)));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("add_transition"),
				{
					{  TEXT("asset"),        Str(Asset)},
                    {TEXT("from_id"), Str(TEXT("nope"))},
                    {  TEXT("to_id"),    Str(TEXT("a"))}
            },
				UnknownId)));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("add_transition"),
				{
					{  TEXT("asset"),        Str(Asset)},
                    {TEXT("from_id"),    Str(TEXT("a"))},
                    {  TEXT("to_id"), Str(TEXT("nope"))}
            },
				UnknownId)));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_node_fields"),
				{
					{      TEXT("asset"),        Str(Asset)},
                    {         TEXT("id"), Str(TEXT("nope"))},
                    {TEXT("fields_json"),   Str(TEXT("{}"))}
            },
				UnknownId)));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_breakpoint"),
				{
					{  TEXT("asset"),        Str(Asset)},
                    {     TEXT("id"), Str(TEXT("nope"))},
                    {TEXT("enabled"),        Bool(true)}
            },
				UnknownId)));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("add_transition"),
				{
					{  TEXT("asset"),       Str(Asset)},
                    {TEXT("from_id"), Str(TEXT("end"))},
                    {  TEXT("to_id"),   Str(TEXT("a"))}
            },
				TEXT("end is an end node, which has no outputs."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("remove_transition"),
				{
					{TEXT("asset"),     Str(Asset)},
                    {   TEXT("id"), Str(TEXT("a"))},
                    { TEXT("rule"),         Num(3)}
            },
				TEXT("a has 1 rule. Rule numbers start at 1, so rule 3 does not exist."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_rule_fields"),
				{
					{      TEXT("asset"),      Str(Asset)},
                    {         TEXT("id"),  Str(TEXT("a"))},
                    {       TEXT("rule"),          Num(0)},
                    {TEXT("fields_json"), Str(TEXT("{}"))}
            },
				TEXT("so rule 0 does not exist."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_rule_fields"),
				{
					{      TEXT("asset"),       Str(Asset)},
                    {         TEXT("id"), Str(TEXT("end"))},
                    {       TEXT("rule"),           Num(1)},
                    {TEXT("fields_json"),  Str(TEXT("{}"))}
            },
				TEXT("Only combo nodes have rules."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_breakpoint"),
				{
					{  TEXT("asset"),       Str(Asset)},
                    {     TEXT("id"), Str(TEXT("end"))},
                    {TEXT("enabled"),       Bool(true)}
            },
				TEXT("Breakpoints stop on combo nodes"))));

			// Arguments
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("add_node"),
				{
					{TEXT("asset"),        Str(Asset)},
                    { TEXT("type"), Str(TEXT("boss"))},
                    { TEXT("name"),     Str(TEXT(""))}
            },
				TEXT("type is \"boss\"."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("add_node"),
				{
					{      TEXT("asset"),         Str(Asset)},
                    {       TEXT("type"), Str(TEXT("combo"))},
                    {       TEXT("name"),      Str(TEXT(""))},
                    {TEXT("fields_json"), Str(TEXT("{nope"))}
            },
				TEXT("fields_json is not a JSON object."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("set_node_fields"),
				{
					{      TEXT("asset"),                     Str(Asset)},
                    {         TEXT("id"),                 Str(TEXT("a"))},
                    {TEXT("fields_json"), Str(TEXT("{\"guid\": \"x\"}"))}
            },
				TEXT("fields_json cannot set id, guid or type."))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("apply_graph"),
				{
					{TEXT("asset"),										   Str(Asset)},
                    { TEXT("json"), Str(TEXT("{\"schema\": \"other\", \"version\": 1}"))},
                    {TEXT("remap"),                                        Str(TEXT(""))}
            },
				TEXT("This reader reads"))));
			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("apply_graph"),
				{
					{TEXT("asset"),          Str(Asset)},
                    { TEXT("json"),     Str(JsonBefore)},
                    {TEXT("remap"), Str(TEXT("nopair"))}
            },
				TEXT("remap takes from=to pairs"))));

			ASSERT_THAT(AreEqual(JsonBefore,
				CallTool(TEXT("describe_graph"),
					{
						{TEXT("asset"), Str(Asset)}
            })
					.Text,
				TEXT("no failed call changed the graph")));
		}

		TEST_METHOD(EditToolsChangeTheGraph)
		{
			const FString Asset = GraphPath(TEXT("CG_Edits"));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("create_graph"), {
																		   {TEXT("asset"), Str(Asset)}
            }))));
			for (const TCHAR* Name : {TEXT("A"), TEXT("B")})
			{
				ASSERT_THAT(IsTrue(
					Succeeds(CallTool(TEXT("add_node"), {
															{TEXT("asset"),         Str(Asset)},
                                                            { TEXT("type"), Str(TEXT("combo"))},
                                                            { TEXT("name"),          Str(Name)}
                }))));
			}
			ASSERT_THAT(IsTrue(
				Succeeds(CallTool(TEXT("add_node"), {
														{TEXT("asset"),       Str(Asset)},
                                                        { TEXT("type"), Str(TEXT("end"))},
                                                        { TEXT("name"), Str(TEXT("End"))}
            }))));
			auto Connect = [&Asset](const TCHAR* From, const TCHAR* To)
			{
				return CallTool(TEXT("add_transition"),
					{
						{  TEXT("asset"), Str(Asset)},
                        {TEXT("from_id"),  Str(From)},
                        {  TEXT("to_id"),    Str(To)}
                })
					.bSucceeded;
			};
			ASSERT_THAT(IsTrue(
				Connect(TEXT("start"), TEXT("a")) && Connect(TEXT("a"), TEXT("b")) && Connect(TEXT("a"), TEXT("end")) && Connect(TEXT("b"), TEXT("end"))));

			UVA_GraphAsset* Graph = FindGraph(Asset);
			ASSERT_THAT(IsNotNull(Graph));
			auto FindIndex = [Graph](const TCHAR* Name)
			{
				return Graph->Nodes.IndexOfByPredicate([Name](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeName == FName(Name); });
			};

			// Removing rule 1 moves rule 2 up
			ASSERT_THAT(
				IsTrue(Succeeds(CallTool(TEXT("remove_transition"), {
																		{TEXT("asset"),     Str(Asset)},
                                                                        {   TEXT("id"), Str(TEXT("a"))},
                                                                        { TEXT("rule"),         Num(1)}
            }))));
			ASSERT_THAT(AreEqual(FindIndex(TEXT("End")), Graph->GetOutputTarget(FindIndex(TEXT("A")), 0), TEXT("rule 1 now goes to End")));

			// set_rule_fields changes a rule's target and fields
			const FString Fields = TEXT("{\"to\": \"b\", \"holdTime\": 0.5, \"direction\": \"Back\", \"directionSpace\": \"Target\", ")
				TEXT("\"startSection\": \"Recovery\", \"bOverrideBlendIn\": true, \"blendInTime\": 0.05}");
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("set_rule_fields"),
				{
					{      TEXT("asset"),     Str(Asset)},
                    {         TEXT("id"), Str(TEXT("a"))},
                    {       TEXT("rule"),         Num(1)},
                    {TEXT("fields_json"),    Str(Fields)}
            }))));
			const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Graph->Nodes[FindIndex(TEXT("A"))].NodeInfo);
			ASSERT_THAT(IsTrue(InfoA && InfoA->Transitions.Num() == 1 && InfoA->Transitions[0].HoldTime == 0.5f
							   && InfoA->Transitions[0].Direction == EVA_ComboInputDirection::Back
							   && InfoA->Transitions[0].DirectionSpace == EVA_ComboDirectionSpace::Target
							   && InfoA->Transitions[0].StartSection == FName(TEXT("Recovery")) && InfoA->Transitions[0].GetEntryBlendInTime() == 0.05f));
			ASSERT_THAT(AreEqual(FindIndex(TEXT("B")), Graph->GetOutputTarget(FindIndex(TEXT("A")), 0)));

			// validate_graph names the node and the 1-based rule: a hold time needs an input action
			const TSharedPtr<FJsonObject> Validation = CallTool(TEXT("validate_graph"),
				{
					{TEXT("asset"), Str(Asset)}
            }).Json();
			ASSERT_THAT(IsTrue(Validation.IsValid()));
			const bool bHasRuleIssue = Validation->GetArrayField(TEXT("issues"))
										   .ContainsByPredicate(
											   [](const TSharedPtr<FJsonValue>& Issue)
											   {
												   const TSharedPtr<FJsonObject>& Object = Issue->AsObject();
												   int32 Rule = INDEX_NONE;
												   return Object->GetStringField(TEXT("severity")) == TEXT("error")
													   && Object->GetStringField(TEXT("node")) == TEXT("a") && Object->TryGetNumberField(TEXT("rule"), Rule)
													   && Rule == 1 && Object->GetStringField(TEXT("message")).Contains(TEXT("hold time"));
											   });
			ASSERT_THAT(IsTrue(bHasRuleIssue, TEXT("the issue names node a and rule 1")));

			// remove_node leaves the outputs that pointed at it unconnected
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("remove_node"), {
																		  {TEXT("asset"),     Str(Asset)},
                                                                          {   TEXT("id"), Str(TEXT("b"))}
            }))));
			ASSERT_THAT(IsTrue(FindIndex(TEXT("B")) == INDEX_NONE && Graph->GetOutputTarget(FindIndex(TEXT("A")), 0) == INDEX_NONE));

			// set_breakpoint changes the editor setting of the node's guid
			const FGuid GuidA = Graph->Nodes[FindIndex(TEXT("A"))].NodeInfo->NodeGuid;
			const FToolResult Set =
				CallTool(TEXT("set_breakpoint"), {
													 {  TEXT("asset"),     Str(Asset)},
                                                     {     TEXT("id"), Str(TEXT("a"))},
                                                     {TEXT("enabled"),     Bool(true)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Set) && UVA_ComboBreakpointSettings::Get()->HasBreakpoint(*Graph, GuidA)));
			ASSERT_THAT(IsTrue(CallTool(TEXT("set_breakpoint"),
				{
					{  TEXT("asset"),     Str(Asset)},
                    {     TEXT("id"), Str(TEXT("a"))},
                    {TEXT("enabled"),    Bool(false)}
            })
					.bSucceeded));
			ASSERT_THAT(IsFalse(UVA_ComboBreakpointSettings::Get()->HasBreakpoint(*Graph, GuidA)));

			// auto_layout places every node again, Start leftmost
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("set_node_fields"),
				{
					{      TEXT("asset"),                                Str(Asset)},
                    {         TEXT("id"),                            Str(TEXT("a"))},
                    {TEXT("fields_json"), Str(TEXT("{\"position\": [-2000, 500]}"))}
            }))));
			ASSERT_THAT(IsTrue(Graph->Nodes[FindIndex(TEXT("A"))].Position.X < Graph->Nodes[Graph->StartNodeIndex].Position.X));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("auto_layout"), {
																		  {TEXT("asset"), Str(Asset)}
            }))));
			for (int32 NodeIndex = 0; NodeIndex < Graph->Nodes.Num(); ++NodeIndex)
			{
				ASSERT_THAT(IsTrue(NodeIndex == Graph->StartNodeIndex || Graph->Nodes[Graph->StartNodeIndex].Position.X < Graph->Nodes[NodeIndex].Position.X));
			}

			// Each editing call is one undo transaction
			ResetUndoBuffer();
			const int32 NumNodes = Graph->Nodes.Num();
			ASSERT_THAT(IsTrue(
				Succeeds(CallTool(TEXT("add_node"), {
														{TEXT("asset"),         Str(Asset)},
                                                        { TEXT("type"), Str(TEXT("combo"))},
                                                        { TEXT("name"),     Str(TEXT("C"))}
            }))));
			ASSERT_THAT(AreEqual(NumNodes + 1, Graph->Nodes.Num()));
			ASSERT_THAT(IsTrue(GEditor->UndoTransaction(), TEXT("one undo")));
			ASSERT_THAT(AreEqual(NumNodes, Graph->Nodes.Num(), TEXT("the undo removes the added node")));
		}

		// set_node_fields links a transition node to a node of another graph, named by that graph's id. "to": null enters the graph's first node,
		// and add_transition from the node jumps inside this graph again.
		TEST_METHOD(LinkToAnotherGraph)
		{
			const FString Target = GraphPath(TEXT("CG_LinkTarget"));
			const FString Asset = GraphPath(TEXT("CG_Links"));
			auto AddNode = [](const FString& Path, const TCHAR* Type, const TCHAR* Name)
			{
				return CallTool(TEXT("add_node"),
					{
						{TEXT("asset"), Str(Path)},
                        { TEXT("type"), Str(Type)},
                        { TEXT("name"), Str(Name)}
                })
					.bSucceeded;
			};
			auto Connect = [](const FString& Path, const TCHAR* From, const TCHAR* To)
			{
				return CallTool(TEXT("add_transition"),
					{
						{  TEXT("asset"), Str(Path)},
                        {TEXT("from_id"), Str(From)},
                        {  TEXT("to_id"),   Str(To)}
                })
					.bSucceeded;
			};
			auto SetFinisherFields = [&Asset](const FString& Fields)
			{
				return CallTool(TEXT("set_node_fields"),
					{
						{      TEXT("asset"),            Str(Asset)},
                        {         TEXT("id"), Str(TEXT("finisher"))},
                        {TEXT("fields_json"),           Str(Fields)}
                })
					.bSucceeded;
			};

			// CG_LinkTarget: Start to F1, and F2. CG_Links: Start to A, A to the transition node Finisher, and a combo node F2 of its own.
			ASSERT_THAT(IsTrue(CallTool(TEXT("create_graph"),
								   {
									   {TEXT("asset"), Str(Target)}
            })
								   .bSucceeded
							   && CallTool(TEXT("create_graph"), {{TEXT("asset"), Str(Asset)}}).bSucceeded));
			ASSERT_THAT(
				IsTrue(AddNode(Target, TEXT("combo"), TEXT("F1")) && AddNode(Target, TEXT("combo"), TEXT("F2")) && Connect(Target, TEXT("start"), TEXT("f1"))));
			ASSERT_THAT(IsTrue(AddNode(Asset, TEXT("combo"), TEXT("A")) && AddNode(Asset, TEXT("transition"), TEXT("Finisher"))
							   && AddNode(Asset, TEXT("combo"), TEXT("F2")) && Connect(Asset, TEXT("start"), TEXT("a"))
							   && Connect(Asset, TEXT("a"), TEXT("finisher"))));
			const UVA_GraphAsset* TargetGraph = FindGraph(Target);
			const UVA_GraphAsset* Graph = FindGraph(Asset);
			ASSERT_THAT(IsTrue(TargetGraph && Graph));
			auto FindIndex = [](const UVA_GraphAsset& InGraph, const TCHAR* Name)
			{
				return InGraph.Nodes.IndexOfByPredicate([Name](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeName == FName(Name); });
			};

			// Each edit imports the graph again, which makes new node infos
			auto GetFinisher = [Graph, &FindIndex]()
			{
				return Cast<UVA_GraphTransitionNodeInfo>(Graph->GetNodeInfo(FindIndex(*Graph, TEXT("Finisher"))));
			};
			const FGuid TargetF2 = TargetGraph->GetNodeGuid(FindIndex(*TargetGraph, TEXT("F2")));
			ASSERT_THAT(IsTrue(TargetF2.IsValid()));

			ASSERT_THAT(IsTrue(SetFinisherFields(FString::Printf(TEXT("{\"targetGraph\": \"%s\", \"to\": \"f2\"}"), *TargetGraph->GetPathName()))));
			const UVA_GraphTransitionNodeInfo* Finisher = GetFinisher();
			ASSERT_THAT(IsTrue(
				Finisher && Finisher->TargetGraph.Get() == TargetGraph && Finisher->TargetNodeGuid == TargetF2, TEXT("the link enters F2 of CG_LinkTarget")));
			ASSERT_THAT(AreEqual(INDEX_NONE, Graph->GetOutputTarget(FindIndex(*Graph, TEXT("Finisher")), 0), TEXT("a link's output stays unconnected")));

			// describe_graph names the node by its id in CG_LinkTarget
			const TSharedPtr<FJsonObject> Described = CallTool(TEXT("describe_graph"),
				{
					{TEXT("asset"), Str(Asset)}
            }).Json();
			ASSERT_THAT(IsTrue(Described.IsValid()));
			const TSharedPtr<FJsonValue>* DescribedFinisher =
				Described->GetArrayField(TEXT("nodes"))
					.FindByPredicate([](const TSharedPtr<FJsonValue>& Node) { return Node->AsObject()->GetStringField(TEXT("id")) == TEXT("finisher"); });
			ASSERT_THAT(IsTrue(DescribedFinisher && (*DescribedFinisher)->AsObject()->GetStringField(TEXT("to")) == TEXT("f2")
							   && (*DescribedFinisher)->AsObject()->GetStringField(TEXT("targetGraph")) == TargetGraph->GetPathName()));

			// remove_node of this graph's f2 keeps the link, whose "to" names a node of CG_LinkTarget
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("remove_node"), {
																		  {TEXT("asset"),      Str(Asset)},
                                                                          {   TEXT("id"), Str(TEXT("f2"))}
            }))));
			Finisher = GetFinisher();
			ASSERT_THAT(IsTrue(
				Finisher && Finisher->TargetGraph.Get() == TargetGraph && Finisher->TargetNodeGuid == TargetF2, TEXT("removing f2 here keeps the link")));

			// Without "to" the link enters the graph's first node
			ASSERT_THAT(IsTrue(SetFinisherFields(TEXT("{\"to\": null}"))));
			Finisher = GetFinisher();
			ASSERT_THAT(IsTrue(Finisher && Finisher->TargetGraph.Get() == TargetGraph && !Finisher->TargetNodeGuid.IsValid()));
			ASSERT_THAT(AreEqual(FindIndex(*TargetGraph, TEXT("F1")), UVA_GraphAsset::GetLinkTarget(*Finisher), TEXT("the link enters F1")));

			// add_transition from the node jumps inside this graph
			ASSERT_THAT(IsTrue(Connect(Asset, TEXT("finisher"), TEXT("a"))));
			Finisher = GetFinisher();
			ASSERT_THAT(IsTrue(Finisher && !Finisher->TargetGraph, TEXT("the node no longer links")));
			ASSERT_THAT(AreEqual(FindIndex(*Graph, TEXT("A")), Graph->GetOutputTarget(FindIndex(*Graph, TEXT("Finisher")), 0)));
		}

		TEST_METHOD(SaveRefusesErrorsUnlessForced)
		{
			const FString Asset = GraphPath(TEXT("CG_Errors"));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("create_graph"), {
																		   {TEXT("asset"), Str(Asset)}
            }))));
			// A transition node without a target is an error
			ASSERT_THAT(IsTrue(Succeeds(
				CallTool(TEXT("add_node"), {
											   {TEXT("asset"),              Str(Asset)},
                                               { TEXT("type"), Str(TEXT("transition"))},
                                               { TEXT("name"),       Str(TEXT("Jump"))}
            }))));

			ASSERT_THAT(IsTrue(ExpectFailure(TEXT("save_graph"),
				{
					{TEXT("asset"), Str(Asset)}
            },
				TEXT("and was not saved"))));
			ASSERT_THAT(IsFalse(IFileManager::Get().FileExists(*GetSavedFilename(Asset)), TEXT("nothing was written")));

			const FToolResult Forced = CallTool(TEXT("save_graph"), {
																		{TEXT("asset"), Str(Asset)},
                                                                        {TEXT("force"), Bool(true)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Forced) && Forced.GetNumber(TEXT("errors")) > 0, TEXT("force saves and reports the errors")));
			ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*GetSavedFilename(Asset)), TEXT("the package file exists")));
		}

		TEST_METHOD(ApplyGraphCreatesAndLists)
		{
			const FString Source = GraphPath(TEXT("CG_Source"));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("create_graph"), {
																		   {TEXT("asset"), Str(Source)}
            }))));
			ASSERT_THAT(IsTrue(
				Succeeds(CallTool(TEXT("add_node"), {
														{TEXT("asset"),        Str(Source)},
                                                        { TEXT("type"), Str(TEXT("combo"))},
                                                        { TEXT("name"),     Str(TEXT("A"))}
            }))));
			ASSERT_THAT(IsTrue(Succeeds(CallTool(TEXT("add_transition"),
				{
					{    TEXT("asset"),     Str(Source)},
                    {  TEXT("from_id"),  Str(TEXT("a"))},
                    {    TEXT("to_id"),  Str(TEXT("a"))},
                    {TEXT("rule_json"), Str(RuleJson())}
            }))));
			const FString SourceJson = CallTool(TEXT("describe_graph"),
				{
					{TEXT("asset"),
                     Str(Source)}
            }).Text;

			// The JSON from another project, with the remap that brings its paths back
			const FString Moved = SourceJson.Replace(TEXT("/Temp/VA_ComboSequencerMCPTests/"), TEXT("/OldProject/"));
			const FString Remap = TEXT("/OldProject/=/Temp/VA_ComboSequencerMCPTests/");
			const FString Copy = GraphPath(TEXT("CG_Copy"));
			const FToolResult Applied = CallTool(TEXT("apply_graph"), {
																		  {TEXT("asset"),  Str(Copy)},
                                                                          { TEXT("json"), Str(Moved)},
                                                                          {TEXT("remap"), Str(Remap)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Applied)));
			ASSERT_THAT(IsTrue(Applied.Json()->GetBoolField(TEXT("created")) && Applied.Json()->GetArrayField(TEXT("importWarnings")).IsEmpty()));
			ASSERT_THAT(AreEqual(WithoutRunFields(SourceJson), WithoutRunFields(CallTool(TEXT("describe_graph"),
																   {
																	   {TEXT("asset"), Str(Copy)}
            })
																	   .Text)));

			const FToolResult Again = CallTool(TEXT("apply_graph"), {
																		{TEXT("asset"),  Str(Copy)},
                                                                        { TEXT("json"), Str(Moved)},
                                                                        {TEXT("remap"), Str(Remap)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Again) && !Again.Json()->GetBoolField(TEXT("created")), TEXT("the second apply replaces the asset")));

			const FToolResult Listed = CallTool(TEXT("list_graphs"), {
																		 {TEXT("path"), Str(Folder)}
            });
			ASSERT_THAT(IsTrue(Succeeds(Listed)));
			TArray<FString> Listing;
			Listed.Json()->TryGetStringArrayField(TEXT("graphs"), Listing);
			ASSERT_THAT(IsTrue(Listing == TArray<FString>{Copy, Source}, Listed.Text));
		}
	};

	// One MCP session over the server's real HTTP transport: initialize, tools/list, tools/call of several tools, then describe_toolset with tool
	// search on. It writes what a client sees to Saved/Design/Mcp for review.
	TEST_CLASS_WITH_FLAGS(Server, "VA.ComboSequencer.MCP", McpTestFlags)
	{
		static constexpr uint32 TestPort = 18731;

		struct FResponse
		{
			bool bDone = false;
			int32 Code = 0;
			FString Text;
			FString SessionId;
		};

		TSharedRef<FResponse> Response = MakeShared<FResponse>();
		FString SessionId;
		uint32 Port = 0;
		int32 NextId = 1;
		bool bStartedServer = false;
		bool bSavedToolSearch = true;
		FString Asset;

		// The tools/call examples for call_examples.json, and the last call's tool and arguments
		TArray<TSharedPtr<FJsonValue>> Examples;
		FString LastTool;
		TSharedPtr<FJsonObject> LastArguments;

		AFTER_EACH()
		{
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			if (bStartedServer)
			{
				Module.StopServer();
			}
			GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = bSavedToolSearch;
			Module.RefreshTools();
			if (UVA_GraphAsset* Graph = Asset.IsEmpty() ? nullptr : FindGraph(Asset))
			{
				Graph->ClearFlags(RF_Standalone);
			}
			ResetUndoBuffer();
		}

		static void WriteEvidence(const TCHAR* FileName, const TSharedRef<FJsonObject>& Object)
		{
			FString Json;
			FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Json));
			FFileHelper::SaveStringToFile(
				Json, *(FPaths::ProjectSavedDir() / TEXT("Design/Mcp") / FileName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		// Sends a JSON-RPC message. A request has an id, a notification has none.
		void Post(const TCHAR* Method, const TSharedRef<FJsonObject>& Params, bool bNotification = false)
		{
			const TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
			Message->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
			if (!bNotification)
			{
				Message->SetNumberField(TEXT("id"), NextId++);
			}
			Message->SetStringField(TEXT("method"), Method);
			Message->SetObjectField(TEXT("params"), Params);

			Response = MakeShared<FResponse>();
			const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
			Request->SetURL(FString::Printf(TEXT("http://127.0.0.1:%u/mcp"), Port));
			Request->SetVerb(TEXT("POST"));
			Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
			Request->SetHeader(TEXT("Accept"), TEXT("application/json, text/event-stream"));
			if (!SessionId.IsEmpty())
			{
				Request->SetHeader(TEXT("Mcp-Session-Id"), SessionId);
			}
			Request->SetContentAsString(WriteJson(Message));
			Request->OnProcessRequestComplete().BindLambda(
				[Result = Response](FHttpRequestPtr, FHttpResponsePtr HttpResponse, bool)
				{
					Result->Code = HttpResponse ? HttpResponse->GetResponseCode() : 0;
					Result->Text = HttpResponse ? HttpResponse->GetContentAsString() : FString();
					Result->SessionId = HttpResponse ? HttpResponse->GetHeader(TEXT("Mcp-Session-Id")) : FString();
					Result->bDone = true;
				});
			Request->ProcessRequest();
		}

		// tools/call of one of our tools, or of a top-level tool such as describe_toolset
		void CallTool(const TCHAR* Tool, const TSharedRef<FJsonObject>& Arguments, bool bToolsetTool = true)
		{
			LastTool = bToolsetTool ? FString::Printf(TEXT("%s.%s"), ToolsetName, Tool) : FString(Tool);
			LastArguments = Arguments;
			const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("name"), LastTool);
			Params->SetObjectField(TEXT("arguments"), Arguments);
			Post(TEXT("tools/call"), Params);
		}

		// Sends, then waits for the response. The next step checks it.
		void Step(const TCHAR* Description, TFunction<void()> Send)
		{
			TestCommandBuilder.Then(Description, MoveTemp(Send)).Until(Description, [this]() { return Response->bDone; }, FTimespan::FromSeconds(10.0));
		}

		// The result object of the last response, which must be a JSON-RPC result
		TSharedPtr<FJsonObject> GetResult()
		{
			const TSharedPtr<FJsonObject> Message = ParseJson(Response->Text);
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!Message || !Message->TryGetObjectField(TEXT("result"), Result))
			{
				TestRunner->AddError(FString::Printf(TEXT("HTTP %d without a JSON-RPC result: %s"), Response->Code, *Response->Text.Left(400)));
				return nullptr;
			}
			return *Result;
		}

		// The text content of the last tools/call result parsed as JSON, null for an error result
		TSharedPtr<FJsonObject> GetToolJson()
		{
			const TSharedPtr<FJsonObject> Result = GetResult();
			const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
			FString Text;
			// A successful result may leave isError out
			bool bIsError = false;
			if (Result)
			{
				Result->TryGetBoolField(TEXT("isError"), bIsError);
			}
			if (Result && !bIsError && Result->TryGetArrayField(TEXT("content"), Content) && !Content->IsEmpty())
			{
				(*Content)[0]->AsObject()->TryGetStringField(TEXT("text"), Text);
			}
			return ParseJson(Text);
		}

		// The tool's returnValue object in the last tools/call result
		TSharedPtr<FJsonObject> GetReturnValue()
		{
			const TSharedPtr<FJsonObject> Json = GetToolJson();
			const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
			return Json && Json->TryGetObjectField(TEXT("returnValue"), ReturnValue) ? *ReturnValue : nullptr;
		}

		// The last call for call_examples.json: the request, the response, and its text content parsed
		void AddExample()
		{
			const TSharedRef<FJsonObject> Example = MakeShared<FJsonObject>();
			Example->SetStringField(TEXT("tool"), LastTool);
			Example->SetObjectField(TEXT("arguments"), LastArguments);
			Example->SetObjectField(TEXT("response"), ParseJson(Response->Text));
			Example->SetObjectField(TEXT("contentTextParsed"), GetToolJson());
			Examples.Add(MakeShared<FJsonValueObject>(Example));
		}

		TEST_METHOD(ToolsListAndCallOverHttp)
		{
			// The engine logs its EULA notice when the server starts
			TestRunner->AddExpectedMessagePlain(
				TEXT("Licensed Technology under the UE EULA"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

			EnsureInputAction();

			// Every toolset tool listed as its own MCP tool, instead of through call_tool
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			bSavedToolSearch = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = false;
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			Module.RefreshTools();
			if (!Module.GetServer())
			{
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
				Module.StartServer(TestPort, Settings->ServerUrlPath);
#else
				Module.StartServer(TestPort);
#endif
				bStartedServer = true;
			}
			ASSERT_THAT(IsNotNull(Module.GetServer(), TEXT("the server runs")));
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
			Port = Module.GetServer()->GetPort();
#else
			Port = Module.GetServer()->GetServerPort();
#endif
			Asset = FString::Printf(TEXT("%s/S%s/CG_Http"), TestRoot, *FGuid::NewGuid().ToString());

			const TSharedRef<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
			ClientInfo->SetStringField(TEXT("name"), TEXT("va-combo-tests"));
			ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
			const TSharedRef<FJsonObject> Initialize = MakeShared<FJsonObject>();
			Initialize->SetStringField(TEXT("protocolVersion"), TEXT("2025-11-25"));
			Initialize->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());
			Initialize->SetObjectField(TEXT("clientInfo"), ClientInfo);

			Step(TEXT("initialize"), [this, Initialize]() { Post(TEXT("initialize"), Initialize); });
			Step(TEXT("notifications/initialized"),
				[this]()
				{
					SessionId = Response->SessionId;
					ASSERT_THAT(IsTrue(GetResult().IsValid() && !SessionId.IsEmpty(), TEXT("initialize gives a session")));
					Post(TEXT("notifications/initialized"), MakeShared<FJsonObject>(), true);
				});
			Step(TEXT("tools/list"),
				[this]()
				{
					ASSERT_THAT(AreEqual(202, Response->Code, TEXT("the notification is accepted")));
					Post(TEXT("tools/list"), MakeShared<FJsonObject>());
				});
			Step(TEXT("create_graph"),
				[this]()
				{
					const TSharedPtr<FJsonObject> Result = GetResult();
					ASSERT_THAT(IsTrue(Result.IsValid()));
					WriteEvidence(TEXT("tools_list.json"), ParseJson(Response->Text).ToSharedRef());
					TArray<FString> Names;
					for (const TSharedPtr<FJsonValue>& Tool : Result->GetArrayField(TEXT("tools")))
					{
						Names.Add(Tool->AsObject()->GetStringField(TEXT("name")));
					}
					for (const TCHAR* Tool : {TEXT("create_graph"), TEXT("describe_graph"), TEXT("save_graph")})
					{
						ASSERT_THAT(
							IsTrue(Names.Contains(FString::Printf(TEXT("%s.%s"), ToolsetName, Tool)), FString::Printf(TEXT("tools/list has %s"), Tool)));
					}
					CallTool(TEXT("create_graph"), MakeArgs({
													   {TEXT("asset"), Str(Asset)}
                    }));
				});
			Step(TEXT("add_node Light"),
				[this]()
				{
					ASSERT_THAT(IsTrue(GetReturnValue().IsValid() && FindGraph(Asset), TEXT("create_graph made the asset")));
					CallTool(TEXT("add_node"), MakeArgs({
												   {TEXT("asset"),         Str(Asset)},
                                                   { TEXT("type"), Str(TEXT("combo"))},
                                                   { TEXT("name"), Str(TEXT("Light"))}
                    }));
				});
			Step(TEXT("add_node Heavy"),
				[this]()
				{
					CallTool(TEXT("add_node"), MakeArgs({
												   {TEXT("asset"),         Str(Asset)},
                                                   { TEXT("type"), Str(TEXT("combo"))},
                                                   { TEXT("name"), Str(TEXT("Heavy"))}
                    }));
				});
			Step(TEXT("add_transition from start"),
				[this]()
				{
					CallTool(
						TEXT("add_transition"), MakeArgs({
													{  TEXT("asset"),         Str(Asset)},
                                                    {TEXT("from_id"), Str(TEXT("start"))},
                                                    {  TEXT("to_id"), Str(TEXT("light"))}
                    }));
				});
			Step(TEXT("add_transition"),
				[this]()
				{
					const TSharedRef<FJsonObject> Rule = MakeShared<FJsonObject>();
					Rule->SetStringField(TEXT("inputAction"), InputActionPath);
					Rule->SetNumberField(TEXT("holdTime"), 0.5);
					Rule->SetBoolField(TEXT("bTransitionInterrupts"), true);
					CallTool(TEXT("add_transition"), MakeArgs({
														 {    TEXT("asset"),           Str(Asset)},
                                                         {  TEXT("from_id"),   Str(TEXT("light"))},
														 {    TEXT("to_id"),   Str(TEXT("heavy"))},
                                                         {TEXT("rule_json"), Str(WriteJson(Rule))}
                    }));
				});
			Step(TEXT("validate_graph"),
				[this]()
				{
					const TSharedPtr<FJsonObject> ReturnValue = GetReturnValue();
					int32 Rule = INDEX_NONE;
					ASSERT_THAT(IsTrue(ReturnValue && ReturnValue->TryGetNumberField(TEXT("rule"), Rule) && Rule == 1, TEXT("add_transition returns rule 1")));
					AddExample();
					CallTool(TEXT("validate_graph"), MakeArgs({
														 {TEXT("asset"), Str(Asset)}
                    }));
				});
			Step(TEXT("describe_graph"),
				[this]()
				{
					ASSERT_THAT(IsTrue(GetReturnValue().IsValid(), TEXT("validate_graph returns an object")));
					AddExample();
					CallTool(TEXT("describe_graph"), MakeArgs({
														 {TEXT("asset"), Str(Asset)}
                    }));
				});
			Step(TEXT("describe_toolset with tool search on"),
				[this]()
				{
					// The graph arrives as a JSON object, not as text
					const TSharedPtr<FJsonObject> Graph = GetReturnValue();
					FString Schema;
					ASSERT_THAT(
						IsTrue(Graph && Graph->TryGetStringField(TEXT("schema"), Schema) && Schema == TEXT("va-combo-graph"), Response->Text.Left(400)));
					AddExample();
					const TSharedRef<FJsonObject> Calls = MakeShared<FJsonObject>();
					Calls->SetArrayField(TEXT("examples"), Examples);
					WriteEvidence(TEXT("call_examples.json"), Calls);

					GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = true;
					IModelContextProtocolModule::GetChecked().RefreshTools();
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
					// UE 5.9 renamed describe_toolset to describe_toolsets, which takes a list of names
					TArray<TSharedPtr<FJsonValue>> ToolsetNames;
					ToolsetNames.Add(Str(ToolsetName));
					CallTool(TEXT("describe_toolsets"),
						MakeArgs({
							{TEXT("toolset_names"), MakeShared<FJsonValueArray>(ToolsetNames)}
                    }),
						false);
#else
					CallTool(TEXT("describe_toolset"),
						MakeArgs({
							{TEXT("toolset_name"), Str(ToolsetName)}
                    }),
						false);
#endif
				});
			TestCommandBuilder.Then(TEXT("the toolset description"),
				[this]()
				{
					const TSharedRef<FJsonObject> Evidence = MakeShared<FJsonObject>();
					Evidence->SetObjectField(TEXT("response"), ParseJson(Response->Text));
					TSharedPtr<FJsonObject> Toolset = GetToolJson();
					Evidence->SetObjectField(TEXT("contentTextParsed"), Toolset);
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 9, 0)
					// describe_toolsets returns {"toolsets": {<name>: <description>}}
					const TSharedPtr<FJsonObject>* Toolsets = nullptr;
					const TSharedPtr<FJsonObject>* Named = nullptr;
					Toolset = Toolset && Toolset->TryGetObjectField(TEXT("toolsets"), Toolsets) && (*Toolsets)->TryGetObjectField(ToolsetName, Named) ? *Named : nullptr;
#endif
					WriteEvidence(TEXT("describe_toolset.json"), Evidence);
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					ASSERT_THAT(IsTrue(Toolset && Toolset->TryGetArrayField(TEXT("tools"), Tools) && Tools->Num() == 14, Response->Text.Left(400)));
				});
		}
	};
} // namespace VA_ComboMcpTests
