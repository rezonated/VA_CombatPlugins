// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestContentCommandlet.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/VA_AnimNotify_ComboEvent.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "AnimationBlueprintLibrary.h"
#include "Graph/TransitionValidators/VA_TransitionValidator_TargetDist.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphEndNodeInfo.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Graph/VA_GraphTransitionNodeInfo.h"
#include "HAL/FileManager.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboSequencerTestsLog.h"

namespace VA_ComboTestContentPrivate
{
	const TCHAR* GeneratedPath = TEXT("/VA_ComboSequencerTests/Generated/");
	const TCHAR* SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");
	const FName NotifyTrackName(TEXT("Combo"));

	struct FMontageSection
	{
		const TCHAR* Name;
		float StartTime;
		const TCHAR* NextName;
	};

	FString DescribeRule(const FVA_NodeTransitionRule& Rule)
	{
		TArray<FString> Parts;
		if (Rule.InputAction)
		{
			Parts.Add(Rule.InputAction->GetName());
		}
		if (Rule.GameplayEvent.IsValid())
		{
			Parts.Add(Rule.GameplayEvent.ToString());
		}
		if (Parts.IsEmpty())
		{
			Parts.Add(TEXT("auto"));
		}
		if (Rule.bTransitionInterrupts)
		{
			Parts.Add(Rule.bInterruptRequiresTransitionWindow ? TEXT("interrupt+window") : TEXT("interrupt"));
		}
		if (Rule.HoldTime > 0.f)
		{
			Parts.Add(FString::Printf(TEXT("hold %.2f"), Rule.HoldTime));
		}
		if (Rule.ChargeLevelTag.IsValid())
		{
			Parts.Add(FString::Printf(TEXT("level{%s}"), *Rule.ChargeLevelTag.ToString()));
		}
		if (!Rule.OwnerMustHaveTags.IsEmpty())
		{
			Parts.Add(FString::Printf(TEXT("has{%s}"), *Rule.OwnerMustHaveTags.ToStringSimple()));
		}
		for (const UVA_TransitionValidator* Validator : Rule.TransitionValidators)
		{
			const UVA_TransitionValidator_TargetDist* TargetDist = Cast<UVA_TransitionValidator_TargetDist>(Validator);
			Parts.Add(TargetDist ? FString::Printf(TEXT("TargetDist %.0f"), TargetDist->MaxDistance) : GetNameSafe(Validator));
		}
		return FString::Join(Parts, TEXT(" "));
	}

	FString DescribeNode(const FVA_GraphNode& Node, int32 NodeIndex)
	{
		const UVA_GraphNodeInfoBase* NodeInfo = Node.NodeInfo;
		FString Description =
			FString::Printf(TEXT("%d %s"), NodeIndex, *StaticEnum<EVA_GraphNodeType>()->GetNameStringByValue(static_cast<int64>(Node.NodeType)));
		if (NodeInfo)
		{
			Description += TEXT(" ") + NodeInfo->NodeName.ToString();
		}

		if (const UVA_GraphNodeInfo* ComboInfo = Cast<UVA_GraphNodeInfo>(NodeInfo))
		{
			Description += TEXT(" ") + (ComboInfo->Montage ? ComboInfo->Montage->GetName() : FString(TEXT("no-montage")));
			for (const TEnumAsByte<EMovementMode> Mode : ComboInfo->MovementModeFilter)
			{
				Description += TEXT(" filter:") + StaticEnum<EMovementMode>()->GetNameStringByValue(Mode.GetValue());
			}
			if (ComboInfo->bRequiresTarget)
			{
				Description += FString::Printf(TEXT(" requires-target max %.0f warp %.0f"), ComboInfo->TargetSelectionWeights.MaxTargetDistance,
					ComboInfo->TargetSelectionWeights.WarpMaxDistance);
			}
		}
		else if (const UVA_GraphTransitionNodeInfo* TransitionInfo = Cast<UVA_GraphTransitionNodeInfo>(NodeInfo))
		{
			Description += TEXT(" target ") + TransitionInfo->TargetNodeGuid.ToString(EGuidFormats::Short);
			if (TransitionInfo->TargetGraph)
			{
				Description += TEXT(" in ") + TransitionInfo->TargetGraph->GetName();
			}
		}

		return Description;
	}

	FString DescribeGraph(const UVA_GraphAsset& Graph)
	{
		TArray<FString> NodeParts;
		TArray<FString> EdgeParts;
		for (int32 NodeIndex = 0; NodeIndex < Graph.Nodes.Num(); ++NodeIndex)
		{
			const FVA_GraphNode& Node = Graph.Nodes[NodeIndex];
			NodeParts.Add(DescribeNode(Node, NodeIndex));

			const UVA_GraphNodeInfo* ComboInfo = Cast<UVA_GraphNodeInfo>(Node.NodeInfo);
			for (int32 OutputIndex = 0; OutputIndex < Node.NumOutputs; ++OutputIndex)
			{
				const FString Rule =
					ComboInfo && ComboInfo->Transitions.IsValidIndex(OutputIndex) ? TEXT(" ") + DescribeRule(ComboInfo->Transitions[OutputIndex]) : FString();
				EdgeParts.Add(FString::Printf(TEXT("%d.%d->%d%s"), NodeIndex, OutputIndex, Graph.GetOutputTarget(NodeIndex, OutputIndex), *Rule));
			}
		}

		return FString::Printf(TEXT("%s: tag %s, priority %d, activation %s, mapping %s, start %d, %d nodes [%s], %d edges [%s]"), *Graph.GetName(),
			*Graph.Tag.ToString(), Graph.Priority, *GetNameSafe(Graph.ActivationInput), *GetNameSafe(Graph.InputMappingContext),
			static_cast<int32>(Graph.StartNodeIndex), Graph.Nodes.Num(), *FString::Join(NodeParts, TEXT(", ")), EdgeParts.Num(),
			*FString::Join(EdgeParts, TEXT(", ")));
	}

	FString DescribeMontage(const UAnimMontage& Montage)
	{
		TArray<FString> SectionParts;
		for (const FCompositeSection& Section : Montage.CompositeSections)
		{
			SectionParts.Add(FString::Printf(TEXT("%s %.3f->%s"), *Section.SectionName.ToString(), Section.GetTime(), *Section.NextSectionName.ToString()));
		}

		TArray<FString> NotifyParts;
		for (const FAnimNotifyEvent& Event : Montage.Notifies)
		{
			if (const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(Event.NotifyStateClass))
			{
				NotifyParts.Add(
					FString::Printf(TEXT("Tags{%s} %.3f-%.3f"), *TagsNotify->Tags.ToStringSimple(), Event.GetTriggerTime(), Event.GetEndTriggerTime()));
			}
			else if (const UVA_AnimNotify_ComboEvent* EventNotify = Cast<UVA_AnimNotify_ComboEvent>(Event.Notify))
			{
				NotifyParts.Add(FString::Printf(TEXT("ComboEvent{%s} %.3f"), *EventNotify->EventTag.ToString(), Event.GetTriggerTime()));
			}
			else
			{
				NotifyParts.Add(FString::Printf(TEXT("%s %.3f"), *Event.NotifyName.ToString(), Event.GetTriggerTime()));
			}
		}

		const FSlotAnimationTrack& Track = Montage.SlotAnimTracks[0];
		const FAnimSegment* Segment = Track.AnimTrack.AnimSegments.IsEmpty() ? nullptr : &Track.AnimTrack.AnimSegments[0];
		return FString::Printf(TEXT("%s: length %.3f s, slot %s, source %s (%.3f-%.3f at %.3f), sections [%s], %d notifies [%s], blend in %.2f out %.2f, "
									"rate %.2f, root motion %s, skeleton %s"),
			*Montage.GetName(), Montage.GetPlayLength(), *Track.SlotName.ToString(), Segment ? *GetNameSafe(Segment->GetAnimReference()) : TEXT("none"),
			Segment ? Segment->AnimStartTime : 0.f, Segment ? Segment->AnimEndTime : 0.f, Segment ? Segment->AnimPlayRate : 0.f,
			*FString::Join(SectionParts, TEXT(", ")), Montage.Notifies.Num(), *FString::Join(NotifyParts, TEXT(", ")), Montage.BlendIn.GetBlendTime(),
			Montage.BlendOut.GetBlendTime(), Montage.RateScale, Montage.HasRootMotion() ? TEXT("yes") : TEXT("no"), *GetNameSafe(Montage.GetSkeleton()));
	}

	FString DescribeMappingContext(const UInputMappingContext& MappingContext)
	{
		TArray<const UInputAction*> Actions;
		for (const FEnhancedActionKeyMapping& Mapping : MappingContext.GetMappings())
		{
			Actions.AddUnique(Mapping.Action);
		}

		TArray<FString> ActionParts;
		for (const UInputAction* Action : Actions)
		{
			TArray<FString> Keys;
			for (const FEnhancedActionKeyMapping& Mapping : MappingContext.GetMappings())
			{
				if (Mapping.Action == Action)
				{
					Keys.Add(Mapping.Key.ToString());
				}
			}
			ActionParts.Add(FString::Printf(TEXT("%s<-%s"), *GetNameSafe(Action), *FString::Join(Keys, TEXT(","))));
		}

		return FString::Printf(
			TEXT("%s: %d mappings [%s]"), *MappingContext.GetName(), MappingContext.GetMappings().Num(), *FString::Join(ActionParts, TEXT("; ")));
	}

	// Creates the generated assets in memory, then saves them together
	class FContentWriter
	{
	public:
		template <typename AssetType> AssetType* CreateAsset(const TCHAR* AssetName)
		{
			const FString PackageName = FString(GeneratedPath) + AssetName;
			if (FindPackage(nullptr, *PackageName))
			{
				UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s is already loaded, so it cannot be recreated. Run the commandlet in a fresh process."),
					*PackageName);
				bFailed = true;
				return nullptr;
			}

			// The new package replaces the file on disk, so it is complete without loading that file
			UPackage* Package = CreatePackage(*PackageName);
			Package->MarkAsFullyLoaded();
			Package->SetPersistentGuid(FGuid::NewDeterministicGuid(PackageName));
			AssetType* Asset = NewObject<AssetType>(Package, AssetName, RF_Public | RF_Standalone);
			Assets.Add(Asset);
			return Asset;
		}

		void Fail(const FString& Message)
		{
			UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s"), *Message);
			bFailed = true;
		}

		bool SaveAll(bool bOnlyMissing)
		{
			for (UObject* Asset : Assets)
			{
				UPackage* Package = Asset->GetPackage();
				const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
				if (bOnlyMissing && IFileManager::Get().FileExists(*Filename))
				{
					continue;
				}
				UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("Saving %s."), *Filename);

				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				SaveArgs.Error = GWarn;
				if (!UPackage::SavePackage(Package, Asset, *Filename, SaveArgs))
				{
					Fail(FString::Printf(TEXT("Could not save %s."), *Filename));
					return false;
				}
			}
			return true;
		}

		bool bFailed = false;
		TArray<UObject*> Assets;
	};

	// Deterministic, so every run writes the same guids
	FGuid MakeGuid(const UObject& Asset, const FString& Key)
	{
		return FGuid::NewDeterministicGuid(Asset.GetPathName() + TEXT("/") + Key);
	}

	UInputAction* CreateInputAction(FContentWriter& Writer, const TCHAR* AssetName)
	{
		UInputAction* Action = Writer.CreateAsset<UInputAction>(AssetName);
		if (Action)
		{
			Action->ValueType = EInputActionValueType::Boolean;
		}
		return Action;
	}

	UAnimMontage* CreateMontage(
		FContentWriter& Writer, const TCHAR* AssetName, UAnimSequenceBase& Source, float TargetLength, TConstArrayView<FMontageSection> Sections)
	{
		UAnimMontage* Montage = Writer.CreateAsset<UAnimMontage>(AssetName);
		if (!Montage)
		{
			return nullptr;
		}

		Montage->SetSkeleton(Source.GetSkeleton());

		// TargetLength trims a longer source or slows a shorter one
		FAnimSegment Segment;
		Segment.SetAnimReference(&Source, true);
		const float SourceLength = Segment.GetLength();
		if (TargetLength > 0.f && SourceLength > TargetLength)
		{
			Segment.AnimEndTime = Segment.AnimStartTime + (Segment.AnimEndTime - Segment.AnimStartTime) * TargetLength / SourceLength;
		}
		else if (TargetLength > 0.f && SourceLength < TargetLength)
		{
			Segment.AnimPlayRate *= SourceLength / TargetLength;
		}

		// The constructor adds the DefaultSlot track
		Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Add(Segment);
		Montage->SetCompositeLength(Segment.GetLength());

		for (const FMontageSection& Section : Sections)
		{
			if (Montage->AddAnimCompositeSection(Section.Name, Section.StartTime) == INDEX_NONE)
			{
				Writer.Fail(FString::Printf(TEXT("%s: could not add section %s."), AssetName, Section.Name));
			}
		}

		// Adding a section links the one before it, so the links are set once every section exists
		for (const FMontageSection& Section : Sections)
		{
			const int32 SectionIndex = Montage->GetSectionIndex(Section.Name);
			if (Montage->CompositeSections.IsValidIndex(SectionIndex))
			{
				Montage->CompositeSections[SectionIndex].NextSectionName = Section.NextName ? FName(Section.NextName) : NAME_None;
			}
		}

		Montage->BlendIn.SetBlendTime(0.1f);
		Montage->BlendOut.SetBlendTime(0.1f);
		Montage->RateScale = 1.f;

		// Updates the common frame rate the montage editor uses
		Montage->PostEditChange();

		UAnimationBlueprintLibrary::AddAnimationNotifyTrack(Montage, NotifyTrackName);
		return Montage;
	}

	// The library gives each notify a random guid
	void SetNotifyGuid(UAnimMontage& Montage, const UObject& Notify, const FString& Key)
	{
		for (FAnimNotifyEvent& Event : Montage.Notifies)
		{
			const UObject* EventNotify = Event.NotifyStateClass ? static_cast<const UObject*>(Event.NotifyStateClass.Get()) : Event.Notify.Get();
			if (EventNotify == &Notify)
			{
				Event.Guid = MakeGuid(Montage, Key);
			}
		}
	}

	void AddTransitionWindow(FContentWriter& Writer, UAnimMontage& Montage, float StartTime, float Duration)
	{
		UVA_AnimNotifyState_Tags* Window = Cast<UVA_AnimNotifyState_Tags>(
			UAnimationBlueprintLibrary::AddAnimationNotifyStateEvent(&Montage, NotifyTrackName, StartTime, Duration, UVA_AnimNotifyState_Tags::StaticClass()));
		if (!Window)
		{
			Writer.Fail(FString::Printf(TEXT("%s: could not add the transition window at %.3f s."), *Montage.GetName(), StartTime));
			return;
		}

		Window->Tags.AddTag(VA_ComboSequencerTags::State_TransitionWindow);
		SetNotifyGuid(Montage, *Window, FString::Printf(TEXT("Window%.3f"), StartTime));
	}

	void AddComboEvent(FContentWriter& Writer, UAnimMontage& Montage, float Time, FGameplayTag EventTag)
	{
		UVA_AnimNotify_ComboEvent* EventNotify = Cast<UVA_AnimNotify_ComboEvent>(
			UAnimationBlueprintLibrary::AddAnimationNotifyEvent(&Montage, NotifyTrackName, Time, UVA_AnimNotify_ComboEvent::StaticClass()));
		if (!EventNotify)
		{
			Writer.Fail(FString::Printf(TEXT("%s: could not add the combo event at %.3f s."), *Montage.GetName(), Time));
			return;
		}

		EventNotify->EventTag = EventTag;
		SetNotifyGuid(Montage, *EventNotify, FString::Printf(TEXT("Event%.3f"), Time));
	}

	// One test montage: a window from 30 % to 70 % of the play length and a hit event at 50 %. A TargetLength above 0 trims or slows the source.
	UAnimMontage* CreateTestMontage(FContentWriter& Writer, const TCHAR* AssetName, UAnimSequenceBase& Source, float TargetLength = 0.f)
	{
		const FMontageSection DefaultSection[] = {
			{TEXT("Default"), 0.f, nullptr}
        };
		UAnimMontage* Montage = CreateMontage(Writer, AssetName, Source, TargetLength, DefaultSection);
		if (Montage)
		{
			const float Length = Montage->GetPlayLength();
			AddTransitionWindow(Writer, *Montage, 0.3f * Length, 0.4f * Length);
			AddComboEvent(Writer, *Montage, 0.5f * Length, VA_ComboSequencerTestTags::Event_Hit);
		}
		return Montage;
	}

	FVA_NodeTransitionRule InputRule(UInputAction* Action, bool bInterrupts, bool bRequiresWindow)
	{
		FVA_NodeTransitionRule Rule;
		Rule.InputAction = Action;
		Rule.TriggerEvent = ETriggerEvent::Triggered;
		Rule.bTransitionInterrupts = bInterrupts;
		Rule.bInterruptRequiresTransitionWindow = bRequiresWindow;
		return Rule;
	}

	FVA_NodeTransitionRule EventRule(FGameplayTag EventTag, bool bInterrupts, bool bRequiresWindow)
	{
		FVA_NodeTransitionRule Rule;
		Rule.GameplayEvent = EventTag;
		Rule.bTransitionInterrupts = bInterrupts;
		Rule.bInterruptRequiresTransitionWindow = bRequiresWindow;
		return Rule;
	}

	// No input and no event: the transition is taken when the node ends
	FVA_NodeTransitionRule AutoRule()
	{
		return FVA_NodeTransitionRule();
	}

	// Collects nodes and links, then writes the flattened arrays the graph editor writes
	class FGraphBuilder
	{
	public:
		explicit FGraphBuilder(UVA_GraphAsset& InGraph) : Graph(InGraph) {}

		int32 AddStart() { return AddNode(EVA_GraphNodeType::StartNode, nullptr, 1); }

		int32 AddEnd() { return AddNode(EVA_GraphNodeType::EndNode, CreateNodeInfo<UVA_GraphEndNodeInfo>(TEXT("End")), 0); }

		int32 AddCombo(const TCHAR* NodeName, UAnimMontage* Montage, TArray<FVA_NodeTransitionRule> Rules)
		{
			UVA_GraphNodeInfo* NodeInfo = CreateNodeInfo<UVA_GraphNodeInfo>(NodeName);
			NodeInfo->Montage = Montage;
			for (int32 RuleIndex = 0; RuleIndex < Rules.Num(); ++RuleIndex)
			{
				Rules[RuleIndex].EditorId = MakeGuid(Graph, FString::Printf(TEXT("%s/T%d"), NodeName, RuleIndex));
			}
			NodeInfo->Transitions = MoveTemp(Rules);
			return AddNode(EVA_GraphNodeType::ComboNode, NodeInfo, NodeInfo->Transitions.Num());
		}

		int32 AddTransitionNode(const TCHAR* NodeName)
		{
			return AddNode(EVA_GraphNodeType::TransitionNode, CreateNodeInfo<UVA_GraphTransitionNodeInfo>(NodeName), 1);
		}

		// A transition node that links to another combo asset, at the node with TargetGuid, or without one at the asset's first node. Its output
		// stays unconnected, as the graph editor writes it.
		int32 AddLink(const TCHAR* NodeName, UVA_GraphAsset* TargetGraph, const FGuid& TargetGuid = FGuid())
		{
			UVA_GraphTransitionNodeInfo* NodeInfo = CreateNodeInfo<UVA_GraphTransitionNodeInfo>(NodeName);
			NodeInfo->TransitionType = EVA_TransitionNodeType::NamedNode;
			NodeInfo->TargetGraph = TargetGraph;
			NodeInfo->TargetNodeGuid = TargetGuid;
			const int32 NodeIndex = AddNode(EVA_GraphNodeType::TransitionNode, NodeInfo, 1);
			PendingNodes[NodeIndex].bLink = true;
			return NodeIndex;
		}

		UVA_GraphNodeInfo& GetComboInfo(int32 NodeIndex) { return *CastChecked<UVA_GraphNodeInfo>(PendingNodes[NodeIndex].NodeInfo); }

		// A transition node's link sets its target guid, which is how the editor stores it
		void Link(int32 FromIndex, int32 OutputIndex, int32 ToIndex)
		{
			FPendingNode& From = PendingNodes[FromIndex];
			From.Targets[OutputIndex] = static_cast<int16>(ToIndex);

			if (UVA_GraphTransitionNodeInfo* TransitionInfo = Cast<UVA_GraphTransitionNodeInfo>(From.NodeInfo))
			{
				TransitionInfo->TransitionType = EVA_TransitionNodeType::NamedNode;
				TransitionInfo->TargetNodeGuid = PendingNodes[ToIndex].NodeInfo->NodeGuid;
			}
		}

		void Finish(FContentWriter& Writer)
		{
			Graph.Nodes.Reset(PendingNodes.Num());
			Graph.OutputTargets.Reset();
			for (int32 NodeIndex = 0; NodeIndex < PendingNodes.Num(); ++NodeIndex)
			{
				const FPendingNode& Pending = PendingNodes[NodeIndex];
				if (!Pending.bLink && Pending.Targets.Contains(INDEX_NONE))
				{
					Writer.Fail(FString::Printf(TEXT("%s: node %d has an unlinked output."), *Graph.GetName(), NodeIndex));
				}

				FVA_GraphNode& Node = Graph.Nodes.AddDefaulted_GetRef();
				Node.NodeInfo = Pending.NodeInfo;
				Node.FirstOutput = static_cast<int16>(Graph.OutputTargets.Num());
				Node.NumOutputs = static_cast<uint8>(Pending.Targets.Num());
				Node.NodeType = Pending.NodeType;
				Node.Position = FVector2D(300.0 * NodeIndex, 0.0);
				Graph.OutputTargets.Append(Pending.Targets);
			}

			Graph.StartNodeIndex = 0;
			Graph.RebuildLookups();
		}

	private:
		struct FPendingNode
		{
			EVA_GraphNodeType NodeType = EVA_GraphNodeType::Unknown;
			UVA_GraphNodeInfoBase* NodeInfo = nullptr;
			TArray<int16> Targets;
			bool bLink = false;
		};

		template <typename NodeInfoType> NodeInfoType* CreateNodeInfo(const TCHAR* NodeName)
		{
			NodeInfoType* NodeInfo = NewObject<NodeInfoType>(&Graph, *FString::Printf(TEXT("NodeInfo_%s"), NodeName));
			NodeInfo->NodeName = NodeName;
			NodeInfo->NodeGuid = MakeGuid(Graph, NodeName);
			return NodeInfo;
		}

		int32 AddNode(EVA_GraphNodeType NodeType, UVA_GraphNodeInfoBase* NodeInfo, int32 NumOutputs)
		{
			FPendingNode& Pending = PendingNodes.AddDefaulted_GetRef();
			Pending.NodeType = NodeType;
			Pending.NodeInfo = NodeInfo;
			Pending.Targets.Init(INDEX_NONE, NumOutputs);
			return PendingNodes.Num() - 1;
		}

		UVA_GraphAsset& Graph;
		TArray<FPendingNode> PendingNodes;
	};

	struct FTestInput
	{
		UInputAction* Attack = nullptr;
		UInputAction* Alt = nullptr;
		UInputMappingContext* MappingContext = nullptr;
	};

	struct FTestMontages
	{
		UAnimMontage* A = nullptr;
		UAnimMontage* B = nullptr;
		UAnimMontage* C = nullptr;
		UAnimMontage* Sections = nullptr;
	};

	UVA_GraphAsset* CreateGraph(FContentWriter& Writer, const TCHAR* AssetName, FGameplayTag Tag, UInputAction* ActivationInput,
		UInputMappingContext* MappingContext, int32 Priority = 0)
	{
		UVA_GraphAsset* Graph = Writer.CreateAsset<UVA_GraphAsset>(AssetName);
		if (Graph)
		{
			Graph->ComboName = AssetName;
			Graph->Tag = Tag;
			Graph->Priority = Priority;
			Graph->InputMappingContext = MappingContext;
			Graph->ActivationInput = ActivationInput;
		}
		return Graph;
	}

	void CreateGraphs(FContentWriter& Writer, const FTestInput& Input, const FTestMontages& Montages)
	{
		using namespace VA_ComboSequencerTestTags;

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Basic"), Combo_Basic, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {InputRule(Input.Attack, true, true)});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {InputRule(Input.Attack, true, true)});
			const int32 C = Builder.AddCombo(TEXT("C"), Montages.C, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, C);
			Builder.Link(C, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Event"), Combo_Event, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {EventRule(Event, false, true)});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_EventInterrupt"), Combo_EventInterrupt, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {EventRule(Event_Hit, true, true)});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		// A interrupts at once on Confirm, which no test montage raises, so the server's event check needs the event from test code. The priority
		// makes the activation press start this graph where it is registered.
		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Confirm"), Combo_Confirm, Input.Attack, Input.MappingContext, 10))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {EventRule(Event_Confirm, true, false)});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Auto"), Combo_Auto, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {AutoRule()});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Instant"), Combo_Instant, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), nullptr, {AutoRule()});
			const int32 B = Builder.AddCombo(TEXT("B"), nullptr, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Loop"), Combo_Loop, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), nullptr, {AutoRule()});
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, A);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Hop"), Combo_Hop, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {InputRule(Input.Attack, true, false)});
			const int32 H = Builder.AddTransitionNode(TEXT("H"));
			Builder.AddCombo(TEXT("B"), Montages.B, {});
			const int32 C = Builder.AddCombo(TEXT("C"), Montages.C, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, H);
			Builder.Link(H, 0, C);
			Builder.Link(C, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Air"), Combo_Move, Input.Alt, Input.MappingContext, 10))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.GetComboInfo(A).MovementModeFilter = {MOVE_Falling};
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Ground"), Combo_Move, Input.Alt, Input.MappingContext, 0))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.GetComboInfo(A).MovementModeFilter = {MOVE_Walking};
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Target"), Combo_Target, Input.Attack, Input.MappingContext))
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {AutoRule()});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();

			UVA_GraphNodeInfo& InfoA = Builder.GetComboInfo(A);
			InfoA.bRequiresTarget = true;
			InfoA.TargetSelectionWeights.Strategy = EVA_TargetSelectionStrategy::Weights;
			InfoA.TargetSelectionWeights.MaxTargetDistance = 1500.f;
			InfoA.TargetSelectionWeights.WarpMaxDistance = 400.f;

			UVA_TransitionValidator_TargetDist* TargetDist = NewObject<UVA_TransitionValidator_TargetDist>(&InfoA, TEXT("TargetDist_T0"));
			TargetDist->MaxDistance = 300.f;
			InfoA.Transitions[0].TransitionValidators.Add(TargetDist);

			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Tags"), Combo_Tags, Input.Attack, Input.MappingContext))
		{
			FVA_NodeTransitionRule AllowedRule = AutoRule();
			AllowedRule.OwnerMustHaveTags.AddTag(State_Allowed);

			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {AllowedRule, AutoRule()});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(A, 1, End);
			Builder.Link(B, 0, End);
			Builder.Finish(Writer);
		}

		// Charge levels of one input on A: a tap waits for A's end, the 0.5 s and 1.0 s holds interrupt at the release. A plays two sections,
		// so both levels fit before its blend-out. The priority makes the activation press start this graph where it is registered.
		if (UVA_GraphAsset* Graph = CreateGraph(Writer, TEXT("CG_VA_Charge"), Combo_Charge, Input.Attack, Input.MappingContext, 10))
		{
			FVA_NodeTransitionRule Half = InputRule(Input.Attack, true, false);
			Half.HoldTime = 0.5f;
			Half.ChargeLevelTag = State_ChargeHalf;
			FVA_NodeTransitionRule Full = InputRule(Input.Attack, true, false);
			Full.HoldTime = 1.f;
			Full.ChargeLevelTag = State_ChargeFull;

			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.Sections, {InputRule(Input.Attack, false, false), Half, Full});
			const int32 B = Builder.AddCombo(TEXT("B"), Montages.B, {AutoRule()});
			const int32 C = Builder.AddCombo(TEXT("C"), Montages.C, {AutoRule()});
			const int32 D = Builder.AddCombo(TEXT("D"), Montages.A, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, B);
			Builder.Link(A, 1, C);
			Builder.Link(A, 2, D);
			Builder.Link(B, 0, End);
			Builder.Link(C, 0, End);
			Builder.Link(D, 0, End);
			Builder.Finish(Writer);
		}

		// Links to another graph. CG_VA_LinkTarget has F1, its first node, which an Alt press interrupts into End, and F2, which only CG_VA_Link
		// enters. CG_VA_Link's A links to F1 on an Attack press and to F2 when it ends. The priority makes the activation press start CG_VA_Link
		// where it is registered.
		int32 F2 = INDEX_NONE;
		UVA_GraphAsset* LinkTarget = CreateGraph(Writer, TEXT("CG_VA_LinkTarget"), Combo_LinkTarget, nullptr, Input.MappingContext);
		if (LinkTarget)
		{
			FGraphBuilder Builder(*LinkTarget);
			const int32 Start = Builder.AddStart();
			const int32 F1 = Builder.AddCombo(TEXT("F1"), Montages.B, {InputRule(Input.Alt, true, false)});
			F2 = Builder.AddCombo(TEXT("F2"), Montages.C, {AutoRule()});
			const int32 End = Builder.AddEnd();
			Builder.Link(Start, 0, F1);
			Builder.Link(F1, 0, End);
			Builder.Link(F2, 0, End);
			Builder.Finish(Writer);
		}

		if (UVA_GraphAsset* Graph = LinkTarget ? CreateGraph(Writer, TEXT("CG_VA_Link"), Combo_Link, Input.Attack, Input.MappingContext, 10) : nullptr)
		{
			FGraphBuilder Builder(*Graph);
			const int32 Start = Builder.AddStart();
			const int32 A = Builder.AddCombo(TEXT("A"), Montages.A, {InputRule(Input.Attack, true, false), AutoRule()});
			const int32 L1 = Builder.AddLink(TEXT("L1"), LinkTarget);
			const int32 L2 = Builder.AddLink(TEXT("L2"), LinkTarget, LinkTarget->GetNodeInfo(F2)->NodeGuid);
			Builder.Link(Start, 0, A);
			Builder.Link(A, 0, L1);
			Builder.Link(A, 1, L2);
			Builder.Finish(Writer);
		}
	}
} // namespace VA_ComboTestContentPrivate

UVA_ComboTestContentCommandlet::UVA_ComboTestContentCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UVA_ComboTestContentCommandlet::Main(const FString& Params)
{
	using namespace VA_ComboTestContentPrivate;

	const USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
	UAnimSequenceBase* JumpSource = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jump/MM_Jump.MM_Jump"));
	UAnimSequenceBase* LandSource = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jump/MM_Land.MM_Land"));
	UAnimSequenceBase* IdleSource = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"));
	UAnimSequenceBase* WalkSource =
		LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd"));
	if (!Skeleton || !JumpSource || !LandSource || !IdleSource || !WalkSource)
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("The mannequin skeleton or a source animation is missing."));
		return 1;
	}

	for (const UAnimSequenceBase* Source : {JumpSource, LandSource, IdleSource, WalkSource})
	{
		if (Source->GetSkeleton() != Skeleton)
		{
			UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s uses skeleton %s, not %s."), *Source->GetPathName(), *GetNameSafe(Source->GetSkeleton()),
				SkeletonPath);
			return 1;
		}
	}

	FContentWriter Writer;

	FTestInput Input;
	Input.Attack = CreateInputAction(Writer, TEXT("IA_VA_TestAttack"));
	Input.Alt = CreateInputAction(Writer, TEXT("IA_VA_TestAlt"));
	Input.MappingContext = Writer.CreateAsset<UInputMappingContext>(TEXT("IMC_VA_Test"));
	if (Input.Attack && Input.Alt && Input.MappingContext)
	{
		Input.MappingContext->MapKey(Input.Attack, EKeys::LeftMouseButton);
		Input.MappingContext->MapKey(Input.Attack, EKeys::Gamepad_FaceButton_Bottom);
		Input.MappingContext->MapKey(Input.Attack, EKeys::J);
		Input.MappingContext->MapKey(Input.Alt, EKeys::K);
	}

	FTestMontages Montages;
	Montages.A = CreateTestMontage(Writer, TEXT("AM_VA_Test_A"), *JumpSource);
	Montages.B = CreateTestMontage(Writer, TEXT("AM_VA_Test_B"), *LandSource);
	// MM_Idle is 7.6 s, so C uses its first second to keep combo runs short
	Montages.C = CreateTestMontage(Writer, TEXT("AM_VA_Test_C"), *IdleSource, 1.f);

	// S1 plays into S2, which ends the montage. S3 loops on itself.
	const FMontageSection Sections[] = {
		{TEXT("S1"), 0.f, TEXT("S2")},
        {TEXT("S2"), 1.f,    nullptr},
        {TEXT("S3"), 2.f, TEXT("S3")}
    };
	Montages.Sections = CreateMontage(Writer, TEXT("AM_VA_Test_Sections"), *IdleSource, 3.f, Sections);
	if (UAnimMontage* SectionsMontage = Montages.Sections)
	{
		AddTransitionWindow(Writer, *SectionsMontage, 0.4f, 0.3f);
		AddTransitionWindow(Writer, *SectionsMontage, 1.4f, 0.3f);
		AddTransitionWindow(Writer, *SectionsMontage, 2.4f, 0.3f);
	}

	// The walk moves its root forward, so the input playground's character walks by root motion
	UAnimMontage* RootMotionMontage = CreateTestMontage(Writer, TEXT("AM_VA_Test_RootMotion"), *WalkSource);
	if (RootMotionMontage && !RootMotionMontage->HasRootMotion())
	{
		Writer.Fail(FString::Printf(TEXT("%s has no root motion."), *WalkSource->GetPathName()));
	}

	if (Writer.bFailed || !Input.Attack || !Input.Alt || !Input.MappingContext || !Montages.A || !Montages.B || !Montages.C || !RootMotionMontage)
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("Creating the input or montage assets failed, nothing was saved."));
		return 1;
	}

	CreateGraphs(Writer, Input, Montages);

	if (Writer.bFailed || !Writer.SaveAll(FParse::Param(*Params, TEXT("OnlyMissing"))))
	{
		UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("Generating the test content failed."));
		return 1;
	}

	for (const UObject* Asset : Writer.Assets)
	{
		if (const UVA_GraphAsset* Graph = Cast<UVA_GraphAsset>(Asset))
		{
			UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("%s"), *DescribeGraph(*Graph));
		}
		else if (const UAnimMontage* Montage = Cast<UAnimMontage>(Asset))
		{
			UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("%s"), *DescribeMontage(*Montage));
		}
		else if (const UInputMappingContext* MappingContext = Cast<UInputMappingContext>(Asset))
		{
			UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("%s"), *DescribeMappingContext(*MappingContext));
		}
		else if (const UInputAction* Action = Cast<UInputAction>(Asset))
		{
			UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("%s: %s"), *Action->GetName(),
				*StaticEnum<EInputActionValueType>()->GetNameStringByValue(static_cast<int64>(Action->ValueType)));
		}
	}

	UE_LOG(LogVA_ComboSequencerTests, Display, TEXT("Saved %d assets under %s."), Writer.Assets.Num(), GeneratedPath);
	return 0;
}
