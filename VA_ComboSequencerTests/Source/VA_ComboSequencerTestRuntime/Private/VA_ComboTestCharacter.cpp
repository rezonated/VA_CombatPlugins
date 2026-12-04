// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestCharacter.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/VA_GraphAsset.h"
#include "MotionWarpingComponent.h"
#include "Net/VA_ComboStep.h"
#include "UObject/ConstructorHelpers.h"
#include "VA_ComboSequencerTestsLog.h"

AVA_ComboTestCharacter::AVA_ComboTestCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bReplicates = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshFinder(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	if (MeshFinder.Succeeded())
	{
		GetMesh()->SetSkeletalMeshAsset(MeshFinder.Object);
	}
	GetMesh()->AnimClass = UAnimInstance::StaticClass();

	ComboComponent = CreateDefaultSubobject<UVA_ComboComponent>(TEXT("ComboComponent"));
	MotionWarping = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarping"));

	DefaultComboAssets.Add(TSoftObjectPtr<UVA_GraphAsset>(FSoftObjectPath(TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Basic.CG_VA_Basic"))));
	DefaultComboAssets.Add(TSoftObjectPtr<UVA_GraphAsset>(FSoftObjectPath(TEXT("/VA_ComboSequencerTests/Generated/CG_VA_Event.CG_VA_Event"))));
}

void AVA_ComboTestCharacter::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();

	// The mesh creates its anim instance when it registers, and again when it reinitializes
	GetMesh()->OnAnimInitialized.AddUniqueDynamic(this, &AVA_ComboTestCharacter::HandleAnimInitialized);
	HandleAnimInitialized();
}

void AVA_ComboTestCharacter::HandleAnimInitialized()
{
	if (UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance())
	{
		AnimInstance->OnMontageStarted.AddUniqueDynamic(this, &AVA_ComboTestCharacter::HandleMontageStarted);
	}
}

void AVA_ComboTestCharacter::HandleMontageStarted(UAnimMontage* Montage)
{
	// The montage instance exists with its start position when this broadcasts
	const UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance();
	MontageStarts.Add({GetFNameSafe(Montage), AnimInstance && Montage ? AnimInstance->Montage_GetPosition(Montage) : 0.f, !HasActorBegunPlay()});
}

void AVA_ComboTestCharacter::BeginPlay()
{
	// Through reflection, because the combo component keeps its replicated playback private
	const UClass* ComboClass = UVA_ComboComponent::StaticClass();
	const FStructProperty* RepProperty = FindFProperty<FStructProperty>(ComboClass, TEXT("PlaybackRep"));
	const FFloatProperty* ElapsedProperty = FindFProperty<FFloatProperty>(ComboClass, TEXT("PlaybackElapsed"));
	if (RepProperty && RepProperty->Struct == FVA_ComboPlaybackRep::StaticStruct() && ElapsedProperty)
	{
		const FVA_ComboPlaybackRep& Playback = *RepProperty->ContainerPtrToValuePtr<FVA_ComboPlaybackRep>(ComboComponent);
		const float Elapsed = ElapsedProperty->GetPropertyValue_InContainer(ComboComponent);
		if (Playback.Montage)
		{
			JoinPlayback.MontageName = Playback.Montage->GetFName();
			JoinPlayback.PlayedTime = Elapsed >= 0.f ? Elapsed * Playback.PlayRate * Playback.Montage->RateScale : -1.f;
		}
	}

	// Before Super, which runs the combo component's BeginPlay that registers DefaultCombos
	for (const TSoftObjectPtr<UVA_GraphAsset>& ComboAsset : DefaultComboAssets)
	{
		if (UVA_GraphAsset* LoadedAsset = ComboAsset.LoadSynchronous())
		{
			ComboComponent->DefaultCombos.AddUnique(LoadedAsset);
		}
		else
		{
			UE_LOG(LogVA_ComboSequencerTests, Error, TEXT("%s: %s is missing. Run the VA_ComboTestContent commandlet."), *GetName(), *ComboAsset.ToString());
		}
	}

	Super::BeginPlay();
}

void AVA_ComboTestCharacter::Server_SendComboEvent_Implementation(FGameplayTag EventTag)
{
	ComboComponent->SendComboEvent(EventTag);
}
