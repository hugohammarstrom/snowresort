#pragma once
#include "CoreMinimal.h"

/**
 * The mountain and the snow lying on it. Everything here is in METRES, world-space, Z up.
 *
 * Ground is a static eroded heightmap plus detail noise. Snow is a 25 cm grid stored in sparse
 * 16 m pages which only exist where something has touched it; everywhere else it is derived.
 */
namespace Snow
{
	constexpr float Cell = 0.25f;
	constexpr int32 PageCells = 64;
	constexpr float WorldHalf = 4096.f;   // terrain extent
	constexpr float PlayHalf = 3000.f;    // where the groomer may drive
	constexpr float CellArea = Cell * Cell;
	inline const FVector2D BaseStation(0.0, -1900.0);
}

struct FSnowPage
{
	static constexpr int32 Num = Snow::PageCells * Snow::PageCells;
	float Ground[Num];
	float Base[Num];    // undisturbed snow depth
	float Depth[Num];   // current snow depth
	float Groom[Num];   // 0..1 corduroy
	float Track[Num];   // 0..1 cat-track imprint
	float Pack[Num];    // 0..1 compaction
	float Lat[Num];     // metres across the tiller that laid this cell: drives the corduroy ridges
	float Odo[Num];     // metres along the track that pressed this cell: drives the cleat pattern
	// Ice belongs to the rinks, which lay it again after loading; it is not saved with the cells.
	float Ice[Num];     // 0..1 how much of the cell is ice
	float IceTop[Num];  // depth at which the ice lies; nothing cuts below it
};

/** What every player was last told about a page. The difference from the live page is what this machine has done since. */
struct FSnowShared
{
	float Depth[FSnowPage::Num];
	float Odo[FSnowPage::Num];
	int16 Lat[FSnowPage::Num];     // mm
	uint8 Groom[FSnowPage::Num], Track[FSnowPage::Num], Pack[FSnowPage::Num];
};

struct FSnowSample
{
	float Height = 0, Depth = 0, Groom = 0, Track = 0, Lat = 0, Odo = 0, Ice = 0;
};

/** An oriented implement footprint, e.g. the blade's cutting edge. */
struct FSnowTool
{
	FVector2D Center;
	FVector2D Fwd;
	float HalfWidth = 1;
	float HalfLength = 0.35f;
	float Z = 0;            // edge height at Center
	float SlopeFwd = 0;     // dZ per metre forward
	float SlopeRight = 0;   // dZ per metre right
};

class FSnowField
{
public:
	void Generate(int32 Seed);

	// Static terrain; thread-safe after Generate().
	float GroundAt(double X, double Y) const;
	float BaseSnowAt(double X, double Y) const;
	float SlopeAt(double X, double Y) const;    // tan of coarse slope
	float CoarseHeight(double X, double Y) const;

	// Live surface; game thread only.
	float SurfaceAt(double X, double Y) const;
	float GroomAt(double X, double Y) const;
	/** Samples a grid node, preferring live data over the supplied static values. */
	void SampleNode(int32 IX, int32 IY, float StaticGround, float StaticSnow, FSnowSample& Out) const;

	/** Cuts everything above the edge and reports it as Loose(world XY, lateral, volume m3). The caller owns that snow.
	 *  If Floor is given, nothing is cut below the height it returns. */
	void Shave(const FSnowTool& T, TFunctionRef<void(const FVector2D&, float, float)> Loose, TFunction<float(const FVector2D&)> Floor = nullptr);
	/** Collapses soft snow that stands steeper than it could, e.g. slivers left where a bank was cut. */
	void Relax(const FVector2D& Center, float HalfSize);
	/** Lays loose snow down at a point. It runs downhill first if the spot is steep. */
	void Deposit(const FVector2D& At, float Volume, float Firmness = 0.45f);
	/** Compacts snow under a track that has moved Travel metres. Powder ruts deeply, packed snow barely marks.
	 *  Displaced snow forms a lip; if Thrown is given, half of it is handed to the caller to throw instead. */
	void PressTrack(const FSnowTool& T, float Odometer, float Travel, float* Thrown = nullptr, bool bPrint = true);
	/** 0 = untouched powder, 1 = hard packed. Thin cover counts as hard. */
	float PackAt(double X, double Y) const;
	/** The rotary drum: chops the surface loose, once per pass, and reports the snow it tears out as Loose(world XY, volume m3). */
	void Mill(const FSnowTool& T, TFunctionRef<void(const FVector2D&, float)> Loose);
	/** The finisher behind it: presses the churned snow into flat corduroy. */
	void Till(const FSnowTool& T);
	/** Floods the footprint to T.Z and freezes it, Cover(along, lateral) saying how much of each cell is ice.
	 *  Under only puts the ice back beneath whatever lies on it. Mark leaves the snow alone altogether: another player is
	 *  running the water, and what it does to the depth arrives from them. */
	enum class EFreeze : uint8 { Flood, Under, Mark };
	void Freeze(const FSnowTool& T, TFunctionRef<float(float, float)> Cover, EFreeze How = EFreeze::Flood);
	/** Turns ice back into hard snow. */
	void Thaw(const FSnowTool& T);
	/** 0..1: clear ice at a point. Snow lying on it counts against it. */
	float IceAt(double X, double Y) const;
	/** Slowly buries grooming under new snow. Processes a slice of the pages per call. */
	void Snowfall(float Metres);

	/** Net volume added to the world (m3). With Compacted() and any loose grains this always sums to zero, snowfall aside. */
	double TotalSnowVolume() const;
	double Compacted() const { return CompactedVolume; }
	/** Calls Fn with each small area changed since the last call. */
	void TakeDirty(TFunctionRef<void(const FBox2D&)> Fn);
	/** Adds a smooth, wide dusting of made snow. */
	void Sprinkle(const FVector2D& At, float Radius, float Volume, float Firmness);

	void Serialize(FArchive& Ar);

	// --- Several players on the same snow. Depth travels as differences, so two machines working one spot add up instead of overwriting each other.
	/** Starts or stops keeping track of what the others have not been told. */
	void Share(bool bOn);
	bool Shared() const { return bShared; }
	/** Hands over everything changed here since the last call, in pieces of moderate size. */
	void TakeChanges(TFunctionRef<void(const TArray<uint8>&)> Send);
	/** Works another player's changes into the snow. False if they make no sense. */
	bool ApplyChanges(const TArray<uint8>& Bytes);
	/** All the snow that has been touched, compactly, for someone who joins. */
	void Snapshot(FArchive& Ar);
	/** Tells whether two machines generated the same mountain. */
	uint32 Fingerprint() const;

	int32 NumPages() const { return Pages.Num(); }
	const TMap<FIntPoint, TUniquePtr<FSnowPage>>& GetPages() const { return Pages; }

private:
	static constexpr int32 MapN = 1025;
	static constexpr float MapStep = 8.f;
	TArray<float> Map, SlopeMap;
	TMap<FIntPoint, TUniquePtr<FSnowPage>> Pages;
	static constexpr double DirtyTile = 4.0;
	TSet<FIntPoint> Dirty;
	int32 SnowfallCursor = 0;
	bool bShared = false;
	TSet<FIntPoint> Untold;                    // dirty tiles the other players have not heard about
	TMap<FIntPoint, TUniquePtr<FSnowShared>> Told;
	FSnowShared& ToldPage(FIntPoint Key, const FSnowPage& P);

	mutable FIntPoint LastKey = FIntPoint(MAX_int32, MAX_int32);
	mutable FSnowPage* LastPage = nullptr;

	void Erode(FRandomStream& R, int32 Droplets);
	FSnowPage* FindPage(int32 IX, int32 IY, int32& OutIdx) const;
	FSnowPage& TouchPage(int32 IX, int32 IY, int32& OutIdx);
	TUniquePtr<FSnowPage> MakePage(FIntPoint Key) const;
	float NodeHeight(int32 IX, int32 IY) const;
	static float ClearIce(const FSnowPage& P, int32 N) { return P.Ice[N] <= 0 ? 0.f : P.Ice[N] * (1 - FMath::SmoothStep(0.01f, 0.05f, P.Depth[N] - P.IceTop[N])); }
	/** What has to stay in a cell whatever digs in it. */
	static float Least(const FSnowPage& P, int32 N, float Bare) { return P.Ice[N] > 0 ? FMath::Max(Bare, P.IceTop[N]) : Bare; }
	double CompactedVolume = 0;
	void MarkDirty(const FBox2D& B)
	{
		for (int32 Y = FMath::FloorToInt32(B.Min.Y / DirtyTile); Y <= FMath::FloorToInt32(B.Max.Y / DirtyTile); ++Y)
			for (int32 X = FMath::FloorToInt32(B.Min.X / DirtyTile); X <= FMath::FloorToInt32(B.Max.X / DirtyTile); ++X)
			{
				Dirty.Add(FIntPoint(X, Y));
				if (bShared) Untold.Add(FIntPoint(X, Y));
			}
	}

	/** Calls Fn(Page, Index, IX, IY, Along, Lateral) for each node within the footprint. */
	template <typename F> void ForEach(const FSnowTool& T, float ExtraWidth, F&& Fn);
};
