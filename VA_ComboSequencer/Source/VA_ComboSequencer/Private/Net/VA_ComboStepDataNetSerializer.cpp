// Copyright (c) 2026 Vanan Andreas.

#include "Net/VA_ComboStepDataNetSerializer.h"

#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"
#include "Iris/Serialization/NetBitStreamReader.h"
#include "Iris/Serialization/NetBitStreamWriter.h"
#include "Iris/Serialization/NetErrorContext.h"
#include "Iris/Serialization/NetSerializationContext.h"
#include "Iris/Serialization/NetSerializerDelegates.h"
#include "Iris/Serialization/PackedVectorNetSerializers.h"
#include "Net/VA_ComboStep.h"
#include "VA_ComboSequencerLog.h"

namespace UE::Net
{
	struct FVA_ComboStepDataNetSerializer
	{
		static constexpr uint32 Version = 0;

		struct FQuantizedType
		{
			uint64 WarpLocation[4];
			uint16 PreviousNodeValue;
			uint16 CurrentNodeValue;
			uint16 WarpYaw;
			uint8 TransitionValue;
			uint8 StepId;
			uint8 Flags;
			uint8 InputDirections;
			uint8 HeldModifiers;
			uint8 Padding[5];
		};

		typedef FVA_ComboStepData SourceType;
		typedef FQuantizedType QuantizedType;
		typedef FVA_ComboStepDataNetSerializerConfig ConfigType;

		inline static const ConfigType DefaultConfig;

		static void Serialize(FNetSerializationContext& Context, const FNetSerializeArgs& Args);
		static void Deserialize(FNetSerializationContext& Context, const FNetDeserializeArgs& Args);

		static void Quantize(FNetSerializationContext& Context, const FNetQuantizeArgs& Args);
		static void Dequantize(FNetSerializationContext& Context, const FNetDequantizeArgs& Args);

		static bool IsEqual(FNetSerializationContext& Context, const FNetIsEqualArgs& Args);
		static bool Validate(FNetSerializationContext& Context, const FNetValidateArgs& Args);

	private:
		inline static const FVectorNetQuantizeNetSerializerConfig VectorSerializerConfig;

		static void WritePacked(FNetBitStreamWriter& Writer, uint32 Value, uint32 SmallBits, uint32 LargeBits);
		static uint32 ReadPacked(FNetBitStreamReader& Reader, uint32 SmallBits, uint32 LargeBits);

		class FNetSerializerRegistryDelegates final : private UE::Net::FNetSerializerRegistryDelegates
		{
		public:
			virtual ~FNetSerializerRegistryDelegates();

		private:
			virtual void OnPreFreezeNetSerializerRegistry() override;
		};

		inline static FVA_ComboStepDataNetSerializer::FNetSerializerRegistryDelegates NetSerializerRegistryDelegates;
	};

	UE_NET_IMPLEMENT_SERIALIZER(FVA_ComboStepDataNetSerializer);

	void FVA_ComboStepDataNetSerializer::WritePacked(FNetBitStreamWriter& Writer, uint32 Value, uint32 SmallBits, uint32 LargeBits)
	{
		const bool bSmall = Value < (1U << SmallBits);
		Writer.WriteBool(bSmall);
		Writer.WriteBits(Value, bSmall ? SmallBits : LargeBits);
	}

	uint32 FVA_ComboStepDataNetSerializer::ReadPacked(FNetBitStreamReader& Reader, uint32 SmallBits, uint32 LargeBits)
	{
		const bool bSmall = Reader.ReadBool();
		return Reader.ReadBits(bSmall ? SmallBits : LargeBits);
	}

	void FVA_ComboStepDataNetSerializer::Serialize(FNetSerializationContext& Context, const FNetSerializeArgs& Args)
	{
		const QuantizedType& Value = *reinterpret_cast<const QuantizedType*>(Args.Source);
		FNetBitStreamWriter* Writer = Context.GetBitStreamWriter();

		WritePacked(*Writer, Value.PreviousNodeValue, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
		WritePacked(*Writer, Value.CurrentNodeValue, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits);
		WritePacked(*Writer, Value.TransitionValue, FVA_ComboStepData::SmallTransitionIndexBits, FVA_ComboStepData::LargeTransitionIndexBits);
		Writer->WriteBits(Value.StepId, 8U);

		if (Writer->WriteBool((Value.Flags & FVA_ComboStepData::Flag_HasWarp) != 0))
		{
			Writer->WriteBits(Value.WarpYaw, 16U);

			FNetSerializeArgs MemberArgs = Args;
			MemberArgs.NetSerializerConfig = NetSerializerConfigParam(&VectorSerializerConfig);
			MemberArgs.Source = NetSerializerValuePointer(&Value.WarpLocation[0]);
			UE_NET_GET_SERIALIZER(FVectorNetQuantizeNetSerializer).Serialize(Context, MemberArgs);
		}

		if (Writer->WriteBool(Value.InputDirections != 0))
		{
			Writer->WriteBits(Value.InputDirections, 2 * FVA_ComboInputState::DirectionBits);
		}
		if (Writer->WriteBool(Value.HeldModifiers != 0))
		{
			Writer->WriteBits(Value.HeldModifiers, 8U);
		}
	}

	void FVA_ComboStepDataNetSerializer::Deserialize(FNetSerializationContext& Context, const FNetDeserializeArgs& Args)
	{
		FNetBitStreamReader* Reader = Context.GetBitStreamReader();

		QuantizedType TempValue = {};
		TempValue.PreviousNodeValue = static_cast<uint16>(ReadPacked(*Reader, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits));
		TempValue.CurrentNodeValue = static_cast<uint16>(ReadPacked(*Reader, FVA_ComboStepData::SmallNodeIndexBits, FVA_ComboStepData::LargeNodeIndexBits));

		const uint32 TransitionValue = ReadPacked(*Reader, FVA_ComboStepData::SmallTransitionIndexBits, FVA_ComboStepData::LargeTransitionIndexBits);
		if (TransitionValue > static_cast<uint32>(FVA_ComboStepData::MaxTransitionIndex + 1))
		{
			Context.SetError(GNetError_InvalidValue);
			return;
		}
		TempValue.TransitionValue = static_cast<uint8>(TransitionValue);
		TempValue.StepId = static_cast<uint8>(Reader->ReadBits(8U));

		if (Reader->ReadBool())
		{
			TempValue.Flags = FVA_ComboStepData::Flag_HasWarp;
			TempValue.WarpYaw = static_cast<uint16>(Reader->ReadBits(16U));

			FNetDeserializeArgs MemberArgs = Args;
			MemberArgs.NetSerializerConfig = NetSerializerConfigParam(&VectorSerializerConfig);
			MemberArgs.Target = NetSerializerValuePointer(&TempValue.WarpLocation[0]);
			UE_NET_GET_SERIALIZER(FVectorNetQuantizeNetSerializer).Deserialize(Context, MemberArgs);
		}

		if (Reader->ReadBool())
		{
			TempValue.InputDirections = static_cast<uint8>(Reader->ReadBits(2 * FVA_ComboInputState::DirectionBits));
		}
		if (Reader->ReadBool())
		{
			TempValue.HeldModifiers = static_cast<uint8>(Reader->ReadBits(8U));
		}

		QuantizedType& Target = *reinterpret_cast<QuantizedType*>(Args.Target);
		Target = TempValue;
	}

	void FVA_ComboStepDataNetSerializer::Quantize(FNetSerializationContext& Context, const FNetQuantizeArgs& Args)
	{
		const SourceType& Source = *reinterpret_cast<const SourceType*>(Args.Source);

		QuantizedType TempValue = {};
		TempValue.PreviousNodeValue = static_cast<uint16>(FMath::Clamp<int32>(Source.PreviousNodeIndex, INDEX_NONE, FVA_ComboStepData::MaxNodeIndex) + 1);
		TempValue.CurrentNodeValue = static_cast<uint16>(FMath::Clamp<int32>(Source.CurrentNodeIndex, INDEX_NONE, FVA_ComboStepData::MaxNodeIndex) + 1);
		TempValue.TransitionValue = static_cast<uint8>(FMath::Clamp<int32>(Source.TransitionIndex, INDEX_NONE, FVA_ComboStepData::MaxTransitionIndex) + 1);
		TempValue.StepId = Source.StepId;
		TempValue.Flags = Source.Flags & FVA_ComboStepData::KnownFlagsMask;
		TempValue.InputDirections = Source.Input.Directions & FVA_ComboInputState::DirectionsMask;
		TempValue.HeldModifiers = Source.Input.HeldModifiers;

		if (Source.HasWarp())
		{
			TempValue.WarpYaw = Source.WarpYaw;

			FNetQuantizeArgs MemberArgs = Args;
			MemberArgs.NetSerializerConfig = NetSerializerConfigParam(&VectorSerializerConfig);
			MemberArgs.Source = NetSerializerValuePointer(&Source.WarpLocation);
			MemberArgs.Target = NetSerializerValuePointer(&TempValue.WarpLocation[0]);
			UE_NET_GET_SERIALIZER(FVectorNetQuantizeNetSerializer).Quantize(Context, MemberArgs);
		}

		QuantizedType& Target = *reinterpret_cast<QuantizedType*>(Args.Target);
		Target = TempValue;
	}

	void FVA_ComboStepDataNetSerializer::Dequantize(FNetSerializationContext& Context, const FNetDequantizeArgs& Args)
	{
		const QuantizedType& Source = *reinterpret_cast<const QuantizedType*>(Args.Source);
		SourceType& Target = *reinterpret_cast<SourceType*>(Args.Target);

		Target.PreviousNodeIndex = static_cast<int16>(static_cast<int32>(Source.PreviousNodeValue) - 1);
		Target.CurrentNodeIndex = static_cast<int16>(static_cast<int32>(Source.CurrentNodeValue) - 1);
		Target.TransitionIndex = static_cast<int8>(static_cast<int32>(Source.TransitionValue) - 1);
		Target.StepId = Source.StepId;
		Target.Flags = Source.Flags;
		Target.WarpYaw = Source.WarpYaw;
		Target.WarpLocation = FVector::ZeroVector;
		Target.Input.Directions = Source.InputDirections;
		Target.Input.HeldModifiers = Source.HeldModifiers;

		if (Source.Flags & FVA_ComboStepData::Flag_HasWarp)
		{
			FNetDequantizeArgs MemberArgs = Args;
			MemberArgs.NetSerializerConfig = NetSerializerConfigParam(&VectorSerializerConfig);
			MemberArgs.Source = NetSerializerValuePointer(&Source.WarpLocation[0]);
			MemberArgs.Target = NetSerializerValuePointer(&Target.WarpLocation);
			UE_NET_GET_SERIALIZER(FVectorNetQuantizeNetSerializer).Dequantize(Context, MemberArgs);
		}
	}

	bool FVA_ComboStepDataNetSerializer::IsEqual(FNetSerializationContext& Context, const FNetIsEqualArgs& Args)
	{
		if (Args.bStateIsQuantized)
		{
			const QuantizedType& Value0 = *reinterpret_cast<const QuantizedType*>(Args.Source0);
			const QuantizedType& Value1 = *reinterpret_cast<const QuantizedType*>(Args.Source1);
			return FPlatformMemory::Memcmp(&Value0, &Value1, sizeof(QuantizedType)) == 0;
		}

		QuantizedType Value0 = {};
		QuantizedType Value1 = {};

		FNetQuantizeArgs QuantizeArgs = {};
		QuantizeArgs.NetSerializerConfig = Args.NetSerializerConfig;

		QuantizeArgs.Source = NetSerializerValuePointer(Args.Source0);
		QuantizeArgs.Target = NetSerializerValuePointer(&Value0);
		Quantize(Context, QuantizeArgs);

		QuantizeArgs.Source = NetSerializerValuePointer(Args.Source1);
		QuantizeArgs.Target = NetSerializerValuePointer(&Value1);
		Quantize(Context, QuantizeArgs);

		return FPlatformMemory::Memcmp(&Value0, &Value1, sizeof(QuantizedType)) == 0;
	}

	bool FVA_ComboStepDataNetSerializer::Validate(FNetSerializationContext& Context, const FNetValidateArgs& Args)
	{
		const SourceType& Source = *reinterpret_cast<const SourceType*>(Args.Source);
		return Source.IsValidData();
	}

	static const FName PropertyNetSerializerRegistry_NAME_VA_ComboStepData(TEXT("VA_ComboStepData"));
	UE_NET_IMPLEMENT_NAMED_STRUCT_NETSERIALIZER_INFO(PropertyNetSerializerRegistry_NAME_VA_ComboStepData, FVA_ComboStepDataNetSerializer);

	FVA_ComboStepDataNetSerializer::FNetSerializerRegistryDelegates::~FNetSerializerRegistryDelegates()
	{
		UE_NET_UNREGISTER_NETSERIALIZER_INFO(PropertyNetSerializerRegistry_NAME_VA_ComboStepData);
	}

	void FVA_ComboStepDataNetSerializer::FNetSerializerRegistryDelegates::OnPreFreezeNetSerializerRegistry()
	{
		const FNetSerializer& VectorSerializer = UE_NET_GET_SERIALIZER(FVectorNetQuantizeNetSerializer);
		if (sizeof(QuantizedType::WarpLocation) < VectorSerializer.QuantizedTypeSize
			|| alignof(decltype(QuantizedType::WarpLocation)) < VectorSerializer.QuantizedTypeAlignment)
		{
			UE_LOG(LogVA_ComboSequencer, Error, TEXT("FVA_ComboStepDataNetSerializer will not be registered, the vector storage is too small."));
			return;
		}

		UE_NET_REGISTER_NETSERIALIZER_INFO(PropertyNetSerializerRegistry_NAME_VA_ComboStepData);
	}
} // namespace UE::Net
