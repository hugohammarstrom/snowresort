#include "SnowPark.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "ProceduralMeshComponent.h"
#include "SnowRink.h"
#include "SnowTerrain.h"

static constexpr float SideSlope = 0.8f;   // the flanks lie at about the angle snow rests at

float FSnowDesign::Height() const
{
	static constexpr float H[4][3] = { { 0.8f, 1.4f, 2.2f }, { 0.8f, 1.4f, 2.1f }, { 0.5f, 0.9f, 1.3f }, { 0.8f, 1.3f, 1.9f } };
	return H[(int32)Kind][Size];
}
float FSnowDesign::HalfWidth() const
{
	static constexpr float W[3] = { 3.f, 3.3f, 3.8f };
	return W[Size];
}
float FSnowDesign::Ramp() const { return Kind == EFeature::Berm ? 3.f : Height() * 5.6f; }
float FSnowDesign::Length() const
{
	static constexpr float Table[3] = { 3.f, 6.f, 9.f };
	switch (Kind)
	{
	case EFeature::Kicker: return Ramp() + Height() / SideSlope;
	case EFeature::Tabletop: return Ramp() + Table[Size] + Height() * 3.6f;
	case EFeature::Roller: return Height() * 9.f;
	default: return 14.f + 5.f * Size;
	}
}

float FSnowDesign::Profile(float A, float L) const
{
	const float H = Height(), R = Ramp(), Len = Length(), W = HalfWidth();
	if (A < 0 || A > Len) return 0;
	float Z = 0;
	switch (Kind)
	{
	case EFeature::Kicker:
		// The transition steepens toward the lip, then the back falls away.
		Z = A < R ? H * FMath::Square(A / R) : H - (A - R) * SideSlope;
		break;
	case EFeature::Tabletop:
	{
		const float Land = Len - H * 3.6f;
		if (A < R) Z = H * FMath::Pow(A / R, 1.7f);
		else if (A < Land) Z = H * 0.94f;
		else Z = H * 0.94f * (0.5f + 0.5f * FMath::Cos(PI * (A - Land) / (Len - Land)));
		break;
	}
	case EFeature::Roller:
		Z = H * FMath::Square(FMath::Sin(PI * A / Len));
		break;
	default:
	{
		// A wall rising steadily to one side, faded in and out along its length.
		const float S = bMirror ? -L : L, Ends = FMath::SmoothStep(0.f, R, A) * FMath::SmoothStep(0.f, R, Len - A);
		Z = S < -W ? 0 : S < W ? H * (S + W) / (2 * W) : H - (S - W) * SideSlope;
		return FMath::Max(0.f, Z * Ends);
	}
	}
	return FMath::Max(0.f, Z - FMath::Max(0.f, FMath::Abs(L) - W) * SideSlope);
}

FVector2D FSnowDesign::ToLocal(const FVector2D& P) const
{
	const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
	const FVector2D D = P - Origin;
	return FVector2D(D.X * C + D.Y * S, D.Y * C - D.X * S);
}
FVector2D FSnowDesign::ToWorld(float A, float L) const
{
	const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
	return Origin + FVector2D(A * C - L * S, A * S + L * C);
}

bool FSnowDesign::HeightAt(const FVector2D& P, float& Out) const
{
	const FVector2D Q = ToLocal(P);
	if (Q.X < 0 || Q.X > Length() || FMath::Abs(Q.Y) > Reach()) return false;
	Out = Plane.X + Plane.Y * Q.X + Plane.Z * Q.Y + Profile(Q.X, Q.Y);
	return true;
}

void FSnowDesign::Seat(const FSnowField& Field)
{
	const float Len = Length(), W = HalfWidth(), Mid = Len / 2;
	double Z = 0, ZA = 0, ZL = 0, AA = 0, LL = 0;
	constexpr int32 N = 6;
	for (int32 I = -N; I <= N; ++I)
		for (int32 J = -N; J <= N; ++J)
		{
			const float A = Mid * I / N, L = W * J / N;
			const FVector2D P = ToWorld(Mid + A, L);
			// Powder will be packed down before anything stands on it.
			const float S = Field.SurfaceAt(P.X, P.Y) - 0.3f * (1 - Field.PackAt(P.X, P.Y));
			Z += S; ZA += S * A; ZL += S * L; AA += A * A; LL += L * L;
		}
	Plane.Y = ZA / AA;
	Plane.Z = ZL / LL;
	Plane.X = Z / FMath::Square(2 * N + 1) - Plane.Y * Mid;
}

void FSnowDesign::Measure(const FSnowField& Field)
{
	constexpr float Step = 0.5f;
	double Need = 0, Have = 0;
	for (float A = Step / 2; A < Length(); A += Step)
		for (float L = -Reach(); L <= Reach(); L += Step)
		{
			const float H = Profile(A, L);
			if (H < 0.03f) continue;
			const FVector2D P = ToWorld(A, L);
			Need += H;
			Have += FMath::Clamp(Field.SurfaceAt(P.X, P.Y) - (Plane.X + Plane.Y * A + Plane.Z * L), 0.f, H);
		}
	Built = Need > 0 ? Have / Need : 0;
	Missing = (Need - Have) * Step * Step;
}

FString FSnowDesign::Name() const
{
	static const TCHAR* K[] = { TEXT("Kicker"), TEXT("Tabletop"), TEXT("Roller"), TEXT("Berm") };
	static const TCHAR* S[] = { TEXT("Small"), TEXT("Medium"), TEXT("Large") };
	return FString::Printf(TEXT("%s %s"), S[Size], *FString(K[(int32)Kind]).ToLower());
}

void FSnowDesign::Serialize(FArchive& Ar)
{
	uint8 K = (uint8)Kind;
	Ar << K << Size << bMirror << Origin << Yaw << Plane;
	Kind = (EFeature)FMath::Min<uint8>(K, (uint8)EFeature::Count - 1);
	Size = FMath::Clamp(Size, 0, 2);
}

ASnowPark::ASnowPark()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

UStaticMeshComponent* ASnowPark::NewOutline()
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	C->RegisterComponent();
	return C;
}

void ASnowPark::Init(ASnowTerrain* InTerrain)
{
	Terrain = InTerrain;
	Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	Ghost = NewOutline();
	Ghost->SetVisibility(false);
	StakeMesh = NewOutline();
	GradeMap = NewObject<UProceduralMeshComponent>(this);
	GradeMap->SetupAttachment(RootComponent);
	GradeMap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GradeMap->SetCastShadow(false);
	GradeMap->RegisterComponent();
	GradeMap->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Grade.M_Grade")));
	GradeMap->SetMaterial(1, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_GradeLine.M_GradeLine")));
}

void ASnowPark::Draw(UStaticMeshComponent* C, const FSnowDesign& D, FColor Color)
{
	// Ribs and rails lie just above the finished surface, so snow rising to them shows how close it is.
	FMeshKit K;
	const float Len = D.Length(), W = D.HalfWidth(), Out = D.Reach();
	auto P = [&](float A, float L) { return FVector(A, L, D.Plane.Y * A + D.Plane.Z * L + D.Profile(A, L) + 0.05); };
	auto Run = [&](FVector A, FVector B) { K.Cyl(A, B, 0.045f, 0.045f, 4, Color); };
	const int32 Steps = FMath::CeilToInt32(Len / 0.7f);
	for (const float L : { -W, 0.f, W })
		for (int32 I = 0; I < Steps; ++I) Run(P(Len * I / Steps, L), P(Len * (I + 1) / Steps, L));
	auto Rib = [&](float A)
	{
		const float X[] = { -Out, -W, -W / 2, 0, W / 2, W, Out };
		for (int32 I = 0; I < 6; ++I) Run(P(A, X[I]), P(A, X[I + 1]));
	};
	for (float A = 0.01f; A < Len; A += 1.4f) Rib(A);
	if (D.Kind == EFeature::Kicker || D.Kind == EFeature::Tabletop) Rib(D.Ramp());
	Rib(Len - 0.01f);
	C->SetStaticMesh(K.Build(this, Toon));
	C->SetWorldLocationAndRotation(FVector(D.Origin, D.Plane.X) * 100, FRotator(0, D.Yaw, 0));
}

void FGradeLine::Rebuild()
{
	Curve.Reset();
	Bounds = FBox2D(ForceInit);
	for (int32 I = 0; I + 1 < Stakes.Num(); ++I)
	{
		const FVector &B = Stakes[I], &C = Stakes[I + 1];
		const FVector A = I ? Stakes[I - 1] : B * 2 - C, D = I + 2 < Stakes.Num() ? Stakes[I + 2] : C * 2 - B;
		const int32 N = FMath::Max(1, FMath::RoundToInt32(FVector2D::Distance(FVector2D(B), FVector2D(C))));
		// Tangents scaled to the span, so uneven stake spacing does not make the grade overshoot.
		const double LB = FMath::Max(0.1, FVector::Dist(A, B)), LC = FMath::Max(0.1, FVector::Dist(B, C)), LD = FMath::Max(0.1, FVector::Dist(C, D));
		const FVector T0 = ((B - A) / LB + (C - B) / LC) * 0.5 * LC, T1 = ((C - B) / LC + (D - C) / LD) * 0.5 * LC;
		for (int32 K = 0; K < N; ++K) Curve.Add(FMath::CubicInterp(B, T0, C, T1, K / double(N)));
	}
	if (Stakes.Num() > 1) Curve.Add(Stakes.Last());
	for (const FVector& P : Curve) Bounds += FVector2D(P);
	if (Bounds.bIsValid) Bounds = Bounds.ExpandBy(40);
}

bool FGradeLine::Project(const FVector2D& P, float& Along, float& Dist, float& Z) const
{
	if (Curve.Num() < 2 || !Bounds.IsInside(P)) return false;
	double Best = MAX_dbl;
	for (int32 I = 0; I + 1 < Curve.Num(); ++I)
	{
		const FVector2D A(Curve[I]), D = FVector2D(Curve[I + 1]) - A;
		const double T = FMath::Clamp(((P - A) | D) / FMath::Max(1e-6, D.SizeSquared()), 0.0, 1.0), S = FVector2D::DistSquared(P, A + D * T);
		if (S >= Best) continue;
		Best = S;
		Along = I + T;
		Z = FMath::Lerp(Curve[I].Z, Curve[I + 1].Z, T);
	}
	Dist = FMath::Sqrt(Best);
	return true;
}

bool FGradeLine::HeightAt(const FVector2D& P, float& Out) const
{
	float Along, Dist;
	return Project(P, Along, Dist, Out) && Dist <= HalfWidth;
}

FVector FGradeLine::PointAt(float Along) const
{
	const float T = FMath::Clamp(Along, 0.f, Curve.Num() - 1.001f);
	return FMath::Lerp(Curve[(int32)T], Curve[(int32)T + 1], FMath::Frac(T));
}

void FGradeLine::Measure(const FSnowField& Field)
{
	int32 Good = 0, All = 0;
	for (int32 I = 0; I + 1 < Curve.Num(); ++I)
	{
		const FVector2D D = FVector2D(Curve[I + 1] - Curve[I]).GetSafeNormal(), R(-D.Y, D.X);
		for (const float L : { -2.f, 0.f, 2.f })
		{
			const FVector2D P = FVector2D(Curve[I]) + R * L;
			++All;
			Good += FMath::Abs(Field.SurfaceAt(P.X, P.Y) - Curve[I].Z) < Slack;
		}
	}
	OnGrade = All ? Good / float(All) : 0;
}

bool ASnowPark::GuideAt(const FVector2D& P, float& Out) const
{
	for (int32 I = Designs.Num() - 1; I >= 0; --I) if (Designs[I].HeightAt(P, Out)) return true;
	for (int32 I = Lines.Num() - 1; I >= 0; --I) if (Lines[I].HeightAt(P, Out)) return true;
	if (Rinks) for (const FRink& R : *Rinks) if (R.HeightAt(P, Out)) return true;
	return false;
}

bool ASnowPark::PlantStake(const FVector& At)
{
	if (bLineOpen && Lines.Num() && FVector2D::Distance(FVector2D(Lines.Last().Stakes.Last()), FVector2D(At)) < 2) return false;
	if (!bLineOpen || !Lines.Num() || FVector2D::Distance(FVector2D(Lines.Last().Stakes.Last()), FVector2D(At)) > 120) Lines.AddDefaulted();
	bLineOpen = true;
	Lines.Last().Stakes.Add(At);
	Lines.Last().Rebuild();
	bStakesDirty = true;
	return true;
}

bool ASnowPark::NearestStake(const FVector2D& P, float MaxDist, int32& Line, int32& Stake) const
{
	double Best = MaxDist;
	Line = INDEX_NONE;
	for (int32 I = 0; I < Lines.Num(); ++I)
		for (int32 K = 0; K < Lines[I].Stakes.Num(); ++K)
			if (const double D = FVector2D::Distance(P, FVector2D(Lines[I].Stakes[K])); D < Best)
			{
				Best = D;
				Line = I;
				Stake = K;
			}
	return Line != INDEX_NONE;
}

void ASnowPark::MoveStake(int32 Line, int32 Stake, float Dz)
{
	Lines[Line].Stakes[Stake].Z += Dz;
	Lines[Line].Rebuild();
	bStakesDirty = true;
}

void ASnowPark::RemoveStake(int32 Line, int32 Stake)
{
	Lines[Line].Stakes.RemoveAt(Stake);
	if (Lines[Line].Stakes.Num()) Lines[Line].Rebuild();
	else
	{
		if (Line == Lines.Num() - 1) bLineOpen = false;
		Lines.RemoveAt(Line);
	}
	bStakesDirty = true;
}

int32 ASnowPark::NearestLine(const FVector2D& P, float MaxDist) const
{
	int32 Best = INDEX_NONE;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		float Along, Dist, Z;
		if (!Lines[I].Project(P, Along, Dist, Z) || Dist > MaxDist) continue;
		MaxDist = Dist;
		Best = I;
	}
	return Best;
}

void ASnowPark::DrawStakes()
{
	bStakesDirty = false;
	SpreadGrade();
	GradeTimer = 1;
	StakeMesh->SetVisibility(Lines.Num() > 0);
	if (!Lines.Num()) return;
	// Built about the first stake to keep vertex positions small.
	const FVector Org = Lines[0].Stakes[0];
	const FColor Wood(222, 178, 112);
	FMeshKit K;
	for (const FGradeLine& G : Lines)
	{
		for (const FVector& St : G.Stakes)
		{
			const FVector P = St - Org;
			K.Box(P + FVector(0, 0, 0.1), FVector(0.045, 0.045, 1.5), Wood, 0.01f);
			K.Box(P + FVector(0, 0, 1.5), FVector(0.06, 0.06, 0.14), Pal::Orange, 0.015f);
			K.Box(P + FVector(0, 0, 0.03), FVector(0.3, 0.3, 0.03), Pal::Orange, 0.01f);     // the grade mark
		}
	}
	StakeMesh->SetStaticMesh(K.Build(this, Toon));
	StakeMesh->SetWorldLocation(Org * 100);
}

void ASnowPark::SpreadGrade()
{
	Points.Reset();
	Cells.Reset();
	TMap<FIntPoint, int32> At;
	TArray<double> Best;
	constexpr double C = Snow::Cell, Reach = FGradeLine::HalfWidth + 1.5 * Snow::Cell;
	for (const FGradeLine& G : Lines)
		for (int32 I = 0; I + 1 < G.Curve.Num(); ++I)
		{
			const FVector2D A(G.Curve[I]), D = FVector2D(G.Curve[I + 1]) - A;
			const double Len2 = FMath::Max(1e-6, D.SizeSquared());
			const FBox2D B = (FBox2D(A, A) + FVector2D(G.Curve[I + 1])).ExpandBy(Reach);
			const bool bFirst = I == 0, bLast = I + 2 == G.Curve.Num();
			for (int32 Y = FMath::CeilToInt32(B.Min.Y / C); Y * C <= B.Max.Y; ++Y)
				for (int32 X = FMath::CeilToInt32(B.Min.X / C); X * C <= B.Max.X; ++X)
				{
					const FVector2D P(X * C, Y * C);
					const double Raw = ((P - A) | D) / Len2, T = FMath::Clamp(Raw, 0.0, 1.0), S = FVector2D::Distance(P, A + D * T);
					// Square ends, at the first and last stake.
					if (S > Reach || (bFirst && Raw < -0.15) || (bLast && Raw > 1.15)) continue;
					const float Want = FMath::Lerp(G.Curve[I].Z, G.Curve[I + 1].Z, T);
					if (const int32* Old = At.Find({ X, Y }))
					{
						if (S < Best[*Old]) { Best[*Old] = S; Points[*Old] = { P, Want, float(S / FGradeLine::HalfWidth) }; }
						continue;
					}
					At.Add({ X, Y }, Points.Num());
					Points.Add({ P, Want, float(S / FGradeLine::HalfWidth) });
					Best.Add(S);
				}
		}
	if (Rinks) for (const FRink& R : *Rinks)
	{
		if (R.Flood > 0) continue;   // finished: the ice speaks for itself
		const double Out = R.HalfLength() + R.HalfWidth();
		for (int32 Y = FMath::CeilToInt32((R.Pos.Y - Out) / C); Y * C <= R.Pos.Y + Out; ++Y)
			for (int32 X = FMath::CeilToInt32((R.Pos.X - Out) / C); X * C <= R.Pos.X + Out; ++X)
			{
				const FVector2D P(X * C, Y * C);
				const float Off = R.Outside(P);
				if (Off > 1.5 * C || At.Contains({ X, Y })) continue;
				At.Add({ X, Y }, Points.Num());
				Points.Add({ P, R.Z, 1 + Off / R.HalfWidth() });
			}
	}
	for (const TPair<FIntPoint, int32>& K : At)
	{
		const int32 *R = At.Find(K.Key + FIntPoint(1, 0)), *U = At.Find(K.Key + FIntPoint(0, 1)), *V = At.Find(K.Key + FIntPoint(1, 1));
		if (R && U && V) Cells.Add(FIntVector4(K.Value, *R, *U, *V));
	}
}

void ASnowPark::DrawGrade()
{
	if (bStakesDirty) DrawStakes();
	GradeTimer = 0;
	High = Low = OnIt = 0;
	const bool bShow = bGradeMap && Cells.Num() > 0;
	GradeMap->SetVisibility(bShow);
	if (!bShow) return;
	const FSnowField& F = Terrain->Field;
	constexpr double Near = 45, Far = 120;
	const FVector Org(Points[0].P, Points[0].Want);
	static TArray<FVector> V;
	static TArray<FVector2D> UV;
	static TArray<int32> Tri, Slot;
	const TArray<FVector> NoN;
	const TArray<FColor> NoC;
	const TArray<FProcMeshTangent> NoT;
	V.Reset(); UV.Reset(); Tri.Reset();
	Slot.Init(INDEX_NONE, Points.Num());
	auto Vertex = [&](int32 K)
	{
		if (Slot[K] != INDEX_NONE) return Slot[K];
		const FGradePoint& Q = Points[K];
		const float S = F.SurfaceAt(Q.P.X, Q.P.Y), E = S - Q.Want;
		if (Q.Side <= 1) ++(FMath::Abs(E) < FGradeLine::Slack ? OnIt : E > 0 ? High : Low);
		// Just clear of the snow, a little more with distance where the snow itself is drawn coarser.
		V.Add((FVector(Q.P, S + 0.035 + 0.003 * FVector2D::Distance(Q.P, Viewer)) - Org) * 100);
		UV.Add(FVector2D(E, Q.Side));
		return Slot[K] = V.Num() - 1;
	};
	for (const FIntVector4& C : Cells)
	{
		if (FVector2D::DistSquared(Points[C.X].P, Viewer) > Near * Near) continue;
		const int32 A = Vertex(C.X), R = Vertex(C.Y), U = Vertex(C.Z), D = Vertex(C.W);
		Tri.Append({ A, U, R, R, U, D });
	}
	GradeMap->SetWorldLocation(Org * 100);
	if (Tri.Num()) GradeMap->CreateMeshSection(0, V, Tri, NoN, UV, NoC, NoT, false);
	else GradeMap->ClearMeshSection(0);

	// The planned surface itself, strung up as lines: centre, both edges and a rung every other metre.
	V.Reset(); UV.Reset(); Tri.Reset();
	auto Off = [&](const FVector& P) { return F.SurfaceAt(P.X, P.Y) - float(P.Z); };
	auto Run = [&](const FVector& A, const FVector& B)
	{
		const double D = FVector2D::Distance(FVector2D(A), Viewer);
		if (D > Far) return;
		const double H = 0.022 + 0.0011 * D;
		const FVector Fwd = (B - A).GetSafeNormal(), Side = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal() * H, Lift(0, 0, 0.03);
		const float EA = Off(A), EB = Off(B);
		for (const FVector& W : { Side, FVector(0, 0, H) })
		{
			const int32 N = V.Num();
			for (const FVector& P : { A - W, A + W, B - W, B + W }) V.Add((P + Lift - Org) * 100);
			UV.Append({ FVector2D(EA, 0), FVector2D(EA, 0), FVector2D(EB, 0), FVector2D(EB, 0) });
			Tri.Append({ N, N + 1, N + 2, N + 2, N + 1, N + 3 });
		}
	};
	for (const FGradeLine& G : Lines)
		for (int32 I = 0; I < G.Curve.Num() && G.Curve.Num() > 1; ++I)
		{
			auto Rail = [&](int32 K, double L)
			{
				const FVector2D D = FVector2D(G.Curve[FMath::Min(K + 1, G.Curve.Num() - 1)] - G.Curve[FMath::Max(K - 1, 0)]).GetSafeNormal();
				return G.Curve[K] + FVector(-D.Y * L, D.X * L, 0);
			};
			constexpr double W = FGradeLine::HalfWidth;
			if (I + 1 < G.Curve.Num()) for (const double L : { -W, 0.0, W }) Run(Rail(I, L), Rail(I + 1, L));
			if (I % 2 == 0 || I + 1 == G.Curve.Num()) for (int32 K = 0; K < 4; ++K) Run(Rail(I, W * (K / 2.0 - 1)), Rail(I, W * ((K + 1) / 2.0 - 1)));
		}
	if (Tri.Num()) GradeMap->CreateMeshSection(1, V, Tri, NoN, UV, NoC, NoT, false);
	else GradeMap->ClearMeshSection(1);
}

void ASnowPark::SerializeStakes(FArchive& Ar)
{
	int32 N = Lines.Num();
	Ar << N;
	if (Ar.IsLoading())
	{
		Lines.Reset();
		bLineOpen = false;
	}
	for (int32 I = 0; I < N && !Ar.IsError(); ++I)
	{
		if (Ar.IsLoading()) Lines.AddDefaulted();
		Ar << Lines[I].Stakes;
		if (Ar.IsLoading()) Lines[I].Rebuild();
	}
	if (Ar.IsLoading()) Lines.RemoveAll([](const FGradeLine& G) { return !G.Stakes.Num(); });
	bStakesDirty = true;
}

int32 ASnowPark::Nearest(const FVector2D& P, float MaxDist) const
{
	int32 Best = INDEX_NONE;
	double D = MaxDist;
	for (int32 I = 0; I < Designs.Num(); ++I)
		if (const double S = FVector2D::Distance(P, Designs[I].ToWorld(Designs[I].Length() / 2, 0)); S < D)
		{
			D = S;
			Best = I;
		}
	return Best;
}

void ASnowPark::Place()
{
	Preview.Seat(Terrain->Field);
	Preview.Measure(Terrain->Field);
	Designs.Add(Preview);
	Outlines.Add(NewOutline());
	Draw(Outlines.Last(), Preview, FColor(255, 150, 30, 0));
	bPlanning = false;
}

bool ASnowPark::RemoveNearest(const FVector2D& P)
{
	const int32 I = Nearest(P, 25);
	if (I == INDEX_NONE) return false;
	RemoveDesign(I);
	return true;
}

void ASnowPark::RemoveDesign(int32 I)
{
	Outlines[I]->DestroyComponent();
	Outlines.RemoveAt(I);
	Designs.RemoveAt(I);
}

int32 ASnowPark::SetDesign(const FSnowDesign& D)
{
	int32 I = Designs.IndexOfByPredicate([&](const FSnowDesign& O) { return O.Id == D.Id; });
	if (I == INDEX_NONE)
	{
		I = Designs.AddDefaulted();
		Outlines.Add(NewOutline());
	}
	Designs[I] = D;
	Designs[I].Measure(Terrain->Field);
	Draw(Outlines[I], D, FColor(255, 150, 30, 0));
	return I;
}

int32 ASnowPark::SetLine(uint32 Id, const TArray<FVector>& Stakes)
{
	int32 I = Lines.IndexOfByPredicate([Id](const FGradeLine& L) { return L.Id == Id; });
	if (I == INDEX_NONE)
	{
		I = bLineOpen ? Lines.Num() - 1 : Lines.Num();   // the line being staked here stays last
		Lines.InsertDefaulted(I);
		Lines[I].Id = Id;
	}
	Lines[I].Stakes = Stakes;
	Lines[I].Rebuild();
	bStakesDirty = true;
	return I;
}

void ASnowPark::RemoveLine(int32 I)
{
	if (I == Lines.Num() - 1) bLineOpen = false;
	Lines.RemoveAt(I);
	bStakesDirty = true;
}

void ASnowPark::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Terrain) return;
	Ghost->SetVisibility(bPlanning);
	GhostTimer += Dt;
	if (bPlanning && GhostTimer > 0.07f)
	{
		GhostTimer = 0;
		Preview.Seat(Terrain->Field);
		Preview.Measure(Terrain->Field);
		Draw(Ghost, Preview, FColor(40, 200, 255, 0));
	}
	if (bStakesDirty) DrawStakes();
	GradeTimer += Dt;
	if (GradeTimer > 0.2f) DrawGrade();
	Timer += Dt;
	if (Timer < 0.5f) return;
	Timer = 0;
	for (FGradeLine& G : Lines) G.Measure(Terrain->Field);
	for (int32 I = 0; I < Designs.Num(); ++I)
	{
		Designs[I].Measure(Terrain->Field);
		Outlines[I]->SetVisibility(Designs[I].Built < 0.97f);   // done: let the jump speak for itself
	}
}

void ASnowPark::Serialize(FArchive& Ar)
{
	int32 N = Designs.Num();
	Ar << N;
	if (Ar.IsLoading())
	{
		for (UStaticMeshComponent* C : Outlines) C->DestroyComponent();
		Outlines.Reset();
		Designs.Reset();
	}
	for (int32 I = 0; I < N && !Ar.IsError(); ++I)
	{
		if (Ar.IsLoading()) Designs.AddDefaulted();
		Designs[I].Serialize(Ar);
		if (Ar.IsLoading())
		{
			Outlines.Add(NewOutline());
			Draw(Outlines.Last(), Designs[I], FColor(255, 150, 30, 0));
		}
	}
}
