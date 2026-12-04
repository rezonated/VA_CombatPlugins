// Copyright (c) 2026 Vanan Andreas.

#include "ActorComponents/VA_ComboComponent.h"
#include "AssetToolsModule.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphUtilities.h"
#include "Editor.h"
#include "Framework/MetaData/DriverMetaData.h"
#include "Graph/VA_GraphAsset.h"
#include "IAssetTools.h"
#include "Kismet2/DebuggerCommands.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "SGraphPin.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "VA_ComboBreakpointSettings.h"
#include "VA_ComboDebugCommands.h"
#include "VA_ComboGraphSaveChecks.h"
#include "VA_ComboGraphNode.h"
#include "VA_ComboGraphTerminalNode.h"
#include "VA_ComboSequencerEditorStyle.h"
#include "VA_EdGraphNode.h"
#include "VA_EdGraphNodeBase.h"
#include "VA_GraphAssetAction.h"

#define LOCTEXT_NAMESPACE "FVA_ComboSequencerEditorModule"

// Pin of every combo graph node. Its AutomationDriver id is "VA_ComboGraphPin_" followed by the pin name.
class SVA_ComboGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SVA_ComboGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SGraphPin::Construct(SGraphPin::FArguments(), InPin);

		// Pin names only tell the pins apart. Combo node outputs show their rule number instead.
		SetShowLabel(false);

		AddMetadata(FDriverMetaData::Id(FName(*FString::Printf(TEXT("VA_ComboGraphPin_%s"), *InPin->PinName.ToString()))));
	}

protected:
	//~ Begin SGraphPin interface
	virtual FSlateColor GetPinColor() const override { return FSlateColor(FLinearColor::White); }
	//~ End SGraphPin interface
};

struct FVA_ComboGraphPinFactory : public FGraphPanelPinFactory
{
	virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override
	{
		// Keys on the owning node, so every pin subcategory of a combo graph gets this widget
		if (Pin && Cast<UVA_EdGraphNodeBase>(Pin->GetOwningNodeUnchecked()))
		{
			return SNew(SVA_ComboGraphPin, Pin);
		}

		return nullptr;
	}
};

struct FVA_ComboGraphNodeFactory : public FGraphPanelNodeFactory
{
	virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* Node) const override
	{
		if (UVA_EdGraphNode* ComboNode = Cast<UVA_EdGraphNode>(Node))
		{
			return SNew(SVA_ComboGraphNode, ComboNode);
		}
		if (UVA_EdGraphNodeBase* OtherNode = Cast<UVA_EdGraphNodeBase>(Node))
		{
			return SNew(SVA_ComboGraphTerminalNode, OtherNode);
		}

		return nullptr;
	}
};

class FVA_ComboSequencerEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid);

	TSharedPtr<FVA_GraphAssetAction> GraphAssetAction;
	TSharedPtr<FVA_ComboGraphPinFactory> PinFactory;
	TSharedPtr<FVA_ComboGraphNodeFactory> NodeFactory;
	FDelegateHandle DebugNodeChangedHandle;

	// Last node start reported by any combo component, so a breakpoint pauses once per node start
	TWeakObjectPtr<const UVA_GraphAsset> LastDebugAsset;
	FGuid LastDebugNodeGuid;
};

void FVA_ComboSequencerEditorModule::StartupModule()
{
	IAssetTools& AssetTools = IAssetTools::Get();
	const EAssetTypeCategories::Type AssetCategory =
		AssetTools.RegisterAdvancedAssetCategory(TEXT("VA_ComboSequencer"), LOCTEXT("AssetCategory", "VA Combo Sequencer"));
	GraphAssetAction = MakeShared<FVA_GraphAssetAction>(AssetCategory);
	AssetTools.RegisterAssetTypeActions(GraphAssetAction.ToSharedRef());

	FVA_ComboSequencerEditorStyle::Register();
	FVA_ComboDebugCommands::Register();
	FVA_ComboGraphSaveChecks::Register();

	PinFactory = MakeShared<FVA_ComboGraphPinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(PinFactory);

	NodeFactory = MakeShared<FVA_ComboGraphNodeFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(NodeFactory);

	UVA_ComboBreakpointSettings::Get()->RemoveMissingAssets();

	DebugNodeChangedHandle = UVA_ComboComponent::OnDebugNodeChanged.AddRaw(this, &FVA_ComboSequencerEditorModule::HandleDebugNodeChanged);
}

void FVA_ComboSequencerEditorModule::ShutdownModule()
{
	UVA_ComboComponent::OnDebugNodeChanged.Remove(DebugNodeChangedHandle);

	FEdGraphUtilities::UnregisterVisualNodeFactory(NodeFactory);
	FEdGraphUtilities::UnregisterVisualPinFactory(PinFactory);
	NodeFactory.Reset();
	PinFactory.Reset();

	FVA_ComboGraphSaveChecks::Unregister();
	FVA_ComboDebugCommands::Unregister();
	FVA_ComboSequencerEditorStyle::Unregister();

	if (FAssetToolsModule* AssetToolsModule = FModuleManager::GetModulePtr<FAssetToolsModule>(TEXT("AssetTools")); AssetToolsModule && GraphAssetAction)
	{
		AssetToolsModule->Get().UnregisterAssetTypeActions(GraphAssetAction.ToSharedRef());
	}
	GraphAssetAction.Reset();
}

void FVA_ComboSequencerEditorModule::HandleDebugNodeChanged(const UVA_ComboComponent* Component, const UVA_GraphAsset* Asset, const FGuid& NodeGuid)
{
	// The server copy of a remote-driven pawn reports the same node again later, it only drives the editor highlight
	if (!Component || !Component->IsDriver())
	{
		return;
	}

	const bool bSameNode = Asset == LastDebugAsset.Get() && NodeGuid == LastDebugNodeGuid;
	LastDebugAsset = Asset;
	LastDebugNodeGuid = NodeGuid;

	if (bSameNode || !Asset || !NodeGuid.IsValid() || !FPlayWorldCommandCallbacks::HasPlayWorld())
	{
		return;
	}

	if (!UVA_ComboBreakpointSettings::Get()->HasBreakpoint(*Asset, NodeGuid))
	{
		return;
	}

	// An asset editor's Step to Next Node may have paused in this broadcast already
	if (!FPlayWorldCommandCallbacks::HasPlayWorldAndPaused())
	{
		FPlayWorldCommandCallbacks::PausePlaySession_Clicked();
	}

	if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
	{
		AssetEditorSubsystem->OpenEditorForAsset(const_cast<UVA_GraphAsset*>(Asset));
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FVA_ComboSequencerEditorModule, VA_ComboSequencerEditor)
