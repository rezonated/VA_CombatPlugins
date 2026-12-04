// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Iris/Serialization/NetSerializer.h"
#include "Iris/Serialization/NetSerializerConfig.h"
#include "VA_ComboStepDataNetSerializer.generated.h"

USTRUCT()
struct FVA_ComboStepDataNetSerializerConfig : public FNetSerializerConfig
{
	GENERATED_BODY()
};

namespace UE::Net
{
	// Iris serializer for FVA_ComboStepData, registered for the struct name VA_ComboStepData
	UE_NET_DECLARE_SERIALIZER(FVA_ComboStepDataNetSerializer, VA_COMBOSEQUENCER_API);
} // namespace UE::Net
