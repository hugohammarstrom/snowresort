#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowGear.generated.h"

class ASnowTerrain;
class UInstancedStaticMeshComponent;
class USpotLightComponent;
class UStaticMeshComponent;

struct FSnowCannon
{
	FVector2D Pos = FVector2D::ZeroVector;
	float Yaw = 0;            // of the sled
	float Aim = 180;          // barrel, relative to the sled
	bool bOn = false;
	float Made = 0;           // m3 since it was placed
	// Runtime
	float Z = 0, Spin = 0, Debt = 0;
	int32 Shot = 0;
	uint32 Id = 0;            // the same for every player
	FVector2D Goal = FVector2D::ZeroVector;   // where someone else has towed it
	bool bGliding = false;
};

struct FSlopeLamp
{
	FVector Pos = FVector::ZeroVector;
	float Yaw = 0;            // the way it shines
	// Runtime
	bool bLit = false;
	double SwitchAt = -1;     // pending change
	float Age = 9;            // since it last switched
	uint32 Id = 0;
};

/** Placeable equipment: towable snow cannons and slope floodlights. Metres. */
UCLASS()
class ASnowGear : public AActor
{
	GENERATED_BODY()
public:
	static constexpr int32 MaxCannons = 12, MaxLamps = 80;
	static constexpr float Hardness = 0.78f;    // packing of man-made snow; powder is 0, groomed 0.95

	ASnowGear();
	virtual void Tick(float Dt) override;
	void Init(ASnowTerrain* InTerrain);
	void Serialize(FArchive& Ar);

	int32 NearestCannon(const FVector2D& P, float MaxDist) const;
	int32 AddCannon(const FVector2D& P, float Yaw);
	void Tow(const FVector2D& Hitch, float HitchYaw);
	int32 Towed = INDEX_NONE;

	bool AddLamp(const FVector2D& P, float Yaw);
	/** Switches every lamp, one after another, starting with the nearest. */
	void SwitchLamps(const FVector2D& From);
	int32 LitLamps() const;
	void TurnLamp(int32 I, float Degrees);
	/** Preview under the cursor: 0 nothing, 1 lamp, 2 cannon. */
	void ShowGhost(int32 Kind, const FVector2D& P, float Yaw);

	void RemoveCannon(int32 I);
	void RemoveLamp(int32 I);
	/** Another player placed or changed one. Its index, or INDEX_NONE if there is no room. */
	int32 SetCannon(uint32 Id, const FSnowCannon& C);
	int32 SetLamp(uint32 Id, const FVector& P, float Yaw);
	bool bLaysSnow = true;    // off for a guest: the snow comes from the host
	bool RemoveNearest(const FVector2D& P, float MaxDist);
	bool Collide(FVector2D& At, float Radius) const;

	TArray<FSnowCannon> Cannons;
	TArray<FSlopeLamp> Lamps;
	bool bLampsOn = false;
	int32 Clunks = 0;         // counts lamp switches, for the sound
	bool bPaused = false;

private:
	UPROPERTY() TObjectPtr<ASnowTerrain> Terrain;
	UPROPERTY() TObjectPtr<UStaticMesh> SledMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> BarrelMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> FanMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> PoleMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> HeadOn;
	UPROPERTY() TObjectPtr<UStaticMesh> HeadOff;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CannonParts;   // sled, barrel, fan for each
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> LampParts;     // pole, head for each
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> Lights;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Ghost;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Plume;

	struct FDrop { FVector P, V; float Age = 1, Life = 0, Volume = 0; int32 Cannon = -1; };
	TArray<FDrop> Drops;
	TArray<FTransform> DropXf;
	int32 DropCursor = 0;
	double Clock = 0;
	float RelaxTimer = 0, ShadowTimer = 0;

	UStaticMeshComponent* Part(UStaticMesh* M);
	void MakeCannonParts();
	void MakeLampParts(const FSlopeLamp& L);
	void Fire(int32 Index, float Dt);
	void ShowLamp(int32 I);
};
