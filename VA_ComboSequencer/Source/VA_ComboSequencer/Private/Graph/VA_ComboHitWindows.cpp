// Copyright (c) 2026 Vanan Andreas.

#include "Graph/VA_ComboHitWindows.h"

#include "Algo/Sort.h"

FVA_ComboHitWindows::FGetHitWindows FVA_ComboHitWindows::GetHitWindows;

void FVA_ComboHitWindows::Get(const UAnimMontage* Montage, TArray<FVA_ComboHitWindow>& OutWindows)
{
	OutWindows.Reset();
	if (Montage && GetHitWindows.IsBound())
	{
		GetHitWindows.Execute(*Montage, OutWindows);
		Algo::Sort(OutWindows, [](const FVA_ComboHitWindow& A, const FVA_ComboHitWindow& B) { return A.StartTime < B.StartTime; });
	}
}
