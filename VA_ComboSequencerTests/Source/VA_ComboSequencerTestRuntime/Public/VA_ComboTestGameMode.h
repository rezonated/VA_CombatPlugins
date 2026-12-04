// Copyright (c) 2026 Vanan Andreas.

#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/GameModeBase.h"
#include "VA_ComboTestGameMode.generated.h"

// The test floor, a 100 x 100 m cube slab. It replicates so clients stand on the same floor as the server.
UCLASS(NotPlaceable)
class VA_COMBOSEQUENCERTESTRUNTIME_API AVA_ComboTestFloor : public AStaticMeshActor
{
	GENERATED_BODY()

public:
	AVA_ComboTestFloor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

// Game mode for /Engine/Maps/Entry?game=/Script/VA_ComboSequencerTestRuntime.VA_ComboTestGameMode
// - Spawns the floor and a player start at (0,0,100) when the map has none.
// - Players spawn 300 cm apart on the X axis, even and odd player indices facing each other, with TeamID = player index + 1.
// - ?VAComboPawn=GAS selects AVA_ComboTestCharacterGAS from the VA_ComboSequencerGASTests plugin, or logs an Error and keeps the default pawn.
UCLASS()
class VA_COMBOSEQUENCERTESTRUNTIME_API AVA_ComboTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AVA_ComboTestGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ Begin AGameModeBase interface
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual APawn* SpawnDefaultPawnFor_Implementation(AController* NewPlayer, AActor* StartSpot) override;
	//~ End AGameModeBase interface

	// Index of the player in the game state's player array, 0 when it has none
	int32 GetTestPlayerIndex(const AController* Controller) const;

private:
	void EnsureTestLevel();
};
