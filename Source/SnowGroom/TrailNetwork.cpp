#include "TrailNetwork.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowTerrain.h"

static const TCHAR* Names[] = { TEXT("First Light"), TEXT("Corduroy Alley"), TEXT("Widowmaker"), TEXT("Marmot Run"), TEXT("Sidewinder"), TEXT("Long Way Home"),
	TEXT("North Bowl"), TEXT("Ptarmigan"), TEXT("Diesel Dawn"), TEXT("Timberline"), TEXT("Whiteout"), TEXT("Old Goat"), TEXT("Snowcat Special"), TEXT("Lynx"), TEXT("Avalanche Alley"), TEXT("Sunday Stroll") };

static FColor PoleColor(int32 G)
{
	static const FColor C[] = { FColor(40, 170, 80), FColor(40, 110, 225), FColor(222, 44, 40), FColor(26, 27, 34) };
	return C[G];
}
FLinearColor ATrailNetwork::Color(EGrade G) { return FLinearColor(PoleColor((int32)G)); }
const TCHAR* ATrailNetwork::GradeName(EGrade G)
{
	static const TCHAR* N[] = { TEXT("GREEN"), TEXT("BLUE"), TEXT("RED"), TEXT("BLACK") };
	return N[(int32)G];
}

ATrailNetwork::ATrailNetwork()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

void ATrailNetwork::Init(ASnowTerrain* InTerrain)
{
	Terrain = InTerrain;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	for (int32 G = 0; G < 4; ++G)
	{
		FMeshKit K;
		K.Cyl(FVector(0, 0, -0.5), FVector(0, 0, 2.3), 0.05f, 0.05f, 7, PoleColor(G));
		K.Cyl(FVector(0, 0, 1.95), FVector(0, 0, 2.15), 0.056f, 0.056f, 7, FColor(255, 150, 30));
		K.Cyl(FVector(-0.03, 0, 1.6), FVector(0.03, 0, 1.6), 0.27f, 0.27f, 14, PoleColor(G));
		UInstancedStaticMeshComponent* M = NewObject<UInstancedStaticMeshComponent>(this);
		M->SetupAttachment(RootComponent);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetStaticMesh(K.Build(this, Toon));
		M->RegisterComponent();
		Poles.Add(M);
	}
}

void ATrailNetwork::Toggle(const FVector2D& At)
{
	if (!bRecording)
	{
		FTrail& T = Trails.AddDefaulted_GetRef();
		T.Name = Names[Counter % UE_ARRAY_COUNT(Names)];
		if (Counter >= UE_ARRAY_COUNT(Names)) T.Name += FString::Printf(TEXT(" %d"), Counter / (int32)UE_ARRAY_COUNT(Names) + 1);
		++Counter;
		T.Path.Add(At);
		T.Clicks.Add(At);
		T.Plan = NextWidth;
		bRecording = true;
		return;
	}
	bRecording = false;
	if (Trails.Last().Path.Num() < 6) Trails.Pop();   // too short to be a run
	else
	{
		Trails.Last().bOpen = true;
		Measure(Trails.Last());
	}
	RebuildPoles();
}

void ATrailNetwork::Extend(const FVector2D& At)
{
	if (!bRecording) return;
	FTrail& T = Trails.Last();
	while (FVector2D::Distance(T.Path.Last(), At) >= Spacing) T.Path.Add(T.Path.Last() + (At - T.Path.Last()).GetSafeNormal() * Spacing);
}

void ATrailNetwork::Bend(const FVector2D& To)
{
	if (!bRecording) return;
	FTrail& T = Trails.Last();
	if (FVector2D::Distance(T.Clicks.Last(), To) < 2) return;
	T.Clicks.Add(To);
	T.Path = Round(T.Clicks, T.Plan);
}

TArray<FVector2D> ATrailNetwork::Round(const TArray<FVector2D>& C, float Width)
{
	if (C.Num() < 2) return C;
	auto Even = [](const TArray<FVector2D>& In, double Step)
	{
		double Len = 0;
		for (int32 I = 1; I < In.Num(); ++I) Len += FVector2D::Distance(In[I - 1], In[I]);
		const int32 N = FMath::Max(1, FMath::RoundToInt32(Len / Step));
		TArray<FVector2D> Out;
		Out.Add(In[0]);
		double Gone = 0;
		for (int32 I = 1; I < In.Num(); ++I)
		{
			const double D = FVector2D::Distance(In[I - 1], In[I]);
			while (Out.Num() < N && Out.Num() * Len / N <= Gone + D) Out.Add(FMath::Lerp(In[I - 1], In[I], (Out.Num() * Len / N - Gone) / FMath::Max(D, 1e-9)));
			Gone += D;
		}
		Out.Add(In.Last());
		return Out;
	};
	// Averaging along the line turns a corner into an arc. The reach follows the width, so the inside edge has room to turn too.
	TArray<FVector2D> P = Even(C, 1);
	const int32 Reach = FMath::RoundToInt32(FMath::Clamp(Width * 0.7f, 9.f, 42.f));
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		TArray<FVector2D> Sum;
		Sum.Add(FVector2D::ZeroVector);
		for (const FVector2D& Q : P) Sum.Add(Sum.Last() + Q - C[0]);
		for (int32 I = 0; I < P.Num(); ++I)
		{
			const int32 R = FMath::Min3(Reach, I, P.Num() - 1 - I);   // both ends stay where they were clicked
			P[I] = C[0] + (Sum[I + R + 1] - Sum[I - R]) / (2 * R + 1);
		}
	}
	return Even(P, Spacing);
}

int32 ATrailNetwork::Nearest(const FVector2D& At, float MaxDist) const
{
	int32 Best = INDEX_NONE;
	double D = FMath::Square((double)MaxDist);
	for (int32 I = 0; I < Trails.Num(); ++I)
		for (const FVector2D& P : Trails[I].Path)
			if (const double S = FVector2D::DistSquared(P, At); S < D)
			{
				D = S;
				Best = I;
			}
	return Best;
}

void ATrailNetwork::SetWidth(int32 I, float Metres)
{
	if (!Trails.IsValidIndex(I)) return;
	Trails[I].Plan = NextWidth = FMath::Clamp(Metres, MinWidth, MaxWidth);
	if (!Trails[I].bOpen)
	{
		if (Trails[I].Clicks.Num() > 1) Trails[I].Path = Round(Trails[I].Clicks, Trails[I].Plan);
		return;
	}
	Measure(Trails[I]);
	RebuildPoles();
}

void ATrailNetwork::Sides(const TArray<FVector2D>& Path, float Half, TArray<FVector2D>& Left, TArray<FVector2D>& Right)
{
	Left.Reset();
	Right.Reset();
	for (int32 I = 0; I < Path.Num(); ++I)
	{
		const FVector2D D = (Path[FMath::Min(I + 1, Path.Num() - 1)] - Path[FMath::Max(I - 1, 0)]).GetSafeNormal(), R(-D.Y, D.X);
		// Inside a turn tighter than the run is wide, the edge would double back on itself: leave those points out.
		auto Clear = [&](const FVector2D& P)
		{
			const int32 Near = FMath::CeilToInt32(Half * 2 / Spacing) + 1;
			for (int32 K = FMath::Max(0, I - Near); K <= FMath::Min(Path.Num() - 1, I + Near); ++K) if (FVector2D::Distance(P, Path[K]) < Half * 0.97 - 0.1) return false;
			return true;
		};
		if (const FVector2D P = Path[I] - R * Half; Clear(P)) Left.Add(P);
		if (const FVector2D P = Path[I] + R * Half; Clear(P)) Right.Add(P);
	}
}

void ATrailNetwork::FindClicks(int32 I)
{
	FTrail& T = Trails[I];
	if (T.Clicks.Num() > 1 || T.Path.Num() < 2) return;
	// Keep the points that matter: split wherever the path strays furthest from a straight line.
	const double Slack = FMath::Max(2.5f, T.Plan * 0.12f);
	TArray<int32> Keep = { 0, T.Path.Num() - 1 };
	for (int32 K = 0; K + 1 < Keep.Num();)
	{
		const FVector2D A = T.Path[Keep[K]], B = T.Path[Keep[K + 1]], D = B - A;
		double Far = Slack;
		int32 At = INDEX_NONE;
		for (int32 J = Keep[K] + 1; J < Keep[K + 1]; ++J)
		{
			const double S = FMath::Clamp(((T.Path[J] - A) | D) / FMath::Max(1e-6, D.SizeSquared()), 0.0, 1.0), Off = FVector2D::Distance(T.Path[J], A + D * S);
			if (Off > Far) { Far = Off; At = J; }
		}
		if (At == INDEX_NONE) ++K;
		else Keep.Insert(At, K + 1);
	}
	T.Clicks.Reset();
	for (const int32 K : Keep) T.Clicks.Add(T.Path[K]);
}

void ATrailNetwork::Reshape(int32 I, const TArray<FVector2D>& C)
{
	if (!Trails.IsValidIndex(I) || C.Num() < 2) return;
	const TArray<FVector2D> P = Round(C, Trails[I].Plan);
	if (P.Num() < 6) return;   // still has to be a run
	Trails[I].Clicks = C;
	Trails[I].Path = P;
	Trails[I].Edge.SetNumZeroed(P.Num());
}

void ATrailNetwork::Settle(int32 I)
{
	if (!Trails.IsValidIndex(I)) return;
	Measure(Trails[I]);
	RebuildPoles();
}

bool ATrailNetwork::DeleteNearest(const FVector2D& At)
{
	const int32 I = Nearest(At, 60);
	if (I == INDEX_NONE) return false;
	RemoveTrail(I);
	return true;
}

void ATrailNetwork::RemoveTrail(int32 I)
{
	if (bRecording && I == Trails.Num() - 1) bRecording = false;
	Trails.RemoveAt(I);
	RebuildPoles();
}

int32 ATrailNetwork::SetTrail(const FTrail& T)
{
	int32 I = Trails.IndexOfByPredicate([&](const FTrail& O) { return O.Id == T.Id; });
	if (I == INDEX_NONE)
	{
		I = bRecording ? Trails.Num() - 1 : Trails.Num();   // the one being drawn here stays last
		Trails.InsertDefaulted(I);
		Counter = FMath::Max(Counter, Trails.Num());        // so the next name is a new one
	}
	Trails[I] = T;
	Trails[I].bOpen = true;
	Measure(Trails[I]);
	RebuildPoles();
	return I;
}

void ATrailNetwork::Measure(FTrail& T) const
{
	const FSnowField& F = Terrain->Field;
	const int32 N = T.Path.Num();
	T.Edge.SetNum(N);
	T.Length = (N - 1) * Spacing;
	float Sum = 0, Lo = MAX_flt, Hi = -MAX_flt;
	int32 Hit = 0, Total = 0;
	TArray<float> Z, Grades;
	for (int32 I = 0; I < N; ++I)
	{
		const FVector2D Dir = (T.Path[FMath::Min(I + 1, N - 1)] - T.Path[FMath::Max(I - 1, 0)]).GetSafeNormal(), Right(-Dir.Y, Dir.X);
		auto Reach = [&](double Side)
		{
			// Walk outwards until 1.5 m of ungroomed snow says this is the edge.
			float Last = 0;
			for (float D = 0; D < 40 && D - Last < 1.5f; D += 0.5f) if (F.GroomAt(T.Path[I].X + Right.X * Side * D, T.Path[I].Y + Right.Y * Side * D) > 0.4f) Last = D;
			return Last;
		};
		T.Edge[I] = FVector2f(Reach(-1), Reach(1));
		Sum += T.Edge[I].X + T.Edge[I].Y;
		const float Half = T.Plan / 2, Step = FMath::Max(0.5f, Half / 12);
		for (float D = -Half; D <= Half + 0.01f; D += Step)
		{
			++Total;
			Hit += F.GroomAt(T.Path[I].X + Right.X * D, T.Path[I].Y + Right.Y * D) > 0.4f;
		}
		Z.Add(F.CoarseHeight(T.Path[I].X, T.Path[I].Y));
		Lo = FMath::Min(Lo, Z.Last());
		Hi = FMath::Max(Hi, Z.Last());
	}
	T.Drop = Hi - Lo;
	T.Width = Sum / N;
	T.Coverage = Total ? Hit / float(Total) : 0;
	const int32 Span = FMath::Min(6, N - 1);
	for (int32 I = 0; I + Span < N; ++I) Grades.Add(FMath::Abs(Z[I + Span] - Z[I]) / (Span * Spacing));
	Grades.Sort();
	T.Steepest = Grades.Num() ? FMath::RadiansToDegrees(FMath::Atan(Grades[FMath::Min(Grades.Num() - 1, Grades.Num() * 9 / 10)])) : 0;
	T.Grade = T.Steepest < 9 ? EGrade::Green : T.Steepest < 16 ? EGrade::Blue : T.Steepest < 24 ? EGrade::Red : EGrade::Black;
}

void ATrailNetwork::RebuildPoles()
{
	TArray<FTransform> Xf[4];
	for (const FTrail& T : Trails)
	{
		if (!T.bOpen) continue;
		for (int32 I = 0; I < T.Path.Num(); I += 7)
		{
			const FVector2D Dir = (T.Path[FMath::Min(I + 1, T.Path.Num() - 1)] - T.Path[FMath::Max(I - 1, 0)]).GetSafeNormal(), Right(-Dir.Y, Dir.X);
			for (int32 S = -1; S <= 1; S += 2)
			{
				const FVector2D P = T.Path[I] + Right * S * (FMath::Max(S < 0 ? T.Edge[I].X : T.Edge[I].Y, T.Plan / 2) + 0.8f);
				bool bInside = false;   // of a sharp turn, where it would stand on the run
				for (int32 K = FMath::Max(0, I - 16); K <= FMath::Min(T.Path.Num() - 1, I + 16); ++K) bInside |= FVector2D::Distance(P, T.Path[K]) < T.Plan / 2;
				if (bInside) continue;
				Xf[(int32)T.Grade].Add(FTransform(FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), 0), FVector(P, Terrain->Field.SurfaceAt(P.X, P.Y)) * 100.0));
			}
		}
	}
	for (int32 G = 0; G < 4; ++G)
	{
		Poles[G]->ClearInstances();
		Poles[G]->AddInstances(Xf[G], false, true);
	}
}

void ATrailNetwork::Tick(float Dt)
{
	Super::Tick(Dt);
	Timer += Dt;
	if (Timer < 1.5f || !Terrain) return;
	Timer = 0;
	for (FTrail& T : Trails) Measure(T);
	if (Trails.Num()) RebuildPoles();
}

void ATrailNetwork::Serialize(FArchive& Ar)
{
	int32 N = Trails.Num() - (bRecording ? 1 : 0);
	Ar << Counter << N;
	if (Ar.IsLoading())
	{
		Trails.Reset();
		bRecording = false;
	}
	for (int32 I = 0; I < N && !Ar.IsError(); ++I)
	{
		if (Ar.IsLoading()) Trails.AddDefaulted();
		FTrail& T = Trails[I];
		Ar << T.Name << T.Path;
		if (Format >= 1) Ar << T.Plan;
		if (Format >= 2) Ar << T.Clicks;
		if (Ar.IsLoading())
		{
			T.bOpen = true;
			Measure(T);
		}
	}
	if (Ar.IsLoading()) RebuildPoles();
}
