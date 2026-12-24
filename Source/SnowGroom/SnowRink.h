#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowRink.generated.h"

class ASnowGameMode;
class FSnowField;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/** A level sheet with rounded corners: first a plan to push snow to, then ice. Metres. A runs along it from the middle, L to the right. */
struct FRink
{
	static constexpr float Slack = 0.1f;     // metres from the plan that the water evens out by itself
	static constexpr float Enough = 0.9f;    // share of it that has to be level before the water stays put
	FVector2D Pos = FVector2D::ZeroVector;
	float Yaw = 0, Z = 0;
	int32 Size = 1;               // 0..2
	float Flood = 0;              // 0 only planned, 1 frozen, in between the water is spreading
	// Refreshed while it stands there
	float Level = 0, Missing = 0, Excess = 0;   // share on the plan, m3 the low parts still need, and m3 to push off the high ones
	float Clear = 0;              // share of the ice without snow on it
	FVector2D LowAt = FVector2D::ZeroVector;   // where it needs snow the most

	float HalfLength() const { static constexpr float H[] = { 10, 15, 28 }; return H[Size]; }
	float HalfWidth() const { static constexpr float H[] = { 5, 7.5f, 13 }; return H[Size]; }
	float Corner() const { return HalfWidth() * 0.6f; }
	bool Frozen() const { return Flood >= 1; }
	FVector2D ToLocal(const FVector2D& P) const;
	FVector2D ToWorld(float A, float L) const;
	/** The outline, in local metres, closed. */
	TArray<FVector2D> Edge() const;
	/** Metres outside the edge; negative inside. */
	float Outside(const FVector2D& P) const;
	bool HeightAt(const FVector2D& P, float& Out) const { Out = Z; return Outside(P) < 0.4f; }
	/** Finds the level that needs the least snow moved. */
	void Seat(const FSnowField& Field, float Step);
	void Measure(const FSnowField& Field, float Step);
	FString Name() const;
};

/** Ice rinks: planned with the mouse, levelled with the groomer, flooded, and skated on. */
UCLASS()
class ASnowRink : public AActor
{
	GENERATED_BODY()
public:
	ASnowRink();
	virtual void Tick(float Dt) override;
	void Init(ASnowGameMode* InMode);
	void Serialize(FArchive& Ar);

	TArray<FRink> Rinks;
	FRink Preview;
	bool bPlanning = false, bPaused = false;
	bool bBlocked = false;        // the preview cannot be built where it is

	/** Lays the plan out where the preview is. Returns what is in the way, or nothing if it went well. */
	FString Place();
	void Remove(int32 I);
	/** Lets the water on, over a level plan or over worn ice. False if it is not level enough. */
	bool Flood(int32 I);
	/** Ice from edge to edge at once. */
	void Finish(int32 I);
	/** The rink a point is on. */
	int32 At(const FVector2D& P) const;
	/** The closest one with ice on it. */
	int32 NearestIce(const FVector2D& P) const;
	/** A blade has cut from A to B. */
	void Scratch(const FVector& A, const FVector& B);

private:
	UPROPERTY() TObjectPtr<ASnowGameMode> Mode;
	UPROPERTY() TObjectPtr<UMaterialInterface> Toon;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Marks;   // one per rink
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Ghost;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cuts;
	static constexpr int32 MaxCuts = 4000;
	TArray<FVector2D> CutAt;
	int32 CutCursor = 0;
	float Timer = 0, GhostTimer = 0;

	UStaticMeshComponent* NewMarks();
	void DrawPlan(UStaticMeshComponent* C, const FRink& R, FColor Color);
	void DrawRink(UStaticMeshComponent* C, const FRink& R);
	/** Freezes the part of a rink between two distances along it, up to where the water has come. */
	void Spread(const FRink& R, float From, float To, float Front, bool bKeepSnow);
	/** Takes the skate marks off a rink. */
	void Smooth(const FRink& R);
	FString Blocked(const FRink& R) const;
};
