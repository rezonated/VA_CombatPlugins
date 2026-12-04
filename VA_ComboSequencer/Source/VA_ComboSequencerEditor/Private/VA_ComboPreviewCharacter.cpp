// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboPreviewCharacter.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/CapsuleComponent.h"
#include "Execution/VA_ComboExecutor_Montage.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "MotionWarpingComponent.h"

AVA_ComboPreviewCharacter::AVA_ComboPreviewCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	Combo = CreateDefaultSubobject<UVA_ComboComponent>(TEXT("ComboComponent"));
	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));

	// Editor worlds draw the capsule and the facing arrow, which a player does not see
	GetCapsuleComponent()->SetVisibility(false);
	if (UArrowComponent* Arrow = GetArrowComponent())
	{
		Arrow->SetVisibility(false);
	}

	// The character turns toward its movement input (FVA_ComboPreviewScene::SetViewYaw) and does not walk, so it stays on the preview floor and
	// near the target dummy. Root motion still moves it.
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->MaxWalkSpeed = 0.f;
}

void AVA_ComboPreviewCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	Combo->SetExecutor(NewObject<UVA_ComboExecutor_Montage>(Combo));
	Combo->OnChargeChanged.AddDynamic(this, &AVA_ComboPreviewCharacter::HandleChargeChanged);
}

void AVA_ComboPreviewCharacter::HandleChargeChanged(const FVA_ComboChargeState& ChargeState)
{
	OnChargeChanged.Broadcast(ChargeState);
}
