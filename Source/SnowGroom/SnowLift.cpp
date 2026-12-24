#include "SnowLift.h"
#include "Algo/BinarySearch.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowTerrain.h"

static float YawOf(const FVector2D& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); }

const FLiftSpec& ASnowLift::Spec(ELift K)
{
	static const FLiftSpec S[] = {
		//                    gauge  end   tower  hang  clear span spacing pace longest swath station post
		{ TEXT("Drag lift"),  1.2f, 5.0f,  8.0f, 4.1f, 5.2f,  60,  16, 2.6f, 1200, 5, 2.2f, 0.35f },
		{ TEXT("Chairlift"),  2.8f, 4.4f, 11.3f, 3.2f, 7.5f,  85,  24, 2.4f, 2500, 8, 5.5f, 0.7f },
		{ TEXT("Gondola"),    3.2f, 5.2f, 14.0f, 4.4f, 9.0f, 120,  60, 5.0f, 3500, 9, 7.5f, 0.8f },
	};
	return S[(int32)K];
}

const FLiftSpec& FLift::Spec() const { return ASnowLift::Spec(Kind); }

/** How far a rope hangs down in the middle of a span. */
static float Sag(float Span) { return Span * Span * 0.0002f; }

FVector FLift::RopeAt(float At, float Side) const
{
	if (Posts.Num() < 2) return FVector(Bottom, 0);
	At = FMath::Clamp(At, 0.f, Length);
	const int32 I = FMath::Clamp((int32)Algo::UpperBoundBy(Posts, At, &FPost::At) - 1, 0, Posts.Num() - 2);
	const FPost &A = Posts[I], &B = Posts[I + 1];
	const float Span = B.At - A.At, U = (At - A.At) / Span;
	const FVector2D D = Dir();
	return FVector(Bottom + D * At + FVector2D(-D.Y, D.X) * Side * Spec().Gauge, FMath::Lerp(A.Foot.Z + A.Height, B.Foot.Z + B.Height, U) - 4 * Sag(Span) * U * (1 - U));
}

FTransform FLift::CarrierAt(float Along) const
{
	const float Turn = PI * Spec().Gauge, Loop2 = Loop();
	Along = FMath::Fmod(Along, Loop2);
	if (Along < 0) Along += Loop2;
	const FVector2D D = Dir(), R(-D.Y, D.X);
	auto Make = [](const FVector& P, const FVector2D& Way) { return FTransform(FRotator(0, YawOf(Way), 0), P * 100); };
	// Up one side, round the top wheel, down the other, round the bottom one.
	if (Along < Length) return Make(RopeAt(Along, 1), D);
	Along -= Length;
	if (Along < Turn)
	{
		const double T = Along / Spec().Gauge, C = FMath::Cos(T), S = FMath::Sin(T);
		return Make(RopeAt(Length, 0) + FVector((R * C + D * S) * Spec().Gauge, 0), D * C - R * S);
	}
	Along -= Turn;
	if (Along < Length) return Make(RopeAt(Length - Along, -1), -D);
	const double T = (Along - Length) / Spec().Gauge, C = FMath::Cos(T), S = FMath::Sin(T);
	return Make(RopeAt(0, 0) - FVector((R * C + D * S) * Spec().Gauge, 0), R * S - D * C);
}

ASnowLift::ASnowLift()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

void ASnowLift::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	BuildMeshes();
	FLift First;
	First.Bottom = Mode->Scenery->LiftBottom;
	First.Top = Mode->Scenery->LiftTop;
	Add(First);
}

void ASnowLift::BuildMeshes()
{
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	Meshes.SetNum((int32)ELift::Num * MeshKinds);
	auto Keep = [&](ELift K, int32 What, const FMeshKit& M) { Meshes[(int32)K * MeshKinds + What] = M.Build(this, Toon); };

	FMeshKit Line;
	Line.Cyl(FVector(0, 0, 0), FVector(1, 0, 0), 0.035f, 0.035f, 4, Pal::Dark);
	Rope = Line.Build(this, Toon);

	for (int32 I = 0; I < (int32)ELift::Num; ++I)
	{
		const ELift K = (ELift)I;
		const FLiftSpec& S = Spec(K);
		const bool bDrag = K == ELift::Drag, bGondola = K == ELift::Gondola;
		// One metre of tower, stretched to fit.
		FMeshKit P;
		P.Cyl(FVector(0, 0, 0), FVector(0, 0, 1), S.PostR * 0.6f, S.PostR * 0.43f, 10, bDrag ? Pal::Dark : Pal::Steel);
		Keep(K, Pole, P);

		// The top of it, from the height of the rope.
		FMeshKit H;
		H.Box(FVector(0, 0, -0.32), FVector(bDrag ? 0.12 : 0.22, S.Gauge + 0.4, bDrag ? 0.1 : 0.2), bGondola ? Pal::Steel : Pal::Navy);
		const int32 Wheels = bDrag ? 1 : bGondola ? 4 : 3;
		for (int32 Sd = -1; Sd <= 1; Sd += 2)
		{
			const double Reach = 0.22 * Wheels;
			H.Box(FVector(0, Sd * (S.Gauge + 0.16), -0.14), FVector(Reach, 0.05, 0.08), Pal::Dark);
			for (int32 W = 0; W < Wheels; ++W)
			{
				const double X = (W - (Wheels - 1) * 0.5) * 0.44;
				H.Cyl(FVector(X, Sd * S.Gauge - 0.06, -0.17), FVector(X, Sd * S.Gauge + 0.06, -0.17), 0.13f, 0.13f, 10, Pal::Orange);
			}
		}
		Keep(K, Head, H);

		// Stations: the line leaves towards +X, and the carriers come round behind the mast.
		FMeshKit T;
		auto Wheel = [&](double Z) { T.Cyl(FVector(0, 0, Z - 0.12), FVector(0, 0, Z + 0.12), S.Gauge, S.Gauge, 24, Pal::Yellow); T.Cyl(FVector(0, 0, Z - 0.2), FVector(0, 0, Z + 0.2), 0.4f, 0.4f, 12, Pal::Dark); };
		auto Hut = [&](double X, double Y, double Half)
		{
			T.Box(FVector(X, Y, 0.1), FVector(Half + 0.2, Half, 2.6), Pal::Wood, 0.05f);   // reaches down into a slope
			T.Box(FVector(X, Y, 2.9), FVector(Half + 0.5, Half + 0.3, 0.2), Pal::Snow, 0.15f);
			T.Box(FVector(X + Half + 0.22, Y, 1.7), FVector(0.05, Half * 0.65, 0.5), Pal::Glass, 0.02f);
		};
		if (bDrag)
		{
			for (int32 Sd = -1; Sd <= 1; Sd += 2) T.Cyl(FVector(-1.6, Sd * 0.9, -4), FVector(0, Sd * 0.15, S.EndHeight + 0.3), 0.16f, 0.13f, 8, Pal::Steel);
			T.Cyl(FVector(1.0, 0, -4), FVector(0, 0, S.EndHeight + 0.3), 0.16f, 0.13f, 8, Pal::Steel);
			T.Box(FVector(-0.1, 0, S.EndHeight + 0.55), FVector(0.75, 0.5, 0.3), Pal::Red, 0.08f);
			T.Box(FVector(-0.1, 0, S.EndHeight + 0.93), FVector(0.7, 0.46, 0.1), Pal::Snow, 0.08f);
			Wheel(S.EndHeight);
			Hut(-1.5, 4.4, 1.0);
		}
		else if (bGondola)
		{
			T.Box(FVector(0, 0, -1.9), FVector(7, 5.3, 2.2), Pal::Rock, 0.05f);   // platform, down into the slope
			T.Box(FVector(0, 0, 2.6), FVector(1.1, 1.1, 2.4), Pal::Steel, 0.1f);
			for (int32 A = -1; A <= 1; A += 2) for (int32 B = -1; B <= 1; B += 2) T.Box(FVector(A * 6.2, B * 4.9, 2.7), FVector(0.2, 0.2, 2.6), Pal::Steel, 0.04f);
			T.Box(FVector(0, 0, 6.2), FVector(7.4, 5.5, 1.3), Pal::Navy, 0.35f, FVector2D(0.95, 0.9));
			for (int32 B = -1; B <= 1; B += 2) T.Box(FVector(0, B * 5.36, 6.1), FVector(6.2, 0.08, 0.55), Pal::GlassHi, 0.03f, FVector2D(1, 1), FRotator(0, 0, 0));
			T.Box(FVector(0, 0, 7.65), FVector(6.9, 4.9, 0.25), Pal::Snow, 0.2f);
			Wheel(S.EndHeight - 0.35);
			Hut(-3, 7.4, 1.4);
		}
		else
		{
			T.Box(FVector(0, 0, 4.4), FVector(5, 4.2, 0.9), Pal::Red, 0.3f, FVector2D(0.9, 0.85));
			T.Box(FVector(0, 0, 5.4), FVector(4.6, 3.7, 0.22), Pal::Snow, 0.18f);
			T.Box(FVector(0, 0, 0.8), FVector(0.8, 0.8, 3.2), Pal::Steel, 0.1f);
			Wheel(3.42);
			Hut(-3, 6.2, 1.3);
		}
		Keep(K, Station, T);

		// Carriers hang from the rope at zero.
		FMeshKit C;
		if (bDrag)
		{
			C.Box(FVector(0, 0, -0.35), FVector(0.24, 0.13, 0.26), Pal::Orange, 0.05f);   // the reel
			C.Cyl(FVector(0, 0, 0), FVector(0, 0, -0.2), 0.03f, 0.03f, 5, Pal::Steel);
			C.Cyl(FVector(0, 0, -0.55), FVector(0, 0, -2.9), 0.018f, 0.018f, 4, Pal::Dark);
			C.Cyl(FVector(0, 0, -2.9), FVector(0, 0, -4.0), 0.035f, 0.035f, 6, Pal::Wood);
			C.Box(FVector(0, 0, -4.03), FVector(0.05, 0.62, 0.05), Pal::Wood, 0.03f);
		}
		else if (bGondola)
		{
			C.Box(FVector(0, 0, 0), FVector(0.4, 0.09, 0.1), Pal::Dark, 0.03f);
			C.Cyl(FVector(0, 0, 0), FVector(0, 0, -1.9), 0.06f, 0.06f, 6, Pal::Steel);
			C.Box(FVector(0, 0, -1.98), FVector(0.95, 0.85, 0.09), Pal::Snow, 0.07f);
			C.Box(FVector(0, 0, -2.65), FVector(1.06, 0.96, 0.6), Pal::Glass, 0.12f, FVector2D(0.92, 0.92));
			C.Box(FVector(0, 0, -3.75), FVector(1.0, 0.9, 0.55), Pal::Orange, 0.18f);
			C.Box(FVector(0, 0, -3.22), FVector(1.08, 0.98, 0.06), Pal::Snow, 0.03f);
			for (int32 A = -1; A <= 1; A += 2) for (int32 B = -1; B <= 1; B += 2) C.Box(FVector(A * 0.99, B * 0.89, -2.65), FVector(0.06, 0.06, 0.6), Pal::Orange, 0.02f);
			for (int32 B = -1; B <= 1; B += 2) C.Box(FVector(0, B * 0.97, -3.7), FVector(0.4, 0.06, 0.28), Pal::Dark, 0.03f);   // ski racks
		}
		else
		{
			C.Cyl(FVector(0, 0, 0), FVector(0, 0, -2.6), 0.04f, 0.04f, 5, Pal::Dark);
			C.Box(FVector(0.05, 0, -3.1), FVector(0.3, 1.15, 0.06), Pal::Navy, 0.03f);
			C.Box(FVector(-0.28, 0, -2.75), FVector(0.05, 1.15, 0.38), Pal::Navy, 0.03f);
			C.Box(FVector(0, 0, -2.45), FVector(0.05, 1.2, 0.05), Pal::Steel, 0.02f);
		}
		Keep(K, Carrier, C);
	}
}

void ASnowLift::Lay(FLift& L) const
{
	const FSnowField& F = Mode->Terrain->Field;
	const FLiftSpec& S = L.Spec();
	const FVector2D D = L.Dir();
	L.Length = FVector2D::Distance(L.Bottom, L.Top);
	L.Posts.Reset();
	// A tower may stand every few metres, in three heights; the ground is looked at twice as often.
	constexpr int32 Tall = 3;
	constexpr float Heights[Tall] = { 1, 1.3f, 1.6f }, Closest = 12;
	const int32 N = FMath::Max(2, FMath::RoundToInt32(L.Length / 5));
	const float Step = L.Length / N;
	TArray<float> Ground, Cost, Gap;
	TArray<int32> Back;
	TArray<bool> Taken;
	Ground.SetNum(2 * N + 1);
	for (int32 I = 0; I <= 2 * N; ++I)
	{
		const FVector2D P = L.Bottom + D * (I * Step / 2);
		Ground[I] = F.GroundAt(P.X, P.Y) + F.BaseSnowAt(P.X, P.Y);
	}
	Taken.Init(false, N + 1);
	for (int32 J = 1; J < N; ++J)
	{
		FVector2D P = L.Bottom + D * (J * Step);
		Taken[J] = Mode->Scenery->Collide(P, S.PostR + 0.3f);
	}
	auto Height = [&](int32 J, int32 K) { return J == 0 || J == N ? S.EndHeight : S.Tower * Heights[K]; };
	Cost.Init(MAX_flt, (N + 1) * Tall);
	Gap.Init(0, (N + 1) * Tall);
	Back.Init(INDEX_NONE, (N + 1) * Tall);
	Cost[0] = 0;
	const int32 Far = FMath::Max(1, FMath::FloorToInt32(S.Span / Step));
	for (int32 J = 1; J <= N; ++J)
	{
		if (J < N && (J * Step < Closest || (N - J) * Step < Closest)) continue;
		for (int32 K = 0; K < (J == N ? 1 : Tall); ++K)
			for (int32 I = FMath::Max(0, J - Far); I < J; ++I)
			{
				const float Span = (J - I) * Step;
				if (Span < Closest) break;
				for (int32 Q = 0; Q < Tall; ++Q)
				{
					const int32 Was = I * Tall + Q, Now = J * Tall + K;
					if (Cost[Was] == MAX_flt) continue;
					float C = Cost[Was] + 1 + 0.3f * FMath::Square(Span / S.Span) + 0.4f * K + (Taken[J] ? 20 : 0);
					if (C >= Cost[Now]) continue;
					const float A = Ground[2 * I] + Height(I, Q), B = Ground[2 * J] + Height(J, K), Dip = 4 * Sag(Span);
					float Short = 0;
					for (int32 M = 2 * I + 1; M < 2 * J; ++M)
					{
						const float U = (M - 2 * I) / float(2 * (J - I)), End = FMath::Min(M, 2 * N - M) * Step / 2;
						const float Need = FMath::Lerp(S.Hang + 0.3f, S.Clear, FMath::Min(1.f, End / 30));   // it comes down to the stations
						Short = FMath::Max(Short, Ground[M] + Need - (FMath::Lerp(A, B, U) - Dip * U * (1 - U)));
					}
					C += Short * 100;
					if (C >= Cost[Now]) continue;
					Cost[Now] = C;
					Gap[Now] = FMath::Max(Gap[Was], Short);
					Back[Now] = Was;
				}
			}
	}
	L.bRough = Gap[N * Tall] > 0.4f || Back[N * Tall] == INDEX_NONE;
	for (int32 At = N * Tall; At != INDEX_NONE; At = Back[At])
	{
		const int32 J = At / Tall;
		L.Posts.Insert({ J * Step, FVector(L.Bottom + D * (J * Step), Ground[2 * J]), Height(J, At % Tall) }, 0);
	}
	if (L.Posts.Num() < 2) L.Posts.Insert({ 0, FVector(L.Bottom, Ground[0]), S.EndHeight }, 0);
	L.Drop = Ground.Last() - Ground[0];
}

FString ASnowLift::SiteBlocked(const FVector2D& P, ELift Kind) const
{
	const FLiftSpec& S = Spec(Kind);
	FVector2D Q = P;
	for (const FLift& O : Lifts)
		if (FMath::PointDistToSegment(FVector(P, 0), FVector(O.Bottom, 0), FVector(O.Top, 0)) < O.Spec().StationR + S.StationR + 4) return TEXT("Too close to another lift");
	// Asked for by itself: Collide has no way to push out from the very middle of something.
	if (Mode->Scenery->Building(P, S.StationR + 1) || Mode->Scenery->Collide(Q, S.StationR + 1) || Mode->Gear->Collide(Q, S.StationR)) return TEXT("Something is in the way of the station");
	if (Mode->Terrain->Field.SlopeAt(P.X, P.Y) > 0.65f) return TEXT("Too steep for a station here");
	return FString();
}

FString ASnowLift::Blocked(const FLift& L) const
{
	if (L.Length < FLift::Shortest) return FString::Printf(TEXT("Too short - a lift needs at least %.0f m"), FLift::Shortest);
	if (L.Length > L.Spec().Longest) return FString::Printf(TEXT("Too long - %.0f m is the most for this kind"), L.Spec().Longest);
	for (const FVector2D& P : { L.Bottom, L.Top })
		if (const FString Site = SiteBlocked(P, L.Kind); !Site.IsEmpty()) return Site;
	const FVector A(L.Bottom, 0), B(L.Top, 0);
	for (const FLift& O : Lifts)
	{
		FVector P, Q;
		FMath::SegmentDistToSegmentSafe(A, B, FVector(O.Bottom, 0), FVector(O.Top, 0), P, Q);
		if (FVector::Distance(P, Q) < O.Spec().StationR + L.Spec().StationR + 4) return TEXT("Lifts cannot cross or run into each other");
	}
	const FVector2D D = L.Dir();
	for (float At = 0; At < L.Length; At += 3)
	{
		const FVector2D P = L.Bottom + D * At;
		if (Mode->Scenery->Building(P, L.Spec().Gauge + 2)) return TEXT("There is a building under the line");
		for (const FRink& R : Mode->Rink->Rinks) if (R.Outside(P) < L.Spec().Gauge + 2) return TEXT("There is a rink under the line");
	}
	if (L.bRough) return TEXT("The ground is too rough along this line");
	return FString();
}

FString ASnowLift::Start(const FVector2D& P)
{
	const FString No = SiteBlocked(P, Preview.Kind);
	if (!No.IsEmpty()) return No;
	bStarted = true;
	From = To = P;
	Plan();
	return FString();
}

void ASnowLift::Aim(const FVector2D& P)
{
	bPlanning = true;
	To = P;
}

void ASnowLift::Plan()
{
	const FSnowField& F = Mode->Terrain->Field;
	auto H = [&](const FVector2D& P) { return F.GroundAt(P.X, P.Y); };
	// Lifts go up, whichever end was put down first.
	const bool bUp = H(To) >= H(From);
	Preview.Bottom = bUp ? From : To;
	Preview.Top = bUp ? To : From;
	Preview.Posts.Reset();
	Preview.Length = FVector2D::Distance(From, To);
	Preview.Drop = FMath::Abs(H(To) - H(From));
	if (Preview.Length >= FLift::Shortest && Preview.Length <= Preview.Spec().Longest) Lay(Preview);
	Why = Blocked(Preview);
}

FString ASnowLift::Place()
{
	Plan();
	if (!Why.IsEmpty()) return Why;
	Add(Preview);
	bStarted = false;
	return FString();
}

UInstancedStaticMeshComponent* ASnowLift::Instances(UStaticMesh* M, const TArray<FTransform>& Xf, bool bShadow, FParts& Out)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(bShadow);
	C->SetStaticMesh(M);
	C->RegisterComponent();
	C->AddInstances(Xf, false, true);
	Out.All.Add(C);
	return C;
}

void ASnowLift::Add(const FLift& In)
{
	FLift& L = Lifts.Add_GetRef(In);
	FParts& Pt = Parts.AddDefaulted_GetRef();
	Lay(L);
	L.Phase = 0;
	L.Pace = L.bOn ? L.Spec().Pace : 0;
	auto Mesh = [&](int32 What) { return Meshes[(int32)L.Kind * MeshKinds + What].Get(); };
	const FVector2D D = L.Dir();
	const float Yaw = YawOf(D);
	constexpr float Buried = 4;

	TArray<FTransform> Ends, Poles, Heads, Ropes;
	for (int32 I = 0; I < L.Posts.Num(); ++I)
	{
		const FLift::FPost& P = L.Posts[I];
		if (I == 0 || I + 1 == L.Posts.Num())
		{
			Ends.Add(FTransform(FRotator(0, I ? Yaw + 180 : Yaw, 0), P.Foot * 100));
			continue;
		}
		Poles.Add(FTransform(FRotator(0, Yaw, 0), (P.Foot - FVector(0, 0, Buried)) * 100, FVector(1, 1, P.Height + Buried - 0.3)));
		Heads.Add(FTransform(FRotator(0, Yaw, 0), (P.Foot + FVector(0, 0, P.Height)) * 100));
	}
	for (int32 I = 0; I + 1 < L.Posts.Num(); ++I)
		for (const float Side : { -1.f, 1.f })
			for (int32 K = 0; K < 8; ++K)
			{
				const FVector A = L.RopeAt(FMath::Lerp(L.Posts[I].At, L.Posts[I + 1].At, K / 8.f), Side), B = L.RopeAt(FMath::Lerp(L.Posts[I].At, L.Posts[I + 1].At, (K + 1) / 8.f), Side);
				Ropes.Add(FTransform((B - A).Rotation(), A * 100, FVector((B - A).Size(), 1, 1)));
			}
	Instances(Mesh(Station), Ends, true, Pt);
	if (Poles.Num())
	{
		Instances(Mesh(Pole), Poles, true, Pt);
		Instances(Mesh(Head), Heads, true, Pt);
	}
	Instances(Rope, Ropes, false, Pt);
	const int32 N = FMath::Max(2, FMath::RoundToInt32(L.Loop() / L.Spec().Spacing));
	for (int32 I = 0; I < N; ++I) Pt.Xf.Add(L.CarrierAt(I * L.Loop() / N));
	Pt.Carriers = Instances(Mesh(Carrier), Pt.Xf, true, Pt);

	// Trees that are gone already cost nothing to clear again, so this also finishes a job cut short by a save.
	L.Clearing.Reset();
	for (float At = L.Length + L.Spec().StationR; At > -L.Spec().StationR; At -= 4) L.Clearing.Add(L.Bottom + D * At);
	Solidify();
}

void ASnowLift::Remove(int32 I)
{
	if (!Lifts.IsValidIndex(I)) return;
	for (const TWeakObjectPtr<UPrimitiveComponent>& C : Parts[I].All) if (C.IsValid()) C->DestroyComponent();
	Parts.RemoveAt(I);
	Lifts.RemoveAt(I);
	Solidify();
}

int32 ASnowLift::SetLift(const FLift& Like)
{
	const int32 I = Lifts.IndexOfByPredicate([&](const FLift& L) { return L.Id == Like.Id; });
	if (I != INDEX_NONE)
	{
		Lifts[I].bOn = Like.bOn;   // nothing else about it can change
		return I;
	}
	if (Lifts.Num() >= 64) return INDEX_NONE;
	Add(Like);
	return Lifts.Num() - 1;
}

void ASnowLift::Solidify()
{
	TArray<FVector> Out;
	for (const FLift& L : Lifts)
		for (int32 I = 0; I < L.Posts.Num(); ++I)
			Out.Add(FVector(FVector2D(L.Posts[I].Foot), I == 0 || I + 1 == L.Posts.Num() ? L.Spec().StationR : L.Spec().PostR));
	Mode->Scenery->SetLiftSolids(Out);
}

int32 ASnowLift::Nearest(const FVector2D& P) const
{
	int32 Best = INDEX_NONE;
	double D = MAX_dbl;
	for (int32 I = 0; I < Lifts.Num(); ++I)
		if (const double S = FVector2D::Distance(P, Lifts[I].Bottom); S < D)
		{
			D = S;
			Best = I;
		}
	return Best;
}

void ASnowLift::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Mode || bPaused) return;
	Dt = FMath::Min(Dt, 0.1f);
	PlanTimer += Dt;
	if (bPlanning && bStarted && PlanTimer > 0.07f)
	{
		PlanTimer = 0;
		Plan();
	}
	ClearTimer += Dt;
	const bool bClear = ClearTimer > 0.03f;
	if (bClear) ClearTimer = 0;
	for (int32 I = 0; I < Lifts.Num(); ++I)
	{
		FLift& L = Lifts[I];
		if (bClear && L.Clearing.Num()) Mode->Scenery->Fell(L.Clearing.Pop(), L.Spec().Swath, L.Dir());
		// Runs up and slows down gently, with people on it.
		L.Pace = FMath::FInterpConstantTo(L.Pace, L.bOn ? L.Spec().Pace : 0.f, Dt, 0.8f);
		if (L.Pace <= 0) continue;
		const float Loop = L.Loop();
		L.Phase = FMath::Fmod(L.Phase + L.Pace * Dt, Loop);
		FParts& P = Parts[I];
		if (!P.Carriers.IsValid()) continue;
		for (int32 K = 0; K < P.Xf.Num(); ++K) P.Xf[K] = L.CarrierAt(L.Phase + K * Loop / P.Xf.Num());
		P.Carriers->BatchUpdateInstancesTransforms(0, P.Xf, true, true, true);
	}
}

void ASnowLift::Serialize(FArchive& Ar)
{
	int32 N = Lifts.Num();
	Ar << N;
	if (Ar.IsLoading()) while (Lifts.Num()) Remove(Lifts.Num() - 1);
	for (int32 I = 0; I < N && !Ar.IsError(); ++I)
	{
		FLift L;
		if (Ar.IsSaving()) L = Lifts[I];
		uint8 Kind = (uint8)L.Kind;
		Ar << Kind << L.Bottom << L.Top << L.bOn;
		if (!Ar.IsLoading() || Ar.IsError()) continue;
		L.Kind = (ELift)FMath::Min<uint8>(Kind, (uint8)ELift::Num - 1);
		if (const double D = FVector2D::Distance(L.Bottom, L.Top); D >= FLift::Shortest - 1 && D < 2 * Snow::WorldHalf) Add(L);
	}
}
