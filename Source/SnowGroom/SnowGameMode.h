#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SnowGameMode.generated.h"

/** The rules for who may join, which only exist on the host. The mountain itself is in ASnowGameState, which everyone has. */
UCLASS()
class ASnowGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	static constexpr int32 MaxPlayers = 4;

	ASnowGameMode();
	virtual void StartPlay() override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& Error) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* For, const FTransform& At) override;
};
