#include "SnowGear.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowTerrain.h"

namespace
{
	constexpr float MakeRate = 1.3f;       // m3 per second
	constexpr float DropsPerSecond = 260;
	constexpr int32 DropsPerLoad = 13;     // one visible flake cluster in thirteen carries the snow for all of them
	constexpr float Gravity = 5.5f;        // the plume floats on its own air stream
	constexpr float LampHeight = 9.f;
	const FVector Muzzle(0, 0, 1.75);
	FVector2D Heading(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
}

ASnowGear::ASnowGear()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
	Plume = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Plume");
	Plume->SetupAttachment(RootComponent);
	Plume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Plume->SetCastShadow(true);   // its shadow is what makes white snow show up against white ground
}

UStaticMeshComponent* ASnowGear::Part(UStaticMesh* M)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetStaticMesh(M);
	C->RegisterComponent();
	return C;
}

void ASnowGear::Init(ASnowTerrain* InTerrain)
{
	Terrain = InTerrain;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));

	FMeshKit S;   // sled, travelling along +X
	for (int32 Sd = -1; Sd <= 1; Sd += 2)
	{
		S.Box(FVector(-0.1, Sd * 0.75, 0.08), FVector(1.25, 0.14, 0.05), Pal::Dark, 0.02f);
		S.Box(FVector(1.25, Sd * 0.75, 0.2), FVector(0.22, 0.14, 0.04), Pal::Dark, 0.02f, FVector2D(1, 1), FRotator(38, 0, 0));
		for (int32 E = -1; E <= 1; E += 2) S.Box(FVector(E * 0.7, Sd * 0.68, 0.32), FVector(0.06, 0.06, 0.24), Pal::Steel, 0.01f);
	}
	S.Box(FVector(0, 0, 0.58), FVector(1.0, 0.8, 0.07), Pal::Yellow, 0.02f);
	S.Box(FVector(1.55, 0, 0.5), FVector(0.65, 0.07, 0.06), Pal::Dark, 0.01f);
	S.Box(FVector(-0.72, 0, 0.92), FVector(0.22, 0.5, 0.28), Pal::Navy, 0.04f);
	S.Box(FVector(-0.95, 0.2, 1.0), FVector(0.015, 0.12, 0.08), FColor(90, 255, 140, 40), 0.005f);
	S.Cyl(FVector(0, 0, 0.6), FVector(0, 0, 1.3), 0.2f, 0.16f, 12, Pal::Steel);
	SledMesh = S.Build(this, Toon);

	FMeshKit B;   // barrel, firing along +X
	B.Box(FVector(0, 0, -0.42), FVector(0.14, 0.62, 0.05), Pal::Steel, 0.02f);
	for (int32 Sd = -1; Sd <= 1; Sd += 2) B.Box(FVector(0, Sd * 0.6, -0.2), FVector(0.1, 0.05, 0.26), Pal::Steel, 0.02f);
	B.Cyl(FVector(-0.75, 0, 0), FVector(-0.45, 0, 0), 0.62f, 0.52f, 20, Pal::Yellow);
	B.Cyl(FVector(-0.45, 0, 0), FVector(0.75, 0, 0), 0.52f, 0.5f, 20, Pal::Orange);
	B.Cyl(FVector(0.75, 0, 0), FVector(0.95, 0, 0), 0.56f, 0.56f, 20, Pal::Steel);
	B.Cyl(FVector(0.951, 0, 0), FVector(0.955, 0, 0), 0.46f, 0.46f, 20, Pal::Dark);
	for (int32 I = 0; I < 16; ++I)
	{
		const double A = 2 * PI * I / 16;
		B.Box(FVector(0.98, FMath::Cos(A) * 0.51, FMath::Sin(A) * 0.51), FVector(0.03, 0.03, 0.03), Pal::Snow, 0.005f);
	}
	BarrelMesh = B.Build(this, Toon);

	FMeshKit F;
	F.Cyl(FVector(0.95, 0, 0), FVector(1.02, 0, 0), 0.1f, 0.06f, 10, Pal::Yellow);
	for (int32 I = 0; I < 5; ++I)
	{
		F.Xf = FTransform(FQuat(FVector::XAxisVector, 2 * PI * I / 5));
		F.Box(FVector(0.97, 0, 0.25), FVector(0.012, 0.07, 0.19), Pal::Steel, 0.005f, FVector2D(1, 1.5), FRotator(0, 25, 0));
	}
	FanMesh = F.Build(this, Toon);

	FMeshKit P;
	P.Cyl(FVector(0, 0, -2), FVector(0, 0, LampHeight), 0.16f, 0.1f, 10, Pal::Steel);
	P.Box(FVector(0, 0, 0.5), FVector(0.24, 0.24, 0.7), Pal::Orange, 0.05f);
	P.Box(FVector(0.15, 0, LampHeight), FVector(0.08, 1.15, 0.07), Pal::Dark, 0.02f);
	PoleMesh = P.Build(this, Toon);
	for (int32 On = 0; On < 2; ++On)
	{
		FMeshKit H;
		for (const float Y : { -0.75f, 0.f, 0.75f })
		{
			H.Box(FVector(0.32, Y, LampHeight - 0.02), FVector(0.14, 0.3, 0.22), Pal::Dark, 0.03f, FVector2D(1, 1), FRotator(-32, 0, 0));
			H.Box(FVector(0.45, Y, LampHeight - 0.1), FVector(0.02, 0.25, 0.17), On ? Pal::Lamp : FColor(120, 128, 140), 0.01f, FVector2D(1, 1), FRotator(-32, 0, 0));
		}
		(On ? HeadOn : HeadOff) = H.Build(this, Toon);
	}

	FMeshKit Fl;
	FRandomStream R(31);
	for (int32 I = 0; I < 9; ++I)
		Fl.Box(R.GetUnitVector() * FMath::Sqrt(R.FRand()), FVector(R.FRandRange(0.05f, 0.17f), R.FRandRange(0.05f, 0.14f), R.FRandRange(0.04f, 0.1f)), Pal::Snow, 0, FVector2D(0.6, 0.6), FRotator(R.FRandRange(-60, 60), R.FRandRange(0, 360), 0));
	Plume->SetStaticMesh(Fl.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Grain.M_Grain"))));
	Drops.SetNum(2600);
	DropXf.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001)), Drops.Num());
	Plume->AddInstances(DropXf, false, true);
}

int32 ASnowGear::NearestCannon(const FVector2D& P, float MaxDist) const
{
	int32 Best = INDEX_NONE;
	double D = MaxDist;
	for (int32 I = 0; I < Cannons.Num(); ++I)
		if (const double S = FVector2D::Distance(P, Cannons[I].Pos); S < D)
		{
			D = S;
			Best = I;
		}
	return Best;
}

void ASnowGear::MakeCannonParts()
{
	CannonParts.Add(Part(SledMesh));
	CannonParts.Add(Part(BarrelMesh));
	CannonParts.Add(Part(FanMesh));
}

int32 ASnowGear::AddCannon(const FVector2D& P, float Yaw)
{
	if (Cannons.Num() >= MaxCannons) return INDEX_NONE;
	FSnowCannon& C = Cannons.AddDefaulted_GetRef();
	C.Pos = P;
	C.Yaw = Yaw;
	C.Z = Terrain->Field.SurfaceAt(P.X, P.Y);
	MakeCannonParts();
	return Cannons.Num() - 1;
}

void ASnowGear::Tow(const FVector2D& Hitch, float HitchYaw)
{
	if (!Cannons.IsValidIndex(Towed)) return;
	FSnowCannon& C = Cannons[Towed];
	C.bGliding = false;
	const FVector2D D = Hitch - C.Pos;
	// Drags behind like a trailer, and is shoved straight when backing up would fold it.
	const float Free = D.Size() > 0.1 ? FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)) : HitchYaw;
	C.Yaw = HitchYaw - FMath::Clamp(FMath::FindDeltaAngleDegrees(Free, HitchYaw), -65.f, 65.f);
	C.Pos = Hitch - Heading(C.Yaw) * 2.2;
}

bool ASnowGear::Collide(FVector2D& At, float Radius) const
{
	bool bHit = false;
	auto Push = [&](const FVector2D& P, double R)
	{
		const FVector2D D = At - P;
		const double L = D.Size();
		if (L >= R + Radius || L < 1e-3) return;
		At = P + D / L * (R + Radius);
		bHit = true;
	};
	for (int32 I = 0; I < Cannons.Num(); ++I) if (I != Towed) Push(Cannons[I].Pos, 1.0);
	for (const FSlopeLamp& L : Lamps) Push(FVector2D(L.Pos), 0.3);
	return bHit;
}

void ASnowGear::MakeLampParts(const FSlopeLamp& L)
{
	const FTransform X(FRotator(0, L.Yaw, 0), L.Pos * 100);
	LampParts.Add(Part(PoleMesh));
	LampParts.Last()->SetWorldTransform(X);
	LampParts.Add(Part(HeadOff));
	LampParts.Last()->SetWorldTransform(X);
	USpotLightComponent* S = NewObject<USpotLightComponent>(this);
	S->SetupAttachment(RootComponent);
	S->SetMobility(EComponentMobility::Movable);
	S->IntensityUnits = ELightUnits::Unitless;
	S->SetIntensity(0);
	S->SetAttenuationRadius(5200);
	S->SetInnerConeAngle(40);
	S->SetOuterConeAngle(72);
	S->SetLightColor(FLinearColor(1.f, 0.92f, 0.74f));
	S->SetCastShadows(false);
	S->MaxDrawDistance = 160000;
	S->MaxDistanceFadeRange = 30000;
	S->RegisterComponent();
	S->SetWorldLocationAndRotation((L.Pos + FVector(Heading(L.Yaw) * 0.6, LampHeight)) * 100, FRotator(-42, L.Yaw, 0));
	S->SetVisibility(false);
	Lights.Add(S);
}

bool ASnowGear::AddLamp(const FVector2D& P, float Yaw)
{
	if (Lamps.Num() >= MaxLamps) return false;
	FSlopeLamp& L = Lamps.AddDefaulted_GetRef();
	L.Pos = FVector(P, Terrain->Field.SurfaceAt(P.X, P.Y));
	L.Yaw = Yaw;
	MakeLampParts(L);
	if (bLampsOn) L.SwitchAt = Clock + 0.25;   // joins the ones already burning
	return true;
}

void ASnowGear::TurnLamp(int32 I, float Degrees)
{
	FSlopeLamp& L = Lamps[I];
	L.Yaw = FRotator::NormalizeAxis(L.Yaw + Degrees);
	const FTransform X(FRotator(0, L.Yaw, 0), L.Pos * 100);
	LampParts[I * 2]->SetWorldTransform(X);
	LampParts[I * 2 + 1]->SetWorldTransform(X);
	Lights[I]->SetWorldLocationAndRotation((L.Pos + FVector(Heading(L.Yaw) * 0.6, LampHeight)) * 100, FRotator(-42, L.Yaw, 0));
}

void ASnowGear::ShowGhost(int32 Kind, const FVector2D& P, float Yaw)
{
	if (!Ghost.Num())
	{
		for (UStaticMesh* M : { PoleMesh.Get(), HeadOn.Get(), SledMesh.Get(), BarrelMesh.Get() })
		{
			Ghost.Add(Part(M));
			Ghost.Last()->SetCastShadow(false);
		}
	}
	const FVector At(P, Terrain->Field.SurfaceAt(P.X, P.Y));
	for (int32 I = 0; I < 4; ++I) Ghost[I]->SetVisibility(Kind == (I < 2 ? 1 : 2));
	if (Kind == 1) for (int32 I = 0; I < 2; ++I) Ghost[I]->SetWorldLocationAndRotation(At * 100, FRotator(0, Yaw, 0));
	if (Kind == 2)
	{
		Ghost[2]->SetWorldLocationAndRotation(At * 100, FRotator(0, Yaw - 180, 0));
		Ghost[3]->SetWorldLocationAndRotation((At + Muzzle) * 100, FRotator(34, Yaw, 0));
	}
}

int32 ASnowGear::LitLamps() const
{
	int32 N = 0;
	for (const FSlopeLamp& L : Lamps) N += L.bLit;
	return N;
}

void ASnowGear::SwitchLamps(const FVector2D& From)
{
	bLampsOn = !bLampsOn;
	TArray<int32> Order;
	for (int32 I = 0; I < Lamps.Num(); ++I)
	{
		Lamps[I].SwitchAt = -1;
		if (Lamps[I].bLit != bLampsOn) Order.Add(I);
	}
	// Walk from lamp to nearest lamp, so the light runs along the slope instead of jumping about.
	FVector2D At = From;
	const double Gap = FMath::Min(0.42, 14.0 / FMath::Max(1, Order.Num()));
	for (double T = Clock + 0.15; Order.Num(); T += Gap)
	{
		int32 Best = 0;
		for (int32 K = 1; K < Order.Num(); ++K)
			if (FVector2D::DistSquared(FVector2D(Lamps[Order[K]].Pos), At) < FVector2D::DistSquared(FVector2D(Lamps[Order[Best]].Pos), At)) Best = K;
		Lamps[Order[Best]].SwitchAt = T;
		At = FVector2D(Lamps[Order[Best]].Pos);
		Order.RemoveAt(Best);
	}
}

void ASnowGear::ShowLamp(int32 I)
{
	const FSlopeLamp& L = Lamps[I];
	// Strikes with a flash and a couple of stutters before it settles.
	float K = 0;
	if (L.bLit) K = L.Age < 0.06f ? 1.9f : L.Age < 0.11f ? 0.25f : L.Age < 0.17f ? 1.5f : 1.f + 0.45f * FMath::Exp(-(L.Age - 0.17f) * 7);
	Lights[I]->SetVisibility(K > 0);
	if (K > 0) Lights[I]->SetIntensity(150000 * K);
	UStaticMesh* Want = K > 0.5f ? HeadOn : HeadOff;
	if (LampParts[I * 2 + 1]->GetStaticMesh() != Want) LampParts[I * 2 + 1]->SetStaticMesh(Want);
}

bool ASnowGear::RemoveNearest(const FVector2D& P, float MaxDist)
{
	int32 Lamp = INDEX_NONE;
	double D = MaxDist;
	for (int32 I = 0; I < Lamps.Num(); ++I)
		if (const double S = FVector2D::Distance(P, FVector2D(Lamps[I].Pos)); S < D)
		{
			D = S;
			Lamp = I;
		}
	if (const int32 C = NearestCannon(P, D); C != INDEX_NONE)
	{
		RemoveCannon(C);
		return true;
	}
	if (Lamp == INDEX_NONE) return false;
	RemoveLamp(Lamp);
	return true;
}

void ASnowGear::RemoveCannon(int32 C)
{
	for (int32 K = 2; K >= 0; --K)
	{
		CannonParts[C * 3 + K]->DestroyComponent();
		CannonParts.RemoveAt(C * 3 + K);
	}
	Cannons.RemoveAt(C);
	if (Towed == C) Towed = INDEX_NONE;
	else if (Towed > C) --Towed;
	for (FDrop& Dr : Drops) Dr.Cannon = Dr.Cannon == C ? -1 : Dr.Cannon > C ? Dr.Cannon - 1 : Dr.Cannon;
}

void ASnowGear::RemoveLamp(int32 Lamp)
{
	for (int32 K = 1; K >= 0; --K)
	{
		LampParts[Lamp * 2 + K]->DestroyComponent();
		LampParts.RemoveAt(Lamp * 2 + K);
	}
	Lights[Lamp]->DestroyComponent();
	Lights.RemoveAt(Lamp);
	Lamps.RemoveAt(Lamp);
}

int32 ASnowGear::SetCannon(uint32 Id, const FSnowCannon& New)
{
	int32 I = Cannons.IndexOfByPredicate([Id](const FSnowCannon& C) { return C.Id == Id; });
	if (I == INDEX_NONE)
	{
		I = AddCannon(New.Pos, New.Yaw);
		if (I == INDEX_NONE) return I;
		Cannons[I].Id = Id;
	}
	FSnowCannon& C = Cannons[I];
	C.Aim = New.Aim;
	C.bOn = New.bOn;
	if (I == Towed) return I;   // on our own hook
	C.Yaw = New.Yaw;
	C.Goal = New.Pos;
	C.bGliding = C.Pos != C.Goal;
	return I;
}

int32 ASnowGear::SetLamp(uint32 Id, const FVector& P, float Yaw)
{
	int32 I = Lamps.IndexOfByPredicate([Id](const FSlopeLamp& L) { return L.Id == Id; });
	if (I == INDEX_NONE)
	{
		if (!AddLamp(FVector2D(P), Yaw)) return I;
		I = Lamps.Num() - 1;
		Lamps[I].Id = Id;
	}
	Lamps[I].Pos = P;
	TurnLamp(I, Yaw - Lamps[I].Yaw);
	Lamps[I].Yaw = Yaw;   // to the bit, or it would look changed
	return I;
}

void ASnowGear::Fire(int32 Index, float Dt)
{
	FSnowCannon& C = Cannons[Index];
	int32 Running = 0;
	for (const FSnowCannon& O : Cannons) Running += O.bOn;
	// Many cannons share the visible plume budget; the snow they make does not change.
	const float Rate = FMath::Min(DropsPerSecond, Drops.Num() / 2.6f / FMath::Max(1, Running));
	for (C.Debt += Dt * Rate; C.Debt >= 1; C.Debt -= 1)
	{
		const float Dir = C.Yaw + C.Aim + (FMath::FRand() + FMath::FRand() - 1) * 9;
		const float Dist = 17 + (FMath::FRand() + FMath::FRand() - 1) * 7;
		const FVector2D H = Heading(Dir), To = C.Pos + H * Dist;
		const float Life = FMath::FRandRange(1.7f, 2.3f), Land = Terrain->Field.SurfaceAt(To.X, To.Y);
		FDrop& D = Drops[DropCursor];
		DropCursor = (DropCursor + 1) % Drops.Num();
		if (bLaysSnow && D.Volume > 0 && D.Age < D.Life) Terrain->Field.Sprinkle(FVector2D(D.P), 1.5f, D.Volume, Hardness);
		D.P = FVector(C.Pos + Heading(C.Yaw + C.Aim) * 0.9, C.Z + Muzzle.Z + 0.55);
		// Aimed so that it comes down exactly where its snow is laid.
		D.V = FVector(H * (FVector2D::Distance(To, FVector2D(D.P)) / Life), (Land - D.P.Z) / Life + 0.5f * Gravity * Life);
		D.Age = 0;
		D.Life = Life;
		D.Cannon = Index;
		D.Volume = ++C.Shot % DropsPerLoad ? 0.f : MakeRate / Rate * DropsPerLoad;
	}
}

void ASnowGear::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Terrain || bPaused) return;
	Dt = FMath::Min(Dt, 0.1f);
	Clock += Dt;
	FSnowField& F = Terrain->Field;

	for (int32 I = 0; I < Cannons.Num(); ++I)
	{
		FSnowCannon& C = Cannons[I];
		if (C.bGliding && I != Towed)
		{
			C.Pos = FMath::Vector2DInterpTo(C.Pos, C.Goal, Dt, 9);
			if (FVector2D::Distance(C.Pos, C.Goal) < 0.01) { C.Pos = C.Goal; C.bGliding = false; }
		}
		C.Z = FMath::FInterpTo(C.Z, F.SurfaceAt(C.Pos.X, C.Pos.Y), Dt, 8);
		C.Spin += (C.bOn ? 1500 : 0) * Dt;
		if (C.bOn) Fire(I, Dt);
		const FVector2D H = Heading(C.Yaw), R(-H.Y, H.X), A = C.Pos + H, B = C.Pos - H, L = C.Pos - R * 0.7, Q = C.Pos + R * 0.7;
		const FVector Fwd(H * 2, F.SurfaceAt(A.X, A.Y) - F.SurfaceAt(B.X, B.Y)), Rt(R * 1.4, F.SurfaceAt(Q.X, Q.Y) - F.SurfaceAt(L.X, L.Y));
		const FVector Org(C.Pos, C.Z);
		CannonParts[I * 3]->SetWorldTransform(FTransform(FRotationMatrix::MakeFromXY(Fwd, Rt).ToQuat(), Org * 100));
		const FTransform Barrel(FRotator(34, C.Yaw + C.Aim, 0), (Org + Muzzle) * 100);
		CannonParts[I * 3 + 1]->SetWorldTransform(Barrel);
		CannonParts[I * 3 + 2]->SetWorldTransform(FTransform(FRotator(0, 0, FMath::Fmod(C.Spin, 360.f))) * Barrel);
	}

	bool bAny = false;
	for (int32 I = 0; I < Drops.Num(); ++I)
	{
		FDrop& D = Drops[I];
		if (D.Life <= 0) continue;
		bAny = true;
		D.Age += Dt;
		if (D.Age >= D.Life)
		{
			if (D.Volume > 0)
			{
				if (bLaysSnow) F.Sprinkle(FVector2D(D.P), 1.5f, D.Volume, Hardness);
				if (Cannons.IsValidIndex(D.Cannon)) Cannons[D.Cannon].Made += D.Volume;
			}
			D = FDrop();
			DropXf[I].SetScale3D(FVector(0.001));
			continue;
		}
		D.V.Z -= Gravity * Dt;
		D.P += D.V * Dt;
		const float A = D.Age / D.Life;
		DropXf[I] = FTransform(FRotator(I * 37 + D.Age * 90, I * 71, 0), D.P * 100, FVector((0.2f + 0.5f * A) * FMath::Min(1.f, (1 - A) * 6)));
	}
	Plume->SetVisibility(bAny);
	if (bAny) Plume->BatchUpdateInstancesTransforms(0, DropXf, true, true, true);

	if (bLaysSnow && (RelaxTimer += Dt) > 0.7f)
	{
		RelaxTimer = 0;
		for (const FSnowCannon& C : Cannons) if (C.bOn) F.Relax(C.Pos + Heading(C.Yaw + C.Aim) * 17, 11);
	}

	for (int32 I = 0; I < Lamps.Num(); ++I)
	{
		FSlopeLamp& L = Lamps[I];
		L.Age += Dt;
		if (L.SwitchAt >= 0 && Clock >= L.SwitchAt)
		{
			L.SwitchAt = -1;
			L.bLit = bLampsOn;
			L.Age = 0;
			++Clunks;
			ShowLamp(I);
		}
		else if (L.bLit && L.Age < 1.2f) ShowLamp(I);
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if ((ShadowTimer += Dt) > 0.5f && PC && PC->PlayerCameraManager)
	{
		// Only the few nearest lamps cast shadows, which keeps a long lit slope affordable.
		ShadowTimer = 0;
		const FVector Cam = PC->PlayerCameraManager->GetCameraLocation() / 100;
		TArray<TPair<double, int32>> Near;
		for (int32 I = 0; I < Lamps.Num(); ++I) if (Lamps[I].bLit) Near.Add({ FVector::DistSquared(Lamps[I].Pos, Cam), I });
		Near.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		for (int32 K = 0; K < Near.Num(); ++K)
		{
			const bool bCast = K < 3 && Near[K].Key < 70 * 70;
			if ((bool)Lights[Near[K].Value]->CastShadows != bCast) Lights[Near[K].Value]->SetCastShadows(bCast);
		}
	}
}

void ASnowGear::Serialize(FArchive& Ar)
{
	int32 NC = Cannons.Num(), NL = Lamps.Num();
	Ar << NC << NL << bLampsOn;
	if (Ar.IsLoading())
	{
		while (RemoveNearest(FVector2D::ZeroVector, MAX_flt)) {}
		for (FDrop& D : Drops) D = FDrop();
		for (FTransform& T : DropXf) T.SetScale3D(FVector(0.001));
		Towed = INDEX_NONE;
	}
	for (int32 I = 0; I < NC && !Ar.IsError(); ++I)
	{
		FSnowCannon C;
		if (Ar.IsSaving()) C = Cannons[I];
		Ar << C.Pos << C.Yaw << C.Aim << C.bOn << C.Made;
		if (Ar.IsLoading() && !Ar.IsError())
			if (const int32 K = AddCannon(C.Pos, C.Yaw); K != INDEX_NONE)
			{
				Cannons[K].Aim = C.Aim;
				Cannons[K].bOn = C.bOn;
				Cannons[K].Made = C.Made;
			}
	}
	for (int32 I = 0; I < NL && !Ar.IsError(); ++I)
	{
		FSlopeLamp L;
		if (Ar.IsSaving()) L = Lamps[I];
		Ar << L.Pos << L.Yaw;
		if (Ar.IsLoading() && !Ar.IsError() && Lamps.Num() < MaxLamps)
		{
			L.bLit = bLampsOn;
			Lamps.Add(L);
			MakeLampParts(L);
			ShowLamp(Lamps.Num() - 1);
		}
	}
}
