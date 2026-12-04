// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboFrameData.h"

#include "Animation/AnimMontage.h"
#include "Graph/VA_ComboHitWindows.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphValidation.h"
#include "VA_ComboGraphPresentation.h"

#define LOCTEXT_NAMESPACE "VA_ComboFrameData"

namespace VA_ComboFrameDataPrivate
{
	const FNumberFormattingOptions& SecondsFormat()
	{
		static const FNumberFormattingOptions Options =
			FNumberFormattingOptions().SetUseGrouping(false).SetMinimumFractionalDigits(3).SetMaximumFractionalDigits(3);
		return Options;
	}

	FText TriggerText(const FVA_NodeTransitionRule& Rule)
	{
		// The chip's text in its order: key, direction and modifier, event, auto
		const FVA_ComboChipModel Chip = VA_ComboGraphPresentation::MakeChipModel(Rule, nullptr, EVA_ComboKeyDisplay::Action);
		const FString Auto = Chip.bAuto ? FString(TEXT("auto")) : FString();
		FString Text;
		for (const FString* Part : {&Chip.Key.Text, &Chip.Condition, &Chip.Event, &Auto})
		{
			if (!Part->IsEmpty())
			{
				Text += Text.IsEmpty() ? *Part : TEXT(" ") + *Part;
			}
		}
		return FText::FromString(Text);
	}

	// "0.100 to 0.300 s (6 to 18 f)" for each span, or "none"
	FText SpansText(TConstArrayView<FVector2f> Spans, int32 FrameRate)
	{
		if (Spans.IsEmpty())
		{
			return LOCTEXT("NoWindow", "none");
		}
		TArray<FText> Texts;
		for (const FVector2f& Span : Spans)
		{
			Texts.Add(FText::Format(LOCTEXT("Window", "{0} to {1} s ({2} to {3} f)"), FText::AsNumber(Span.X, &SecondsFormat()),
				FText::AsNumber(Span.Y, &SecondsFormat()), VA_ComboFrameData::ToFrames(Span.X, FrameRate), VA_ComboFrameData::ToFrames(Span.Y, FrameRate)));
		}
		return FText::Join(FText::FromString(TEXT(", ")), Texts);
	}

	// The node the rule enters, from VA_GraphValidation::GetRuleTarget. A node of another combo asset, which a link leads to, has the asset's name.
	FText TargetText(const FVA_GraphValidationInput& Input, const UVA_GraphAsset* Asset, int32 Target)
	{
		const FVA_GraphNode* Node = VA_GraphValidation::GetNode(Input, Asset, Target);
		if (!Node)
		{
			return LOCTEXT("NotConnected", "not connected");
		}
		if (Node->NodeType == EVA_GraphNodeType::EndNode)
		{
			return Asset ? FText::Format(LOCTEXT("LinkedEnd", "{0}: End"), FText::FromName(Asset->GetFName())) : LOCTEXT("End", "End");
		}
		return Asset ? VA_GraphValidation::GetLinkedNodeLabel(*Asset, Target) : VA_GraphValidation::GetNodeLabel(Input.Nodes, Target);
	}
} // namespace VA_ComboFrameDataPrivate

void VA_ComboFrameData::MakeRows(const FVA_GraphValidationInput& Input, TArray<TSharedPtr<FVA_ComboFrameDataRow>>& OutRows)
{
	using namespace VA_ComboFrameDataPrivate;

	OutRows.Reset();
	for (int32 NodeIndex = 0; NodeIndex < Input.Nodes.Num(); ++NodeIndex)
	{
		const FVA_GraphNode& Node = Input.Nodes[NodeIndex];
		const UVA_GraphNodeInfo* Info = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
		if (Node.NodeType != EVA_GraphNodeType::ComboNode || !Info)
		{
			continue;
		}

		const UAnimMontage* Montage = Info->Montage;
		const float Rate = UVA_GraphAsset::GetNodePlayRate(*Info);

		FVA_ComboFrameDataRow& NodeRow = *OutRows.Add_GetRef(MakeShared<FVA_ComboFrameDataRow>());
		NodeRow.NodeGuid = Info->NodeGuid;
		NodeRow.NodeIndex = NodeIndex;
		NodeRow.Name = VA_GraphValidation::GetNodeLabel(Input.Nodes, NodeIndex);
		NodeRow.BufferTime = Info->InputBufferTime;
		if (Montage)
		{
			NodeRow.Montage = FText::FromName(Montage->GetFName());
			if (!FMath::IsNearlyEqual(Rate, 1.f))
			{
				const FNumberFormattingOptions RateFormat = FNumberFormattingOptions().SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(2);
				NodeRow.Montage = FText::Format(LOCTEXT("MontageAtRate", "{0} at x{1}"), NodeRow.Montage, FText::AsNumber(Rate, &RateFormat));
			}
			const FVA_ComboTimeline Timeline = VA_ComboGraphPresentation::MakeTimeline(*Info);
			NodeRow.Length = Timeline.Length;
			NodeRow.BlendOutStart = Timeline.BlendOutStart;
			NodeRow.Windows = Timeline.Windows;
			NodeRow.Active = Timeline.Active;
		}
		else
		{
			NodeRow.Montage = LOCTEXT("NoMontage", "no montage");
		}

		for (int32 RuleIndex = 0; RuleIndex < Info->Transitions.Num(); ++RuleIndex)
		{
			const FVA_NodeTransitionRule& Rule = Info->Transitions[RuleIndex];
			const UVA_GraphAsset* TargetAsset = nullptr;
			const int32 Target = VA_GraphValidation::GetRuleTarget(Input, NodeIndex, RuleIndex, nullptr, &TargetAsset);
			FVA_ComboFrameDataRow& RuleRow = *OutRows.Add_GetRef(MakeShared<FVA_ComboFrameDataRow>());
			RuleRow.NodeGuid = Info->NodeGuid;
			RuleRow.NodeIndex = NodeIndex;
			RuleRow.RuleIndex = RuleIndex;
			RuleRow.Name = FText::Format(LOCTEXT("RuleName", "{0}. {1} to {2}"), RuleIndex + 1, TriggerText(Rule), TargetText(Input, TargetAsset, Target));
			RuleRow.bHasEvent = Rule.GameplayEvent.IsValid();
			RuleRow.EventTime = UVA_GraphAsset::GetEventNotifyTime(Montage, Rule.GameplayEvent, Rate);
			RuleRow.EarliestLeave = UVA_GraphAsset::ComputeEarliestTransitionTime(Montage, Rule, Rate);
			RuleRow.HoldTime = Rule.HoldTime;
			RuleRow.BlendInTime = Rule.GetEntryBlendInTime();
			RuleRow.StartSection = Rule.StartSection;
			const FVA_GraphNode* TargetNode = VA_GraphValidation::GetNode(Input, TargetAsset, Target);
			const UVA_GraphNodeInfo* TargetInfo = TargetNode ? Cast<UVA_GraphNodeInfo>(TargetNode->NodeInfo) : nullptr;
			const int32 SectionIndex = TargetInfo && TargetInfo->Montage ? TargetInfo->Montage->GetSectionIndex(Rule.StartSection) : INDEX_NONE;
			RuleRow.StartPosition = SectionIndex != INDEX_NONE ? TargetInfo->Montage->CompositeSections[SectionIndex].GetTime() : -1.f;
		}
	}
}

int32 VA_ComboFrameData::ToFrames(float Seconds, int32 FrameRate)
{
	return FMath::RoundToInt(Seconds * static_cast<float>(FrameRate));
}

FText VA_ComboFrameData::FormatTime(float Seconds, int32 FrameRate)
{
	return FText::Format(LOCTEXT("Time", "{0} s ({1} f)"), FText::AsNumber(Seconds, &VA_ComboFrameDataPrivate::SecondsFormat()), ToFrames(Seconds, FrameRate));
}

FText VA_ComboFrameData::GetCellText(const FVA_ComboFrameDataRow& Row, EVA_ComboFrameDataColumn Column, int32 FrameRate)
{
	using namespace VA_ComboFrameDataPrivate;

	const bool bNodeRow = Row.RuleIndex == INDEX_NONE;
	switch (Column)
	{
		case EVA_ComboFrameDataColumn::Name:
			return Row.Name;
		case EVA_ComboFrameDataColumn::Montage:
			return Row.Montage;
		case EVA_ComboFrameDataColumn::Length:
			return Row.Length >= 0.f ? FormatTime(Row.Length, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::Active:
			// Empty while no hit detection plugin reports hit windows
			return Row.Length >= 0.f && FVA_ComboHitWindows::GetHitWindows.IsBound() ? SpansText(Row.Active, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::Window:
			return Row.Length >= 0.f ? SpansText(Row.Windows, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::BlendOut:
			return Row.BlendOutStart >= 0.f ? FormatTime(Row.BlendOutStart, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::Buffer:
			if (!bNodeRow)
			{
				return FText::GetEmpty();
			}
			return Row.BufferTime >= 0.f ? FormatTime(Row.BufferTime, FrameRate) : LOCTEXT("NoBufferLimit", "until the node ends");
		case EVA_ComboFrameDataColumn::Event:
			if (!Row.bHasEvent)
			{
				return FText::GetEmpty();
			}
			return Row.EventTime >= 0.f ? FormatTime(Row.EventTime, FrameRate) : LOCTEXT("NoEventNotify", "not on the montage");
		case EVA_ComboFrameDataColumn::Leave:
			return Row.EarliestLeave >= 0.f ? FormatTime(Row.EarliestLeave, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::Hold:
			return Row.HoldTime > 0.f ? FormatTime(Row.HoldTime, FrameRate) : FText::GetEmpty();
		case EVA_ComboFrameDataColumn::Start:
			if (Row.StartSection.IsNone())
			{
				return FText::GetEmpty();
			}
			return Row.StartPosition >= 0.f
					 ? FText::Format(LOCTEXT("StartAt", "{0} at {1}"), FText::FromName(Row.StartSection), FormatTime(Row.StartPosition, FrameRate))
					 : FText::Format(LOCTEXT("StartNotOnMontage", "{0}, not on the montage"), FText::FromName(Row.StartSection));
		case EVA_ComboFrameDataColumn::BlendIn:
			return Row.BlendInTime >= 0.f ? FormatTime(Row.BlendInTime, FrameRate) : FText::GetEmpty();
		default:
			return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
