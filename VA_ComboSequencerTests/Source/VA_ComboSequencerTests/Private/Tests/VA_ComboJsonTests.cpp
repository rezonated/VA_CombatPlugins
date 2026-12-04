// Copyright (c) 2026 Vanan Andreas.

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CQTest.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Execution/VA_ComboNodeExecutionSettings.h"
#include "GameplayTagContainer.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "InputAction.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Payloads/VA_ComboPayload_SendComboEvent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboEditorTestUtils.h"
#include "VA_ComboGraphJson.h"
#include "VA_ComboGraphJsonCommandlet.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestWorld.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_GraphAssetEditorApp.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace VA_ComboJsonTests
{
	using namespace VA_ComboEditorTests;
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	const TCHAR* GeneratedPath = TEXT("/VA_ComboSequencerTests/Generated");

	// Every CG_VA_ asset of the generated test content, by name
	TArray<UVA_GraphAsset*> LoadGeneratedGraphs()
	{
		FARFilter Filter;
		Filter.PackagePaths.Add(FName(GeneratedPath));
		Filter.ClassPaths.Add(UVA_GraphAsset::StaticClass()->GetClassPathName());
		TArray<FAssetData> AssetDatas;
		IAssetRegistry::GetChecked().GetAssets(Filter, AssetDatas);
		AssetDatas.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });

		TArray<UVA_GraphAsset*> Graphs;
		for (const FAssetData& AssetData : AssetDatas)
		{
			if (UVA_GraphAsset* Graph = Cast<UVA_GraphAsset>(AssetData.GetAsset()))
			{
				Graphs.Add(Graph);
			}
		}
		return Graphs;
	}

	// The JSON without the lines that start with Prefix
	FString WithoutLines(const FString& Json, const TCHAR* Prefix)
	{
		TArray<FString> Lines;
		Json.ParseIntoArray(Lines, TEXT("\n"), false);
		Lines.RemoveAll([Prefix](const FString& Line) { return Line.TrimStart().StartsWith(Prefix); });
		return FString::Join(Lines, TEXT("\n"));
	}

	// The JSON without its asset line, which names the asset it came from
	FString WithoutAssetLine(const FString& Json)
	{
		return WithoutLines(Json, TEXT("\"asset\": "));
	}

	TSharedPtr<FJsonObject> ParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root);
		return Root;
	}

	FString WriteJson(const TSharedPtr<FJsonObject>& Root)
	{
		FString Json;
		FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
		return Json;
	}

	TSharedPtr<FJsonObject> FindJsonNode(const FJsonObject& Root, const TCHAR* Id)
	{
		for (const TSharedPtr<FJsonValue>& Node : Root.GetArrayField(TEXT("nodes")))
		{
			if (Node->AsObject()->GetStringField(TEXT("id")) == Id)
			{
				return Node->AsObject();
			}
		}
		return nullptr;
	}

	const FVA_GraphNode* FindNamedNode(const UVA_GraphAsset& Asset, const TCHAR* Name)
	{
		return Asset.Nodes.FindByPredicate([Name](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeName == FName(Name); });
	}

	FString DiffStruct(const UStruct& Struct, const void* A, const void* B, const FString& Path);

	// The path of the first difference, empty when the values match. Instanced objects compare by class and properties, the rest by Identical.
	FString DiffValue(const FProperty& Property, const void* A, const void* B, const FString& Path)
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
		{
			FScriptArrayHelper ArrayA(ArrayProperty, A);
			FScriptArrayHelper ArrayB(ArrayProperty, B);
			if (ArrayA.Num() != ArrayB.Num())
			{
				return Path + TEXT(" (count)");
			}
			for (int32 Index = 0; Index < ArrayA.Num(); ++Index)
			{
				const FString Diff =
					DiffValue(*ArrayProperty->Inner, ArrayA.GetRawPtr(Index), ArrayB.GetRawPtr(Index), FString::Printf(TEXT("%s[%d]"), *Path, Index));
				if (!Diff.IsEmpty())
				{
					return Diff;
				}
			}
			return FString();
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
		{
			return DiffStruct(*StructProperty->Struct, A, B, Path);
		}

		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property);
		if (ObjectProperty
			&& (ObjectProperty->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)
				|| ObjectProperty->PropertyClass->HasAnyClassFlags(CLASS_DefaultToInstanced)))
		{
			const UObject* ObjectA = ObjectProperty->GetObjectPropertyValue(A);
			const UObject* ObjectB = ObjectProperty->GetObjectPropertyValue(B);
			if (!ObjectA || !ObjectB || ObjectA->GetClass() != ObjectB->GetClass())
			{
				return ObjectA == ObjectB ? FString() : Path + TEXT(" (object)");
			}
			return DiffStruct(*ObjectA->GetClass(), ObjectA, ObjectB, Path);
		}

		return Property.Identical(A, B) ? FString() : Path;
	}

	FString DiffStruct(const UStruct& Struct, const void* A, const void* B, const FString& Path)
	{
		// EditorId is the graph editor's pin key, which an import renews. Nodes and NodeInfo compare in DiffGraphs.
		static const FName EditorIdName(TEXT("EditorId"));
		static const FName NodesName(TEXT("Nodes"));
		static const FName NodeInfoName(TEXT("NodeInfo"));
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			const FName Name = It->GetFName();
			if (It->HasAnyPropertyFlags(CPF_Transient) || Name == EditorIdName || Name == NodesName || Name == NodeInfoName)
			{
				continue;
			}
			const FString Diff = DiffValue(**It, It->ContainerPtrToValuePtr<void>(A), It->ContainerPtrToValuePtr<void>(B), Path + TEXT(".") + It->GetName());
			if (!Diff.IsEmpty())
			{
				return Diff;
			}
		}
		return FString();
	}

	// The flattened graphs through reflection: the asset's properties, each node, its node info and its rules
	FString DiffGraphs(const UVA_GraphAsset& A, const UVA_GraphAsset& B)
	{
		FString Diff = DiffStruct(*UVA_GraphAsset::StaticClass(), &A, &B, TEXT("asset"));
		if (!Diff.IsEmpty() || A.Nodes.Num() != B.Nodes.Num())
		{
			return Diff.IsEmpty() ? TEXT("nodes (count)") : Diff;
		}

		for (int32 NodeIndex = 0; NodeIndex < A.Nodes.Num(); ++NodeIndex)
		{
			const FString NodePath = FString::Printf(TEXT("nodes[%d]"), NodeIndex);
			Diff = DiffStruct(*FVA_GraphNode::StaticStruct(), &A.Nodes[NodeIndex], &B.Nodes[NodeIndex], NodePath);
			const UObject* InfoA = A.Nodes[NodeIndex].NodeInfo;
			const UObject* InfoB = B.Nodes[NodeIndex].NodeInfo;
			if (Diff.IsEmpty() && (!InfoA || !InfoB || InfoA->GetClass() != InfoB->GetClass()))
			{
				Diff = InfoA == InfoB ? FString() : NodePath + TEXT(".NodeInfo (object)");
			}
			else if (Diff.IsEmpty())
			{
				Diff = DiffStruct(*InfoA->GetClass(), InfoA, InfoB, NodePath + TEXT(".NodeInfo"));
			}
			if (!Diff.IsEmpty())
			{
				return Diff;
			}
		}
		return FString();
	}

	bool HasWarning(const FVA_ComboGraphJsonImportReport& Report, const FString& Text)
	{
		return Report.Warnings.ContainsByPredicate([&Text](const FText& Warning) { return Warning.ToString().Contains(Text); });
	}

	TEST_CLASS_WITH_FLAGS(JsonFormat, "VA.ComboSequencer.Editor", ComboTestFlags)
	{
		TArray<TStrongObjectPtr<UVA_GraphAsset>> Assets;
		TArray<FString> Files;
		TArray<FString> Folders;

		AFTER_EACH()
		{
			if (const TSharedPtr<SNotificationItem> Toast = FVA_ComboGraphSaveChecks::GetLastToast().Item.Pin())
			{
				Toast->Fadeout();
			}

			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			for (const TStrongObjectPtr<UVA_GraphAsset>& Asset : Assets)
			{
				CloseEditors(*Asset);
				if (Settings->BreakpointMap.Remove(Asset->GetPathName()) > 0)
				{
					Settings->SaveConfig();
				}
				Asset->ClearFlags(RF_Standalone);
			}
			for (const FString& File : Files)
			{
				IFileManager::Get().Delete(*File, false, true, true);
			}
			for (const FString& Folder : Folders)
			{
				IFileManager::Get().DeleteDirectory(*Folder, false, true);
			}
			ResetUndoBuffer();
		}

		UVA_GraphAsset* NewAsset()
		{
			Assets.Emplace(NewTestAsset());
			return Assets.Last().Get();
		}

		// A new asset with the JSON of a generated graph imported
		UVA_GraphAsset* NewAssetFrom(const TCHAR* GraphName)
		{
			UVA_GraphAsset* Asset = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			return VA_ComboGraphJson::ImportGraph(*Asset, VA_ComboGraphJson::ExportGraph(*LoadGraph(GraphName)), {}, Report) ? Asset : nullptr;
		}

		TEST_METHOD(RoundTripsEveryGeneratedGraph)
		{
			const TArray<UVA_GraphAsset*> Graphs = LoadGeneratedGraphs();
			ASSERT_THAT(IsTrue(Graphs.Num() >= 12, TEXT("the generated CG_VA_ assets load")));

			for (const UVA_GraphAsset* Original : Graphs)
			{
				const FString Name = Original->GetName();
				const FString First = VA_ComboGraphJson::ExportGraph(*Original);
				UVA_GraphAsset* Copy = NewAsset();
				FVA_ComboGraphJsonImportReport Report;
				ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, First, {}, Report), Name + TEXT(": ") + Report.Error.ToString()));
				ASSERT_THAT(IsTrue(Report.Warnings.IsEmpty(), Name + TEXT(" imports without warnings")));

				const FString Second = VA_ComboGraphJson::ExportGraph(*Copy);
				ASSERT_THAT(AreEqual(WithoutAssetLine(First), WithoutAssetLine(Second), Name + TEXT(" exports the same JSON again")));
				ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Original, *Copy), Name + TEXT(" has the same flattened graph")));
			}
		}

		TEST_METHOD(ChargeGraphFormat)
		{
			const UVA_GraphAsset* Charge = LoadGraph(TEXT("CG_VA_Charge"));
			const FString Json = VA_ComboGraphJson::ExportGraph(*Charge);
			ASSERT_THAT(AreEqual(Json, VA_ComboGraphJson::ExportGraph(*Charge), TEXT("a second export gives the same bytes")));
			ASSERT_THAT(IsTrue(Json.StartsWith(TEXT("{\n\t\"schema\": \"va-combo-graph\",\n\t\"version\": 1,\n\t\"asset\": \"/VA_ComboSequencerTests/Generated/"
													"CG_VA_Charge\",\n")),
				TEXT("the fixed keys come first")));
			ASSERT_THAT(IsTrue(Json.Contains(TEXT("\"start\": \"a\"")) && Json.Contains(TEXT("\"position\": [300, 0]")), TEXT("ids and positions")));
			ASSERT_THAT(IsTrue(Json.Contains(TEXT("\"holdTime\": 0.5,")) && Json.Contains(TEXT("\"bTransitionInterrupts\": true")), TEXT("rule fields")));
			ASSERT_THAT(IsFalse(Json.Contains(TEXT("\"speed\"")) || Json.Contains(TEXT("editorId")) || Json.Contains(TEXT("\"nodeGuid\"")),
				TEXT("defaults and editor pin keys are left out")));
		}

		// A link names its graph under "targetGraph" and the node it enters by that graph's id. The graph's first node needs no "to".
		TEST_METHOD(LinkFormat)
		{
			const UVA_GraphAsset* Link = LoadGraph(TEXT("CG_VA_Link"));
			const UVA_GraphAsset* LinkTarget = LoadGraph(TEXT("CG_VA_LinkTarget"));
			ASSERT_THAT(IsTrue(Link && LinkTarget));
			const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*Link));
			const TSharedPtr<FJsonObject> L1 = Root ? FindJsonNode(*Root, TEXT("l1")) : nullptr;
			const TSharedPtr<FJsonObject> L2 = Root ? FindJsonNode(*Root, TEXT("l2")) : nullptr;
			ASSERT_THAT(IsTrue(L1 && L2));
			ASSERT_THAT(AreEqual(LinkTarget->GetPathName(), L1->GetStringField(TEXT("targetGraph"))));
			ASSERT_THAT(IsFalse(L1->HasField(TEXT("to")), TEXT("the first node of CG_VA_LinkTarget")));
			ASSERT_THAT(AreEqual(FString(TEXT("f2")), L2->GetStringField(TEXT("to")), TEXT("the id of F2 in CG_VA_LinkTarget")));

			// An id that the linked graph does not have enters its first node
			L2->SetStringField(TEXT("to"), TEXT("missing"));
			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, WriteJson(Root), {}, Report), Report.Error.ToString()));
			ASSERT_THAT(IsTrue(HasWarning(Report, TEXT("no node of CG_VA_LinkTarget has the id \"missing\"")), TEXT("the warning names the graph and the id")));
			const FVA_GraphNode* CopyL2 = FindNamedNode(*Copy, TEXT("L2"));
			const UVA_GraphTransitionNodeInfo* CopyInfo = CopyL2 ? Cast<UVA_GraphTransitionNodeInfo>(CopyL2->NodeInfo) : nullptr;
			ASSERT_THAT(
				IsTrue(CopyInfo && CopyInfo->TargetGraph.Get() == LinkTarget && !CopyInfo->TargetNodeGuid.IsValid(), TEXT("the link enters the first node")));
		}

		// A rule's direction, direction space and modifier action are fields under their property names, enums by name, and round-trip
		TEST_METHOD(InputConditionsRoundTrip)
		{
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Source));
			UInputAction* Alt = LoadObject<UInputAction>(nullptr, TEXT("/VA_ComboSequencerTests/Generated/IA_VA_TestAlt.IA_VA_TestAlt"));
			ASSERT_THAT(IsNotNull(Alt));
			FVA_NodeTransitionRule& Rule = CastChecked<UVA_GraphNodeInfo>(FindNamedNode(*Source, TEXT("A"))->NodeInfo)->Transitions[0];
			Rule.Direction = EVA_ComboInputDirection::Back;
			Rule.DirectionSpace = EVA_ComboDirectionSpace::Target;
			Rule.ModifierAction = Alt;

			const FString First = VA_ComboGraphJson::ExportGraph(*Source);
			ASSERT_THAT(IsTrue(First.Contains(TEXT("\"direction\": \"Back\"")) && First.Contains(TEXT("\"directionSpace\": \"Target\""))
								   && First.Contains(FString::Printf(TEXT("\"modifierAction\": \"%s\""), *Alt->GetPathName())),
				*First));

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, First, {}, Report) && Report.Warnings.IsEmpty()));
			ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Source, *Copy), TEXT("the conditions round-trip")));
			ASSERT_THAT(IsTrue(Copy->HasInputConditions() && Copy->GetModifierIndex(Alt) == 0, TEXT("the imported asset lists its modifier action")));
		}

		TEST_METHOD(EntryFieldsRoundTrip)
		{
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Source));
			FVA_NodeTransitionRule& Rule = CastChecked<UVA_GraphNodeInfo>(FindNamedNode(*Source, TEXT("A"))->NodeInfo)->Transitions[0];
			Rule.StartSection = TEXT("S2");
			Rule.bOverrideBlendIn = true;
			Rule.BlendInTime = 0.05f;

			const FString First = VA_ComboGraphJson::ExportGraph(*Source);
			ASSERT_THAT(IsTrue(First.Contains(TEXT("\"startSection\": \"S2\"")) && First.Contains(TEXT("\"bOverrideBlendIn\": true"))
								   && First.Contains(TEXT("\"blendInTime\": 0.05")),
				*First));

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, First, {}, Report) && Report.Warnings.IsEmpty()));
			ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Source, *Copy), TEXT("the entry fields round-trip")));
		}

		TEST_METHOD(GasNodeSettingsRoundTrip)
		{
			const TCHAR* SettingsPath = TEXT("/Script/VA_ComboSequencerGAS.VA_ComboNodeAbilitySettings");
			UClass* SettingsClass = FindObject<UClass>(nullptr, SettingsPath);
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Source));

			if (!SettingsClass)
			{
				// Without the GAS bridge the class is missing: a warning names it and the field stays empty
				const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*Source));
				const TSharedRef<FJsonObject> Settings = MakeShared<FJsonObject>();
				Settings->SetStringField(TEXT("class"), SettingsPath);
				FindJsonNode(*Root, TEXT("a"))->SetObjectField(TEXT("executionSettings"), Settings);

				UVA_GraphAsset* Copy = NewAsset();
				FVA_ComboGraphJsonImportReport Report;
				ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, WriteJson(Root), {}, Report)));
				ASSERT_THAT(IsTrue(HasWarning(Report, SettingsPath), TEXT("the warning names the class")));
				const FVA_GraphNode* NodeA = FindNamedNode(*Copy, TEXT("A"));
				ASSERT_THAT(IsTrue(NodeA && !CastChecked<UVA_GraphNodeInfo>(NodeA->NodeInfo)->ExecutionSettings, TEXT("the settings are empty")));
				return;
			}

			// A has settings with every field set, B has default settings
			UVA_GraphNodeInfo* InfoA = CastChecked<UVA_GraphNodeInfo>(FindNamedNode(*Source, TEXT("A"))->NodeInfo);
			UVA_GraphNodeInfo* InfoB = CastChecked<UVA_GraphNodeInfo>(FindNamedNode(*Source, TEXT("B"))->NodeInfo);
			InfoA->ExecutionSettings = NewObject<UVA_ComboNodeExecutionSettings>(InfoA, SettingsClass);
			InfoB->ExecutionSettings = NewObject<UVA_ComboNodeExecutionSettings>(InfoB, SettingsClass);
			UClass* AbilityClass = FindObject<UClass>(nullptr, TEXT("/Script/VA_ComboSequencerGASTestRuntime.VA_ComboTestAbility_SectionS2"));
			UClass* EffectClass = FindObject<UClass>(nullptr, TEXT("/Script/VA_ComboSequencerGASTestRuntime.VA_ComboTestChargingEffect"));
			ASSERT_THAT(IsTrue(AbilityClass && EffectClass, TEXT("the GAS test classes exist")));
			FindFProperty<FClassProperty>(SettingsClass, TEXT("AbilityClass"))
				->SetObjectPropertyValue_InContainer(InfoA->ExecutionSettings.Get(), AbilityClass);
			FindFProperty<FClassProperty>(SettingsClass, TEXT("ChargingEffect"))
				->SetObjectPropertyValue_InContainer(InfoA->ExecutionSettings.Get(), EffectClass);
			*FindFProperty<FStructProperty>(SettingsClass, TEXT("AbilityTriggerTag"))->ContainerPtrToValuePtr<FGameplayTag>(InfoA->ExecutionSettings.Get()) =
				VA_ComboSequencerTestTags::Event_Hit;

			const FString First = VA_ComboGraphJson::ExportGraph(*Source);
			ASSERT_THAT(IsTrue(First.Contains(FString::Printf(TEXT("\"class\": \"%s\""), SettingsPath)) && First.Contains(TEXT("\"abilityClass\": "))
								   && First.Contains(TEXT("\"chargingEffect\": ")) && First.Contains(TEXT("\"abilityTriggerTag\": ")),
				TEXT("the settings are written as class and fields")));

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, First, {}, Report) && Report.Warnings.IsEmpty()));
			ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Source, *Copy), TEXT("the settings round-trip")));
			ASSERT_THAT(AreEqual(WithoutAssetLine(First), WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Copy))));
		}

		TEST_METHOD(UnknownFieldsWarn)
		{
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Source));
			const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*Source));
			Root->SetNumberField(TEXT("foo"), 1.0);
			const TSharedPtr<FJsonObject> NodeA = FindJsonNode(*Root, TEXT("a"));
			NodeA->SetBoolField(TEXT("bar"), true);
			NodeA->GetArrayField(TEXT("transitions"))[0]->AsObject()->SetNumberField(TEXT("baz"), 2.0);
			const FString Json = WriteJson(Root);

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, Json, {}, Report), TEXT("the import succeeds")));
			ASSERT_THAT(AreEqual(3, Report.Warnings.Num()));
			ASSERT_THAT(IsTrue(HasWarning(Report, TEXT("foo: unknown field")) && HasWarning(Report, TEXT("a.bar: unknown field"))
							   && HasWarning(Report, TEXT("a.transitions[0].baz: unknown field"))));
			ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Source, *Copy), TEXT("the known fields are read")));

			// The editor entry points put the warnings on the Combo Graph message log page and show a toast
			const int32 NumToasts = FVA_ComboGraphSaveChecks::GetNumToasts();
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportWithReport(*Copy, Json)));
			ASSERT_THAT(AreEqual(NumToasts + 1, FVA_ComboGraphSaveChecks::GetNumToasts()));
			ASSERT_THAT(IsTrue(FVA_ComboGraphSaveChecks::GetLastToast().SubText.ToString().StartsWith(TEXT("3 import warnings."))));
			ASSERT_THAT(IsTrue(GetComboGraphListing().ContainsByPredicate([](const TSharedRef<FTokenizedMessage>& Message)
				{ return Message->GetSeverity() == EMessageSeverity::Warning && Message->ToText().ToString().Contains(TEXT("a.bar: unknown field")); })));
		}

		TEST_METHOD(MissingAssetWarns)
		{
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Source));
			const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*Source));
			const TCHAR* MissingPath = TEXT("/Game/VA_Missing/AM_Missing.AM_Missing");
			FindJsonNode(*Root, TEXT("a"))->SetStringField(TEXT("montage"), MissingPath);

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, WriteJson(Root), {}, Report)));
			ASSERT_THAT(AreEqual(1, Report.Warnings.Num()));
			ASSERT_THAT(IsTrue(HasWarning(Report, FString::Printf(TEXT("a.montage: %s was not found"), MissingPath)), TEXT("the warning names the path")));
			const FVA_GraphNode* NodeA = FindNamedNode(*Copy, TEXT("A"));
			ASSERT_THAT(IsTrue(NodeA && !CastChecked<UVA_GraphNodeInfo>(NodeA->NodeInfo)->Montage, TEXT("the field is empty")));
		}

		TEST_METHOD(RemapRewritesPaths)
		{
			const UVA_GraphAsset* Original = LoadGraph(TEXT("CG_VA_Charge"));
			const FString Moved = VA_ComboGraphJson::ExportGraph(*Original).Replace(TEXT("/VA_ComboSequencerTests/Generated/"), TEXT("/OtherProject/Combos/"));

			UVA_GraphAsset* Copy = NewAsset();
			FVA_ComboGraphJsonImportOptions Options;
			Options.Remaps.Emplace(TEXT("/OtherProject/Combos/"), TEXT("/VA_ComboSequencerTests/Generated/"));
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, Moved, Options, Report)));
			ASSERT_THAT(IsTrue(Report.Warnings.IsEmpty(), TEXT("every remapped path resolves")));
			ASSERT_THAT(AreEqual(FString(), DiffGraphs(*Original, *Copy)));

			// Without the remap the same paths are missing
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Copy, Moved, {}, Report) && HasWarning(Report, TEXT("/OtherProject/Combos/"))));
		}

		TEST_METHOD(NodesMatchByGuidThenId)
		{
			UVA_GraphAsset* Asset = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Asset));
			const FString Json = VA_ComboGraphJson::ExportGraph(*Asset);
			auto GetGuid = [&Asset](const TCHAR* Name)
			{
				const FVA_GraphNode* Node = FindNamedNode(*Asset, Name);
				return Node ? Node->NodeInfo->NodeGuid : FGuid();
			};
			const FGuid GuidA = GetGuid(TEXT("A"));
			const FGuid GuidB = GetGuid(TEXT("B"));
			const FGuid GuidC = GetGuid(TEXT("C"));
			UVA_ComboBreakpointSettings* Settings = UVA_ComboBreakpointSettings::Get();
			Settings->ToggleBreakpoint(*Asset, GuidA);

			// Matched by guid
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, Json, {}, Report)));
			ASSERT_THAT(IsTrue(GetGuid(TEXT("A")) == GuidA && Settings->HasBreakpoint(*Asset, GuidA), TEXT("a guid match keeps the guid and its breakpoint")));

			// A without a guid matches by id. B is gone, Z is new without a guid, Y is new with C's guid.
			const TSharedPtr<FJsonObject> Root = ParseJson(Json);
			const TSharedPtr<FJsonObject> NodeA = FindJsonNode(*Root, TEXT("a"));
			NodeA->RemoveField(TEXT("guid"));
			NodeA->GetArrayField(TEXT("transitions"))[0]->AsObject()->SetStringField(TEXT("to"), TEXT("c"));
			TArray<TSharedPtr<FJsonValue>> Nodes = Root->GetArrayField(TEXT("nodes"));
			Nodes.RemoveAll([](const TSharedPtr<FJsonValue>& Node) { return Node->AsObject()->GetStringField(TEXT("id")) == TEXT("b"); });
			for (const TCHAR* NewId : {TEXT("z"), TEXT("y")})
			{
				const TSharedRef<FJsonObject> NewNode = MakeShared<FJsonObject>();
				NewNode->SetStringField(TEXT("id"), NewId);
				NewNode->SetStringField(TEXT("type"), TEXT("end"));
				NewNode->SetStringField(TEXT("name"), FString(NewId).ToUpper());
				Nodes.Add(MakeShared<FJsonValueObject>(NewNode));
			}
			Nodes.Last()->AsObject()->SetStringField(TEXT("guid"), GuidC.ToString());
			Root->SetArrayField(TEXT("nodes"), Nodes);

			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, WriteJson(Root), {}, Report) && Report.Warnings.IsEmpty()));
			ASSERT_THAT(IsTrue(GetGuid(TEXT("A")) == GuidA && Settings->HasBreakpoint(*Asset, GuidA), TEXT("an id match keeps the guid and its breakpoint")));
			ASSERT_THAT(IsTrue(GetGuid(TEXT("C")) == GuidC, TEXT("C keeps its guid")));
			ASSERT_THAT(
				IsFalse(Asset->Nodes.ContainsByPredicate([&GuidB](const FVA_GraphNode& Node) { return Node.NodeInfo && Node.NodeInfo->NodeGuid == GuidB; }),
					TEXT("the unmatched B is removed")));
			const FGuid GuidZ = GetGuid(TEXT("Z"));
			const FGuid GuidY = GetGuid(TEXT("Y"));
			ASSERT_THAT(IsTrue(GuidZ.IsValid() && GuidY.IsValid() && GuidY != GuidC && GuidZ != GuidA && GuidZ != GuidC, TEXT("new nodes get fresh guids")));
			ASSERT_THAT(AreEqual(6, Asset->Nodes.Num(), TEXT("Start, A, C, End, Z and Y")));
		}

		TEST_METHOD(WrongSchemaAndNewerVersionAreRefused)
		{
			UVA_GraphAsset* Asset = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Asset));
			const TArray<FVA_GraphNode> NodesBefore = Asset->Nodes;
			const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*Asset));

			FVA_ComboGraphJsonImportReport Report;
			Root->SetStringField(TEXT("schema"), TEXT("other-schema"));
			ASSERT_THAT(IsFalse(VA_ComboGraphJson::ImportGraph(*Asset, WriteJson(Root), {}, Report)));
			ASSERT_THAT(IsTrue(Report.Error.ToString().Contains(TEXT("other-schema")), TEXT("the error names the schema")));

			Root->SetStringField(TEXT("schema"), VA_ComboGraphJson::Schema);
			Root->SetNumberField(TEXT("version"), 2.0);
			ASSERT_THAT(IsFalse(VA_ComboGraphJson::ImportGraph(*Asset, WriteJson(Root), {}, Report)));
			ASSERT_THAT(IsTrue(Report.Error.ToString().Contains(TEXT("version 2")) && Report.Error.ToString().Contains(TEXT("version 1")),
				TEXT("the error names both versions")));

			ASSERT_THAT(IsFalse(VA_ComboGraphJson::ImportGraph(*Asset, TEXT("{ not json"), {}, Report)));
			ASSERT_THAT(IsTrue(Asset->Nodes.Num() == NodesBefore.Num() && Asset->Nodes[1].NodeInfo == NodesBefore[1].NodeInfo, TEXT("the asset is unchanged")));
		}

		TEST_METHOD(OneUndoRestoresTheGraph)
		{
			UVA_GraphAsset* Asset = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Asset));
			ResetUndoBuffer();
			const TArray<FVA_GraphNode> NodesBefore = Asset->Nodes;
			const TArray<int16> OutputsBefore = Asset->OutputTargets;
			const FString NameBefore = Asset->ComboName;

			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, VA_ComboGraphJson::ExportGraph(*LoadGraph(TEXT("CG_VA_Charge"))), {}, Report)));
			ASSERT_THAT(IsTrue(Asset->ComboName != NameBefore && Asset->Nodes.Num() != NodesBefore.Num()));

			ASSERT_THAT(IsTrue(GEditor->UndoTransaction(), TEXT("one undo")));
			ASSERT_THAT(AreEqual(NameBefore, Asset->ComboName));
			ASSERT_THAT(IsTrue(Asset->OutputTargets == OutputsBefore && Asset->Nodes.Num() == NodesBefore.Num()));
			for (int32 NodeIndex = 0; NodeIndex < NodesBefore.Num(); ++NodeIndex)
			{
				ASSERT_THAT(IsTrue(Asset->Nodes[NodeIndex].NodeInfo == NodesBefore[NodeIndex].NodeInfo, TEXT("the node infos are back")));
			}
			const FGuid GuidA = FindNamedNode(*Asset, TEXT("A"))->NodeInfo->NodeGuid;
			ASSERT_THAT(AreEqual(1, Asset->FindNodeIndexByGuid(GuidA), TEXT("the guid lookup follows the undo")));
		}

		TEST_METHOD(OpenEditorRebuilds)
		{
			UVA_GraphAsset* Asset = NewAssetFrom(TEXT("CG_VA_Basic"));
			ASSERT_THAT(IsNotNull(Asset));
			const FString BasicJson = VA_ComboGraphJson::ExportGraph(*Asset);
			FVA_GraphAssetEditorApp* App = OpenEditor(*Asset);
			ASSERT_THAT(IsNotNull(App));
			ResetUndoBuffer();

			const FString ChargeJson = VA_ComboGraphJson::ExportGraph(*LoadGraph(TEXT("CG_VA_Charge")));
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, ChargeJson, {}, Report)));
			ASSERT_THAT(AreEqual(6, App->GetWorkingGraph()->Nodes.Num(), TEXT("the editor graph has Start, A, B, C, D and End")));

			// The export writes the editor graph into the asset first, so equal JSON means the editor graph is the imported one. A, B, C and End
			// match Basic's nodes by id and keep their guids.
			ASSERT_THAT(AreEqual(WithoutLines(WithoutAssetLine(ChargeJson), TEXT("\"guid\": ")),
				WithoutLines(WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Asset)), TEXT("\"guid\": "))));

			ASSERT_THAT(IsTrue(GEditor->UndoTransaction(), TEXT("one undo")));
			ASSERT_THAT(AreEqual(5, App->GetWorkingGraph()->Nodes.Num(), TEXT("the editor graph is back to Start, A, B, C and End")));
			ASSERT_THAT(AreEqual(WithoutAssetLine(BasicJson), WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Asset))));
		}

		// Payloads are instanced objects: the writer gives each its class path and fields, and the reader creates new ones in the target asset
		TEST_METHOD(PayloadsRoundTrip)
		{
			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Auto"));
			ASSERT_THAT(IsNotNull(Source));
			UVA_GraphNodeInfo* SourceA = CastChecked<UVA_GraphNodeInfo>(Source->GetNodeInfo(FindNode(*Source, TEXT("A"))));
			UVA_ComboPayload_SendComboEvent* Payload = NewObject<UVA_ComboPayload_SendComboEvent>(SourceA);
			Payload->EventTag = VA_ComboSequencerTestTags::Event_Confirm;
			Payload->NetMode = EVA_ComboPayloadNetMode::ServerOnly;
			Payload->Trigger = EVA_ComboPayloadTrigger::Hit;
			SourceA->Payloads.Add(Payload);

			const FString Json = VA_ComboGraphJson::ExportGraph(*Source);
			ASSERT_THAT(IsTrue(Json.Contains(TEXT("VA_ComboPayload_SendComboEvent")), TEXT("the payload's class path is written")));
			UVA_GraphAsset* Target = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Target, Json, {}, Report), Report.Error.ToString()));
			ASSERT_THAT(IsTrue(Report.Warnings.IsEmpty(), TEXT("no import warnings")));

			const UVA_GraphNodeInfo* TargetA = Cast<UVA_GraphNodeInfo>(Target->GetNodeInfo(FindNode(*Target, TEXT("A"))));
			ASSERT_THAT(IsTrue(TargetA && TargetA->Payloads.Num() == 1));
			const UVA_ComboPayload_SendComboEvent* Read = Cast<UVA_ComboPayload_SendComboEvent>(TargetA->Payloads[0]);
			ASSERT_THAT(IsTrue(Read && Read->EventTag == VA_ComboSequencerTestTags::Event_Confirm && Read->NetMode == EVA_ComboPayloadNetMode::ServerOnly));
			ASSERT_THAT(IsTrue(Read->Trigger == EVA_ComboPayloadTrigger::Hit, TEXT("the payload's trigger is read")));
			ASSERT_THAT(IsTrue(Read->IsIn(Target), TEXT("the payload belongs to the target asset")));
			ASSERT_THAT(AreEqual(WithoutAssetLine(Json), WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Target))));
		}

		TEST_METHOD(ClipboardRoundTrip)
		{
			// The engine's Windows clipboard code logs this in a -nullrhi editor, while the copy and the paste still work
			TestRunner->AddExpectedMessagePlain(TEXT("CloseClipboard failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

			// Windows logs this while another program holds the clipboard. The round trip below then runs again.
			TestRunner->AddExpectedMessagePlain(TEXT("OpenClipboard failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
			FString SavedClipboard;
			FPlatformApplicationMisc::ClipboardPaste(SavedClipboard);

			UVA_GraphAsset* Source = NewAssetFrom(TEXT("CG_VA_Charge"));
			UVA_GraphAsset* Target = NewAsset();
			ASSERT_THAT(IsTrue(Source && OpenEditor(*Source) && OpenEditor(*Target)));

			// The JSON menu's Copy as JSON in one editor, Paste JSON in the other. Every program on the desktop shares the clipboard and can change it
			// between the copy and the paste, or hold it for a moment, so a failed round trip runs again after 0.25 s, at most five times. An import
			// that fails on the copied JSON fails every attempt.
			const FString Exported = VA_ComboGraphJson::ExportGraph(*Source);
			FString Copied;
			bool bPasted = false;
			for (int32 Attempt = 1; Attempt <= 5 && !bPasted; ++Attempt)
			{
				if (Attempt > 1)
				{
					FPlatformProcess::Sleep(0.25f);
				}
				VA_ComboGraphJson::CopyToClipboard(*Source);
				FPlatformApplicationMisc::ClipboardPaste(Copied);
				bPasted = Copied == Exported && VA_ComboGraphJson::PasteFromClipboard(*Target);
				if (!bPasted)
				{
					TestRunner->AddInfo(FString::Printf(
						TEXT("Round trip %d failed, the clipboard %s the copied JSON"), Attempt, Copied == Exported ? TEXT("held") : TEXT("did not hold")));
				}
			}
			FPlatformApplicationMisc::ClipboardCopy(*SavedClipboard);
			const FVA_ComboGraphSaveChecks::FToastRecord& Toast = FVA_ComboGraphSaveChecks::GetLastToast();
			const FString ToastText = Toast.Text.ToString() + TEXT(" | ") + Toast.SubText.ToString();
			ASSERT_THAT(AreEqual(Exported, Copied, TEXT("the clipboard holds the copied JSON")));
			ASSERT_THAT(IsTrue(bPasted, *FString::Printf(TEXT("the paste imports, last toast: %s"), *ToastText)));
			ASSERT_THAT(
				IsTrue(Toast.Text.ToString().Contains(TEXT("imported from JSON")), *FString::Printf(TEXT("the import toast, last toast: %s"), *ToastText)));
			ASSERT_THAT(AreEqual(WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Source)), WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Target))));
		}

		TEST_METHOD(AutoLayoutPlacesMissingPositions)
		{
			const TSharedPtr<FJsonObject> Root = ParseJson(VA_ComboGraphJson::ExportGraph(*LoadGraph(TEXT("CG_VA_Charge"))));
			Root->RemoveField(TEXT("editor"));
			for (const TSharedPtr<FJsonValue>& Node : Root->GetArrayField(TEXT("nodes")))
			{
				Node->AsObject()->RemoveField(TEXT("position"));
			}

			// The rects the graph editor draws at most: combo nodes 236 wide and taller with each rule, the others 160 by 48
			auto CheckLayout = [this](const UVA_GraphAsset& Asset)
			{
				TArray<FBox2D> Rects;
				for (const FVA_GraphNode& Node : Asset.Nodes)
				{
					const FVector2D Size = Node.NodeType == EVA_GraphNodeType::ComboNode ? FVector2D(236.0, FMath::Max(130.0, 50.0 + 26.0 * Node.NumOutputs))
																						 : FVector2D(160.0, 48.0);
					Rects.Emplace(Node.Position, Node.Position + Size);
				}
				for (int32 First = 0; First < Rects.Num(); ++First)
				{
					for (int32 Second = First + 1; Second < Rects.Num(); ++Second)
					{
						ASSERT_THAT(IsFalse(Rects[First].Intersect(Rects[Second]), FString::Printf(TEXT("nodes %d and %d do not overlap"), First, Second)));
					}
					ASSERT_THAT(IsTrue(First == 0 || Rects[0].Min.X < Rects[First].Min.X, TEXT("Start is leftmost")));
				}
			};

			UVA_GraphAsset* Asset = NewAsset();
			FVA_ComboGraphJsonImportReport Report;
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, WriteJson(Root), {}, Report) && Report.Warnings.IsEmpty()));
			CheckLayout(*Asset);

			// Columns by depth from Start, in rule order down each column
			const FVector2D A = FindNamedNode(*Asset, TEXT("A"))->Position;
			const FVector2D B = FindNamedNode(*Asset, TEXT("B"))->Position;
			const FVector2D C = FindNamedNode(*Asset, TEXT("C"))->Position;
			const FVector2D D = FindNamedNode(*Asset, TEXT("D"))->Position;
			const FVector2D End = FindNamedNode(*Asset, TEXT("End"))->Position;
			ASSERT_THAT(IsTrue(A.X < B.X && B.X == C.X && C.X == D.X && D.X < End.X, TEXT("one column per depth")));
			ASSERT_THAT(IsTrue(B.Y < C.Y && C.Y < D.Y, TEXT("rule order down the column")));

			// Only some positions missing: the placed nodes stay and the others go around them
			const TSharedPtr<FJsonObject> NodeB = FindJsonNode(*Root, TEXT("b"));
			NodeB->SetArrayField(TEXT("position"), {MakeShared<FJsonValueNumber>(D.X), MakeShared<FJsonValueNumber>(B.Y + 10.0)});
			ASSERT_THAT(IsTrue(VA_ComboGraphJson::ImportGraph(*Asset, WriteJson(Root), {}, Report) && Report.Warnings.IsEmpty()));
			ASSERT_THAT(IsTrue(FindNamedNode(*Asset, TEXT("B"))->Position == FVector2D(D.X, B.Y + 10.0), TEXT("a given position stays")));
			CheckLayout(*Asset);
		}

		TEST_METHOD(CommandletExportsAndImports)
		{
			const FString Suffix = FGuid::NewGuid().ToString();
			const FString OutDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("VA_ComboSequencerTests") / (TEXT("Json_") + Suffix));
			Folders.Add(OutDir);

			UVA_ComboGraphJsonCommandlet* Commandlet = NewObject<UVA_ComboGraphJsonCommandlet>();
			ASSERT_THAT(AreEqual(0, Commandlet->Main(FString::Printf(TEXT("-export=%s -out=\"%s\""), GeneratedPath, *OutDir))));
			TArray<FString> Exported;
			IFileManager::Get().FindFiles(Exported, *(OutDir / TEXT("*.json")), true, false);
			ASSERT_THAT(AreEqual(LoadGeneratedGraphs().Num(), Exported.Num(), TEXT("one file per generated graph")));

			const FString AssetName = TEXT("CG_JsonImport_") + Suffix;
			const FString PackageName = TEXT("/Temp/VA_ComboSequencerTests/") + AssetName;
			Files.Add(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
			const FString File = OutDir / TEXT("CG_VA_Basic.json");
			ASSERT_THAT(AreEqual(0, Commandlet->Main(FString::Printf(TEXT("-import=\"%s\" -asset=%s"), *File, *PackageName))));

			UVA_GraphAsset* Imported = FindObject<UVA_GraphAsset>(nullptr, *(PackageName + TEXT(".") + AssetName));
			ASSERT_THAT(IsNotNull(Imported, TEXT("the commandlet creates the asset")));
			Assets.Emplace(Imported);
			ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*Files.Last()), TEXT("and saves it")));
			FString FileJson;
			ASSERT_THAT(IsTrue(FFileHelper::LoadFileToString(FileJson, *File)));
			ASSERT_THAT(AreEqual(WithoutAssetLine(FileJson), WithoutAssetLine(VA_ComboGraphJson::ExportGraph(*Imported))));
		}
	};
} // namespace VA_ComboJsonTests
