#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowScenery.generated.h"

class ASnowTerrain;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/** Forest, rocks and base station. Trees can be felled by the groomer. */
UCLASS()
class ASnowScenery : public AActor
{
	GENERATED_BODY()
public:
	ASnowScenery();
	virtual void Tick(float Dt) override;
	void Build(ASnowTerrain* InTerrain, int32 Seed);

	/** Topples trees within Radius (m). Returns how many fell. */
	int32 Fell(const FVector2D& At, float Radius, const FVector2D& Push);
	/** Called when trees come down, with what Fell was given. */
	TFunction<void(const FVector2D&, float, const FVector2D&)> OnFelled;
	/** Pushes At out of rocks, towers and buildings, and optionally tree trunks. Returns true on contact. */
	bool Collide(FVector2D& At, float Radius, bool bTrees = false) const;

	/** Whether one of the buildings at the base is that close. */
	bool Building(const FVector2D& At, float Radius) const;
	/** Stations and towers, which are solid too: X, Y and a radius. */
	void SetLiftSolids(const TArray<FVector>& In) { LiftSolids = In; }

	void Serialize(FArchive& Ar);
	FVector2D LiftBottom, LiftTop;   // of the chairlift the mountain comes with, in a lane without trees

private:
	enum { SpruceA, SpruceB, RockKind, Kinds };
	static constexpr float CellSize = 192.f;
	static constexpr int32 CellsPerSide = 40;
	struct FThing { FVector2f P; float Scale; float Yaw; bool bGone; };
	struct FCell { TArray<FThing> Things[Kinds]; int8 Detail = -1; };
	struct FFalling { TWeakObjectPtr<UStaticMeshComponent> Mesh; FVector Base; FVector Axis; float Yaw; float Age; };
	struct FObstacle { FVector2D P; float R; };

	TArray<FCell> Cells;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Comps;   // Cells * Kinds
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Meshes;                    // Kinds * 2 (near, far)
	UPROPERTY() TObjectPtr<UMaterialInterface> Toon;
	UPROPERTY() TObjectPtr<ASnowTerrain> Terrain;
	TArray<FFalling> Falling;
	TArray<FObstacle> Obstacles;
	TArray<FVector> LiftSolids;

	int32 CellIndex(const FVector2D& P) const;
	void BuildMeshes();
	void BuildBase();
	void Hide(int32 CellIdx, int32 Kind, int32 Thing);
	UStaticMeshComponent* Place(UStaticMesh* M, const FTransform& T);
};
