#include "SnowRink.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Groomer.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowPark.h"
#include "SnowScenery.h"
#include "SnowTerrain.h"

FVector2D FRink::ToLocal(const FVector2D& P) const
{
	const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
	const FVector2D D = P - Pos;
	return FVector2D(D.X * C + D.Y * S, D.Y * C - D.X * S);
}

FVector2D FRink::ToWorld(float A, float L) const
{
	const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
	return Pos + FVector2D(A * C - L * S, A * S + L * C);
}

float FRink::Outside(const FVector2D& P) const
{
	const FVector2D Q = ToLocal(P);
	const double R = Corner(), X = FMath::Abs(Q.X) - HalfLength() + R, Y = FMath::Abs(Q.Y) - HalfWidth() + R;
	return FVector2D(FMath::Max(X, 0.0), FMath::Max(Y, 0.0)).Size() + FMath::Min(FMath::Max(X, Y), 0.0) - R;
}

TArray<FVector2D> FRink::Edge() const
{
	const double HL = HalfLength(), HW = HalfWidth(), Cr = Corner();
	TArray<FVector2D> E;
	for (int32 Q = 0; Q < 4; ++Q)
		for (int32 I = 0; I <= 8; ++I)
		{
			const double T = (Q + I / 8.0) * PI / 2;
			E.Add(FVector2D((HL - Cr) * (Q == 0 || Q == 3 ? 1 : -1) + Cr * FMath::Cos(T), (HW - Cr) * (Q < 2 ? 1 : -1) + Cr * FMath::Sin(T)));
		}
	const FVector2D First = E[0];
	E.Add(First);
	return E;
}

/** Calls Fn(world point) on an even grid over the sheet. */
template <typename F>
static void Over(const FRink& R, float Step, F&& Fn)
{
	const int32 NA = FMath::CeilToInt32(R.HalfLength() / Step), NL = FMath::CeilToInt32(R.HalfWidth() / Step);
	for (int32 I = -NA; I <= NA; ++I)
		for (int32 J = -NL; J <= NL; ++J)
			if (const FVector2D P = R.ToWorld(I * Step, J * Step); R.Outside(P) < 0) Fn(P);
}

void FRink::Seat(const FSnowField& Field, float Step)
{
	double Sum = 0;
	float Top = -MAX_flt;
	int32 N = 0;
	Over(*this, Step, [&](const FVector2D& P)
	{
		// Powder will be packed down before anything stands on it.
		Sum += Field.SurfaceAt(P.X, P.Y) - 0.3f * (1 - Field.PackAt(P.X, P.Y));
		Top = FMath::Max(Top, Field.GroundAt(P.X, P.Y));
		++N;
	});
	Z = FMath::Max(float(Sum / FMath::Max(1, N)), Top + 0.15f);   // the ground itself cannot be cut
}

void FRink::Measure(const FSnowField& Field, float Step)
{
	int32 N = 0, Good = 0;
	double Need = 0, High = 0, Ice = 0;
	float Worst = 0;
	bHole = false;
	Over(*this, Step, [&](const FVector2D& P)
	{
		const float Low = Z - Field.SurfaceAt(P.X, P.Y);
		++N;
		Good += FMath::Abs(Low) < Slack;
		Need += FMath::Max(0.f, Low);
		High += FMath::Max(0.f, -Low - 0.3f * (1 - Field.PackAt(P.X, P.Y)));   // the rest goes down under the tracks
		Ice += Field.IceAt(P.X, P.Y);
		bHole |= Low > 0.02f && Outside(P) < -0.5f;
		if (Low <= Worst) return;
		Worst = Low;
		LowAt = P;
	});
	Level = N ? Good / float(N) : 0;
	Clear = N ? Ice / N : 0;
	Missing = Need * Step * Step;
	Excess = High * Step * Step;
}

FString FRink::Name() const
{
	static const TCHAR* S[] = { TEXT("Small"), TEXT("Medium"), TEXT("Large") };
	return FString::Printf(TEXT("%s ice rink"), S[Size]);
}

ASnowRink::ASnowRink()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
	Cuts = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Cuts");
	Cuts->SetupAttachment(RootComponent);
	Cuts->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Cuts->SetCastShadow(false);
}

UStaticMeshComponent* ASnowRink::NewMarks()
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	C->RegisterComponent();
	return C;
}

void ASnowRink::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	Mode->Park->Rinks = &Rinks;
	Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	Ghost = NewMarks();
	Ghost->SetVisibility(false);
	FMeshKit K;   // one metre of a blade's cut
	K.Box(FVector(0, 0, 0), FVector(0.5, 0.009, 0.002), Pal::Snow, 0);
	Cuts->SetStaticMesh(K.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Puff.M_Puff"))));
	TArray<FTransform> None;
	None.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001)), MaxCuts);
	Cuts->AddInstances(None, false, true);
	CutAt.Init(FVector2D(1e9, 1e9), MaxCuts);
}

void ASnowRink::DrawPlan(UStaticMeshComponent* C, const FRink& R, FColor Color)
{
	// Strung up at the height of the finished ice, like the outline of a jump.
	FMeshKit K;
	const float HL = R.HalfLength(), HW = R.HalfWidth(), Cr = R.Corner();
	auto Run = [&](const FVector2D& A, const FVector2D& B, float Thick) { K.Cyl(FVector(A, 0.05), FVector(B, 0.05), Thick, Thick, 4, Color); };
	const TArray<FVector2D> Edge = R.Edge();
	for (int32 I = 0; I + 1 < Edge.Num(); ++I) Run(Edge[I], Edge[I + 1], 0.07f);
	auto Reach = [&](float Along, float Half, float Other) { const float Over = FMath::Max(0.f, FMath::Abs(Along) - Half + Cr); return Other - Cr + FMath::Sqrt(FMath::Max(0.f, Cr * Cr - Over * Over)); };
	for (float A = 0; A < HL; A += 5) for (const float S : { -1.f, 1.f }) if (A > 0 || S > 0) { const float W = Reach(A, HL, HW); Run(FVector2D(A * S, -W), FVector2D(A * S, W), 0.03f); }
	for (float L = 0; L < HW; L += 5) for (const float S : { -1.f, 1.f }) if (L > 0 || S > 0) { const float W = Reach(L, HW, HL); Run(FVector2D(-W, L * S), FVector2D(W, L * S), 0.03f); }
	C->SetStaticMesh(K.Build(this, Toon));
	C->SetWorldLocationAndRotation(FVector(R.Pos, R.Z) * 100, FRotator(0, R.Yaw, 0));
}

void ASnowRink::DrawRink(UStaticMeshComponent* C, const FRink& R)
{
	FMeshKit K;
	const float HL = R.HalfLength(), HW = R.HalfWidth();
	const FColor Red(196, 72, 78), Blue(62, 104, 186);
	constexpr float Paint = 0.008f;
	auto Bar = [&](float A, float Half, FColor Col) { K.Quad(FVector(A - Half, -HW + 0.05, Paint), FVector(A + Half, -HW + 0.05, Paint), FVector(A + Half, HW - 0.05, Paint), FVector(A - Half, HW - 0.05, Paint), Col, FVector::UpVector); };
	if (R.Frozen())
	{
		Bar(0, 0.12f, Red);
		for (const float S : { -1.f, 1.f }) Bar(S * HL * 0.33f, 0.12f, Blue);
		const double Ring = HW * 0.36;
		for (int32 I = 0; I < 40; ++I)
		{
			auto P = [&](double Rad, int32 N) { const double T = 2 * PI * N / 40; return FVector(FMath::Cos(T) * Rad, FMath::Sin(T) * Rad, Paint); };
			K.Quad(P(Ring - 0.05, I), P(Ring + 0.05, I), P(Ring + 0.05, I + 1), P(Ring - 0.05, I + 1), Blue, FVector::UpVector);
		}
	}
	// Strings of bulbs down both long sides. The ends stay open, for skaters and for the blade.
	constexpr double Tall = 2.7;
	const int32 Spans = FMath::Max(2, FMath::RoundToInt32((2 * HL - 4) / 6.5f));
	const double Span = (2 * HL - 4) / Spans;
	for (const double Side : { -HW - 0.9, HW + 0.9 })
		for (int32 I = 0; I <= Spans; ++I)
		{
			const double A = -HL + 2 + I * Span;
			K.Cyl(FVector(A, Side, -1.6), FVector(A, Side, Tall), 0.06f, 0.045f, 8, Pal::Wood);
			K.Box(FVector(A, Side, Tall + 0.05), FVector(0.09, 0.09, 0.05), Pal::Snow, 0.03f);
			if (I == Spans) continue;
			auto Wire = [&](double T) { return FVector(A + Span * T, Side, Tall - 0.08 - 2.2 * T * (1 - T)); };
			constexpr int32 N = 8;
			for (int32 J = 0; J < N; ++J) K.Cyl(Wire(J / double(N)), Wire((J + 1) / double(N)), 0.012f, 0.012f, 4, Pal::Dark);
			for (int32 J = 0; J < N; ++J) K.Box(Wire((J + 0.5) / N) - FVector(0, 0, 0.09), FVector(0.05, 0.05, 0.07), Pal::Lamp, 0.03f);
		}
	C->SetStaticMesh(K.Build(this, Toon));
	C->SetWorldLocationAndRotation(FVector(R.Pos, R.Z) * 100, FRotator(0, R.Yaw, 0));
	C->SetVisibility(true);
}

FString ASnowRink::Blocked(const FRink& R) const
{
	const FSnowField& F = Mode->Terrain->Field;
	bool bHit = false, bRink = false;
	float Lo = MAX_flt, Hi = -MAX_flt;
	Over(R, 2, [&](const FVector2D& P)
	{
		FVector2D Q = P;
		bHit |= Mode->Scenery->Collide(Q, 1) || Mode->Gear->Collide(Q, 0.5f);
		const float G = F.GroundAt(P.X, P.Y);
		Lo = FMath::Min(Lo, G);
		Hi = FMath::Max(Hi, G);
	});
	for (const FRink& O : Rinks)
	{
		Over(R, 2, [&](const FVector2D& P) { bRink |= O.Outside(P) < 2; });
		Over(O, 2, [&](const FVector2D& P) { bRink |= R.Outside(P) < 2; });
	}
	if (bRink) return TEXT("There is already a rink here");
	if (bHit) return TEXT("Something is in the way of the rink");
	if (Hi - Lo > 2.5f) return TEXT("Too steep for a rink - find flatter ground, like the base");
	return FString();
}

FString ASnowRink::Place()
{
	const FString Why = Blocked(Preview);
	if (!Why.IsEmpty()) return Why;
	const FSnowField& F = Mode->Terrain->Field;
	FRink R = Preview;
	R.Flood = 0;
	R.Id = 0;
	R.bTheirs = false;
	R.Seat(F, 1);
	R.Measure(F, 1);
	Rinks.Add(R);
	Marks.Add(NewMarks());
	DrawPlan(Marks.Last(), R, FColor(255, 150, 30, 0));
	Mode->Park->RinksChanged();
	const FVector2D Along = R.ToWorld(1, 0) - R.ToWorld(0, 0);
	for (float A = -R.HalfLength(); A <= R.HalfLength(); A += 3)
		for (float L = -R.HalfWidth(); L <= R.HalfWidth(); L += 3) Mode->Scenery->Fell(R.ToWorld(A, L), 2.5f, Along);
	return FString();
}

void ASnowRink::Smooth(const FRink& R)
{
	for (int32 K = 0; K < MaxCuts; ++K)
		if (R.Outside(CutAt[K]) < 1)
		{
			CutAt[K] = FVector2D(1e9, 1e9);
			Cuts->UpdateInstanceTransform(K, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001)), true, false, true);
		}
	Cuts->MarkRenderStateDirty();
}

void ASnowRink::Finish(int32 I)
{
	FRink& R = Rinks[I];
	R.Flood = 1;
	Spread(R, -R.HalfLength() - 1, R.HalfLength() + 1, 1e6f, R.bTheirs ? FSnowField::EFreeze::Mark : FSnowField::EFreeze::Flood);
	Smooth(R);
	R.Measure(Mode->Terrain->Field, 1);
	DrawRink(Marks[I], R);
	Mode->Park->RinksChanged();
}

void ASnowRink::Remove(int32 I)
{
	if (!Rinks.IsValidIndex(I)) return;
	const FRink R = Rinks[I];
	FSnowTool T;
	T.Center = R.Pos;
	T.Fwd = R.ToWorld(1, 0) - R.Pos;
	T.HalfLength = R.HalfLength() + 1;
	T.HalfWidth = R.HalfWidth() + 1;
	if (R.Flood > 0) Mode->Terrain->Field.Thaw(T);
	Smooth(R);
	Marks[I]->DestroyComponent();
	Marks.RemoveAt(I);
	Rinks.RemoveAt(I);
	Mode->Park->RinksChanged();
}

bool ASnowRink::Flood(int32 I)
{
	if (!Rinks.IsValidIndex(I)) return false;
	FRink& R = Rinks[I];
	if (R.Flood > 0 && R.Flood < 1) return true;   // already running
	if (!R.Frozen())
	{
		R.Measure(Mode->Terrain->Field, 0.5f);
		if (R.Level < FRink::Enough) return false;
	}
	R.Flood = 0.001f;
	R.bTheirs = false;
	Mode->Park->RinksChanged();
	DrawRink(Marks[I], R);
	return true;
}

int32 ASnowRink::SetRink(uint32 Id, const FRink& Like, FRink::EStage Stage)
{
	int32 I = Rinks.IndexOfByPredicate([Id](const FRink& R) { return R.Id == Id; });
	if (I == INDEX_NONE)
	{
		if (Rinks.Num() >= 64) return INDEX_NONE;
		I = Rinks.Add(Like);
		Rinks[I].Id = Id;
		Rinks[I].Flood = 0;
		Marks.Add(NewMarks());
		DrawPlan(Marks[I], Rinks[I], FColor(255, 150, 30, 0));
		Rinks[I].Measure(Mode->Terrain->Field, 1);
	}
	FRink& R = Rinks[I];
	// Water put on by two players at once would count twice, so only one of them runs it; the host goes first.
	if (Stage == FRink::EStage::Wet && R.Stage() == FRink::EStage::Wet) R.bTheirs |= Mode->IsGuest();
	else if (Stage == FRink::EStage::Wet)
	{
		R.Flood = 0.001f;
		R.bTheirs = true;
		R.Late = 0;
		DrawRink(Marks[I], R);
	}
	if (Stage == FRink::EStage::Ice && !R.Frozen())
	{
		R.bTheirs = true;
		Finish(I);
	}
	Mode->Park->RinksChanged();
	return I;
}

int32 ASnowRink::At(const FVector2D& P) const { return Rinks.IndexOfByPredicate([&](const FRink& R) { return R.Outside(P) < 0; }); }

int32 ASnowRink::NearestIce(const FVector2D& P) const
{
	int32 Best = INDEX_NONE;
	double D = MAX_dbl;
	for (int32 I = 0; I < Rinks.Num(); ++I)
		if (const double S = FVector2D::Distance(P, Rinks[I].Pos); Rinks[I].Frozen() && S < D)
		{
			D = S;
			Best = I;
		}
	return Best;
}

void ASnowRink::Scratch(const FVector& A, const FVector& B)
{
	const FVector D = B - A;
	const double Len = D.Size();
	if (Len < 0.01) return;
	CutAt[CutCursor] = FVector2D(A);
	Cuts->UpdateInstanceTransform(CutCursor, FTransform(D.Rotation(), ((A + B) / 2 + FVector(0, 0, 0.006)) * 100, FVector(Len, 1, 1)), true, true, true);
	CutCursor = (CutCursor + 1) % MaxCuts;
}

void ASnowRink::Spread(const FRink& R, float From, float To, float Front, FSnowField::EFreeze How)
{
	FSnowTool T;
	const float Mid = (From + To) / 2;
	T.Center = R.ToWorld(Mid, 0);
	T.Fwd = R.ToWorld(1, 0) - R.Pos;
	T.HalfLength = (To - From) / 2;
	T.HalfWidth = R.HalfWidth() + 0.5f;
	T.Z = R.Z;
	Mode->Terrain->Field.Freeze(T, [&](float A, float L)
	{
		A += Mid;
		// Faded over two cells, which draws a smooth edge at any angle to the grid.
		const float Edge = 0.5f - R.Outside(R.ToWorld(A, L)) / (2 * Snow::Cell);
		const float Wet = (Front - A - 0.7f * FMath::Sin(L * 0.9f) - 0.4f * FMath::Sin(L * 2.3f + A)) / 0.6f;
		return FMath::Clamp(FMath::Min(Edge, Wet), 0.f, 1.f);
	}, How);
}

void ASnowRink::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Mode || bPaused) return;
	Dt = FMath::Min(Dt, 0.1f);
	const FSnowField& F = Mode->Terrain->Field;
	Ghost->SetVisibility(bPlanning);
	GhostTimer += Dt;
	if (bPlanning && GhostTimer > 0.07f)
	{
		GhostTimer = 0;
		Preview.Seat(F, 2);
		Preview.Measure(F, 2);
		bBlocked = !Blocked(Preview).IsEmpty();
		DrawPlan(Ghost, Preview, bBlocked ? FColor(255, 50, 40, 0) : FColor(40, 200, 255, 0));
	}
	for (int32 I = 0; I < Rinks.Num(); ++I)
	{
		FRink& R = Rinks[I];
		if (R.Flood <= 0 || R.Frozen()) continue;
		// The water runs from one end to the other, and freezes behind its own front.
		const float HL = R.HalfLength(), Way = 2 * HL + 4, Was = -HL - 2 + Way * R.Flood;
		R.Flood = FMath::Min(1.f, R.Flood + Dt / (5 + HL * 0.25f));
		const float Front = -HL - 2 + Way * R.Flood;
		Spread(R, Was - 2.5f, Front + 1.2f, Front, R.bTheirs ? FSnowField::EFreeze::Mark : FSnowField::EFreeze::Flood);
		if (!R.Frozen()) continue;
		if (R.bTheirs)
		{
			// Theirs is a moment behind. If nothing comes at all they have left, and the host lets the rest of the water on.
			R.Flood = 0.999f;
			R.Late += Dt;
			if (R.Late > 4 && !Mode->IsGuest()) R.bTheirs = false;
			continue;
		}
		Finish(I);
		Mode->Groomer->Say(TEXT("The ice is ready - click it to go skating"));
	}
	Timer += Dt;
	if (Timer < 0.5f) return;
	Timer = 0;
	for (FRink& R : Rinks)
	{
		R.Measure(F, 1);
		// Two players who clear the same snow at the same moment take it away twice. The host mends the ice for everyone.
		if (R.bHole && R.Frozen() && Mode->Networked() && !Mode->IsGuest()) Spread(R, -R.HalfLength() - 1, R.HalfLength() + 1, 1e6f, FSnowField::EFreeze::Under);
	}
}

void ASnowRink::Serialize(FArchive& Ar)
{
	int32 N = Rinks.Num();
	Ar << N;
	if (Ar.IsLoading()) while (Rinks.Num()) Remove(Rinks.Num() - 1);
	for (int32 I = 0; I < N && !Ar.IsError(); ++I)
	{
		FRink R;
		if (Ar.IsSaving()) R = Rinks[I];
		bool bIce = R.Flood > 0;
		Ar << R.Pos << R.Yaw << R.Z << R.Size << bIce;
		if (!Ar.IsLoading() || Ar.IsError()) continue;
		R.Size = FMath::Clamp(R.Size, 0, 2);
		R.Flood = bIce ? 1 : 0;
		Rinks.Add(R);
		Marks.Add(NewMarks());
		if (bIce)
		{
			Spread(R, -R.HalfLength() - 1, R.HalfLength() + 1, 1e6f, FSnowField::EFreeze::Under);
			DrawRink(Marks.Last(), R);
		}
		else DrawPlan(Marks.Last(), R, FColor(255, 150, 30, 0));
		Rinks.Last().Measure(Mode->Terrain->Field, 1);
	}
	Mode->Park->RinksChanged();
}
