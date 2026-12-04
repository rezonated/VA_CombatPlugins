// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboAITestContentCommandlet.h"

#include "Components/StateTreeAIComponentSchema.h"
#include "Graph/VA_GraphAsset.h"
#include "Misc/PackageName.h"
#include "StateTree.h"
#include "StateTree/VA_StateTreeRunComboTask.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "VA_ComboAITestContent.h"
#include "VA_ComboAITestFindTargetTask.h"
#include "VA_ComboSequencerTestsLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VA_ComboAITestContentCommandlet)

UVA_ComboAITestContentCommandlet::UVA_ComboAITestContentCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UVA_ComboAITestContentCommandlet::Main(const FString& Params)
{
	using namespace VA_ComboAITests;

	if (FindPackage(nullptr, StateTreePackageName))
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s is already loaded, so it cannot be recreated. Run the commandlet in a fresh process."),
			StateTreePackageName);
		return 1;
	}

	UVA_GraphAsset* Auto = LoadObject<UVA_GraphAsset>(nullptr, AutoGraphPath);
	if (!Auto)
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s is missing. Run -run=VA_ComboTestContent first."), AutoGraphPath);
		return 1;
	}

	// The new package replaces the file on disk, so it is complete without loading that file
	UPackage* Package = CreatePackage(StateTreePackageName);
	Package->MarkAsFullyLoaded();
	Package->SetPersistentGuid(FGuid::NewDeterministicGuid(StateTreePackageName));
	UStateTree* Tree = NewObject<UStateTree>(Package, StateTreeName, RF_Public | RF_Standalone);
	UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(Tree, NAME_None, RF_Transactional);
	EditorData->Schema = NewObject<UStateTreeAIComponentSchema>(EditorData);
	Tree->EditorData = EditorData;

	UStateTreeState& Root = EditorData->AddSubTree(TEXT("Root"));
	Root.AddTask<FVA_ComboAITestFindTargetTask>();
	Root.AddTask<FVA_StateTreeRunComboTask>().GetInstanceData().ComboAsset = Auto;
	EditorData->AddPropertyBinding(Root.Tasks[0], TEXT("Target"), Root.Tasks[1], TEXT("Target"));

	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	if (!Compiler.Compile(*Tree))
	{
		Log.DumpToLog(LogVA_ComboSequencerTests);
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s does not compile."), StateTreeName);
		return 1;
	}

	const FString Filename = FPackageName::LongPackageNameToFilename(StateTreePackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.Error = GWarn;
	if (!UPackage::SavePackage(Package, Tree, *Filename, SaveArgs))
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("Could not save %s."), *Filename);
		return 1;
	}

	UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("Saved %s."), *Filename);
	return 0;
}
