#include "Walker.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Groomer.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowGrains.h"
#include "SnowScenery.h"
#include "SnowTerrain.h"

namespace
{
	constexpr float Thigh = 0.42f, Shin = 0.44f, Sole = 0.05f;
	FVector2D Dir2(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
}

AWalker::AWalker()
{
	// Skis[] are the thighs here; the rest hangs off them.
	for (int32 I = 0; I < 2; ++I)
	{
		Shins.Add(CreateDefaultSubobject<UStaticMeshComponent>(I ? TEXT("ShinR") : TEXT("ShinL")));
		Shins[I]->SetupAttachment(Skis[I]);
		Arms.Add(CreateDefaultSubobject<UStaticMeshComponent>(I ? TEXT("ArmR") : TEXT("ArmL")));
		Arms[I]->SetupAttachment(Rider);
		Shins[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Arms[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AWalker::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	const FColor Jacket(238, 74, 58), Boot(34, 36, 44), Glove(40, 42, 50);
	FMeshKit T;   // trunk and head, pivoting at the hips
	T.Box(FVector(0, 0, 0.02), FVector(0.12, 0.17, 0.1), Pal::Navy, 0.05f);
	T.Box(FVector(0.0, 0, 0.32), FVector(0.13, 0.2, 0.27), Jacket, 0.07f, FVector2D(0.95, 1.12));
	T.Box(FVector(0.0, 0, 0.38), FVector(0.137, 0.216, 0.035), Pal::Snow, 0.015f);
	T.Box(FVector(0.02, 0, 0.73), FVector(0.12, 0.11, 0.13), FColor(238, 190, 158), 0.06f);
	T.Box(FVector(0.0, 0, 0.83), FVector(0.135, 0.125, 0.075), Pal::Yellow, 0.05f);          // woolly hat
	T.Box(FVector(0.0, 0, 0.93), FVector(0.04, 0.04, 0.04), Pal::Snow, 0.03f);
	T.Box(FVector(0.13, 0, 0.745), FVector(0.02, 0.095, 0.035), Pal::Glass, 0.012f);
	Rider->SetStaticMesh(T.Build(this, Toon));
	FMeshKit U;
	U.Cyl(FVector(0, 0, 0.02), FVector(0, 0, -Thigh), 0.105f, 0.085f, 8, Pal::Navy);
	FMeshKit L;
	L.Cyl(FVector(0, 0, 0.02), FVector(0, 0, -Shin + 0.1), 0.085f, 0.075f, 8, Pal::Navy);
	L.Box(FVector(0, 0, -Shin + 0.07), FVector(0.075, 0.075, 0.09), Boot, 0.03f);
	L.Box(FVector(0.05, 0, -Shin), FVector(0.145, 0.065, 0.05), Boot, 0.025f);
	for (int32 I = 0; I < 2; ++I)
	{
		const float S = I ? 1 : -1;
		Skis[I]->SetStaticMesh(U.Build(this, Toon));
		Shins[I]->SetStaticMesh(L.Build(this, Toon));
		Shins[I]->SetRelativeLocation(FVector(0, 0, -Thigh * 100));
		FMeshKit A;
		A.Cyl(FVector(0, 0, 0), FVector(-0.02, S * 0.05, -0.27), 0.07f, 0.06f, 8, Jacket);
		A.Cyl(FVector(-0.02, S * 0.05, -0.27), FVector(0.08, S * 0.04, -0.48), 0.06f, 0.05f, 8, Jacket);
		A.Box(FVector(0.1, S * 0.04, -0.52), FVector(0.05, 0.045, 0.055), Glove, 0.02f);
		Arms[I]->SetStaticMesh(A.Build(this, Toon));
		Arms[I]->SetRelativeLocation(FVector(0, S * 24, 50));
	}
	Lamp->SetRelativeLocation(FVector(22, 0, 165));
	Lamp->SetIntensity(16000);
	SetActorHiddenInGame(true);
}

void AWalker::KeepOut(FVector2D& At) const
{
	constexpr double Me = 0.32;
	auto Box = [&](const FVector2D& C, float Facing, double X0, double X1, double HalfY)
	{
		const FVector2D H = Dir2(Facing), R(-H.Y, H.X), D = At - C;
		const double X = D | H, Y = D | R, Front = X1 + Me - X, Back = X - X0 + Me, Side = HalfY + Me - FMath::Abs(Y);
		if (Front <= 0 || Back <= 0 || Side <= 0) return;
		if (Side <= Front && Side <= Back) At += R * (Y < 0 ? -Side : Side);
		else At += H * (Front < Back ? Front : -Back);
	};
	const AGroomer& G = *Rig;
	Box(G.Pos, G.Yaw, -2.6, 2.7, 2.05);
	Box(G.Pos, G.Yaw, 3.0, 3.8, 2.9);
	Box(G.Pos, G.Yaw, -4.3, -2.6, 2.6);
	if (G.MySled->bOut) Box(G.MySled->Pos, G.MySled->Yaw, -1.5, 1.4, 0.45);
}

void AWalker::Drive(float Dt, float Throttle, float Steer, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	FSnowField& F = Mode->Terrain->Field;
	const float Pack = F.PackAt(Pos.X, Pos.Y);
	const FVector2D Ahead = Dir2(LookYaw), Right(-Ahead.Y, Ahead.X);
	FVector2D Wish = Ahead * Throttle + Right * Steer;
	const float Push = FMath::Min(1.f, (float)Wish.Size());
	Wish = Wish.GetSafeNormal();

	// Powder is heavy going, and so is uphill.
	const FVector2D Slope((F.SurfaceAt(Pos.X + 0.5, Pos.Y) - F.SurfaceAt(Pos.X - 0.5, Pos.Y)), (F.SurfaceAt(Pos.X, Pos.Y + 0.5) - F.SurfaceAt(Pos.X, Pos.Y - 0.5)));
	const float Pace = (bRun ? 5.4f : 2.5f) * FMath::Lerp(bRun ? 0.45f : 0.6f, 1.f, Pack) * FMath::Clamp(1 - 0.9f * float(Slope | Wish), 0.25f, 1.15f);
	Vel = FMath::Vector2DInterpTo(Vel, Wish * Push * Pace, Dt, bAir ? 1.2f : 9.f);
	if (!bAir && Slope.Size() > 1.1) Vel -= Slope.GetSafeNormal() * 9 * Dt;   // too steep to stand on
	if (Push > 0.05f) Yaw += FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(Wish.Y, Wish.X))) * (1 - FMath::Exp(-Dt * 11));
	Yaw = FRotator::NormalizeAxis(Yaw);

	FVector2D Next = Pos + Vel * Dt;
	Next.X = FMath::Clamp(Next.X, -Snow::PlayHalf, Snow::PlayHalf);
	Next.Y = FMath::Clamp(Next.Y, -Snow::PlayHalf, Snow::PlayHalf);
	Mode->Scenery->Collide(Next, 0.3f, true);
	Mode->Gear->Collide(Next, 0.3f);
	KeepOut(Next);
	const float Went = FVector2D::Distance(Next, Pos);
	Pos = Next;

	const float G = F.SurfaceAt(Pos.X, Pos.Y);
	if (bLaunch)
	{
		VelZ = 3.3f;
		bAir = true;
		bLaunch = false;
	}
	if (bAir)
	{
		VelZ -= 9.81f * Dt;
		Z += VelZ * Dt;
		if (Z <= G)
		{
			for (int32 I = 0; I < 8; ++I) Spray(FVector(Pos, G + 0.05), FVector(FMath::FRandRange(-1.2, 1.2), FMath::FRandRange(-1.2, 1.2), FMath::FRandRange(0.4, 1.4)), 0.12f);
			Squat = FMath::Min(0.2f, -VelZ * 0.03f);
			bAir = false;
			VelZ = 0;
			Z = G;
			++Steps;
		}
	}
	else if (Z > G + 0.5f) bAir = true;   // off an edge
	else Z = FMath::FInterpTo(Z, G, Dt, 16);
	Squat = FMath::FInterpTo(Squat, 0, Dt, 8);
	Sink = FMath::FInterpTo(Sink, bAir ? 0.f : 0.16f * (1 - Pack), Dt, 6);
	Up = FVector::UpVector;

	// Feet come down in turn, each leaving its print.
	const float Now = Went / FMath::Max(Dt, 1e-4f);
	Amp = FMath::FInterpTo(Amp, bAir ? 0.35f : FMath::Clamp(Now / 4.5f, 0.f, 1.f) * 0.55f + (Now > 0.2f ? 0.15f : 0.f), Dt, 8);
	if (!bAir && Now > 0.15f)
	{
		const float Was = Stride;
		Stride += Went / FMath::Lerp(1.25f, 2.5f, FMath::Clamp((Now - 1.5f) / 3.5f, 0.f, 1.f));
		const bool bLeft = Stride >= 1, bRight = Was < 0.5f && Stride >= 0.5f;
		if (bLeft) Stride -= 1;
		if (bLeft || bRight)
		{
			++Steps;
			const FVector2D H = Dir2(Yaw), R(-H.Y, H.X), At = Pos + H * 0.2 + R * (bRight ? 0.15 : -0.15);
			Firmness = F.PackAt(At.X, At.Y);
			// The snow grid is coarser than a boot, so a print is the one cell it lands in.
			FSnowTool T;
			T.Fwd = FVector2D(1, 0);
			T.HalfWidth = T.HalfLength = 0.13f;
			T.Center = FVector2D(FMath::RoundToDouble(At.X / Snow::Cell), FMath::RoundToDouble(At.Y / Snow::Cell)) * Snow::Cell;
			F.PressTrack(T, 0, bRun ? 1.8f : 1.3f, nullptr, false);
			for (int32 I = 0; I < 2 + int32(6 * (1 - Firmness)); ++I)
				Spray(FVector(At, G + 0.05), FVector(Vel * 0.5 + FVector2D(FMath::FRandRange(-0.5, 0.5), FMath::FRandRange(-0.5, 0.5)), FMath::FRandRange(0.3, 1.1)), 0.08f);
		}
	}

	FGrainMachine M;
	M.Frame = Frame();
	M.Velocity = FVector(Vel, VelZ);
	M.bSled = true;
	M.BladeLift = 100;
	Grains.Step(F, M, Dt);
}

void AWalker::Pose(float Dt, bool bRidden, bool bLight)
{
	SetActorHiddenInGame(!bRidden || bHidden);
	Lamp->SetVisibility(bRidden && bLight);
	if (!bRidden) return;
	SetActorLocationAndRotation(FVector(Pos, Z) * 100, FRotator(0, Yaw, 0));
	float Hip = 0, Swing[2];
	for (int32 I = 0; I < 2; ++I)
	{
		// Forward to back while it carries, then lifted through with a bent knee.
		const float Ph = FMath::Frac(Stride + 0.5f * I);
		Swing[I] = Amp * FMath::Cos(2 * PI * Ph) + 0.6f * Squat;
		const float Knee = Ph > 0.5f || bAir ? 1.5f * Amp * (bAir ? 0.8f : FMath::Sin(PI * (Ph - 0.5f) / 0.5f)) : 0;
		const float Bend = Knee + 0.12f + 3 * Squat;
		Skis[I]->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Swing[I] + 0.06f), 0, 0));
		Shins[I]->SetRelativeRotation(FRotator(-FMath::RadiansToDegrees(Bend), 0, 0));
		Hip = FMath::Max(Hip, Thigh * FMath::Cos(Swing[I] + 0.06f) + Shin * FMath::Cos(Swing[I] + 0.06f - Bend));
	}
	// The hips ride at whatever height puts the lower foot on the snow.
	const float H = Hip + Sole - Sink;
	for (int32 I = 0; I < 2; ++I) Skis[I]->SetRelativeLocation(FVector(0, I ? 10 : -10, H * 100));
	Rider->SetRelativeLocationAndRotation(FVector(0, 0, H * 100), FRotator(-4 - 14 * Amp * (bRun ? 1 : 0.4f), 0, 0));
	for (int32 I = 0; I < 2; ++I) Arms[I]->SetRelativeRotation(FRotator(bAir ? 40.f : FMath::RadiansToDegrees(-0.9f * (Swing[I] - 0.6f * Squat)) + 6, 0, 0));
}

void AWalker::NetPose(FArchive& Ar)
{
	Super::NetPose(Ar);
	Ar << Stride << Amp << Sink << bRun;
}

void AWalker::Coast(float Dt)
{
	Super::Coast(Dt);
	// The legs keep going between two messages.
	const float Now = Speed();
	if (!bAir && Now > 0.15f) Stride = FMath::Frac(Stride + Now * Dt / FMath::Lerp(1.25f, 2.5f, FMath::Clamp((Now - 1.5f) / 3.5f, 0.f, 1.f)));
}
