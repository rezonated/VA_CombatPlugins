// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboGraphSaveChecks.h"

#include "Editor.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfoBase.h"
#include "Logging/MessageLog.h"
#include "Logging/TokenizedMessage.h"
#include "MessageLogInitializationOptions.h"
#include "MessageLogModule.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "VA_GraphAssetEditorApp.h"

#define LOCTEXT_NAMESPACE "VA_ComboGraphSaveChecks"

const FName FVA_ComboGraphSaveChecks::LogName(TEXT("ComboGraph"));
FDelegateHandle FVA_ComboGraphSaveChecks::PreSaveHandle;
bool FVA_ComboGraphSaveChecks::bSavingAnyway = false;
FVA_ComboGraphSaveChecks::FToastRecord FVA_ComboGraphSaveChecks::LastToast;
int32 FVA_ComboGraphSaveChecks::NumToasts = 0;

namespace VA_ComboGraphSaveChecksPrivate
{
	constexpr int32 MaxToastErrors = 3;

	FText GetAssetName(const UVA_GraphAsset& Asset)
	{
		return FText::FromName(Asset.GetFName());
	}

	FText FormatIssue(const UVA_GraphAsset& Asset, const FVA_GraphIssue& Issue)
	{
		return FText::Format(LOCTEXT("IssueLine", "{0}: {1}"), VA_GraphValidation::GetNodeLabel(Asset.Nodes, Issue.NodeIndex), Issue.Message);
	}

	FNotificationButtonInfo MakeButton(FText Text, FText ToolTip, FSimpleDelegate Callback, SNotificationItem::ECompletionState State)
	{
		return FNotificationButtonInfo(MoveTemp(Text), MoveTemp(ToolTip), MoveTemp(Callback), State);
	}
} // namespace VA_ComboGraphSaveChecksPrivate

void FVA_ComboGraphSaveChecks::Register()
{
	FMessageLogInitializationOptions InitOptions;
	InitOptions.bShowPages = true;
	InitOptions.bAllowClear = true;
	FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog")).RegisterLogListing(LogName, LOCTEXT("LogLabel", "Combo Graph"), InitOptions);

	PreSaveHandle = UVA_GraphAsset::OnPreSave.AddStatic(&FVA_ComboGraphSaveChecks::HandleGraphAssetPreSave);
}

void FVA_ComboGraphSaveChecks::Unregister()
{
	UVA_GraphAsset::OnPreSave.Remove(PreSaveHandle);

	if (FMessageLogModule* MessageLogModule = FModuleManager::GetModulePtr<FMessageLogModule>(TEXT("MessageLog")))
	{
		MessageLogModule->UnregisterLogListing(LogName);
	}
}

void FVA_ComboGraphSaveChecks::ReportIssues(const UVA_GraphAsset& Asset, TConstArrayView<FVA_GraphIssue> Issues)
{
	FMessageLog Log(LogName);
	Log.SuppressLoggingToOutputLog(true);
	Log.NewPage(VA_ComboGraphSaveChecksPrivate::GetAssetName(Asset));

	const FSoftObjectPath AssetPath(&Asset);
	for (const FVA_GraphIssue& Issue : Issues)
	{
		const UVA_GraphNodeInfoBase* NodeInfo = Asset.GetNodeInfo(Issue.NodeIndex);
		const FGuid NodeGuid = NodeInfo ? NodeInfo->NodeGuid : FGuid();
		const FText NodeText = FText::Format(LOCTEXT("NodeToken", "{0}:"), VA_GraphValidation::GetNodeLabel(Asset.Nodes, Issue.NodeIndex));

		const TSharedRef<FTokenizedMessage> Message =
			FTokenizedMessage::Create(Issue.Severity == EVA_GraphIssueSeverity::Error ? EMessageSeverity::Error : EMessageSeverity::Warning);
		Message->AddToken(FTextToken::Create(NodeText)->OnMessageTokenActivated(
			FOnMessageTokenActivated::CreateLambda([AssetPath, NodeGuid](const TSharedRef<IMessageToken>&) { FocusNode(AssetPath, NodeGuid); })));
		Message->AddToken(FTextToken::Create(Issue.Message));
		Log.AddMessage(Message);
	}
}

void FVA_ComboGraphSaveChecks::ShowSaveRefused(const UVA_GraphAsset& Asset, TConstArrayView<FVA_GraphIssue> Issues, FSimpleDelegate SaveAnyway)
{
	using namespace VA_ComboGraphSaveChecksPrivate;

	const int32 NumErrors = VA_GraphValidation::CountErrors(Issues);
	TArray<FText> Lines;
	for (const FVA_GraphIssue& Issue : Issues)
	{
		if (Issue.Severity == EVA_GraphIssueSeverity::Error && Lines.Num() < MaxToastErrors)
		{
			Lines.Add(FormatIssue(Asset, Issue));
		}
	}
	if (NumErrors > MaxToastErrors)
	{
		Lines.Add(FText::Format(LOCTEXT("MoreErrors", "and {0} more"), NumErrors - MaxToastErrors));
	}

	FNotificationInfo Info(
		FText::Format(LOCTEXT("SaveRefused", "{0} was not saved. It has {1} {1}|plural(one=error,other=errors)."), GetAssetName(Asset), NumErrors));
	Info.SubText = FText::Join(FText::FromString(TEXT("\n")), Lines);
	Info.bFireAndForget = false;
	Info.bUseThrobber = false;
	Info.DefaultState = SNotificationItem::CS_Fail;
	Info.WidthOverride = 480.f;

	// Every button closes the toast
	const TSharedRef<TWeakPtr<SNotificationItem>> Item = MakeShared<TWeakPtr<SNotificationItem>>();
	auto Close = [Item]()
	{
		if (const TSharedPtr<SNotificationItem> PinnedItem = Item->Pin())
		{
			PinnedItem->Fadeout();
		}
	};
	Info.ButtonDetails.Add(MakeButton(LOCTEXT("ShowErrors", "Show errors"), LOCTEXT("ShowErrorsTooltip", "Open the Combo Graph message log"),
		FSimpleDelegate::CreateLambda(
			[Close]()
			{
				Close();
				OpenLog();
			}),
		SNotificationItem::CS_Fail));
	Info.ButtonDetails.Add(MakeButton(LOCTEXT("SaveAnyway", "Save anyway"), LOCTEXT("SaveAnywayTooltip", "Save the asset with its errors"),
		FSimpleDelegate::CreateLambda(
			[Close, SaveAnyway]()
			{
				Close();
				SaveAnyway.ExecuteIfBound();
			}),
		SNotificationItem::CS_Fail));
	Info.ButtonDetails.Add(MakeButton(
		LOCTEXT("Dismiss", "Dismiss"), LOCTEXT("DismissTooltip", "Close this message"), FSimpleDelegate::CreateLambda(Close), SNotificationItem::CS_Fail));

	ShowToast(Info);
	*Item = LastToast.Item;
}

void FVA_ComboGraphSaveChecks::SaveAnyway(TFunctionRef<void()> Save)
{
	TGuardValue<bool> SavingAnywayGuard(bSavingAnyway, true);
	Save();
}

void FVA_ComboGraphSaveChecks::OpenLog()
{
	FMessageLog(LogName).Open(EMessageSeverity::Info, true);
}

void FVA_ComboGraphSaveChecks::FocusNode(const FSoftObjectPath& AssetPath, const FGuid& NodeGuid)
{
	UVA_GraphAsset* Asset = Cast<UVA_GraphAsset>(AssetPath.TryLoad());
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!Asset || !AssetEditorSubsystem || !AssetEditorSubsystem->OpenEditorForAsset(Asset))
	{
		return;
	}

	IAssetEditorInstance* Instance = AssetEditorSubsystem->FindEditorForAsset(Asset, true);
	if (Instance && Instance->GetEditorName() == FVA_GraphAssetEditorApp::ToolkitName)
	{
		static_cast<FVA_GraphAssetEditorApp*>(Instance)->FocusNode(NodeGuid);
	}
}

void FVA_ComboGraphSaveChecks::HandleGraphAssetPreSave(const UVA_GraphAsset& Asset, FObjectPreSaveContext SaveContext)
{
	using namespace VA_ComboGraphSaveChecksPrivate;

	if (bSavingAnyway || SaveContext.IsProceduralSave() || (SaveContext.GetSaveFlags() & SAVE_FromAutosave) != 0)
	{
		return;
	}

	static TArray<FVA_GraphIssue> Issues;
	VA_GraphValidation::Validate(Asset, Issues);
	const int32 NumErrors = VA_GraphValidation::CountErrors(Issues);
	if (NumErrors == 0)
	{
		return;
	}

	ReportIssues(Asset, Issues);

	FNotificationInfo Info(FText::Format(LOCTEXT("SavedWithErrors", "{0} saved with {1} {1}|plural(one=error,other=errors)"), GetAssetName(Asset), NumErrors));
	Info.ExpireDuration = 8.f;
	Info.bUseThrobber = false;
	Info.ButtonDetails.Add(MakeButton(LOCTEXT("ShowErrors", "Show errors"), LOCTEXT("ShowErrorsTooltip", "Open the Combo Graph message log"),
		FSimpleDelegate::CreateStatic(&FVA_ComboGraphSaveChecks::OpenLog), SNotificationItem::CS_None));
	ShowToast(Info);
}

void FVA_ComboGraphSaveChecks::ShowToast(FNotificationInfo& Info)
{
	++NumToasts;
	LastToast.Text = Info.Text.Get();
	LastToast.SubText = Info.SubText.Get();
	LastToast.Buttons = Info.ButtonDetails;
	LastToast.Item = FSlateNotificationManager::Get().AddNotification(Info);
}

#undef LOCTEXT_NAMESPACE
