// Copyright (c) 2026 Vanan Andreas.

#include "VA_ComboTestGameMode.h"

#include "ActorComponents/VA_ComboComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "VA_ComboSequencerTestsLog.h"
#include "VA_ComboTestCharacter.h"

namespace VA_ComboTestGameModePrivate
{
	constexpr double PlayerSpacing = 300.0;

	// Native fixture of the VA_ComboSequencerGASTests plugin, so this module stays free of GAS
	const TCHAR* GASPawnClassPath = TEXT("/Script/VA_ComboSequencerGASTestRuntime.VA_ComboTestCharacterGAS");
} // namespace VA_ComboTestGameModePrivate

AVA_ComboTestFloor::AVA_ComboTestFloor(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		GetStaticMeshComponent()->SetStaticMesh(CubeFinder.Object);
	}
}

AVA_ComboTestGameMode::AVA_ComboTestGameMode(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	DefaultPawnClass = AVA_ComboTestCharacter::StaticClass();
}

void AVA_ComboTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	if (UGameplayStatics::ParseOption(Options, TEXT("VAComboPawn")) == TEXT("GAS"))
	{
		// A native class exists once its module loads, so resolving it needs no load attempt
		if (UClass* GASPawnClass = TSoftClassPtr<APawn>(FSoftObjectPath(VA_ComboTestGameModePrivate::GASPawnClassPath)).Get())
		{
			DefaultPawnClass = GASPawnClass;
		}
		else
		{
			UE_LOG(LogVA_ComboSequencerTests, Error,
				TEXT("?VAComboPawn=GAS needs %s. Enable VA_ComboSequencerGAS and VA_ComboSequencerGASTests. The default pawn is used."),
				VA_ComboTestGameModePrivate::GASPawnClassPath);
		}
	}

	// Players log in before BeginPlay, so the level gets its floor and start here
	EnsureTestLevel();
}

void AVA_ComboTestGameMode::EnsureTestLevel()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (!TActorIterator<AVA_ComboTestFloor>(World))
	{
		const FTransform FloorTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(100.0, 100.0, 1.0));
		World->SpawnActor<AVA_ComboTestFloor>(AVA_ComboTestFloor::StaticClass(), FloorTransform, SpawnParams);
	}

	if (!TActorIterator<APlayerStart>(World))
	{
		World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(0.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams);
	}
}

int32 AVA_ComboTestGameMode::GetTestPlayerIndex(const AController* Controller) const
{
	const APlayerState* PlayerState = Controller ? Controller->PlayerState.Get() : nullptr;
	const int32 PlayerIndex = GameState && PlayerState ? GameState->PlayerArray.IndexOfByKey(PlayerState) : INDEX_NONE;
	return FMath::Max(PlayerIndex, 0);
}

APawn* AVA_ComboTestGameMode::SpawnDefaultPawnFor_Implementation(AController* NewPlayer, AActor* StartSpot)
{
	const int32 PlayerIndex = GetTestPlayerIndex(NewPlayer);
	const FVector Origin = StartSpot ? StartSpot->GetActorLocation() : FVector(0.0, 0.0, 100.0);
	const FRotator Facing(0.0, PlayerIndex % 2 == 0 ? 0.0 : 180.0, 0.0);
	const FTransform SpawnTransform(Facing, Origin + FVector(VA_ComboTestGameModePrivate::PlayerSpacing * PlayerIndex, 0.0, 0.0));

	APawn* Pawn = SpawnDefaultPawnAtTransform(NewPlayer, SpawnTransform);
	if (UVA_ComboComponent* ComboComponent = Pawn ? Pawn->FindComponentByClass<UVA_ComboComponent>() : nullptr)
	{
		ComboComponent->SetTeamID(PlayerIndex + 1);
	}

	return Pawn;
}
