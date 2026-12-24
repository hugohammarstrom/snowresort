#include "Skater.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGrains.h"
#include "SnowRink.h"
#include "SnowTerrain.h"

static FVector2D Toward(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }

ASkater::ASkater()
{
	for (int32 I = 0; I < 2; ++I)
	{
		Blades.Add(CreateDefaultSubobject<UStaticMeshComponent>(I ? TEXT("BladeR") : TEXT("BladeL")));
		Blades[I]->SetupAttachment(Shins[I]);
		Blades[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void ASkater::Init(ASnowGameState* InMode)
{
	Super::Init(InMode);
	FMeshKit B;
	B.Box(FVector(0.05, 0, -Shin - Sole - 0.012), FVector(0.13, 0.03, 0.014), Pal::Snow, 0.005f);
	for (const float X : { -0.05f, 0.14f }) B.Box(FVector(X, 0, -Shin - Sole - 0.03), FVector(0.025, 0.014, 0.018), Pal::Snow, 0.004f);
	B.Box(FVector(0.05, 0, -Shin - Sole - BladeH + 0.011), FVector(0.175, 0.006, 0.011), Pal::Steel, 0.002f);
	UStaticMesh* M = B.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon")));
	for (UStaticMeshComponent* C : Blades) C->SetStaticMesh(M);
}

void ASkater::PlaceAt(const FVector2D& P, float InYaw)
{
	Super::PlaceAt(P, InYaw);
	Glide = Power = Skid = Edge = Down = Spin = 0;
	bHop = bBack = bCutting[0] = bCutting[1] = false;
	Ice = Mode->Terrain->Field.IceAt(P.X, P.Y);
}

float ASkater::Push(int32 I) const
{
	const float Ph = FMath::Frac(Glide + 0.5f * I);
	return Ph < 0.5f ? Power * FMath::Sin(2 * PI * Ph) : 0.f;
}

float ASkater::Scrape() const
{
	return bAir ? 0.f : FMath::Min(1.f, Ice * (0.03f * Speed() + 0.45f * FMath::Max(Push(0), Push(1)) + 0.10f * FMath::Abs(Edge) * Speed() / 4 + 0.9f * Skid));
}

void ASkater::Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side)
{
	Ice = FMath::FInterpTo(Ice, G.Ice, Dt, 12);
	const float V = FMath::Abs(Fwd);
	if (Throttle >= 0) bBack = false;
	else if (Fwd < 0.4f) bBack = true;   // S stops first, and then goes backwards
	const bool bStop = !bAir && Down <= 0 && Throttle < 0 && !bBack && Ice > 0.3f;
	if (FMath::Abs(Steer) > 0.2f && Skid < 0.3f) SkidSide = FMath::Sign(Steer);
	Skid = FMath::FInterpTo(Skid, bStop ? 1.f : 0.f, Dt, 10);
	Edge = FMath::FInterpTo(Edge, bAir || Down > 0 ? 0.f : FMath::Clamp(FMath::Atan(YawRate * Fwd / 9.81f), -0.85f, 0.85f), Dt, 9);
	const bool bStride = !bAir && Down <= 0 && Throttle != 0 && !bStop;
	Power = FMath::FInterpTo(Power, bStride ? (bBack ? 0.55f : 1.f) : 0.f, Dt, 7);

	if (Down > 0)
	{
		// Down on the ice they slide on, a good way.
		Down -= Dt;
		YawRate = 0;
		if (!bAir) for (float* S : { &Fwd, &Side }) *S *= FMath::Exp(-Dt * FMath::Lerp(4.f, 0.8f, Ice));
		bHop = false;
		return;
	}
	if (bAir)
	{
		YawRate = FMath::FInterpTo(YawRate, Steer * 12, Dt, FMath::Abs(Steer) > 0.1f ? 16 : 6);
		Spin += YawRate * Dt;
		return;
	}
	if (bHop)
	{
		VelZ += FMath::Lerp(2.2f, 3.4f, Ice);
		bLaunch = true;
	}
	bHop = false;
	Spin = 0;

	if (Power > 0.02f) Glide = FMath::Frac(Glide + Dt / FMath::Lerp(0.85f, 1.3f, FMath::Clamp(V / 9, 0.f, 1.f)));
	// Every push is felt; the steel then runs almost freely.
	const float Kick = FMath::Max(Push(0), Push(1));
	Fwd += Throttle * (bStop ? 0.f : 1.f) * Kick * (bBack ? 3.2f : 5.6f) * Ice * FMath::Clamp(1 - Fwd * FMath::Sign(Throttle) / (bBack ? 5.f : 10.5f), 0.f, 1.3f) * Dt;
	Fwd += -9.81f * G.Along * Dt * Ice;
	// In snow the blades sink: a few stiff steps is all there is.
	if (Ice < 0.5f) Fwd = FMath::FInterpTo(Fwd, Throttle * 1.1f, Dt, 5 * (1 - 2 * Ice));
	const float Stop = Ice * (0.14f + 0.004f * V * V + 8.5f * Skid);
	Fwd = FMath::Sign(Fwd) * FMath::Max(0.f, FMath::Abs(Fwd) - Stop * Dt);

	// An edge holds sideways and hands the speed on in the new direction.
	const float Was = Side;
	Side *= FMath::Exp(-Dt * 11);
	Fwd = (Fwd < 0 ? -1 : 1) * FMath::Sqrt(Fwd * Fwd + 0.9f * FMath::Max(0.f, Was * Was - Side * Side));
	const float Turn = FMath::Min(3.4f, 11.f / FMath::Max(1.f, V)) * FMath::Lerp(0.6f, 1.f, Ice) * (1 - 0.5f * Skid);
	YawRate = FMath::FInterpTo(YawRate, Steer * Turn, Dt, 8);
}

void ASkater::Landed(float Impact)
{
	HalfTurns = FMath::RoundToInt32(FMath::Abs(FMath::RadiansToDegrees(Spin)) / 180);
	Spin = 0;
	YawRate *= 0.2f;
	if (Impact > 11) Crashed();
	else if (Vel.Size() > 4)
	{
		// Forwards or backwards is fine, across the blades is not.
		const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(Vel.Y, Vel.X))));
		if (Off > 62 && Off < 118) Crashed();
	}
}

void ASkater::Crashed()
{
	if (Down > 0) return;
	++Crashes;
	Down = FallTime;
	HalfTurns = 0;
}

void ASkater::NetPose(FArchive& Ar)
{
	Super::NetPose(Ar);
	Ar << YawRate << Ice << Glide << Power << Skid << SkidSide << Edge << Down << bBack;
}

void ASkater::Coast(float Dt)
{
	ASnowmobile::Coast(Dt);
	if (Power > 0.02f) Glide = FMath::Frac(Glide + Dt / FMath::Lerp(0.85f, 1.3f, FMath::Clamp(Speed() / 9, 0.f, 1.f)));
	Carve();
}

void ASkater::Carve()
{
	const FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Toward(Yaw), R(-H.Y, H.X);
	for (int32 I = 0; I < 2; ++I)
	{
		const FVector2D P = Pos + R * (I ? 1 : -1) * (0.12 + 0.34 * Push(I)) - H * 0.25 * Push(I);
		const FVector Now(P, F.SurfaceAt(P.X, P.Y));
		const bool bOn = !bAir && Down <= 0 && F.IceAt(P.X, P.Y) > 0.6f;
		const double Far = FVector::Distance(Now, Cut[I]);
		if (!bOn || !bCutting[I] || Far > 3)   // further than anyone slides between two frames: put there
		{
			bCutting[I] = bOn;
			Cut[I] = Now;
		}
		else if (Far > 0.3)
		{
			Mode->Rink->Scratch(Cut[I], Now);
			Cut[I] = Now;
		}
	}
}

void ASkater::Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Toward(Yaw), R(-H.Y, H.X);
	const float V = Vel.Size();
	Carve();
	if (!bAir && Ice < 0.5f && V > 0.1f)
	{
		FSnowTool T;
		T.Fwd = H;
		T.HalfWidth = T.HalfLength = 0.18f;
		T.Center = Pos;
		F.PressTrack(T, 0, V * Dt, nullptr, false);
	}
	// Shaved ice: a sheet of it from a stop, a little off every hard edge.
	if (!bAir) SprayDebt += Dt * FMath::Min(170.f, Ice * V * (24 * Skid + 3 * FMath::Max(0.f, FMath::Abs(Edge) - 0.3f)) + (Down > 0 ? 6 * V : 0));
	for (; SprayDebt >= 1; SprayDebt -= 1)
		Spray(FVector(Pos + R * FMath::FRandRange(-0.3, 0.3) + H * FMath::FRandRange(-0.1, 0.3), Z + 0.04), FVector(Vel * FMath::FRandRange(0.6, 1.2) + R * FMath::FRandRange(-0.7, 0.7), FMath::FRandRange(0.3, 1.0 + 1.2 * Skid)), 0.09f);

	FGrainMachine M;
	M.Frame = Frame();
	M.Velocity = FVector(Vel, VelZ);
	M.bSled = true;
	M.BladeLift = 100;
	if (bStepsGrains) Grains.Step(F, M, Dt);
}

void ASkater::Pose(float Dt, bool bRidden, bool bLight)
{
	SetActorHiddenInGame(!bRidden || bHidden);
	Lamp->SetVisibility(bRidden && bLight);
	if (!bRidden) return;
	const float Fall = Down > 0 ? FMath::Clamp(FMath::Min((FallTime - Down) * 5, Down * 3), 0.f, 1.f) : 0;
	const FTransform X = Frame();
	// The whole body tips about the blades: into a turn, back against a stop, or all the way over.
	const FQuat Tip = FRotator(14 * Skid, 0, FMath::RadiansToDegrees(Edge) + 80 * Fall).Quaternion() * FRotator(0, 72 * Skid * SkidSide, 0).Quaternion();
	SetActorLocationAndRotation((X.GetLocation() + FVector(0, 0, 0.12 * Fall + 0.1 * FMath::Abs(FMath::Sin(Edge)))) * 100, X.GetRotation() * Tip);

	const float Bent = 0.28f + 0.42f * Power + 0.35f * Skid + 0.25f * FMath::Abs(Edge) + 2.5f * Squat + (bAir ? -0.15f : 0.f);
	float Hip = 0, Swing[2], Bend[2], Out[2];
	for (int32 I = 0; I < 2; ++I)
	{
		// The gliding leg sits under the body, shin upright so the blade lies flat; the other drives out and back.
		const float P = Push(I);
		Swing[I] = FMath::Lerp(Bent, -0.4f, P);
		Bend[I] = FMath::Lerp(Bent, 0.12f, P);
		Out[I] = 0.05f + 0.55f * P;
		Hip = FMath::Max(Hip, FMath::Cos(Out[I]) * (Thigh * FMath::Cos(Swing[I]) + Shin * FMath::Cos(Swing[I] - Bend[I])));
	}
	const FVector Hips(-Thigh * FMath::Sin(Bent) + 0.02, 0.05 * (Push(0) - Push(1)), Hip + Sole + BladeH);
	for (int32 I = 0; I < 2; ++I)
	{
		const float S = I ? 1 : -1;
		Skis[I]->SetRelativeLocationAndRotation((Hips + FVector(0, 0.1 * S, 0)) * 100, FRotator(FMath::RadiansToDegrees(Swing[I]), 0, -S * FMath::RadiansToDegrees(Out[I])));
		Shins[I]->SetRelativeRotation(FRotator(-FMath::RadiansToDegrees(Bend[I]), 0, 0));
		// Arms go opposite the legs, and in close for a spin.
		const bool bSpin = bAir && FMath::Abs(YawRate) > 3;
		Arms[I]->SetRelativeRotation(FRotator(bSpin ? 62.f : 12 + 46 * (Push(1 - I) - Push(I)) + 20 * Skid, bSpin ? -S * 30 : 0, -S * (bSpin ? 0.f : 10 + 26 * Skid + 12 * FMath::Abs(Edge))));
	}
	Rider->SetRelativeLocationAndRotation(Hips * 100, FRotator(-10 - 26 * Power * (bBack ? 0.3f : 1) + 8 * Skid - 40 * Squat, 0, -0.35f * FMath::RadiansToDegrees(Edge)));
}
