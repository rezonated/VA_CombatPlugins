// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "VA_ComboTestCharacter.generated.h"

class UAnimMontage;
class UMotionWarpingComponent;
class UVA_ComboComponent;
class UVA_GraphAsset;

// Test pawn: the simple Manny mesh with a plain UAnimInstance, a combo component and motion warping
UCLASS()
class VA_COMBOSEQUENCERTESTRUNTIME_API AVA_ComboTestCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AVA_ComboTestCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ Begin AActor interface
	virtual void PostRegisterAllComponents() override;
	virtual void BeginPlay() override;
	//~ End AActor interface

	UVA_ComboComponent* GetComboComponent() const { return ComboComponent; }
	UMotionWarpingComponent* GetMotionWarping() const { return MotionWarping; }

	// Loaded into the combo component's DefaultCombos at BeginPlay. Soft, because the content commandlet creates these assets after this
	// class first loads.
	UPROPERTY(EditDefaultsOnly, Category = "Combo")
	TArray<TSoftObjectPtr<UVA_GraphAsset>> DefaultComboAssets;

	struct FMontageStart
	{
		FName MontageName;
		float Position = 0.f;

		// Started before the character's play began, which on a client is by a rep notify of the character's first replication
		bool bBeforeBeginPlay = false;
	};

	// Every montage start on the mesh's anim instance, in order. Recording begins at component registration, before replication applies the
	// initial state, so a late joiner's first simulated montage start is included.
	const TArray<FMontageStart>& GetMontageStarts() const { return MontageStarts; }

	// The combo component's replicated montage when the character's play began, which on a client is what its first replication carried
	struct FJoinPlayback
	{
		FName MontageName;

		// How far the montage had played on the server, in montage time. Below 0 when it had stopped or no montage was set.
		float PlayedTime = -1.f;
	};

	const FJoinPlayback& GetJoinPlayback() const { return JoinPlayback; }

	// Raises EventTag on the server copy's combo component, as a game's own hit report would. Test only: it trusts the client. A game's report
	// must be verified on the server before it raises the event, or a cheater reports hits on a miss.
	UFUNCTION(Server, Reliable)
	void Server_SendComboEvent(FGameplayTag EventTag);

private:
	UFUNCTION()
	void HandleAnimInitialized();

	UFUNCTION()
	void HandleMontageStarted(UAnimMontage* Montage);

	TArray<FMontageStart> MontageStarts;
	FJoinPlayback JoinPlayback;

	UPROPERTY(VisibleAnywhere, Category = "Combo")
	TObjectPtr<UVA_ComboComponent> ComboComponent;

	UPROPERTY(VisibleAnywhere, Category = "Combo")
	TObjectPtr<UMotionWarpingComponent> MotionWarping;
};
