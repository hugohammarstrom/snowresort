#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowLift.generated.h"

class ASnowGameState;
class UInstancedStaticMeshComponent;
class UPrimitiveComponent;
class UStaticMesh;

enum class ELift : uint8 { Drag, Chair, Gondola, Num };

/** What sets one kind of lift apart from another. Metres and seconds. */
struct FLiftSpec
{
	const TCHAR* Name;
	float Gauge;        // from the middle of the line to either rope
	float EndHeight;    // of the rope at the stations
	float Tower;        // and at an ordinary tower
	float Hang;         // from the rope to the bottom of what hangs on it
	float Clear;        // the least height of the rope out on the line
	float Span;         // the most between two towers
	float Spacing;      // between carriers
	float Pace;
	float Longest;
	float Swath;        // half the width cleared of trees
	float StationR, PostR;
};

/** A line between two stations. Only the ends, the kind and whether it runs are saved; the towers follow from the ground. */
struct FLift
{
	static constexpr float Shortest = 60;
	ELift Kind = ELift::Chair;
	FVector2D Bottom = FVector2D::ZeroVector, Top = FVector2D::ZeroVector;
	bool bOn = true;
	uint32 Id = 0;                      // the same for every player
	// Derived
	struct FPost { float At = 0; FVector Foot = FVector::ZeroVector; float Height = 0; };
	TArray<FPost> Posts;                // stations first and last
	float Length = 0, Drop = 0;
	bool bRough = false;                // the ground comes too close to the rope somewhere
	// Runtime
	float Phase = 0, Pace = 0;
	TArray<FVector2D> Clearing;         // where trees still stand in the way, next one last

	const FLiftSpec& Spec() const;
	FVector2D Dir() const { return (Top - Bottom).GetSafeNormal(); }
	/** The rope, some way up the line. Side is 1 for the way up, -1 for the way down, 0 in between them. */
	FVector RopeAt(float At, float Side) const;
	/** All the way round, over both wheels. */
	float Loop() const { return 2 * (Length + PI * Spec().Gauge); }
	/** A point on that loop, and the way it is moving. */
	FTransform CarrierAt(float Along) const;
	float Minutes() const { return Length / Spec().Pace / 60; }
};

/** Drag lifts, chairlifts and gondolas: laid out with the mouse, two clicks each. The mountain comes with one chairlift. */
UCLASS()
class ASnowLift : public AActor
{
	GENERATED_BODY()
public:
	ASnowLift();
	virtual void Tick(float Dt) override;
	void Init(ASnowGameState* InMode);
	void Serialize(FArchive& Ar);
	static const FLiftSpec& Spec(ELift K);

	TArray<FLift> Lifts;
	FLift Preview;
	bool bPlanning = false, bPaused = false;
	bool bStarted = false;              // one station is down, and the other follows the cursor
	FString Why;                        // the preview cannot be built like this; empty if it can

	/** Puts the first station down. Returns what is in the way, or nothing if it went well. */
	FString Start(const FVector2D& P);
	void Aim(const FVector2D& P);
	/** Builds what is previewed, on the same terms. */
	FString Place();
	void Remove(int32 I);
	/** Takes over how another player describes a lift. Returns where it is in the list. */
	int32 SetLift(const FLift& Like);
	/** The one with its bottom station closest. */
	int32 Nearest(const FVector2D& P) const;

private:
	struct FParts
	{
		TArray<TWeakObjectPtr<UPrimitiveComponent>> All;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Carriers;
		TArray<FTransform> Xf;
	};
	enum { Station, Pole, Head, Carrier, MeshKinds };
	UPROPERTY() TObjectPtr<ASnowGameState> Mode;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Meshes;   // MeshKinds for each kind of lift
	UPROPERTY() TObjectPtr<UStaticMesh> Rope;
	TArray<FParts> Parts;               // one per lift
	FVector2D From = FVector2D::ZeroVector, To = FVector2D::ZeroVector;
	float PlanTimer = 0, ClearTimer = 0;

	void BuildMeshes();
	/** Finds the fewest towers that keep the rope clear of the ground. */
	void Lay(FLift& L) const;
	void Plan();
	void Add(const FLift& L);
	/** Tells everything that moves where the stations and towers are. */
	void Solidify();
	FString SiteBlocked(const FVector2D& P, ELift Kind) const;
	FString Blocked(const FLift& L) const;
	UInstancedStaticMeshComponent* Instances(UStaticMesh* M, const TArray<FTransform>& Xf, bool bShadow, FParts& Out);
};
