#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowPark.generated.h"

class ASnowTerrain;
class FSnowField;
struct FRink;
class UStaticMeshComponent;

enum class EFeature : uint8 { Kicker, Tabletop, Roller, Berm, Count };

/** The planned shape of a jump or berm. Metres. A runs along the direction of travel from the start, L to the right. */
struct FSnowDesign
{
	EFeature Kind = EFeature::Kicker;
	int32 Size = 1;               // 0..2
	bool bMirror = false;         // which side a berm banks to
	FVector2D Origin = FVector2D::ZeroVector;
	float Yaw = 0;
	FVector3f Plane = FVector3f::ZeroVector;   // base height at the origin, slope along, slope across
	// Refreshed while someone is near
	float Built = 0, Missing = 0;
	uint32 Id = 0;                // the same for every player

	float Height() const;
	float HalfWidth() const;
	float Ramp() const;
	float Length() const;
	/** Half-width including the sloping sides. */
	float Reach() const { return HalfWidth() + Height() * 1.25f; }

	float Profile(float A, float L) const;
	FVector2D ToLocal(const FVector2D& P) const;
	FVector2D ToWorld(float A, float L) const;
	/** Planned surface height; false outside the footprint. */
	bool HeightAt(const FVector2D& P, float& Out) const;
	/** Lays the base plane through the snow as it is now. */
	void Seat(const FSnowField& Field);
	void Measure(const FSnowField& Field);
	FString Name() const;
	void Serialize(FArchive& Ar);
};

/** A row of grade stakes. The blade holds an even, smoothed grade from one to the next, level across. */
struct FGradeLine
{
	static constexpr float HalfWidth = 3.4f;
	static constexpr float Slack = 0.08f;  // metres from the plan that still count as on grade
	TArray<FVector> Stakes;      // Z is the finished surface
	TArray<FVector> Curve;       // about one point per metre, through every stake
	FBox2D Bounds = FBox2D(ForceInit);
	uint32 Id = 0;
	float OnGrade = 0;           // share of the lane within a few centimetres

	void Rebuild();
	/** Finds the closest point of the line. Along is in Curve steps. */
	bool Project(const FVector2D& P, float& Along, float& Dist, float& Z) const;
	bool HeightAt(const FVector2D& P, float& Out) const;
	FVector PointAt(float Along) const;
	void Measure(const FSnowField& Field);
};

/** Blueprints and grade stakes, with their markings. */
UCLASS()
class ASnowPark : public AActor
{
	GENERATED_BODY()
public:
	ASnowPark();
	virtual void Tick(float Dt) override;
	void Init(ASnowTerrain* InTerrain);

	/** Planned surface at a point, from a blueprint or else a line of stakes. */
	bool GuideAt(const FVector2D& P, float& Out) const;

	/** Plants a stake whose top mark is the current surface. Carries on the last line unless it is far away or was ended. */
	bool PlantStake(const FVector& At);
	void EndLine() { bLineOpen = false; }
	bool NearestStake(const FVector2D& P, float MaxDist, int32& Line, int32& Stake) const;
	void MoveStake(int32 Line, int32 Stake, float Dz);
	void RemoveStake(int32 Line, int32 Stake);
	int32 NearestLine(const FVector2D& P, float MaxDist) const;
	TArray<FGradeLine> Lines;
	bool bLineOpen = false;
	int32 Nearest(const FVector2D& P, float MaxDist) const;
	void Place();
	bool RemoveNearest(const FVector2D& P);
	void RemoveDesign(int32 I);
	void RemoveLine(int32 I);
	/** Another player planned or changed one. Its index. */
	int32 SetDesign(const FSnowDesign& D);
	int32 SetLine(uint32 Id, const TArray<FVector>& Stakes);
	void Serialize(FArchive& Ar);
	void SerializeStakes(FArchive& Ar);

	/** The height map over the lanes and planned rinks: red where snow must go, blue where it is missing, green on grade. */
	bool bGradeMap = true;
	/** Rinks are levelled with the same guide and the same map. Owned by ASnowRink. */
	const TArray<FRink>* Rinks = nullptr;
	void RinksChanged() { bStakesDirty = true; }
	FVector2D Viewer = FVector2D::ZeroVector;
	void DrawGrade();
	int32 High = 0, Low = 0, OnIt = 0;   // points of the map drawn last

	TArray<FSnowDesign> Designs;
	FSnowDesign Preview;
	bool bPlanning = false;

private:
	UPROPERTY() TObjectPtr<ASnowTerrain> Terrain;
	UPROPERTY() TObjectPtr<UMaterialInterface> Toon;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Outlines;   // one per design
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Ghost;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> StakeMesh;
	bool bStakesDirty = false;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> GradeMap;
	/** The lanes on the snow's own grid, worked out once per change of stakes. */
	struct FGradePoint { FVector2D P; float Want, Side; };
	TArray<FGradePoint> Points;
	TArray<FIntVector4> Cells;
	float GradeTimer = 0;
	void SpreadGrade();
	void DrawStakes();
	float Timer = 0, GhostTimer = 0;
	UStaticMeshComponent* NewOutline();
	void Draw(UStaticMeshComponent* C, const FSnowDesign& D, FColor Color);
};
