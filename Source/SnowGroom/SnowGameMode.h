#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SnowGameMode.generated.h"

UCLASS()
class ASnowGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ASnowGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	virtual void InitGame(const FString& Map, const FString& Options, FString& Error) override;

	struct FSite { FString Name, Saved; FDateTime Time; };
	/** Saved mountains, latest first. */
	TArray<FSite> Sites() const;
	FString Site = TEXT("Mountain");
	void OpenSite(const FString& Name);
	void NewSite();

	bool Save();
	bool Load();

	UPROPERTY() TObjectPtr<class ASnowTerrain> Terrain;
	UPROPERTY() TObjectPtr<class ASnowScenery> Scenery;
	UPROPERTY() TObjectPtr<class ATrailNetwork> Trails;
	UPROPERTY() TObjectPtr<class ASnowPark> Park;
	UPROPERTY() TObjectPtr<class ASnowGear> Gear;
	UPROPERTY() TObjectPtr<class ASnowmobile> Sled;
	UPROPERTY() TObjectPtr<class ASkier> Skier;
	UPROPERTY() TObjectPtr<class AHorse> Horse;
	UPROPERTY() TObjectPtr<class AWalker> Walker;
	UPROPERTY() TObjectPtr<class ASkater> Skater;
	UPROPERTY() TObjectPtr<class ASnowRink> Rink;
	UPROPERTY() TObjectPtr<class ASnowLift> Lifts;
	UPROPERTY() TObjectPtr<class ASnowSky> Sky;
	UPROPERTY() TObjectPtr<class AGroomer> Groomer;
	static constexpr int32 FirstSeed = 1912;
	int32 Seed = FirstSeed;
	bool bDemo = false, bTest = false;

private:
	bool bStartInMenu = false;
	float SinceSave = 0;
	static FString SaveDir();
	static int32 PeekSeed(const FString& Path);
	TSharedPtr<SWidget> Hud;
	FString SavePath() const;
};
