// Copyright (c) 2026 Vanan Andreas.

#include "VA_TraceTypes.h"

FVA_TraceSettings::FVA_TraceSettings()
{
	Shapes.AddDefaulted();

	// ObjectTypeQuery3 is Pawn: the engine maps its six default object channels to the first six object type queries in order
	ObjectTypes.Add(ObjectTypeQuery3);
}
