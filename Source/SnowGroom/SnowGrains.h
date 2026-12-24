#pragma once
#include "CoreMinimal.h"

class FSnowField;

/** Where the machine is this step, in metres. Grains collide with it. */
struct FGrainMachine
{
	FTransform Frame;
	FVector Velocity = FVector::ZeroVector;
	float BladeX = 0, BladeHalfW = 0, BladeLift = 0, BladeTilt = 0;
	bool bBuilding = false; // laying snow to a blueprint: what passes under the blade is pressed firm
	float BladeAngle = 0;   // radians, positive turns the blade to the right
	float TrackY = 0, TrackHalfW = 0, TrackHalfL = 0;
	FVector2D Tiller = FVector2D::ZeroVector;
	bool bTilling = false;
	bool bSled = false;     // a snowmobile: small body, no blade
};

/**
 * Loose snow as individual grains. Snow leaves the FSnowField when it is cut or kicked up, lives here while it tumbles,
 * and goes back into the field where it comes to rest. Position-based dynamics; metres; volume is conserved exactly.
 */
class FSnowGrains
{
public:
	static constexpr float Radius = 0.075f;
	static constexpr float Volume = 0.0027f;   // bulk snow per grain, including the air between grains
	static constexpr int32 BladeMax = 2600;          // about 7 m3, a full blade
	static constexpr int32 Max = BladeMax + 1100;    // the rest is for the drum, the tracks and spill

	void Emit(const FVector& At, const FVector& Vel);
	/** Collects loose volume at a point across the blade and emits whole grains as it adds up. */
	void Cut(float Lateral, float HalfWidth, float InVolume, const FVector& At, const FVector& Vel);
	void Step(FSnowField& Field, const FGrainMachine& M, float Dt);
	void SettleAll(FSnowField& Field);
	void Clear();

	int32 Num() const { return Pos.Num(); }
	double LooseVolume() const;
	/** Snow currently being pushed by the blade (m3). */
	float BladeLoad() const { return Carried; }
	static constexpr int32 Bins = 24;
	/** Grains in front of each part of the blade, left to right. */
	int32 Ahead[Bins] = {};
	/**
	 * Another player's loose snow. Every grain tumbles here as well, but the snow itself is theirs: what comes to rest just
	 * goes, since the surface it became arrives from them, and the heap is kept to what they say it is.
	 */
	bool bShadow = false;
	int32 Want[Bins] = {};

	/** Continuous surface over heaped grains, on a world-aligned grid round the blade. Nodes without a heap sit below ground. */
	static constexpr int32 SkinN = 112;
	static constexpr float SkinCell = 0.125f;
	void BuildSkin();
	TArray<float> SkinH;
	FIntPoint SkinMin = FIntPoint::ZeroValue;
	/** How far a grain is buried beneath the skin (m); negative when it pokes out or is loose. */
	float Buried(int32 I) const;

	TArray<FVector3f> Pos;
	TArray<FQuat4f> Rot;
	TArray<float> Size;
	/** Stable index for drawing, so a grain keeps its instance (and motion vectors) while the arrays are shuffled. */
	TArray<int32> Slot;
	static constexpr int32 Slots = Max + 1500;

private:
	static constexpr int32 PatchN = 128;       // 32 m of 25 cm nodes, scrolling with the machine
	static constexpr int32 HashN = 1 << 14;

	TArray<FVector3f> Prev, Vel, Next, Anchor;
	TArray<float> AnchorAge;
	float Pending[Bins] = {};
	float Carried = 0;
	FGrainMachine Last;
	TArray<float> SkinCover, SkinTemp;
	int32 Cursor = 0, SlotsUsed = 0;
	TArray<int32> FreeSlots;
	FRandomStream Rand = FRandomStream(77);

	// Surface heights near the machine, so worker threads never touch the field.
	TArray<FIntPoint> PatchKey;
	TArray<FVector2f> PatchStatic;             // ground, undisturbed snow
	TArray<float> PatchH;
	FIntPoint PatchMin = FIntPoint::ZeroValue;
	void LoadPatch(const FSnowField& Field, const FVector2D& Center);
	bool Ground(const FVector3f& P, float& H, FVector3f& N) const;

	TArray<int32> Start, Order;
	TArray<FIntVector> CellOf;
	static constexpr int32 MaxTouch = 16;
	TArray<int32> Touch, TouchNum;             // neighbours of each grain, found once per step
	void Reorder();
	static uint32 Hash(const FIntVector& C) { return (uint32(C.X) * 73856093u ^ uint32(C.Y) * 19349663u ^ uint32(C.Z) * 83492791u) & (HashN - 1); }
	void BuildGrid();
	void Remove(int32 I);
};
