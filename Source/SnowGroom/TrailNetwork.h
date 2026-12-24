#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrailNetwork.generated.h"

class ASnowTerrain;
class UInstancedStaticMeshComponent;

enum class EGrade : uint8 { Green, Blue, Red, Black };

struct FTrail
{
	FString Name;
	TArray<FVector2D> Path;      // metres, one point per Spacing
	TArray<FVector2D> Clicks;    // where the player pointed; Path is rounded from these. Empty if it was driven instead
	TArray<FVector2f> Edge;      // groomed half-width left/right at each point
	bool bOpen = false;          // finished
	float Plan = 5;              // intended width, edge to edge
	uint32 Id = 0;               // the same for every player
	// Derived
	float Length = 0, Drop = 0, Width = 0, Coverage = 0, Steepest = 0;
	EGrade Grade = EGrade::Green;
};

/** Trails the player lays out. Width, rating and coverage are measured from the snow itself, so widening a run just means grooming beside it. */
UCLASS()
class ATrailNetwork : public AActor
{
	GENERATED_BODY()
public:
	static constexpr float Spacing = 4.f;

	ATrailNetwork();
	virtual void Tick(float Dt) override;
	void Init(ASnowTerrain* InTerrain);

	void Toggle(const FVector2D& At);
	void Extend(const FVector2D& At);
	/** Carries the trail on to a clicked point, through rounded turns. */
	void Bend(const FVector2D& To);
	/** An even path through the clicks, with turns wide enough for a run of this width. */
	static TArray<FVector2D> Round(const TArray<FVector2D>& Clicks, float Width);
	/** Gives a trail that has none a set of points to pull at, taken from its shape. */
	void FindClicks(int32 Trail);
	/** New points for a trail. Quick, for use while dragging; Settle afterwards. */
	void Reshape(int32 Trail, const TArray<FVector2D>& Clicks);
	void Settle(int32 Trail);
	bool DeleteNearest(const FVector2D& At);
	void RemoveTrail(int32 I);
	/** Another player finished or changed one. Its index. */
	int32 SetTrail(const FTrail& T);
	const FTrail* Active() const { return bRecording ? &Trails.Last() : nullptr; }
	int32 Nearest(const FVector2D& At, float MaxDist) const;
	void Serialize(FArchive& Ar);
	int32 Format = 2;            // of the save being read: 0 plain paths, 1 adds the planned width, 2 the clicked points
	static constexpr float MinWidth = 6, MaxWidth = 60;
	float NextWidth = 12;        // for the trail being drawn, and the ones after it
	/** Changes the plan of a finished trail, or of the one being drawn. */
	void SetWidth(int32 Trail, float Metres);
	/** Both sides of a line, for drawing its edges. */
	static void Sides(const TArray<FVector2D>& Path, float Half, TArray<FVector2D>& Left, TArray<FVector2D>& Right);

	TArray<FTrail> Trails;
	static FLinearColor Color(EGrade G);
	static const TCHAR* GradeName(EGrade G);

private:
	UPROPERTY() TObjectPtr<ASnowTerrain> Terrain;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Poles;   // one per grade
	bool bRecording = false;
	float Timer = 0;
	int32 Counter = 0;
	void Measure(FTrail& T) const;
	void RebuildPoles();
};
