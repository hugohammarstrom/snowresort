#include "SnowField.h"
#include "Async/ParallelFor.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

using namespace Snow;

static float Noise(double X, double Y) { return FMath::PerlinNoise2D(FVector2D(X, Y)); }

static float Ridged(double X, double Y, int32 Octaves)
{
	float Sum = 0, Amp = 0.5f, Prev = 1;
	for (int32 i = 0; i < Octaves; ++i)
	{
		float N = 1.f - FMath::Abs(Noise(X, Y));
		N *= N;
		Sum += N * Amp * Prev;
		Prev = N;
		Amp *= 0.5f;
		X = X * 2.03 + 17.1;
		Y = Y * 2.03 - 9.7;
	}
	return Sum;
}

void FSnowField::Generate(int32 Seed)
{
	FRandomStream R(Seed);
	const double OX = R.FRandRange(-80, 80), OY = R.FRandRange(-80, 80);
	Map.SetNumUninitialized(MapN * MapN);
	SlopeMap.SetNumUninitialized(MapN * MapN);

	ParallelFor(MapN, [&](int32 J)
	{
		for (int32 I = 0; I < MapN; ++I)
		{
			const double X = I * MapStep - WorldHalf, Y = J * MapStep - WorldHalf;
			const double WX = X + 260 * Noise(X / 900 + OX, Y / 900 + 3), WY = Y + 260 * Noise(X / 900 - 7, Y / 900 + OY);
			// Valley in the south climbing to a massif in the north, broken into ridges and bowls.
			const float T = FMath::SmoothStep(-2000.0, 2300.0, Y + 420 * Noise(X / 1300 + OX, 5.5));
			float H = 760.f * T;
			H += Ridged(WX / 1900 + OX, WY / 1900 + OY, 5) * (70.f + 420.f * T);
			H += 45.f * Noise(WX / 420 + OX, WY / 420 + OY) * (0.4f + T);
			// A rim of peaks closes the horizon.
			const float Rim = FMath::SmoothStep(2700.0, 4000.0, FMath::Max(FMath::Abs(X), FMath::Abs(Y)));
			H += Rim * (260.f + 520.f * Ridged(X / 1100 + 31, Y / 1100 + OX, 5));
			Map[J * MapN + I] = H;
		}
	});

	Erode(R, 140000);

	// Level ground for the base station.
	const float PadH = CoarseHeight(BaseStation.X, BaseStation.Y);
	for (int32 J = 0; J < MapN; ++J)
		for (int32 I = 0; I < MapN; ++I)
		{
			const double D = FVector2D::Distance(FVector2D(I * MapStep - WorldHalf, J * MapStep - WorldHalf), BaseStation);
			float& H = Map[J * MapN + I];
			H = FMath::Lerp(PadH, H, (float)FMath::SmoothStep(70.0, 330.0, D));
		}

	ParallelFor(MapN, [&](int32 J)
	{
		for (int32 I = 0; I < MapN; ++I)
		{
			const int32 I0 = FMath::Max(I - 1, 0), I1 = FMath::Min(I + 1, MapN - 1), J0 = FMath::Max(J - 1, 0), J1 = FMath::Min(J + 1, MapN - 1);
			const float DX = (Map[J * MapN + I1] - Map[J * MapN + I0]) / ((I1 - I0) * MapStep);
			const float DY = (Map[J1 * MapN + I] - Map[J0 * MapN + I]) / ((J1 - J0) * MapStep);
			SlopeMap[J * MapN + I] = FMath::Sqrt(DX * DX + DY * DY);
		}
	});
}

/** Droplet erosion: carves gullies and lays fans, which is what makes the slopes read as real mountainside. */
void FSnowField::Erode(FRandomStream& R, int32 Droplets)
{
	auto At = [&](int32 I, int32 J) -> float& { return Map[J * MapN + I]; };
	for (int32 D = 0; D < Droplets; ++D)
	{
		float X = R.FRandRange(2, MapN - 3), Y = R.FRandRange(2, MapN - 3), DX = 0, DY = 0, Speed = 1, Water = 1, Sediment = 0;
		for (int32 Step = 0; Step < 40; ++Step)
		{
			const int32 I = (int32)X, J = (int32)Y;
			const float U = X - I, V = Y - J;
			const float A = At(I, J), B = At(I + 1, J), C = At(I, J + 1), E = At(I + 1, J + 1);
			const float GX = FMath::Lerp(B - A, E - C, V), GY = FMath::Lerp(C - A, E - B, U);
			const float H = FMath::BiLerp(A, B, C, E, U, V);
			DX = DX * 0.25f - GX * 0.75f;
			DY = DY * 0.25f - GY * 0.75f;
			const float L = FMath::Sqrt(DX * DX + DY * DY);
			if (L < 1e-4f) break;
			DX /= L; DY /= L;
			X += DX; Y += DY;
			if (X < 2 || Y < 2 || X > MapN - 4 || Y > MapN - 4) break;
			const int32 I2 = (int32)X, J2 = (int32)Y;
			const float NH = FMath::BiLerp(At(I2, J2), At(I2 + 1, J2), At(I2, J2 + 1), At(I2 + 1, J2 + 1), X - I2, Y - J2);
			const float Drop = H - NH;
			const float Cap = FMath::Max(Drop, 0.05f) * Speed * Water * 0.9f;
			float Change;
			if (Drop < 0 || Sediment > Cap)
			{
				Change = Drop < 0 ? FMath::Min(-Drop, Sediment) : (Sediment - Cap) * 0.3f;
				Sediment -= Change;
			}
			else
			{
				Change = -FMath::Min((Cap - Sediment) * 0.25f, Drop * 0.5f);
				Sediment -= Change;
			}
			At(I, J) += Change * (1 - U) * (1 - V);
			At(I + 1, J) += Change * U * (1 - V);
			At(I, J + 1) += Change * (1 - U) * V;
			At(I + 1, J + 1) += Change * U * V;
			Speed = FMath::Min(FMath::Sqrt(FMath::Max(0.f, Speed * Speed + Drop * 0.4f)), 4.f);
			Water *= 0.97f;
		}
	}
}

/** Cubic B-spline: C2-smooth, so an 8 m heightmap does not show facets at 25 cm. */
float FSnowField::CoarseHeight(double X, double Y) const
{
	const double GX = FMath::Clamp((X + WorldHalf) / MapStep, 1.0, MapN - 3.001), GY = FMath::Clamp((Y + WorldHalf) / MapStep, 1.0, MapN - 3.001);
	const int32 I = (int32)GX, J = (int32)GY;
	auto Weights = [](float T, float* W)
	{
		const float T2 = T * T, T3 = T2 * T;
		W[0] = (1 - 3 * T + 3 * T2 - T3) / 6;
		W[1] = (4 - 6 * T2 + 3 * T3) / 6;
		W[2] = (1 + 3 * T + 3 * T2 - 3 * T3) / 6;
		W[3] = T3 / 6;
	};
	float WX[4], WY[4];
	Weights(GX - I, WX);
	Weights(GY - J, WY);
	float H = 0;
	for (int32 B = 0; B < 4; ++B)
	{
		const float* Row = &Map[(J - 1 + B) * MapN + I - 1];
		H += WY[B] * (WX[0] * Row[0] + WX[1] * Row[1] + WX[2] * Row[2] + WX[3] * Row[3]);
	}
	return H;
}

float FSnowField::SlopeAt(double X, double Y) const
{
	const double GX = FMath::Clamp((X + WorldHalf) / MapStep, 0.0, MapN - 1.001), GY = FMath::Clamp((Y + WorldHalf) / MapStep, 0.0, MapN - 1.001);
	const int32 I = (int32)GX, J = (int32)GY;
	const float* P = &SlopeMap[J * MapN + I];
	return FMath::BiLerp(P[0], P[1], P[MapN], P[MapN + 1], (float)(GX - I), (float)(GY - J));
}

float FSnowField::GroundAt(double X, double Y) const
{
	const float Steep = FMath::SmoothStep(0.65f, 1.1f, SlopeAt(X, Y));
	const float Pad = FMath::SmoothStep(60.0, 160.0, FVector2D::Distance(FVector2D(X, Y), BaseStation));
	float H = CoarseHeight(X, Y);
	H += Pad * (1.3f * Noise(X / 43, Y / 43) + 0.28f * Noise(X / 12.7 + 9, Y / 12.7));
	if (Steep > 0) H += Steep * (5.f * (Ridged(X / 31, Y / 31, 3) - 0.4f));
	return H;
}

float FSnowField::BaseSnowAt(double X, double Y) const
{
	const float Cover = 1.f - FMath::SmoothStep(0.8f, 1.1f, SlopeAt(X, Y) + 0.16f * Noise(X / 26, Y / 26));
	const float Pad = FMath::SmoothStep(40.0, 120.0, FVector2D::Distance(FVector2D(X, Y), BaseStation));
	const float Drift = 0.32f * Noise(X / 19 + 40, Y / 31) + 0.11f * Noise(X / 4.3, Y / 6.1 + 12) * Pad;
	return Cover * FMath::Max(0.25f, 1.05f + Drift);
}

FSnowPage* FSnowField::FindPage(int32 IX, int32 IY, int32& OutIdx) const
{
	const FIntPoint Key(IX >> 6, IY >> 6);
	OutIdx = (IY & 63) * PageCells + (IX & 63);
	if (Key != LastKey)
	{
		const TUniquePtr<FSnowPage>* P = Pages.Find(Key);
		LastKey = Key;
		LastPage = P ? P->Get() : nullptr;
	}
	return LastPage;
}

TUniquePtr<FSnowPage> FSnowField::MakePage(FIntPoint Key) const
{
	TUniquePtr<FSnowPage> P = MakeUnique<FSnowPage>();
	FMemory::Memzero(*P);
	ParallelFor(PageCells, [&](int32 J)
	{
		for (int32 I = 0; I < PageCells; ++I)
		{
			const int32 N = J * PageCells + I;
			const double X = (Key.X * PageCells + I) * (double)Cell, Y = (Key.Y * PageCells + J) * (double)Cell;
			P->Ground[N] = GroundAt(X, Y);
			P->Depth[N] = P->Base[N] = BaseSnowAt(X, Y);
		}
	});
	return P;
}

FSnowPage& FSnowField::TouchPage(int32 IX, int32 IY, int32& OutIdx)
{
	if (FSnowPage* P = FindPage(IX, IY, OutIdx)) return *P;
	LastPage = Pages.Add(LastKey, MakePage(LastKey)).Get();
	return *LastPage;
}

float FSnowField::NodeHeight(int32 IX, int32 IY) const
{
	int32 N;
	if (const FSnowPage* P = FindPage(IX, IY, N)) return P->Ground[N] + P->Depth[N];
	const double X = IX * (double)Cell, Y = IY * (double)Cell;
	return GroundAt(X, Y) + BaseSnowAt(X, Y);
}

float FSnowField::SurfaceAt(double X, double Y) const
{
	const double GX = X / Cell, GY = Y / Cell;
	const int32 I = FMath::FloorToInt32(GX), J = FMath::FloorToInt32(GY);
	return FMath::BiLerp(NodeHeight(I, J), NodeHeight(I + 1, J), NodeHeight(I, J + 1), NodeHeight(I + 1, J + 1), (float)(GX - I), (float)(GY - J));
}

float FSnowField::GroomAt(double X, double Y) const
{
	int32 N;
	const FSnowPage* P = FindPage(FMath::RoundToInt32(X / Cell), FMath::RoundToInt32(Y / Cell), N);
	return P ? P->Groom[N] : 0.f;
}

void FSnowField::SampleNode(int32 IX, int32 IY, float StaticGround, float StaticSnow, FSnowSample& Out) const
{
	int32 N;
	if (const FSnowPage* P = FindPage(IX, IY, N))
	{
		Out = { P->Ground[N] + P->Depth[N], P->Depth[N], P->Groom[N], P->Track[N], P->Lat[N], P->Odo[N], ClearIce(*P, N) };
		return;
	}
	Out = { StaticGround + StaticSnow, StaticSnow, 0, 0, 0, 0, 0 };
}

template <typename F>
void FSnowField::ForEach(const FSnowTool& T, float ExtraWidth, F&& Fn)
{
	const FVector2D Right(-T.Fwd.Y, T.Fwd.X);
	const float HW = T.HalfWidth + ExtraWidth;
	const double EX = FMath::Abs(T.Fwd.X) * T.HalfLength + FMath::Abs(Right.X) * HW;
	const double EY = FMath::Abs(T.Fwd.Y) * T.HalfLength + FMath::Abs(Right.Y) * HW;
	const FBox2D B(T.Center - FVector2D(EX, EY), T.Center + FVector2D(EX, EY));
	MarkDirty(B);
	for (int32 J = FMath::FloorToInt32(B.Min.Y / Cell); J <= FMath::CeilToInt32(B.Max.Y / Cell); ++J)
		for (int32 I = FMath::FloorToInt32(B.Min.X / Cell); I <= FMath::CeilToInt32(B.Max.X / Cell); ++I)
		{
			const FVector2D D = FVector2D(I * (double)Cell, J * (double)Cell) - T.Center;
			const float A = D | T.Fwd, L = D | Right;
			if (FMath::Abs(A) > T.HalfLength || FMath::Abs(L) > HW) continue;
			int32 N;
			FSnowPage& P = TouchPage(I, J, N);
			Fn(P, N, I, J, A, L);
		}
}

void FSnowField::Shave(const FSnowTool& T, TFunctionRef<void(const FVector2D&, float, float)> Loose, TFunction<float(const FVector2D&)> Floor)
{
	constexpr float MinDepth = 0.06f;
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32 IX, int32 IY, float A, float L)
	{
		float Edge = T.Z + T.SlopeFwd * A + T.SlopeRight * L - P.Ground[N];
		// The lower half of the snowpack is old and settled. The blade only bites part-way into it, so a slightly
		// low blade finds a floor instead of digging itself, and ever larger banks, deeper with every metre.
		const float Firm = 0.5f * P.Base[N];
		const float Plan = Floor ? Floor(FVector2D(IX * (double)Cell, IY * (double)Cell)) - P.Ground[N] : -MAX_flt;
		if (Plan > -1000) Edge = FMath::Max(Edge, Plan);   // a planned grade may cut into the base, but never past itself
		else if (Edge < Firm) Edge = FMath::Lerp(Firm, Edge, 0.3f);
		const float Cut = P.Depth[N] - FMath::Max(Edge, FMath::Min(Least(P, N, MinDepth), P.Depth[N]));
		if (Cut < 0.004f) return;
		// Tumbling crushes the air out of powder. Snow that has already been moved or packed keeps its volume.
		const float Yield = FMath::Lerp(0.4f, 1.f, FMath::Min(1.f, P.Pack[N] / 0.45f));
		CompactedVolume += Cut * CellArea * (1 - Yield);
		P.Depth[N] -= Cut;
		P.Groom[N] = P.Track[N] = 0;
		P.Pack[N] = 1;   // the blade leaves a firm surface the tracks can ride on
		Loose(FVector2D(IX * (double)Cell, IY * (double)Cell), L, Cut * CellArea * Yield);
	});
}

void FSnowField::Relax(const FVector2D& Center, float HalfSize)
{
	const int32 I0 = FMath::FloorToInt32((Center.X - HalfSize) / Cell), J0 = FMath::FloorToInt32((Center.Y - HalfSize) / Cell), Num = FMath::CeilToInt32(2 * HalfSize / Cell);
	for (int32 J = J0; J < J0 + Num; ++J)
		for (int32 I = I0; I < I0 + Num; ++I)
			for (const FIntPoint D : { FIntPoint(1, 0), FIntPoint(0, 1) })
			{
				int32 NA, NB;
				FSnowPage* A = FindPage(I, J, NA);
				FSnowPage* B = FindPage(I + D.X, J + D.Y, NB);
				if (!A || !B) continue;
				float Diff = A->Ground[NA] + A->Depth[NA] - B->Ground[NB] - B->Depth[NB];
				if (Diff < 0)
				{
					Swap(A, B);
					Swap(NA, NB);
					Diff = -Diff;
				}
				// Per 25 cm cell: undisturbed snow holds a rut wall, snow that was thrown there slumps to a bank.
				const float MaxStep = A->Pack[NA] > 0.2f ? 0.17f : 0.38f;
				if (Diff <= MaxStep) continue;
				const float Move = FMath::Min((Diff - MaxStep) * 0.35f, A->Depth[NA] - Least(*A, NA, 0.05f));
				if (A->Pack[NA] > 0.9f || Move <= 0.002f) continue;
				A->Depth[NA] -= Move;
				B->Depth[NB] += Move;
				B->Pack[NB] = FMath::Lerp(B->Pack[NB], 0.45f, FMath::Min(1.f, Move / 0.12f));
				B->Groom[NB] = FMath::Max(0.f, B->Groom[NB] - Move * 14);
				const FVector2D P(I * (double)Cell, J * (double)Cell);
				MarkDirty(FBox2D(P, P + FVector2D(Cell)));
			}
}

void FSnowField::Deposit(const FVector2D& At, float Volume, float Firmness)
{
	if (Volume <= 0) return;
	int32 IX = FMath::RoundToInt32(At.X / Cell), IY = FMath::RoundToInt32(At.Y / Cell);
	// Roll to the lowest neighbour while the drop is steeper than loose snow can hold.
	for (int32 Hop = 0; Hop < 24; ++Hop)
	{
		const float H = NodeHeight(IX, IY);
		float Best = 0.13f;   // about 28 degrees
		FIntPoint To(0, 0);
		for (const FIntPoint D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			if (const float Drop = H - NodeHeight(IX + D.X, IY + D.Y); Drop > Best)
			{
				Best = Drop;
				To = D;
			}
		if (To == FIntPoint(0, 0)) break;
		IX += To.X;
		IY += To.Y;
	}
	static constexpr float W[3] = { 0.25f, 0.5f, 0.25f };
	for (int32 J = -1; J <= 1; ++J)
		for (int32 I = -1; I <= 1; ++I)
		{
			int32 N;
			FSnowPage& P = TouchPage(IX + I, IY + J, N);
			const float Add = Volume * W[I + 1] * W[J + 1] / CellArea;
			P.Depth[N] += Add;
			// Loose snow on top softens the cell and buries its pattern in proportion to how much landed.
			P.Pack[N] = FMath::Lerp(P.Pack[N], Firmness, FMath::Min(1.f, Add / 0.12f));
			P.Groom[N] = FMath::Max(0.f, P.Groom[N] - Add * 14);
			P.Track[N] = FMath::Max(0.f, P.Track[N] - Add * 14);
		}
	const FVector2D C(IX * (double)Cell, IY * (double)Cell);
	MarkDirty(FBox2D(C - FVector2D(Cell), C + FVector2D(Cell)));
}

float FSnowField::PackAt(double X, double Y) const
{
	int32 N;
	const FSnowPage* P = FindPage(FMath::RoundToInt32(X / Cell), FMath::RoundToInt32(Y / Cell), N);
	const float Thin = 1.f - FMath::SmoothStep(0.1f, 0.5f, P ? P->Depth[N] : BaseSnowAt(X, Y));
	return FMath::Max(Thin, P ? P->Pack[N] : 0.f);
}

void FSnowField::PressTrack(const FSnowTool& T, float Odometer, float Travel, float* Thrown, bool bPrint)
{
	constexpr float MaxSink = 0.45f;     // metres that loose snow of a metre or more gives up when fully packed
	constexpr float PackRate = 0.4f;     // per metre of track rolled over it: one pass packs a cell to about 80%
	constexpr float LipShare = 0.25f;    // part of the displaced snow that is squeezed out sideways
	constexpr float LipWidth = 0.4f;
	const float Gain = 1.f - FMath::Exp(-PackRate * Travel);

	float Squeezed = 0;
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32, int32, float A, float)
	{
		const float Keep = Least(P, N, 0.05f);
		if (P.Ice[N] > 0 ? P.Depth[N] < Keep + 2e-3f : P.Depth[N] < Keep) return;   // bare ground and bare ice take no print; ice another player laid is rounded to the millimetre
		const float Packed = (1 - P.Pack[N]) * Gain;
		const float Sink = FMath::Min(MaxSink * Packed * FMath::Min(1.f, P.Depth[N]), P.Depth[N] - Keep);
		P.Depth[N] -= Sink;
		P.Pack[N] += Packed;
		P.Groom[N] = 0;
		if (bPrint)
		{
			P.Track[N] = 1;
			P.Odo[N] = Odometer + A;
		}
		Squeezed += Sink * CellArea * LipShare;
		CompactedVolume += Sink * CellArea * (1 - LipShare);
	});
	if (Squeezed <= 0) return;
	if (Thrown)
	{
		Squeezed *= 0.5f;
		*Thrown += Squeezed;
	}

	auto Outside = [&](float L) { return FMath::Abs(L) > T.HalfWidth; };
	int32 Lip = 0;
	ForEach(T, LipWidth, [&](FSnowPage&, int32, int32, int32, float, float L) { Lip += Outside(L); });
	if (!Lip)
	{
		CompactedVolume += Squeezed;
		return;
	}
	const float Each = Squeezed / (Lip * CellArea);
	ForEach(T, LipWidth, [&](FSnowPage& P, int32 N, int32, int32, float, float L) { if (Outside(L)) P.Depth[N] += Each; });
}

void FSnowField::Mill(const FSnowTool& T, TFunctionRef<void(const FVector2D&, float)> Loose)
{
	constexpr float Milled = 0.5f;   // packing of freshly chopped snow, which also marks a cell as already done
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32 IX, int32 IY, float, float)
	{
		if (P.Ice[N] > 0 || P.Depth[N] < 0.15f || FMath::Abs(P.Pack[N] - Milled) < 0.06f) return;
		const float Bite = FMath::FRandRange(0.015f, 0.055f);
		P.Depth[N] -= Bite;
		P.Pack[N] = Milled;
		P.Groom[N] = P.Track[N] = 0;
		Loose(FVector2D(IX * (double)Cell, IY * (double)Cell), Bite * CellArea);
	});
}

void FSnowField::Till(const FSnowTool& T)
{
	constexpr float Cover = 0.05f;
	struct FEdit { FSnowPage* P; int32 N; float Line, H, L; };
	static TArray<FEdit> Edits;
	Edits.Reset();
	double Sum = 0;
	ForEach(T, 0.6f, [&](FSnowPage& P, int32 N, int32, int32, float A, float L)
	{
		if (P.Depth[N] < Cover || P.Ice[N] > 0) return;   // the tiller rides over a rink
		// Groom fades over exactly one cell at the ends, so the edge of the corduroy is a clean line at any heading.
		const float Edge = FMath::Clamp((T.HalfWidth - FMath::Abs(L)) / Cell + 0.5f, 0.f, 1.f);
		if (Edge >= P.Groom[N])
		{
			P.Groom[N] = Edge;
			P.Lat[N] = L;   // carried past the end, so ridges interpolate cleanly up to it
		}
		if (FMath::Abs(L) > T.HalfWidth) return;
		const float Line = T.SlopeFwd * A + T.SlopeRight * L;
		Edits.Add({ &P, N, Line, 0, L });
		Sum += P.Ground[N] + P.Depth[N] - Line;
	});
	if (!Edits.Num()) return;

	// The tiller is a rigid bar: it draws the surface to a straight line across its width, at the height that keeps the
	// volume unchanged, so high ends are spread over the lane instead of being left as a ramp.
	const float Mean = Sum / Edits.Num();
	double Before = 0, After = 0;
	for (FEdit& E : Edits)
	{
		const float Old = E.P->Depth[E.N];
		E.H = FMath::Max(0.f, FMath::Lerp(Old, Mean + E.Line - E.P->Ground[E.N], 0.4f) - Cover);
		Before += Old - Cover;
		After += E.H;
	}
	const float Scale = After > 1e-6 ? Before / After : 0;
	for (const FEdit& E : Edits)
	{
		if (After > 1e-6) E.P->Depth[E.N] = Cover + E.H * Scale;
		E.P->Track[E.N] = 0;
		E.P->Pack[E.N] = 0.95f;   // firm, but the finished surface still takes a shallow print
	}
}

void FSnowField::Freeze(const FSnowTool& T, TFunctionRef<float(float, float)> Cover, EFreeze How)
{
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32, int32, float A, float L)
	{
		const float C = Cover(A, L);
		if (C <= 0) return;
		const float Top = FMath::Max(0.05f, T.Z - P.Ground[N]);
		P.Ice[N] = C;
		P.IceTop[N] = Top;
		if (How == EFreeze::Mark || (How == EFreeze::Under && P.Depth[N] >= Top)) return;
		// Water finds its own level: it fills what is low and takes the last bumps with it. That volume comes from the hose.
		CompactedVolume -= (Top - P.Depth[N]) * CellArea;
		P.Depth[N] = Top;
		P.Pack[N] = 1;
		P.Groom[N] = P.Track[N] = 0;
	});
}

void FSnowField::Thaw(const FSnowTool& T)
{
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32, int32, float, float) { P.Ice[N] = P.IceTop[N] = 0; });
}

float FSnowField::IceAt(double X, double Y) const
{
	int32 N;
	const FSnowPage* P = FindPage(FMath::RoundToInt32(X / Cell), FMath::RoundToInt32(Y / Cell), N);
	return P ? ClearIce(*P, N) : 0.f;
}

void FSnowField::Snowfall(float Metres)
{
	if (!Pages.Num()) return;
	TArray<FIntPoint> Keys;
	Pages.GenerateKeyArray(Keys);
	const int32 Count = FMath::Max(1, Keys.Num() / 60);
	const float Fall = Metres * Keys.Num() / Count;
	for (int32 K = 0; K < Count; ++K)
	{
		const FIntPoint Key = Keys[SnowfallCursor++ % Keys.Num()];
		FSnowPage& P = *Pages[Key];
		// It snows on every player's machine by itself, so none of this is news to the others.
		if (const TUniquePtr<FSnowShared>* S = Told.Find(Key))
			for (int32 N = 0; N < FSnowPage::Num; ++N)
			{
				if (P.Ice[N] <= 0) (*S)->Depth[N] += (P.Base[N] - (*S)->Depth[N]) * FMath::Min(1.f, Fall * 1.5f);
				else if (P.Depth[N] - P.IceTop[N] < 0.2f) (*S)->Depth[N] += Fall;
			}
		for (int32 N = 0; N < FSnowPage::Num; ++N)
		{
			// Fresh snow drifts back toward the natural surface rather than piling up forever.
			if (P.Ice[N] <= 0) P.Depth[N] += (P.Base[N] - P.Depth[N]) * FMath::Min(1.f, Fall * 1.5f);
			else if (P.Depth[N] - P.IceTop[N] < 0.2f)
			{
				// Ice has no natural depth of snow to return to: it simply gets covered, until someone clears it.
				P.Depth[N] += Fall;
				P.Pack[N] = FMath::Lerp(P.Pack[N], 0.2f, FMath::Min(1.f, Fall / 0.05f));
			}
			P.Groom[N] = FMath::Max(0.f, P.Groom[N] - Fall * 9);
			P.Track[N] = FMath::Max(0.f, P.Track[N] - Fall * 12);
			P.Pack[N] = FMath::Max(0.f, P.Pack[N] - Fall * 3);
		}
	}
}

double FSnowField::TotalSnowVolume() const
{
	double V = 0;
	for (const auto& It : Pages)
		for (int32 N = 0; N < FSnowPage::Num; ++N) V += (It.Value->Depth[N] - It.Value->Base[N]) * CellArea;
	return V;
}

void FSnowField::TakeDirty(TFunctionRef<void(const FBox2D&)> Fn)
{
	for (const FIntPoint& T : Dirty) Fn(FBox2D(FVector2D(T.X, T.Y) * DirtyTile, FVector2D(T.X + 1, T.Y + 1) * DirtyTile));
	Dirty.Reset();
}

void FSnowField::Sprinkle(const FVector2D& At, float Radius, float Volume, float Firmness)
{
	FSnowTool T;
	T.Center = At;
	T.Fwd = FVector2D(1, 0);
	T.HalfWidth = T.HalfLength = Radius;
	auto W = [&](float A, float L) { const float D = 1 - (A * A + L * L) / (Radius * Radius); return D > 0 ? D * D : 0.f; };
	float Sum = 0;
	ForEach(T, 0, [&](FSnowPage&, int32, int32, int32, float A, float L) { Sum += W(A, L); });
	if (Sum <= 0) return;
	const float K = Volume / (Sum * CellArea);
	ForEach(T, 0, [&](FSnowPage& P, int32 N, int32, int32, float A, float L)
	{
		const float Add = W(A, L) * K;
		if (Add <= 0) return;
		P.Depth[N] += Add;
		P.Pack[N] = FMath::Lerp(P.Pack[N], Firmness, FMath::Min(1.f, Add / 0.12f));
		P.Groom[N] = FMath::Max(0.f, P.Groom[N] - Add * 14);
		P.Track[N] = FMath::Max(0.f, P.Track[N] - Add * 14);
	});
}

void FSnowField::Serialize(FArchive& Ar)
{
	int32 Num = Pages.Num();
	Ar << Num << CompactedVolume;
	auto Cells = [&Ar](FSnowPage& P)
	{
		Ar.Serialize(P.Depth, sizeof(P.Depth) + sizeof(P.Groom) + sizeof(P.Track) + sizeof(P.Pack) + sizeof(P.Lat) + sizeof(P.Odo));
	};
	static_assert(STRUCT_OFFSET(FSnowPage, Odo) - STRUCT_OFFSET(FSnowPage, Depth) == 5 * sizeof(FSnowPage::Depth), "live arrays must stay contiguous");
	if (Ar.IsLoading())
	{
		Pages.Reset();
		LastKey = FIntPoint(MAX_int32, MAX_int32);
		LastPage = nullptr;
		for (int32 K = 0; K < Num && !Ar.IsError(); ++K)
		{
			FIntPoint Key;
			Ar << Key;
			TUniquePtr<FSnowPage> P = MakePage(Key);
			Cells(*P);
			Pages.Add(Key, MoveTemp(P));
		}
		return;
	}
	for (auto& It : Pages)
	{
		Ar << It.Key;
		Cells(*It.Value);
	}
}

// --- Several players

static uint8 Byte(float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V * 255), 0, 255); }
static int16 Milli(float V) { return (int16)FMath::Clamp(FMath::RoundToInt32(V * 1000), -32000, 32000); }

uint32 FSnowField::Fingerprint() const { return FCrc::MemCrc32(Map.GetData(), Map.Num() * sizeof(float)); }

void FSnowField::Share(bool bOn)
{
	if (bOn == bShared) return;
	bShared = bOn;
	Untold.Reset();
	Told.Reset();
	if (!bOn) return;
	for (const auto& It : Pages)
	{
		const FSnowPage& P = *It.Value;
		FSnowShared& S = ToldPage(It.Key, P);
		for (int32 N = 0; N < FSnowPage::Num; ++N)
		{
			S.Depth[N] = P.Depth[N];
			S.Odo[N] = P.Odo[N];
			S.Lat[N] = Milli(P.Lat[N]);
			S.Groom[N] = Byte(P.Groom[N]);
			S.Track[N] = Byte(P.Track[N]);
			S.Pack[N] = Byte(P.Pack[N]);
		}
	}
}

/** A page nobody has mentioned yet is known to everyone as untouched snow. */
FSnowShared& FSnowField::ToldPage(FIntPoint Key, const FSnowPage& P)
{
	TUniquePtr<FSnowShared>& S = Told.FindOrAdd(Key);
	if (!S)
	{
		S = MakeUnique<FSnowShared>();
		FMemory::Memzero(*S);
		FMemory::Memcpy(S->Depth, P.Base, sizeof(S->Depth));
	}
	return *S;
}

void FSnowField::TakeChanges(TFunctionRef<void(const TArray<uint8>&)> Send)
{
	constexpr int32 Side = 16;   // cells along a dirty tile
	static_assert(Side * Snow::Cell == DirtyTile);
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	auto Flush = [&]
	{
		if (Bytes.Num()) Send(Bytes);
		Bytes.Reset();
		Ar.Seek(0);
	};
	for (const FIntPoint& T : Untold)
	{
		const FIntPoint Key(T.X >> 2, T.Y >> 2);
		const TUniquePtr<FSnowPage>* Page = Pages.Find(Key);
		if (!Page) continue;
		const FSnowPage& P = **Page;
		FSnowShared& S = ToldPage(Key, P);
		uint8 Cells[Side * Side];
		int32 Num = 0;
		auto At = [&](int32 C) { return ((T.Y * Side + C / Side) & 63) * PageCells + ((T.X * Side + C % Side) & 63); };
		for (int32 C = 0; C < Side * Side; ++C)
		{
			const int32 N = At(C);
			const uint8 G = Byte(P.Groom[N]), K = Byte(P.Track[N]);
			if (Milli(P.Depth[N] - S.Depth[N]) || G != S.Groom[N] || K != S.Track[N] || Byte(P.Pack[N]) != S.Pack[N] || (G && Milli(P.Lat[N]) != S.Lat[N]) || (K && P.Odo[N] != S.Odo[N])) Cells[Num++] = C;
		}
		if (!Num) continue;
		int16 X = T.X, Y = T.Y;
		uint8 Last = Num - 1;
		Ar << X << Y << Last;
		for (int32 I = 0; I < Num; ++I)
		{
			const int32 N = At(Cells[I]);
			int16 D = Milli(P.Depth[N] - S.Depth[N]);
			S.Depth[N] += D * 0.001f;   // what rounding leaves over goes with the next change
			S.Groom[N] = Byte(P.Groom[N]);
			S.Track[N] = Byte(P.Track[N]);
			S.Pack[N] = Byte(P.Pack[N]);
			S.Lat[N] = Milli(P.Lat[N]);
			S.Odo[N] = P.Odo[N];
			Ar << Cells[I] << D << S.Groom[N] << S.Track[N] << S.Pack[N];
			if (S.Groom[N]) Ar << S.Lat[N];
			if (S.Track[N]) Ar << S.Odo[N];
		}
		if (Bytes.Num() > 48 * 1024) Flush();
	}
	Untold.Reset();
	Flush();
}

bool FSnowField::ApplyChanges(const TArray<uint8>& Bytes)
{
	constexpr int32 Side = 16, Limit = int32(WorldHalf / DirtyTile);
	FMemoryReader Ar(Bytes);
	while (Ar.Tell() < Ar.TotalSize())
	{
		int16 X = 0, Y = 0;
		uint8 Last = 0;
		Ar << X << Y << Last;
		if (Ar.IsError() || X < -Limit || X >= Limit || Y < -Limit || Y >= Limit) return false;
		Dirty.Add(FIntPoint(X, Y));
		for (int32 I = 0; I <= Last; ++I)
		{
			uint8 C = 0, G = 0, K = 0, Pk = 0;
			int16 D = 0, Lat = 0;
			float Odo = 0;
			Ar << C << D << G << K << Pk;
			if (G) Ar << Lat;
			if (K) Ar << Odo;
			if (Ar.IsError() || !FMath::IsFinite(Odo)) return false;
			int32 N;
			FSnowPage& P = TouchPage(X * Side + C % Side, Y * Side + C / Side, N);
			P.Depth[N] += D * 0.001f;
			if (P.Depth[N] < 0)
			{
				P.Depth[N] = 0;      // both dug the same snow. The others hear about the correction.
				if (bShared) Untold.Add(FIntPoint(X, Y));
			}
			P.Groom[N] = G / 255.f;
			P.Track[N] = K / 255.f;
			P.Pack[N] = Pk / 255.f;
			if (G) P.Lat[N] = Lat * 0.001f;
			if (K) P.Odo[N] = Odo;
			if (!bShared) continue;
			FSnowShared& S = ToldPage(LastKey, P);
			S.Depth[N] += D * 0.001f;
			S.Groom[N] = G;
			S.Track[N] = K;
			S.Pack[N] = Pk;
			if (G) S.Lat[N] = Lat;
			if (K) S.Odo[N] = Odo;
		}
	}
	return true;
}

void FSnowField::Snapshot(FArchive& Ar)
{
	int32 Num = Pages.Num();
	Ar << Num;
	TArray<FIntPoint> Keys;
	if (Ar.IsSaving()) Pages.GenerateKeyArray(Keys);
	else
	{
		Pages.Reset();
		LastKey = FIntPoint(MAX_int32, MAX_int32);
		LastPage = nullptr;
	}
	// Layer by layer, which packs far better than cell by cell.
	TArray<int16> Wide;
	TArray<uint8> Thin;
	TArray<float> Odo;
	Wide.SetNumZeroed(FSnowPage::Num);
	Thin.SetNumZeroed(FSnowPage::Num);
	Odo.SetNumZeroed(FSnowPage::Num);
	for (int32 K = 0; K < Num && !Ar.IsError(); ++K)
	{
		FIntPoint Key = Ar.IsSaving() ? Keys[K] : FIntPoint::ZeroValue;
		Ar << Key;
		TUniquePtr<FSnowPage> New = Ar.IsSaving() ? nullptr : MakePage(Key);
		FSnowPage& P = New ? *New : *Pages[Key];
		if (Ar.IsSaving()) for (int32 N = 0; N < FSnowPage::Num; ++N) Wide[N] = Milli(P.Depth[N] - P.Base[N]);
		Ar.Serialize(Wide.GetData(), Wide.Num() * sizeof(int16));
		if (New) for (int32 N = 0; N < FSnowPage::Num; ++N) P.Depth[N] = FMath::Max(0.f, P.Base[N] + Wide[N] * 0.001f);
		for (float* Layer : { P.Groom, P.Track, P.Pack })
		{
			if (!New) for (int32 N = 0; N < FSnowPage::Num; ++N) Thin[N] = Byte(Layer[N]);
			Ar.Serialize(Thin.GetData(), Thin.Num());
			if (New) for (int32 N = 0; N < FSnowPage::Num; ++N) Layer[N] = Thin[N] / 255.f;
		}
		if (!New) for (int32 N = 0; N < FSnowPage::Num; ++N)
		{
			Wide[N] = P.Groom[N] > 0 ? Milli(P.Lat[N]) : 0;
			Odo[N] = P.Track[N] > 0 ? P.Odo[N] : 0;
		}
		Ar.Serialize(Wide.GetData(), Wide.Num() * sizeof(int16));
		Ar.Serialize(Odo.GetData(), Odo.Num() * sizeof(float));
		if (!New) continue;
		for (int32 N = 0; N < FSnowPage::Num; ++N) P.Lat[N] = Wide[N] * 0.001f;
		FMemory::Memcpy(P.Odo, Odo.GetData(), sizeof(P.Odo));
		Pages.Add(Key, MoveTemp(New));
	}
}
