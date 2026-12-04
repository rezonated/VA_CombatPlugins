// Copyright (c) 2026 Vanan Andreas.

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyStates/VA_AnimNotifyState_Tags.h"
#include "CQTest.h"
#include "Graph/VA_GraphAsset.h"
#include "Graph/VA_GraphNodeInfo.h"
#include "Net/VA_ComboStep.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"
#include "UObject/Package.h"
#include "VA_ComboSequencerTags.h"
#include "VA_ComboSequencerTestTags.h"
#include "VA_ComboTestWorld.h"

#if UE_WITH_IRIS
#include "Iris/Serialization/NetBitStreamReader.h"
#include "Iris/Serialization/NetBitStreamWriter.h"
#include "Iris/Serialization/NetSerializationContext.h"
#include "Net/VA_ComboStepDataNetSerializer.h"
#endif

namespace VA_ComboUnitGraphNetTests
{
	using namespace VA_ComboTests;

	constexpr EAutomationTestFlags ComboTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Trigger time of the first TransitionWindow notify state
	float GetWindowStart(const UAnimMontage& Montage)
	{
		for (const FAnimNotifyEvent& Event : Montage.Notifies)
		{
			const UVA_AnimNotifyState_Tags* TagsNotify = Cast<UVA_AnimNotifyState_Tags>(Event.NotifyStateClass);
			if (TagsNotify && TagsNotify->Tags.HasTagExact(VA_ComboSequencerTags::State_TransitionWindow))
			{
				return Event.GetTriggerTime();
			}
		}
		return -1.f;
	}

	TEST_CLASS_WITH_FLAGS(Graph, "VA.ComboSequencer.Unit", ComboTestFlags){
		TEST_METHOD(OutputTargetBounds){const UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
	ASSERT_THAT(IsNotNull(Basic, TEXT("CG_VA_Basic is missing, run the VA_ComboTestContent commandlet")));

	const int32 A = FindNode(*Basic, TEXT("A"));
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Basic->GetOutputTarget(INDEX_NONE, 0), TEXT("invalid node")));
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Basic->GetOutputTarget(Basic->Nodes.Num(), 0), TEXT("node past the end")));
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Basic->GetOutputTarget(A, -1), TEXT("output -1")));
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Basic->GetOutputTarget(A, Basic->Nodes[A].NumOutputs), TEXT("output >= NumOutputs")));
	ASSERT_THAT(AreEqual(FindNode(*Basic, TEXT("B")), Basic->GetOutputTarget(A, 0), TEXT("valid edge")));

	// Node 0 links to node 5, past Nodes. Node 1's only edge is past OutputTargets.
	UVA_GraphAsset* Asset = NewObject<UVA_GraphAsset>(GetTransientPackage());
	Asset->Nodes.SetNum(2);
	Asset->Nodes[0].NodeType = EVA_GraphNodeType::StartNode;
	Asset->Nodes[0].FirstOutput = 0;
	Asset->Nodes[0].NumOutputs = 1;
	Asset->Nodes[1].NodeType = EVA_GraphNodeType::ComboNode;
	Asset->Nodes[1].FirstOutput = 1;
	Asset->Nodes[1].NumOutputs = 1;
	Asset->OutputTargets = {5};
	Asset->RebuildLookups();
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Asset->GetOutputTarget(0, 0), TEXT("target beyond Nodes")));
	ASSERT_THAT(AreEqual(int32(INDEX_NONE), Asset->GetOutputTarget(1, 0), TEXT("edge beyond OutputTargets")));
} // namespace VA_ComboUnitGraphNetTests

TEST_METHOD(GuidLookup)
{
	const UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
	ASSERT_THAT(IsNotNull(Basic));

	// A new asset has no guid lookup until RebuildLookups, so FindNodeIndexByGuid scans the node infos
	UVA_GraphAsset* Asset = NewObject<UVA_GraphAsset>(GetTransientPackage());
	Asset->Nodes = Basic->Nodes;
	Asset->OutputTargets = Basic->OutputTargets;
	Asset->StartNodeIndex = Basic->StartNodeIndex;

	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const TCHAR* PassName = Pass == 0 ? TEXT("fallback scan") : TEXT("after RebuildLookups");
		for (int32 NodeIndex = 0; NodeIndex < Asset->Nodes.Num(); ++NodeIndex)
		{
			if (const UVA_GraphNodeInfoBase* NodeInfo = Asset->Nodes[NodeIndex].NodeInfo)
			{
				ASSERT_THAT(AreEqual(NodeIndex, Asset->FindNodeIndexByGuid(NodeInfo->NodeGuid), PassName));
			}
		}
		ASSERT_THAT(AreEqual(int32(INDEX_NONE), Asset->FindNodeIndexByGuid(FGuid()), PassName));
		ASSERT_THAT(AreEqual(int32(INDEX_NONE), Asset->FindNodeIndexByGuid(FGuid::NewGuid()), PassName));
		Asset->RebuildLookups();
	}
}

TEST_METHOD(TimingCache)
{
	UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
	const UVA_GraphAsset* Hop = LoadGraph(TEXT("CG_VA_Hop"));
	const UVA_GraphAsset* Instant = LoadGraph(TEXT("CG_VA_Instant"));
	ASSERT_THAT(IsTrue(Basic && Hop && Instant));

	const int32 A = FindNode(*Basic, TEXT("A"));
	const int32 C = FindNode(*Basic, TEXT("C"));
	UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(A));
	const UVA_GraphNodeInfo* InfoC = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(C));
	ASSERT_THAT(IsTrue(InfoA && InfoA->Montage && InfoC && InfoC->Montage));

	const float RateA = UVA_GraphAsset::GetNodePlayRate(*InfoA);
	ASSERT_THAT(IsNear(GetWindowStart(*InfoA->Montage) / RateA, Basic->GetEarliestTransitionTime(A, 0), 1e-3f, TEXT("A.T0 is A's window start")));

	const UAnimMontage& MontageC = *InfoC->Montage;
	const float TriggerTime = MontageC.BlendOutTriggerTime >= 0.f ? MontageC.BlendOutTriggerTime : MontageC.GetDefaultBlendOutTime();
	ASSERT_THAT(IsNear(MontageC.GetPlayLength() / UVA_GraphAsset::GetNodePlayRate(*InfoC) - TriggerTime, Basic->GetEarliestTransitionTime(C, 0), 1e-3f,
		TEXT("C.T0 is C's blend-out start")));

	ASSERT_THAT(IsTrue(Hop->GetEarliestTransitionTime(FindNode(*Hop, TEXT("A")), 0) == 0.f, TEXT("interrupt without a window")));
	ASSERT_THAT(IsTrue(Instant->GetEarliestTransitionTime(FindNode(*Instant, TEXT("A")), 0) == 0.f, TEXT("node without a montage")));

	// Moves the window of a montage copy, so the shared generated montage stays unchanged
	UAnimMontage* MovedMontage = DuplicateObject(InfoA->Montage.Get(), GetTransientPackage());
	InfoA->Montage = MovedMontage;
	Basic->RebuildLookups();
	const float Before = Basic->GetEarliestTransitionTime(A, 0);
	bool bMoved = false;
	for (FAnimNotifyEvent& Event : MovedMontage->Notifies)
	{
		if (Cast<UVA_AnimNotifyState_Tags>(Event.NotifyStateClass))
		{
			Event.Link(MovedMontage, Event.GetTime() + 0.1f);
			bMoved = true;
		}
	}
	ASSERT_THAT(IsTrue(bMoved));
	MovedMontage->RefreshCacheData();
	Basic->RebuildLookups();
	ASSERT_THAT(IsNear(Before + 0.1f / RateA, Basic->GetEarliestTransitionTime(A, 0), 1e-3f, TEXT("the cache follows the moved notify")));
}

// A window rule whose montage has no TransitionWindow notify never interrupts, so the runtime takes it when the node ends
TEST_METHOD(WindowRuleWithoutWindow)
{
	UVA_GraphAsset* Basic = CopyGraph(TEXT("CG_VA_Basic"));
	ASSERT_THAT(IsNotNull(Basic));
	const int32 A = FindNode(*Basic, TEXT("A"));
	UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(A));
	ASSERT_THAT(IsTrue(InfoA && InfoA->Montage && InfoA->Transitions.Num() > 0));
	const FVA_NodeTransitionRule& WindowRule = InfoA->Transitions[0];
	ASSERT_THAT(IsTrue(WindowRule.bTransitionInterrupts && WindowRule.bInterruptRequiresTransitionWindow, TEXT("A's first rule waits for a window")));

	UAnimMontage* NoWindow = DuplicateObject(InfoA->Montage.Get(), GetTransientPackage());
	NoWindow->Notifies.Reset();
	NoWindow->RefreshCacheData();
	InfoA->Montage = NoWindow;
	Basic->RebuildLookups();

	const float RateA = UVA_GraphAsset::GetNodePlayRate(*InfoA);
	const float BlendOut = UVA_GraphAsset::GetBlendOutStartTime(NoWindow, RateA);
	ASSERT_THAT(IsTrue(BlendOut > 0.f));
	ASSERT_THAT(IsNear(BlendOut, UVA_GraphAsset::ComputeEarliestTransitionTime(NoWindow, WindowRule, RateA), 1e-4f, TEXT("the blend-out start")));
	ASSERT_THAT(IsNear(BlendOut, Basic->GetEarliestTransitionTime(A, 0), 1e-4f, TEXT("the cache gives the same")));
}

// A rule taken only on its event cannot leave before the notify that raises it. A rule with an input as well can be taken by the press.
TEST_METHOD(EventNotifyTime)
{
	using namespace VA_ComboSequencerTestTags;

	const UVA_GraphAsset* Basic = LoadGraph(TEXT("CG_VA_Basic"));
	const UVA_GraphAsset* EventInterrupt = LoadGraph(TEXT("CG_VA_EventInterrupt"));
	const UAnimMontage* MontageA = LoadMontage(TEXT("AM_VA_Test_A"));
	ASSERT_THAT(IsTrue(Basic && EventInterrupt && MontageA));

	// AM_VA_Test_A raises Hit at half its length, inside its window
	constexpr float Rate = 2.f;
	const float HitTime = 0.5f * MontageA->GetPlayLength();
	const float WindowStart = GetWindowStart(*MontageA);
	ASSERT_THAT(IsTrue(WindowStart > 0.f && WindowStart < HitTime));
	ASSERT_THAT(IsNear(HitTime / Rate, UVA_GraphAsset::GetEventNotifyTime(MontageA, Event_Hit, Rate), 1e-3f, TEXT("the combo event notify")));
	ASSERT_THAT(IsNear(HitTime / Rate, UVA_GraphAsset::GetEventNotifyTime(MontageA, Event, Rate), 1e-3f, TEXT("a child tag raises its parent")));
	ASSERT_THAT(IsTrue(UVA_GraphAsset::GetEventNotifyTime(MontageA, Event_Confirm, Rate) < 0.f, TEXT("no notify raises Confirm")));
	ASSERT_THAT(IsNear(WindowStart / Rate, UVA_GraphAsset::GetEventNotifyTime(MontageA, VA_ComboSequencerTags::State_TransitionWindow, Rate), 1e-3f,
		TEXT("a tags notify state raises its tag")));
	ASSERT_THAT(IsNear((HitTime - 0.1f) / Rate, UVA_GraphAsset::GetEventNotifyTime(MontageA, Event_Hit, Rate, 0.1f), 1e-3f, TEXT("from a start position")));
	ASSERT_THAT(IsTrue(UVA_GraphAsset::GetEventNotifyTime(MontageA, Event_Hit, Rate, HitTime + 0.05f) < 0.f, TEXT("a start past the notify")));

	FVA_NodeTransitionRule Rule;
	Rule.GameplayEvent = Event_Hit;
	Rule.bTransitionInterrupts = true;
	ASSERT_THAT(IsNear(HitTime / Rate, UVA_GraphAsset::ComputeEarliestTransitionTime(MontageA, Rule, Rate), 1e-3f, TEXT("an interrupt waits for its event")));
	Rule.bInterruptRequiresTransitionWindow = true;
	ASSERT_THAT(IsNear(HitTime / Rate, UVA_GraphAsset::ComputeEarliestTransitionTime(MontageA, Rule, Rate), 1e-3f, TEXT("an event after the window opens")));
	Rule.GameplayEvent = Event_Confirm;
	ASSERT_THAT(IsNear(WindowStart / Rate, UVA_GraphAsset::ComputeEarliestTransitionTime(MontageA, Rule, Rate), 1e-3f, TEXT("an event no notify raises")));

	const UVA_GraphNodeInfo* BasicA = Cast<UVA_GraphNodeInfo>(Basic->GetNodeInfo(FindNode(*Basic, TEXT("A"))));
	ASSERT_THAT(IsTrue(BasicA && BasicA->Transitions.Num() > 0 && BasicA->Transitions[0].InputAction));
	FVA_NodeTransitionRule PressOrEvent = BasicA->Transitions[0];
	PressOrEvent.GameplayEvent = Event_Hit;
	ASSERT_THAT(IsNear(WindowStart / Rate, UVA_GraphAsset::ComputeEarliestTransitionTime(MontageA, PressOrEvent, Rate), 1e-3f, TEXT("a rule with an input")));

	const int32 A = FindNode(*EventInterrupt, TEXT("A"));
	const UVA_GraphNodeInfo* InfoA = Cast<UVA_GraphNodeInfo>(EventInterrupt->GetNodeInfo(A));
	ASSERT_THAT(IsTrue(InfoA && InfoA->Montage == MontageA));
	ASSERT_THAT(IsNear(HitTime / UVA_GraphAsset::GetNodePlayRate(*InfoA), EventInterrupt->GetEarliestTransitionTime(A, 0), 1e-3f, TEXT("the cache")));
}

// A rule's StartSection names a montage time. A played position follows the section chain from a start position and ends where the chain ends.
TEST_METHOD(SectionPositions)
{
	const UAnimMontage* Sections = LoadMontage(TEXT("AM_VA_Test_Sections"));
	ASSERT_THAT(IsNotNull(Sections));

	ASSERT_THAT(IsNear(1.f, UVA_GraphAsset::GetSectionStartTime(Sections, FName(TEXT("S2"))), 1e-4f));
	ASSERT_THAT(IsNear(2.f, UVA_GraphAsset::GetSectionStartTime(Sections, FName(TEXT("S3"))), 1e-4f));
	ASSERT_THAT(
		IsTrue(UVA_GraphAsset::GetSectionStartTime(Sections, NAME_None) == 0.f && UVA_GraphAsset::GetSectionStartTime(Sections, FName(TEXT("Missing"))) == 0.f
				   && UVA_GraphAsset::GetSectionStartTime(nullptr, FName(TEXT("S2"))) == 0.f,
			TEXT("no section, a section the montage does not have and no montage start at 0")));

	// S1 plays into S2, which ends the montage. S3 loops on itself, and the chain counts one pass.
	ASSERT_THAT(IsNear(0.5f, UVA_GraphAsset::GetPlayedPosition(*Sections, 0.f, 0.5f), 1e-4f));
	ASSERT_THAT(IsNear(1.5f, UVA_GraphAsset::GetPlayedPosition(*Sections, 0.f, 1.5f), 1e-4f, TEXT("S1 runs into S2")));
	ASSERT_THAT(IsNear(1.25f, UVA_GraphAsset::GetPlayedPosition(*Sections, 1.f, 0.25f), 1e-4f, TEXT("from S2")));
	ASSERT_THAT(IsNear(2.5f, UVA_GraphAsset::GetPlayedPosition(*Sections, 2.f, 0.5f), 1e-4f, TEXT("in S3")));
	ASSERT_THAT(IsTrue(UVA_GraphAsset::GetPlayedPosition(*Sections, 0.f, 2.f) < 0.f, TEXT("the chain from S1 ends after S2")));
	ASSERT_THAT(IsTrue(UVA_GraphAsset::GetPlayedPosition(*Sections, 1.f, 1.f) < 0.f, TEXT("the chain from S2 ends a second later")));
}
}
;

struct FStepRow
{
	int16 PreviousNodeIndex;
	int16 CurrentNodeIndex;
	int8 TransitionIndex;
	uint8 StepId;
	bool bWarp;
	FVector WarpLocation;
	uint16 WarpYaw;

	// FVA_ComboInputState's bits: camera direction in bits 0 to 2, target direction in bits 3 to 5
	uint8 Directions;
	uint8 HeldModifiers;
};

// Row 1 carries camera Back (2) and target Left (3 << 3), row 2 the highest valid values
const FStepRow StepRows[] = {
	{-1, 0, -1, 0, false, FVector::ZeroVector, 0, 0, 0},
	{0, 31, 7, 255, true, FVector(1000.4, -2000.6, 50.0), 12345, 2 | (3 << 3), 0x81},
	{32766, 32, 127, 1, true, FVector(-500000.0, 500000.0, 0.0), 0, 4 | (4 << 3), 0xFF},
};

FVA_ComboStepData MakeData(const FStepRow& Row)
{
	FVA_ComboStepData Data;
	Data.PreviousNodeIndex = Row.PreviousNodeIndex;
	Data.CurrentNodeIndex = Row.CurrentNodeIndex;
	Data.TransitionIndex = Row.TransitionIndex;
	Data.StepId = Row.StepId;
	Data.Flags = Row.bWarp ? FVA_ComboStepData::Flag_HasWarp : 0;
	Data.WarpLocation = Row.bWarp ? Row.WarpLocation : FVector::ZeroVector;
	Data.WarpYaw = Row.bWarp ? Row.WarpYaw : 0;
	Data.Input.Directions = Row.Directions;
	Data.Input.HeldModifiers = Row.HeldModifiers;
	return Data;
}

// Equality after the whole-number rounding of the warp location
bool MatchesRow(const FVA_ComboStepData& Data, const FStepRow& Row)
{
	const FVector ExpectedLocation =
		Row.bWarp ? FVector(FMath::RoundToDouble(Row.WarpLocation.X), FMath::RoundToDouble(Row.WarpLocation.Y), FMath::RoundToDouble(Row.WarpLocation.Z))
				  : FVector::ZeroVector;
	return Data.PreviousNodeIndex == Row.PreviousNodeIndex && Data.CurrentNodeIndex == Row.CurrentNodeIndex && Data.TransitionIndex == Row.TransitionIndex
		&& Data.StepId == Row.StepId && Data.HasWarp() == Row.bWarp && Data.WarpYaw == (Row.bWarp ? Row.WarpYaw : 0)
		&& Data.WarpLocation.Equals(ExpectedLocation, 1e-3) && Data.Input.Directions == Row.Directions && Data.Input.HeldModifiers == Row.HeldModifiers;
}

FString DescribeData(const FVA_ComboStepData& Data)
{
	return FString::Printf(TEXT("prev %d current %d transition %d step %u flags %u yaw %u warp %s directions %u modifiers %u"), Data.PreviousNodeIndex,
		Data.CurrentNodeIndex, Data.TransitionIndex, Data.StepId, Data.Flags, Data.WarpYaw, *Data.WarpLocation.ToString(), Data.Input.Directions,
		Data.Input.HeldModifiers);
}

#if UE_WITH_IRIS
struct FQuantizedStep
{
	alignas(16) uint8 Bytes[128] = {};
};

const UE::Net::FNetSerializer& GetStepSerializer()
{
	return UE_NET_GET_SERIALIZER(UE::Net::FVA_ComboStepDataNetSerializer);
}

void Quantize(const FVA_ComboStepData& Data, FQuantizedStep& OutQuantized)
{
	using namespace UE::Net;
	const FNetSerializer& Serializer = GetStepSerializer();
	FNetSerializationContext Context;
	FNetQuantizeArgs Args = {};
	Args.NetSerializerConfig = Serializer.DefaultConfig;
	Args.Source = NetSerializerValuePointer(&Data);
	Args.Target = NetSerializerValuePointer(&OutQuantized.Bytes[0]);
	Serializer.Quantize(Context, Args);
}
#endif

TEST_CLASS_WITH_FLAGS(Net, "VA.ComboSequencer.Unit", ComboTestFlags){
	TEST_METHOD(LegacyRoundTrip){for (int32 RowIndex = 0; RowIndex < UE_ARRAY_COUNT(StepRows); ++RowIndex){const FStepRow& Row = StepRows[RowIndex];
FVA_ComboStepData Source = MakeData(Row);

FBitWriter Writer(0, true);
bool bWriteSuccess = false;
Source.NetSerialize(Writer, nullptr, bWriteSuccess);
ASSERT_THAT(IsTrue(bWriteSuccess && !Writer.IsError(), FString::Printf(TEXT("row %d writes"), RowIndex)));

const int64 NumBits = Writer.GetNumBits();
// Without input the directions and modifiers cost one bit each, with input 1 + 6 and 1 + 8
if (RowIndex == 0)
{
	ASSERT_THAT(IsTrue(NumBits <= 26 + 2, FString::Printf(TEXT("row 0 uses %lld bits"), NumBits)));
}
else if (RowIndex == 1)
{
	ASSERT_THAT(IsTrue(NumBits <= 26 + 16 + 3 * 21 + 7 + 9, FString::Printf(TEXT("row 1 uses %lld bits"), NumBits)));
}

FBitReader Reader(Writer.GetData(), NumBits);
FVA_ComboStepData Read;
bool bReadSuccess = false;
Read.NetSerialize(Reader, nullptr, bReadSuccess);
ASSERT_THAT(IsTrue(bReadSuccess && !Reader.IsError(), FString::Printf(TEXT("row %d reads"), RowIndex)));
ASSERT_THAT(IsTrue(MatchesRow(Read, Row), FString::Printf(TEXT("row %d round trip: %s"), RowIndex, *DescribeData(Read))));
}
}

TEST_METHOD(LegacyRejectsBadTransition)
{
	// The same layout NetSerialize writes: packed previous, current and transition values, step id, warp flag, no directions, no modifiers
	FBitWriter Writer(0, true);
	const auto WritePacked = [&Writer](uint32 Value, uint32 SmallBits, uint32 LargeBits)
	{
		uint8 bSmall = Value < (1U << SmallBits) ? 1 : 0;
		Writer.SerializeBits(&bSmall, 1);
		Writer.SerializeBits(&Value, bSmall ? SmallBits : LargeBits);
	};
	WritePacked(1, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
	WritePacked(2, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
	WritePacked(200, FVA_ComboStepData::SmallTransitionIndexBits, FVA_ComboStepData::LargeTransitionIndexBits);
	uint8 StepId = 3;
	Writer.SerializeBits(&StepId, 8);
	uint8 bNone = 0;
	Writer.SerializeBits(&bNone, 1);
	Writer.SerializeBits(&bNone, 1);
	Writer.SerializeBits(&bNone, 1);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FVA_ComboStepData Read;
	bool bSuccess = true;
	Read.NetSerialize(Reader, nullptr, bSuccess);
	ASSERT_THAT(IsFalse(bSuccess, TEXT("a transition value of 200 is rejected")));
}

#if UE_WITH_IRIS
TEST_METHOD(IrisRoundTrip)
{
	using namespace UE::Net;
	const FNetSerializer& Serializer = GetStepSerializer();
	ASSERT_THAT(IsTrue(Serializer.QuantizedTypeSize <= sizeof(FQuantizedStep::Bytes)));

	for (int32 RowIndex = 0; RowIndex < UE_ARRAY_COUNT(StepRows); ++RowIndex)
	{
		const FStepRow& Row = StepRows[RowIndex];
		const FVA_ComboStepData Source = MakeData(Row);
		FQuantizedStep Quantized;
		Quantize(Source, Quantized);

		uint8 Buffer[256] = {};
		FNetBitStreamWriter Writer;
		Writer.InitBytes(Buffer, sizeof(Buffer));
		FNetSerializationContext WriteContext(&Writer);
		FNetSerializeArgs SerializeArgs = {};
		SerializeArgs.NetSerializerConfig = Serializer.DefaultConfig;
		SerializeArgs.Source = NetSerializerValuePointer(&Quantized.Bytes[0]);
		Serializer.Serialize(WriteContext, SerializeArgs);
		Writer.CommitWrites();
		ASSERT_THAT(IsFalse(WriteContext.HasErrorOrOverflow(), FString::Printf(TEXT("row %d serializes"), RowIndex)));

		FNetBitStreamReader Reader;
		Reader.InitBits(Buffer, Writer.GetPosBits());
		FNetSerializationContext ReadContext(&Reader);
		FQuantizedStep ReadQuantized;
		FNetDeserializeArgs DeserializeArgs = {};
		DeserializeArgs.NetSerializerConfig = Serializer.DefaultConfig;
		DeserializeArgs.Target = NetSerializerValuePointer(&ReadQuantized.Bytes[0]);
		Serializer.Deserialize(ReadContext, DeserializeArgs);
		ASSERT_THAT(IsFalse(ReadContext.HasErrorOrOverflow(), FString::Printf(TEXT("row %d deserializes"), RowIndex)));

		FVA_ComboStepData Read;
		FNetSerializationContext Context;
		FNetDequantizeArgs DequantizeArgs = {};
		DequantizeArgs.NetSerializerConfig = Serializer.DefaultConfig;
		DequantizeArgs.Source = NetSerializerValuePointer(&ReadQuantized.Bytes[0]);
		DequantizeArgs.Target = NetSerializerValuePointer(&Read);
		Serializer.Dequantize(Context, DequantizeArgs);
		ASSERT_THAT(IsTrue(MatchesRow(Read, Row), FString::Printf(TEXT("row %d round trip: %s"), RowIndex, *DescribeData(Read))));

		// IsEqual on the quantized and on the source path, against the same row and the next row
		const FStepRow& OtherRow = StepRows[(RowIndex + 1) % UE_ARRAY_COUNT(StepRows)];
		const FVA_ComboStepData SameSource = MakeData(Row);
		const FVA_ComboStepData OtherSource = MakeData(OtherRow);
		FQuantizedStep SameQuantized;
		FQuantizedStep OtherQuantized;
		Quantize(SameSource, SameQuantized);
		Quantize(OtherSource, OtherQuantized);

		FNetIsEqualArgs EqualArgs = {};
		EqualArgs.NetSerializerConfig = Serializer.DefaultConfig;
		EqualArgs.bStateIsQuantized = true;
		EqualArgs.Source0 = NetSerializerValuePointer(&Quantized.Bytes[0]);
		EqualArgs.Source1 = NetSerializerValuePointer(&SameQuantized.Bytes[0]);
		ASSERT_THAT(IsTrue(Serializer.IsEqual(Context, EqualArgs), FString::Printf(TEXT("row %d quantized equals itself"), RowIndex)));
		EqualArgs.Source1 = NetSerializerValuePointer(&OtherQuantized.Bytes[0]);
		ASSERT_THAT(IsFalse(Serializer.IsEqual(Context, EqualArgs), FString::Printf(TEXT("row %d quantized differs from the next row"), RowIndex)));

		EqualArgs.bStateIsQuantized = false;
		EqualArgs.Source0 = NetSerializerValuePointer(&Source);
		EqualArgs.Source1 = NetSerializerValuePointer(&SameSource);
		ASSERT_THAT(IsTrue(Serializer.IsEqual(Context, EqualArgs), FString::Printf(TEXT("row %d source equals itself"), RowIndex)));
		EqualArgs.Source1 = NetSerializerValuePointer(&OtherSource);
		ASSERT_THAT(IsFalse(Serializer.IsEqual(Context, EqualArgs), FString::Printf(TEXT("row %d source differs from the next row"), RowIndex)));
	}
}

TEST_METHOD(IrisValidate)
{
	using namespace UE::Net;
	const FNetSerializer& Serializer = GetStepSerializer();
	FNetSerializationContext Context;
	FNetValidateArgs Args = {};
	Args.NetSerializerConfig = Serializer.DefaultConfig;

	FVA_ComboStepData BadPrevious = MakeData(StepRows[0]);
	BadPrevious.PreviousNodeIndex = -2;
	Args.Source = NetSerializerValuePointer(&BadPrevious);
	ASSERT_THAT(IsFalse(Serializer.Validate(Context, Args), TEXT("previous node -2")));

	FVA_ComboStepData UnknownFlag = MakeData(StepRows[0]);
	UnknownFlag.Flags = 1 << 1;
	Args.Source = NetSerializerValuePointer(&UnknownFlag);
	ASSERT_THAT(IsFalse(Serializer.Validate(Context, Args), TEXT("unknown flag bit")));

	FVA_ComboStepData NaNWarp = MakeData(StepRows[1]);
	NaNWarp.WarpLocation.X = std::numeric_limits<double>::quiet_NaN();
	Args.Source = NetSerializerValuePointer(&NaNWarp);
	ASSERT_THAT(IsFalse(Serializer.Validate(Context, Args), TEXT("NaN warp with the warp flag")));

	// Direction values above Right, in either space, and bits above the two spaces
	for (const uint8 Directions : {uint8(5), uint8(7 << 3), uint8(1 << 6)})
	{
		FVA_ComboStepData BadDirections = MakeData(StepRows[0]);
		BadDirections.Input.Directions = Directions;
		Args.Source = NetSerializerValuePointer(&BadDirections);
		ASSERT_THAT(IsFalse(Serializer.Validate(Context, Args), FString::Printf(TEXT("directions %u"), Directions)));
	}

	for (int32 RowIndex = 0; RowIndex < UE_ARRAY_COUNT(StepRows); ++RowIndex)
	{
		const FVA_ComboStepData Data = MakeData(StepRows[RowIndex]);
		Args.Source = NetSerializerValuePointer(&Data);
		ASSERT_THAT(IsTrue(Serializer.Validate(Context, Args), FString::Printf(TEXT("row %d is valid"), RowIndex)));
	}
}

TEST_METHOD(IrisRejectsBadTransition)
{
	using namespace UE::Net;
	uint8 Buffer[64] = {};
	FNetBitStreamWriter Writer;
	Writer.InitBytes(Buffer, sizeof(Buffer));
	const auto WritePacked = [&Writer](uint32 Value, uint32 SmallBits, uint32 LargeBits)
	{
		const bool bSmall = Value < (1U << SmallBits);
		Writer.WriteBool(bSmall);
		Writer.WriteBits(Value, bSmall ? SmallBits : LargeBits);
	};
	WritePacked(1, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
	WritePacked(2, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
	WritePacked(200, FVA_ComboStepData::SmallTransitionIndexBits, FVA_ComboStepData::LargeTransitionIndexBits);
	Writer.WriteBits(3U, 8U);
	Writer.WriteBool(false);
	Writer.WriteBool(false);
	Writer.WriteBool(false);
	Writer.CommitWrites();

	FNetBitStreamReader Reader;
	Reader.InitBits(Buffer, Writer.GetPosBits());
	FNetSerializationContext Context(&Reader);
	FQuantizedStep Quantized;
	FNetDeserializeArgs Args = {};
	Args.NetSerializerConfig = GetStepSerializer().DefaultConfig;
	Args.Target = NetSerializerValuePointer(&Quantized.Bytes[0]);
	GetStepSerializer().Deserialize(Context, Args);
	ASSERT_THAT(IsTrue(Context.HasError(), TEXT("a transition value of 200 sets a context error")));
}
#endif
}
;
} // namespace VA_ComboUnitGraphNetTests
