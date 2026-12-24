#include "SnowGameMode.h"
#include "EngineUtils.h"
#include "Groomer.h"
#include "SnowGameState.h"
#include "SnowPlayerController.h"

ASnowGameMode::ASnowGameMode()
{
	DefaultPawnClass = AGroomer::StaticClass();
	GameStateClass = ASnowGameState::StaticClass();
	PlayerControllerClass = ASnowPlayerController::StaticClass();
}

void ASnowGameMode::StartPlay()
{
	Super::StartPlay();
	GetGameState<ASnowGameState>()->Open(OptionsString);
}

void ASnowGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& Error)
{
	Super::PreLogin(Options, Address, UniqueId, Error);
	if (Error.IsEmpty() && GetNumPlayers() >= MaxPlayers) Error = TEXT("That mountain is full");
}

APawn* ASnowGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* For, const FTransform& At)
{
	APawn* Pawn = Super::SpawnDefaultPawnAtTransform_Implementation(For, At);
	if (AGroomer* New = Cast<AGroomer>(Pawn))
	{
		// The first free parking space outside the garage.
		TSet<int32> Taken;
		for (TActorIterator<AGroomer> It(GetWorld()); It; ++It) if (*It != New) Taken.Add(It->Bay);
		New->Bay = 0;
		while (Taken.Contains(New->Bay)) ++New->Bay;
	}
	return Pawn;
}
