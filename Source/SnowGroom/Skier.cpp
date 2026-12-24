#include "Skier.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGrains.h"
#include "SnowTerrain.h"

static FVector2D Heading(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }

ASkier::ASkier()
{
	Arms = CreateDefaultSubobject<UStaticMeshComponent>("Arms");
	Arms->SetupAttachment(Rider);
	Arms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ASkier::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	const FColor Jacket(238, 74, 58), Pants(44, 62, 108), Boot(34, 36, 44), Skin(40, 42, 50);
	FMeshKit S;
	const FColor Base(24, 26, 34), Top(28, 150, 235);
	S.Box(FVector(0, 0, 0.022), FVector(0.42, 0.042, 0.014), Top, 0.006f);                                                          // waist
	S.Box(FVector(0.54, 0, 0.026), FVector(0.17, 0.064, 0.013), Top, 0.006f, FVector2D(1, 1), FRotator(2, 0, 0));                    // shovel
	S.Box(FVector(0.76, 0, 0.075), FVector(0.09, 0.056, 0.011), Pal::Orange, 0.005f, FVector2D(1, 0.8), FRotator(34, 0, 0));
	S.Box(FVector(-0.52, 0, 0.024), FVector(0.15, 0.058, 0.013), Top, 0.006f);                                                       // tail
	S.Box(FVector(-0.69, 0, 0.045), FVector(0.04, 0.05, 0.011), Pal::Orange, 0.005f, FVector2D(1, 1), FRotator(-24, 0, 0));
	S.Box(FVector(0.17, 0, 0.055), FVector(0.05, 0.04, 0.025), Base, 0.01f);
	S.Box(FVector(-0.17, 0, 0.06), FVector(0.06, 0.04, 0.03), Base, 0.01f);
	// Stiff boots, canted forward
	S.Box(FVector(0.01, 0, 0.09), FVector(0.15, 0.055, 0.045), Boot, 0.02f);
	S.Box(FVector(-0.02, 0, 0.24), FVector(0.085, 0.065, 0.13), Boot, 0.03f, FVector2D(0.95, 1), FRotator(-14, 0, 0));
	for (int32 B = 0; B < 3; ++B) S.Box(FVector(0.05 + B * 0.012, 0, 0.16 + B * 0.07), FVector(0.03, 0.07, 0.01), Pal::Orange, 0.003f, FVector2D(1, 1), FRotator(-14, 0, 0));
	for (UStaticMeshComponent* C : Skis) C->SetStaticMesh(S.Build(this, Toon));

	FMeshKit L;   // legs, bent at the knee
	for (int32 Sd = -1; Sd <= 1; Sd += 2)
	{
		L.Cyl(FVector(-0.02, Sd * 0.14, 0.24), FVector(0.17, Sd * 0.14, 0.52), 0.075f, 0.09f, 8, Pants);
		L.Cyl(FVector(0.17, Sd * 0.14, 0.52), FVector(-0.12, Sd * 0.1, 0.86), 0.09f, 0.115f, 8, Pants);
	}
	L.Box(FVector(-0.12, 0, 0.9), FVector(0.12, 0.17, 0.1), Pants, 0.05f);
	Body->SetStaticMesh(L.Build(this, Toon));

	FMeshKit T;   // upper body, pivoting at the hips
	T.Box(FVector(0.03, 0, 0.27), FVector(0.13, 0.2, 0.28), Jacket, 0.07f, FVector2D(0.95, 1.12));
	T.Box(FVector(0.03, 0, 0.36), FVector(0.137, 0.212, 0.035), Pal::Snow, 0.015f);
	T.Box(FVector(0.06, 0, 0.7), FVector(0.13, 0.115, 0.14), Pal::Snow, 0.075f);
	T.Box(FVector(0.18, 0, 0.7), FVector(0.025, 0.1, 0.045), Pal::Orange, 0.015f);
	FMeshKit A;   // arms and poles, swinging about the shoulders
	for (int32 Sd = -1; Sd <= 1; Sd += 2)
	{
		A.Cyl(FVector(0, Sd * 0.24, 0), FVector(0.09, Sd * 0.33, -0.23), 0.07f, 0.06f, 8, Jacket);
		A.Cyl(FVector(0.09, Sd * 0.33, -0.23), FVector(0.33, Sd * 0.31, -0.27), 0.06f, 0.05f, 8, Jacket);
		A.Box(FVector(0.36, Sd * 0.31, -0.27), FVector(0.05, 0.045, 0.05), Skin, 0.02f);
		A.Cyl(FVector(0.37, Sd * 0.32, -0.2), FVector(-0.42, Sd * 0.40, -1.05), 0.013f, 0.01f, 5, Pal::Dark);
		A.Cyl(FVector(-0.37, Sd * 0.395, -1.0), FVector(-0.385, Sd * 0.397, -1.015), 0.045f, 0.045f, 8, Pal::Steel);
	}
	PoleArms = A.Build(this, Toon);
	Arms->SetStaticMesh(PoleArms);
	FMeshKit B;   // the same arms held out to a tow bar, straight along X
	for (int32 Sd = -1; Sd <= 1; Sd += 2)
	{
		B.Cyl(FVector(0, Sd * 0.24, 0), FVector(0.26, Sd * 0.25, -0.07), 0.07f, 0.06f, 8, Jacket);
		B.Cyl(FVector(0.26, Sd * 0.25, -0.07), FVector(0.5, Sd * 0.13, 0), 0.06f, 0.05f, 8, Jacket);
		B.Box(FVector(0.53, Sd * 0.13, 0), FVector(0.05, 0.045, 0.05), Skin, 0.02f);
		B.Cyl(FVector(0.55, Sd * 0.22, 0), FVector(0.85, 0, 0), 0.01f, 0.01f, 5, Pal::Orange);
	}
	B.Cyl(FVector(0.55, -0.24, 0), FVector(0.55, 0.24, 0), 0.018f, 0.018f, 6, Pal::Dark);
	TowArms = B.Build(this, Toon);
	Arms->SetRelativeLocation(FVector(3, 0, 48));
	Rider->SetStaticMesh(T.Build(this, Toon));
	Lamp->SetRelativeLocation(FVector(30, 0, 165));
	Lamp->SetIntensity(22000);
	SetActorHiddenInGame(true);
}

void ASkier::PlaceAt(const FVector2D& P, float InYaw)
{
	Super::PlaceAt(P, InYaw);
	Down = Spin = Stroke = Thrust = Swing = Tuck = Skid = Edge = 0;   // on their feet, whatever came before
	bPoling = bPlanted = bHop = false;
}

void ASkier::Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side)
{
	Tuck = FMath::FInterpTo(Tuck, !bAir && Throttle > 0 && !bPoling && Fwd > 4 ? 1.f : 0.f, Dt, 5);
	if (FMath::Abs(Steer) > 0.2f && Skid < 0.3f) SkidSide = FMath::Sign(Steer);
	Skid = FMath::FInterpTo(Skid, !bAir && Throttle < 0 && FMath::Abs(Fwd) > 0.6f ? 1.f : 0.f, Dt, 9);
	Edge = FMath::FInterpTo(Edge, bAir || Down > 0 ? 0.f : FMath::Clamp(FMath::Atan(YawRate * FMath::Abs(Fwd) / 9.81f) * 1.15f, -0.95f, 0.95f), Dt, 8);
	// Double-poling: whenever W is held and the hill is not doing the work. A little overlap keeps it from flickering at the limit.
	const float Drop = -9.81f * G.Along;
	bPoling = !bAir && Down <= 0 && Throttle > 0 && Fwd > -0.6f && Fwd < (bPoling ? 6.2f : 5.2f) && Drop < 1.3f;
	Thrust = 0;
	const float Reach = Swing;
	if (bPoling || Stroke > 0.02f)
	{
		// Swing forward, plant, drive back, follow through. A stroke under way is always finished.
		const float Was = Stroke;
		Stroke += Dt / FMath::Lerp(1.15f, 0.85f, FMath::Clamp(Fwd / 6, 0.f, 1.f));
		if (Stroke >= 1) Stroke = bPoling ? Stroke - 1 : 0;
		Swing = Stroke < 0.36f ? FMath::SmoothStep(0.f, 0.36f, Stroke) * 2 - 1 : Stroke < 0.44f ? 1.f : Stroke < 0.80f ? 1 - 2 * FMath::SmoothStep(0.44f, 0.80f, Stroke) : -1.f;
		if (Was < 0.44f && Stroke >= 0.44f) bPlanted = true;
		if (bPoling && Stroke > 0.44f && Stroke < 0.80f) Thrust = FMath::Sin(PI * (Stroke - 0.44f) / 0.36f);
	}
	else Swing = FMath::FInterpTo(Reach, 0, Dt, 6);
	if (Down > 0)
	{
		Down -= Dt;
		YawRate = 0;
		if (!bAir)
		{
			Fwd *= FMath::Exp(-Dt * 2.5f);
			Side *= FMath::Exp(-Dt * 2.5f);
		}
		bHop = false;
		return;
	}
	if (bAir)
	{
		// Winding up a spin; letting go settles it.
		YawRate = FMath::FInterpTo(YawRate, Steer * 6.4f, Dt, FMath::Abs(Steer) > 0.1f ? 9 : 5);
		Spin += YawRate * Dt;
		return;
	}
	if (bHop)
	{
		VelZ += 3.6f;
		bLaunch = true;
	}
	bHop = false;
	Spin = 0;

	const float Pull = -9.81f * G.Along / FMath::Sqrt(1 + G.Along * G.Along), V = FMath::Abs(Fwd);
	Fwd += Pull * Dt;
	// Each push is felt, then the skis run until the next.
	Fwd += Thrust * Throttle * 11.f * (1 - 0.8f * FMath::Clamp(Fwd / 6.2f, 0.f, 1.f)) * Dt;
	// Side-stepping: edges carry the weight, so a skier can always get up out of a dip.
	if (Throttle > 0 && Pull < 0 && Fwd < 1.2f && Fwd > -0.6f && G.Along < 0.6f) Fwd -= Pull * Dt;
	const float Glide = FMath::Lerp(0.9f, 0.25f, G.Pack), Air = FMath::Lerp(0.0066f, 0.0036f, Tuck) * V * V;
	float Stop = Glide + Air + Skid * FMath::Lerp(10.f, 12.5f, G.Pack);
	if (V < 0.5f && FMath::Abs(Pull) < 1.0f && Throttle <= 0) Stop += 3;
	Fwd = FMath::Sign(Fwd) * FMath::Max(0.f, FMath::Abs(Fwd) - Stop * Dt);

	// Edges bite: on packed snow a turn is carved and keeps its speed, in powder it drifts and gives some up.
	Side += -9.81f * G.Across / FMath::Sqrt(1 + G.Across * G.Across) * Dt * 0.35f;
	const float Was = Side;
	Side *= FMath::Exp(-Dt * FMath::Lerp(3.5f, 8.5f, G.Pack) * (1 - 0.6f * Skid));
	Fwd += FMath::Sign(Fwd) * FMath::Abs(Was - Side) * FMath::Lerp(0.1f, 0.32f, G.Pack) * (1 - Skid);
	const float Turn = (1.4f + FMath::Min(1.0f, V * 0.1f)) * (1 - 0.4f * FMath::Clamp(V / 28, 0.f, 1.f)) * (1 - 0.45f * Tuck) * (1 - 0.5f * Skid);
	YawRate = FMath::FInterpTo(YawRate, Steer * Turn, Dt, 6);
}

void ASkier::Landed(float Impact)
{
	HalfTurns = FMath::RoundToInt32(FMath::Abs(FMath::RadiansToDegrees(Spin)) / 180);
	Spin = 0;
	if (Vel.Size() > 5)
	{
		const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(Vel.Y, Vel.X))));
		if (Off > 55 && Off < 125) Crashed();
		else YawRate *= 0.2f;
	}
	if (Impact > 15) Crashed();
}

void ASkier::Crashed()
{
	if (Down > 0) return;
	++Crashes;
	Down = 1.7f;
	HalfTurns = 0;
}

void ASkier::Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Heading(Yaw), R(-H.Y, H.X);
	const float V = Vel.Size(), Slip = FMath::Abs(Vel | R);
	if (!bAir && V > 0.1f)
	{
		// Light, but it adds up: packed snow hardly shows it, powder keeps a clear line. Skidding smears wider.
		FSnowTool T;
		T.Fwd = H;
		T.HalfWidth = 0.2f + 0.5f * Skid + FMath::Min(0.15f, Slip * 0.04f);
		T.HalfLength = FMath::Lerp(0.75f, 0.35f, Skid);   // sideways skis scrape a wide, short patch
		T.Center = Pos;
		F.PressTrack(T, 0, V * Dt * (Down > 0 ? 0.8f : 0.45f), nullptr, false);

		SprayDebt += Dt * FMath::Min(190.f, (Slip * 16 + Skid * V * 22 + FMath::Abs(Edge) * V * 5 + (1 - F.PackAt(Pos.X, Pos.Y)) * V * 1.2f + (Down > 0 ? 60 : 0)));
	}
	if (bPlanted)
	{
		// The poles bite beside the boots.
		bPlanted = false;
		for (int32 I = 0; I < 14; ++I)
			Spray(FVector(Pos + R * (I & 1 ? 0.42 : -0.42) + H * FMath::FRandRange(-0.1, 0.25), Z + 0.05), FVector(-H * FMath::FRandRange(0.2, 1.0) + R * FMath::FRandRange(-0.4, 0.4), FMath::FRandRange(0.5, 1.5)), 0.09f);
	}
	for (; SprayDebt >= 1; SprayDebt -= 1)
	{
		if (Skid > 0.4f)
		{
			// A hockey stop throws a sheet of snow ahead.
			Spray(FVector(Pos + R * FMath::FRandRange(-0.8, 0.8) + H * 0.25, Z + 0.08), FVector(Vel * FMath::FRandRange(0.9, 1.3) + R * FMath::FRandRange(-0.6, 0.6), FMath::FRandRange(0.8, 2.8)), 0.17f);
			continue;
		}
		const float Out = FMath::Abs(YawRate) > 0.15f ? -FMath::Sign(YawRate) : FMath::FRandRange(-1.f, 1.f);
		Spray(FVector(Pos + H * FMath::FRandRange(-0.6, 0.5) + R * Out * 0.2, Z + 0.08), FVector(Vel * 0.45 + R * Out * FMath::FRandRange(0.5, 2.4), FMath::FRandRange(0.4, 1.9)), 0.13f);
	}
	FGrainMachine M;
	M.Frame = Frame();
	M.Velocity = FVector(Vel, VelZ);
	M.bSled = true;
	M.BladeLift = 100;
	if (bStepsGrains) Grains.Step(F, M, Dt);
}

FVector ASkier::Handle() const { return Arms->GetComponentTransform().TransformPosition(FVector(85, 0, 0)) / 100; }

void ASkier::Pose(float Dt, bool bRidden, bool bLight)
{
	SetActorHiddenInGame(!bRidden);
	if (!bRidden) return;
	const FTransform X = Frame();
	SetActorLocationAndRotation(X.GetLocation() * 100, X.GetRotation());
	const float Fall = Down > 0 ? FMath::Clamp(FMath::Min((1.7f - Down) * 5, Down * 3), 0.f, 1.f) : 0;
	const float Lie = Fall * 78;
	// Whole body leans into the turn from the feet; the trunk stays more upright than the legs, as a racer's does.
	const float LeanDeg = FMath::RadiansToDegrees(Edge) * 0.85f, Across = Skid * 72 * SkidSide;
	const FQuat Tip = FRotator(Skid * 16, 0, LeanDeg + Lie).Quaternion();
	const FQuat Hips = Tip * FRotator(0, Across, 0).Quaternion();
	Hang = FMath::FInterpTo(Hang, bTowed ? 1.f : 0.f, Dt, 6);
	const float Crouch = FMath::Clamp(0.1f * Hang + Squat * 2.2f + Tuck * 0.24f + FMath::Abs(Edge) * 0.2f + Skid * 0.14f + (bAir ? 0.12f : 0.f) + 0.05f, 0.f, 0.38f);
	const FQuat Flat = FRotator(0, Across, 0).Quaternion();
	Body->SetRelativeLocationAndRotation(FVector(0, 0, 11 * FMath::Abs(FMath::Sin(Edge))), Hips);
	Body->SetRelativeScale3D(FVector(1, 1 + 0.5f * FMath::Abs(Edge), 1 - Crouch));
	// Tall as the poles go in, folded over them as they drive back.
	const float Work = bPoling || Stroke > 0.02f ? 1.f : 0.f, Fold = Work * (18 - 26 * (Swing + 1) * 0.5f);
	const FRotator Bend(FMath::Lerp(-24 - 44 * Tuck - 24 * Crouch - Fold, 4.f, Hang),   // leaning back against the pull
		 Across * 0.25f, -LeanDeg * 0.5f);
	Rider->SetRelativeLocationAndRotation(Hips.RotateVector(FVector(-12, 0, 90 * (1 - Crouch))), Tip * Bend.Quaternion());
	Rider->SetVisibility(true);
	Arms->SetVisibility(true);
	Arms->SetStaticMesh(bTowed ? TowArms : PoleArms);
	if (bTowed)
	{
		const FRotator To = Rider->GetComponentTransform().InverseTransformVectorNoScale(TowAt * 100 - Arms->GetComponentLocation()).Rotation();
		Arms->SetRelativeRotation(FRotator(FMath::Clamp(To.Pitch, -60., 40.), FMath::Clamp(To.Yaw, -70., 70.), 0));
	}
	else Arms->SetRelativeRotation(FRotator(Work * (Swing > 0 ? 44 * Swing : 34 * Swing) + 26 * Tuck, 0, 0));
	for (int32 I = 0; I < 2; ++I)
	{
		// Always parallel; the inside ski leads a little in a turn.
		const float S = I ? 1 : -1, Lead = S * FMath::Sign(Edge) > 0 ? 14 * FMath::Abs(Edge) : 0;
		// Each ski rolls on its own edge, so both stay on the snow however far the body leans.
		Skis[I]->SetRelativeLocationAndRotation(Flat.RotateVector(FVector(Lead, S * (14 + 6 * FMath::Abs(Edge)), 1.5f + 4 * FMath::Abs(FMath::Sin(Edge)))), Hips);
	}
	Lamp->SetVisibility(bLight);
}

void ASkier::NetPose(FArchive& Ar)
{
	Super::NetPose(Ar);
	Ar << Stroke << Swing << bPoling << Down << Tuck << Skid << SkidSide << Edge;
}
