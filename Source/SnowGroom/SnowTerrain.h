#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowField.h"
#include "SnowTerrain.generated.h"

class UProceduralMeshComponent;

/** Renders an FSnowField as a streaming quadtree: 25 cm vertices under the groomer, 32 m on the horizon. */
UCLASS()
class ASnowTerrain : public AActor
{
	GENERATED_BODY()
public:
	ASnowTerrain();
	virtual void Tick(float Dt) override;

	/** Generates the world and blocks until the area round the viewer is meshed. */
	void Build(int32 Seed, const FVector2D& Viewer);
	void MarkAllDirty();
	/** Quadtree level currently drawn at a point: 0 is the full 25 cm mesh. -1 if nothing is. */
	int32 VisibleLevelAt(const FVector2D& P) const;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	FSnowField Field;

private:
	static constexpr int32 Quads = 64;
	static constexpr int32 Side = Quads + 3;   // one skirt vertex each side
	static constexpr float LeafSize = 16.f;

	struct FStatic { TArray<float> Ground, Snow; };
	struct FChunk
	{
		FIntVector Key;            // x, y, level
		TSharedPtr<FStatic, ESPMode::ThreadSafe> Data;
		TFuture<void> Job;
		TWeakObjectPtr<UProceduralMeshComponent> Mesh;
		uint32 LastUsed = 0;
		bool bMeshed = false, bDirty = false;
	};
	TMap<FIntVector, TUniquePtr<FChunk>> Chunks;

	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Pool;
	UPROPERTY() TObjectPtr<UMaterialInterface> Material;
	TArray<int32> Indices;
	uint32 Frame = 0;
	int32 Jobs = 0;
	int32 MeshBudget = 0;

	static float SizeOf(int32 Level) { return LeafSize * (1 << Level); }
	static constexpr int32 RootLevel = 9;      // 16 m * 2^9 = 8192 m
	FChunk* Request(const FIntVector& Key);
	void Visit(const FIntVector& Key, const FVector2D& Viewer, TArray<FChunk*>& Show);
	void MeshChunk(FChunk& C);
	void Update(const FVector2D& Viewer);
};
