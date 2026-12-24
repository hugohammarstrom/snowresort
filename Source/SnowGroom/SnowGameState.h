#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "SnowGameState.generated.h"

class ASnowPlayerController;
enum class ESnowNews : uint8;

/**
 * The mountain and everything on it. Every player has the whole of it on their own machine, drives there without waiting
 * for anyone, and tells the others what changed: see SnowShare.cpp. The host's copy is the one that is saved.
 */
UCLASS()
class ASnowGameState : public AGameStateBase
{
	GENERATED_BODY()
public:
	ASnowGameState();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** Raises the mountain on the host, or for someone playing alone. */
	void Open(const FString& Options);
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	struct FSite { FString Name, Saved; FDateTime Time; };
	/** Saved mountains, latest first. */
	TArray<FSite> Sites() const;
	UPROPERTY(Replicated) FString Site = TEXT("Mountain");
	void OpenSite(const FString& Name);
	void NewSite();

	bool Save();
	bool Load();

	UPROPERTY() TObjectPtr<class ASnowTerrain> Terrain;
	UPROPERTY() TObjectPtr<class ASnowScenery> Scenery;
	UPROPERTY() TObjectPtr<class ATrailNetwork> Trails;
	UPROPERTY() TObjectPtr<class ASnowPark> Park;
	UPROPERTY() TObjectPtr<class ASnowGear> Gear;
	UPROPERTY() TObjectPtr<class ASnowRink> Rink;
	UPROPERTY() TObjectPtr<class ASnowLift> Lifts;
	UPROPERTY() TObjectPtr<class ASnowSky> Sky;
	/** The player at this machine. */
	UPROPERTY() TObjectPtr<class AGroomer> Groomer;
	static constexpr int32 FirstSeed = 1912;
	UPROPERTY(Replicated) int32 Seed = 0;
	bool bDemo = false, bTest = false, bNetTest = false;
	/** Driven by a script: leaves the player's saves alone. */
	bool Scripted() const { return bDemo || bTest || bNetTest; }

	// --- Several players. See SnowShare.cpp
	/** Opens this mountain to others, without interrupting anything. */
	bool Host();
	bool IsHosting() const { return GetNetMode() == NM_ListenServer; }
	bool IsGuest() const { return GetNetMode() == NM_Client; }
	bool Networked() const { return GetNetMode() != NM_Standalone; }
	/** Where friends on the same network find this machine. */
	FString Address() const;
	void Join(const FString& Where);
	void Leave();
	/** Why the last visit ended, for the title screen. */
	static FString Notice;
	static FString LastHost();
	int32 Players() const;
	/** A guest who has not been given the mountain yet, and how far along that is. */
	bool Fetching() const { return IsGuest() && !bArrived; }
	float FetchProgress() const;
	/** Acts on a message from another player. False if it makes no sense. */
	bool Hear(ASnowPlayerController& From, ESnowNews Kind, const TArray<uint8>& Body);
	void TellTrees(const FVector2D& At, float Radius, const FVector2D& Push);
	/** Sends whatever has changed here since the last time. */
	void TellAll();
	friend struct FNetTest;

private:
	enum class EThing : uint8 { Cannon, Lamp, Design, Line, Trail, Rink, Lift, Weather, Count };
	UPROPERTY(Replicated) uint32 Print = 0;     // of the host's mountain
	UPROPERTY(Replicated) int32 Protocol = 0;
	static constexpr int32 OurProtocol = 3;     // bump when messages change
	bool bArrived = false, bAsked = false, bHearing = false;
	float SinceTold = 0;
	TMap<uint64, TArray<uint8>> Described;          // placed things, as every player last heard of them
	void Raise();
	void ShowHud();
	static void WatchConnection();
	void Visit();
	bool AnyoneElse() const;
	ASnowPlayerController* Me() const;
	void Tell(ESnowNews Kind, const TArray<uint8>& Body, const ASnowPlayerController* Except = nullptr);
	void TellThings();
	void WriteThing(EThing Kind, int32 Index, FArchive& Ar) const;
	bool HearThing(const TArray<uint8>& Body);
	bool HearGone(const TArray<uint8>& Body);
	void Welcome(ASnowPlayerController& New);
	bool bStartInMenu = false;
	float SinceSave = 0;
	static FString SaveDir();
	static int32 PeekSeed(const FString& Path);
	TSharedPtr<SWidget> Hud;
	FString SavePath() const;
};
