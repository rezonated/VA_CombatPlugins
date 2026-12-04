// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "VA_TraceSource.generated.h"

UINTERFACE(BlueprintType, MinimalAPI)
class UVA_TraceSource : public UInterface
{
	GENERATED_BODY()
};

// An actor that gives its tracer's shapes their points itself, instead of the sockets in the window settings
class VA_TRACER_API IVA_TraceSource
{
	GENERATED_BODY()

public:
	// Called every frame for each shape of each open window of the actor's tracer. ShapeIndex is the shape's index in the window's Shapes.
	// OutStart is the shape's start point, with the rotation a box turns with, and OutEnd its end point when it has an end socket. For a
	// Collision shape, OutStart replaces the transform each collision element sits on: the component's, or on a skeletal mesh its bone's.
	// Return false to use the shape's sockets.
	UFUNCTION(BlueprintNativeEvent, Category = "Tracer")
	bool GetTracePoints(FGameplayTag WindowTag, int32 ShapeIndex, FTransform& OutStart, FVector& OutEnd) const;
};
