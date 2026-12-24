#include "Snowmobile.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowGrains.h"
#include "SnowScenery.h"
#include "SnowTerrain.h"

static FVector2D Heading(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }

ASnowmobile::ASnowmobile()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
	auto Part = [&](const TCHAR* Name)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(RootComponent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	};
	Body = Part(TEXT("Body"));
	Rider = Part(TEXT("Rider"));
	Skis.Add(Part(TEXT("SkiL")));
	Skis.Add(Part(TEXT("SkiR")));
	Lamp = CreateDefaultSubobject<USpotLightComponent>("Lamp");
	Lamp->SetupAttachment(RootComponent);
	Lamp->SetRelativeLocation(FVector(110, 0, 85));
	Lamp->SetRelativeRotation(FRotator(-7, 0, 0));
	Lamp->IntensityUnits = ELightUnits::Unitless;
	Lamp->SetIntensity(45000);
	Lamp->SetAttenuationRadius(9000);
	Lamp->SetInnerConeAngle(14);
	Lamp->SetOuterConeAngle(34);
	Lamp->SetLightColor(FLinearColor(0.9f, 0.95f, 1.f));
	Lamp->SetVisibility(false);
}

void ASnowmobile::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	FMeshKit K;
	// Track and tunnel
	K.Prism({ {-1.35, 0.2}, {-1.15, 0.02}, {0.3, 0.02}, {0.5, 0.22}, {0.4, 0.4}, {-1.25, 0.42} }, -0.24f, 0.24f, Pal::Dark);
	for (int32 I = 0; I < 12; ++I) K.Box(FVector(-1.12 + I * 0.125, 0, 0.015), FVector(0.018, 0.23, 0.03), Pal::Steel, 0.005f);
	K.Prism({ {-1.5, 0.46}, {0.45, 0.44}, {0.45, 0.52}, {-1.5, 0.54} }, -0.3f, 0.3f, Pal::Steel);
	K.Box(FVector(-1.52, 0, 0.36), FVector(0.02, 0.27, 0.13), Pal::Dark, 0.01f);
	K.Box(FVector(-1.5, 0, 0.6), FVector(0.03, 0.2, 0.05), Pal::TailLamp, 0.01f);
	for (int32 S = -1; S <= 1; S += 2) K.Box(FVector(-0.1, S * 0.4, 0.3), FVector(0.6, 0.13, 0.025), Pal::Dark, 0.01f);      // running boards
	// Seat
	K.Prism({ {-1.2, 0.54}, {0.0, 0.54}, {0.1, 0.74}, {-0.25, 0.76}, {-1.05, 0.84}, {-1.22, 0.8} }, -0.2f, 0.2f, Pal::Dark);
	// Belly, side panels and hood
	K.Prism({ {0.05, 0.26}, {1.05, 0.26}, {1.38, 0.44}, {1.3, 0.62}, {0.75, 0.9}, {0.1, 0.8} }, -0.4f, 0.4f, Pal::Red);
	K.Prism({ {0.12, 0.76}, {0.8, 0.84}, {1.22, 0.62}, {0.9, 0.96}, {0.3, 1.0} }, -0.28f, 0.28f, Pal::Snow);
	for (int32 S = -1; S <= 1; S += 2)
	{
		K.Box(FVector(0.55, S * 0.405, 0.52), FVector(0.24, 0.012, 0.07), Pal::Dark, 0.005f);
		K.Box(FVector(1.21, S * 0.17, 0.66), FVector(0.05, 0.1, 0.05), Pal::Lamp, 0.015f);
		// Suspension arms down to the skis
		K.Cyl(FVector(0.75, S * 0.3, 0.42), FVector(0.95, S * 0.5, 0.2), 0.028f, 0.028f, 6, Pal::Steel);
		K.Cyl(FVector(0.95, S * 0.32, 0.62), FVector(0.95, S * 0.5, 0.2), 0.04f, 0.03f, 8, Pal::Yellow);
	}
	// Windshield and handlebar
	K.Prism({ {0.72, 0.93}, {0.78, 0.94}, {0.44, 1.28}, {0.4, 1.27} }, -0.27f, 0.27f, Pal::Glass);
	K.Cyl(FVector(0.32, 0, 0.9), FVector(0.14, 0, 1.12), 0.03f, 0.03f, 6, Pal::Dark);
	K.Cyl(FVector(0.12, -0.38, 1.12), FVector(0.12, 0.38, 1.12), 0.025f, 0.025f, 6, Pal::Dark);
	Body->SetStaticMesh(K.Build(this, Toon));

	FMeshKit S;
	S.Box(FVector(0.0, 0, 0.035), FVector(0.55, 0.075, 0.02), Pal::Red, 0.01f);
	S.Box(FVector(0.64, 0, 0.12), FVector(0.14, 0.075, 0.018), Pal::Red, 0.01f, FVector2D(1, 1), FRotator(40, 0, 0));
	S.Box(FVector(0, 0, 0.12), FVector(0.08, 0.03, 0.08), Pal::Dark, 0.01f);
	for (UStaticMeshComponent* C : Skis) C->SetStaticMesh(S.Build(this, Toon));

	FMeshKit R;
	const FColor Suit = Pal::Navy, Boot(30, 30, 36);
	R.Box(FVector(-0.32, 0, 1.12), FVector(0.17, 0.24, 0.32), Suit, 0.08f, FVector2D(0.95, 1.1), FRotator(-14, 0, 0));
	R.Box(FVector(-0.31, 0, 1.2), FVector(0.178, 0.246, 0.05), Pal::Orange, 0.02f, FVector2D(1, 1), FRotator(-14, 0, 0));
	for (int32 Sd = -1; Sd <= 1; Sd += 2)
	{
		R.Cyl(FVector(-0.22, Sd * 0.29, 1.36), FVector(-0.1, Sd * 0.4, 1.12), 0.085f, 0.07f, 8, Suit);
		R.Cyl(FVector(-0.1, Sd * 0.4, 1.12), FVector(0.12, Sd * 0.33, 1.14), 0.07f, 0.055f, 8, Suit);
		R.Box(FVector(0.13, Sd * 0.33, 1.14), FVector(0.06, 0.055, 0.05), Boot, 0.02f);
		R.Cyl(FVector(-0.42, Sd * 0.15, 0.86), FVector(0.05, Sd * 0.33, 0.78), 0.115f, 0.09f, 8, Suit);
		R.Cyl(FVector(0.05, Sd * 0.33, 0.78), FVector(-0.05, Sd * 0.4, 0.4), 0.09f, 0.075f, 8, Suit);
		R.Box(FVector(0.0, Sd * 0.4, 0.37), FVector(0.15, 0.065, 0.06), Boot, 0.02f);
	}
	R.Box(FVector(-0.2, 0, 1.62), FVector(0.16, 0.14, 0.16), Pal::Orange, 0.09f);
	R.Box(FVector(-0.055, 0, 1.62), FVector(0.035, 0.115, 0.06), Pal::Glass, 0.02f);
	Rider->SetStaticMesh(R.Build(this, Toon));
	SetActorHiddenInGame(!bOut);
}

void ASnowmobile::PlaceAt(const FVector2D& P, float InYaw)
{
	Pos = P;
	Yaw = InYaw;
	Vel = FVector2D::ZeroVector;
	VelZ = YawRate = AirTime = 0;
	bAir = false;
	bOut = true;
	++Placed;
	Z = Mode->Terrain->Field.SurfaceAt(P.X, P.Y);
	SetActorHiddenInGame(false);
}

FTransform ASnowmobile::Frame() const
{
	return FTransform(FRotationMatrix::MakeFromZX(Up, FVector(Heading(Yaw), 0)).ToQuat(), FVector(Pos, Z));
}

void ASnowmobile::Plane(const FVector2D& P, float& G, float& Along, float& Across) const
{
	const FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Heading(Yaw), R(-H.Y, H.X);
	float S = 0, SA = 0, SL = 0, AA = 0, LL = 0;
	for (const float A : { -1.05f, -0.35f, 0.35f, 1.05f })
		for (const float L : { -0.4f, 0.4f })
		{
			const FVector2D Q = P + H * A + R * L;
			const float V = F.SurfaceAt(Q.X, Q.Y);
			S += V; SA += V * A; SL += V * L; AA += A * A; LL += L * L;
		}
	G = S / 8;
	Along = SA / AA;
	Across = SL / LL;
}

void ASnowmobile::Control(float Dt, float Throttle, float Steer, const FGround& Gr, float& Fwd, float& Side)
{
	const float GA = Gr.Along, GL = Gr.Across, Pack = Gr.Pack;
	if (!bAir)
	{
		const float Grip = FMath::Lerp(8.f, 10.5f, Pack) * (1 - 0.55f * Gr.Ice), Top = FMath::Lerp(22.f, 29.f, Pack);
		float Push;
		if (Throttle >= 0) Push = Throttle * Grip * (1 - FMath::Square(FMath::Clamp(Fwd / Top, 0.f, 1.f)));
		else Push = Fwd > 0.5f ? Throttle * 11 : Fwd > -3 ? Throttle * 3 : 0;
		// Deep powder bogs a slow sled down; at speed it planes on top.
		const float Drag = (Throttle == 0 ? 1.5f : 0.4f) + 2.4f * (1 - Pack) * (1 - FMath::Clamp(FMath::Abs(Fwd) / 8, 0.f, 1.f)) + 0.05f * FMath::Abs(Fwd);
		const float Pull = -9.81f * GA / FMath::Sqrt(1 + GA * GA);
		if (Throttle == 0 && FMath::Abs(Fwd) < 0.4f && FMath::Abs(Pull) < 4.5f) Fwd = 0;
		else
		{
			Fwd += (Push + Pull) * Dt;
			Fwd = FMath::Sign(Fwd) * FMath::Max(0.f, FMath::Abs(Fwd) - Drag * Dt);
		}
		Side += -9.81f * GL / FMath::Sqrt(1 + GL * GL) * Dt * 0.6f;
		Side *= FMath::Exp(-Dt * FMath::Lerp(3.f, 4.5f, Pack) * (1 - 0.8f * Gr.Ice));   // on ice it just keeps sliding
		const float V = FMath::Abs(Fwd);
		const float Turn = FMath::Min(1.9f, 0.3f * Throttle + V * 0.32f) * (1 - 0.6f * FMath::Clamp(V / 30, 0.f, 1.f)) * (Fwd < -0.3f ? -1 : 1);
		YawRate = FMath::FInterpTo(YawRate, Steer * FMath::Max(0.f, FMath::Abs(Turn)) * FMath::Sign(Turn), Dt, 6);
	}
	else YawRate *= FMath::Exp(-Dt * 0.6f);
}

void ASnowmobile::Drive(float Dt, float Throttle, float Steer, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	FSnowField& F = Mode->Terrain->Field;
	FVector2D H = Heading(Yaw), R(-H.Y, H.X);
	float G, GA, GL;
	Plane(Pos, G, GA, GL);
	const float Pack = F.PackAt(Pos.X, Pos.Y);
	float Fwd = Vel | H, Side = Vel | R;

	Control(Dt, Throttle, Steer, { G, GA, GL, Pack, F.IceAt(Pos.X, Pos.Y) }, Fwd, Side);
	Vel = H * Fwd + R * Side;
	Yaw = FRotator::NormalizeAxis(Yaw + FMath::RadiansToDegrees(YawRate) * Dt);
	H = Heading(Yaw);
	R = FVector2D(-H.Y, H.X);

	FVector2D Next = Pos + Vel * Dt;
	Next.X = FMath::Clamp(Next.X, -Snow::PlayHalf, Snow::PlayHalf);
	Next.Y = FMath::Clamp(Next.Y, -Snow::PlayHalf, Snow::PlayHalf);
	FVector2D Free = Next;
	const bool bHigh = bAir && Z > G + 3;
	bool bHit = !bHigh && Mode->Scenery->Collide(Free, 0.6f, true);
	bHit |= !bHigh && Mode->Gear->Collide(Free, 0.6f);
	if (bHit)
	{
		const FVector2D N = (Free - Next).GetSafeNormal();
		const float Into = -(Vel | N);
		if (Into > 0)
		{
			Vel += N * Into * 1.25;
			if (Into > 7)
			{
				Crashed();
				Vel *= 0.35;
				for (int32 I = 0; I < 30; ++I) Spray(FVector(Free, Z + 0.6), FMath::VRand() * 3 + FVector(0, 0, 2), 0.3f);
			}
		}
		Next = Free;
	}
	Pos = Next;

	VelZ -= 9.81f * Dt;
	Z += VelZ * Dt;
	Plane(Pos, G, GA, GL);
	const float Climb = Vel | (H * GA + R * GL);     // vertical speed of following the surface
	// The sled leaves a lip with the climb it had on the ramp, not the lesser one of its nose already hanging over.
	ClimbHeld = bAir ? -MAX_flt : FMath::Max(Climb, ClimbHeld - 22 * Dt);
	if (!bAir && ClimbHeld - Climb > 2.2f) VelZ = FMath::Max(VelZ, ClimbHeld - 0.08f * FMath::Abs(ClimbHeld));   // relative, so jumps on a downhill work too
	const bool bStick = !bAir && !bLaunch && Z < G + 0.14f && VelZ - Climb < 1.6f;
	const bool bPushOff = bLaunch;
	bLaunch = false;
	if (!bPushOff && ((Z <= G && VelZ - Climb < 1.6f) || bStick))
	{
		if (bAir)
		{
			const float Impact = Climb - VelZ;
			JumpLength = FVector2D::Distance(TakeOff, Pos);
			JumpTime = AirTime;
			if (AirTime > 0.45f)
			{
				++Jumps;
				BestJump = FMath::Max(BestJump, JumpLength);
			}
			Squat = FMath::Min(0.22f, Impact * 0.02f);
			Landed(Impact);
			if (Impact > 9) Vel *= FMath::Max(0.45f, 1 - (Impact - 9) * 0.06f);
			for (int32 I = 0; I < FMath::Min(26, int32(Impact * 3)); ++I) Spray(FVector(Pos + R * FMath::FRandRange(-0.6, 0.6), G + 0.1), FVector(Vel * 0.4 + R * FMath::FRandRange(-2.5, 2.5), FMath::FRandRange(0.5, 2.5)), 0.26f);
		}
		bAir = false;
		AirTime = 0;
		Z = Z < G ? FMath::Max(G - 0.06f, FMath::FInterpTo(Z, G, Dt, 30)) : FMath::FInterpTo(Z, G, Dt, 18);
		VelZ = Climb;
	}
	else
	{
		if (!bAir) TakeOff = Pos;
		bAir = true;
		AirTime += Dt;
	}
	Squat = FMath::FInterpTo(Squat, 0, Dt, 7);
	SteerShown = FMath::FInterpTo(SteerShown, Steer, Dt, 9);
	Lean = FMath::FInterpTo(Lean, bAir ? 0.f : FMath::Clamp(YawRate * FMath::Abs(Fwd) * 0.014f, -0.17f, 0.17f), Dt, 7);
	if (!bAir) Up = FMath::VInterpTo(Up, FVector::CrossProduct(FVector(H, GA), FVector(R, GL)).GetSafeNormal(), Dt, 14).GetSafeNormal();
	else
	{
		// Rotates to follow its arc; throttle lifts the nose, brake drops it.
		const float Nose = FMath::Clamp(VelZ / FMath::Max(4.f, Speed()), -0.5f, 0.6f) + 0.25f * Throttle;
		Up = FMath::VInterpTo(Up, FVector(-H * Nose, 1).GetSafeNormal(), Dt, 2.2f).GetSafeNormal();
	}

	Mark(Dt, Throttle, Grains, Spray);
}

void ASnowmobile::Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Heading(Yaw), R(-H.Y, H.X);
	const float G = Z, Pack = F.PackAt(Pos.X, Pos.Y);
	// The same snow, pressed by a narrower, lighter track.
	const float Travel = FMath::Abs(Vel | H) * Dt;
	Odo += (Vel | H) * Dt;
	if (!bAir && (Travel > 1e-4f || FMath::Abs(Throttle) > 0.1f))
	{
		FSnowTool T;
		T.Fwd = H;
		T.HalfWidth = 0.27f;
		T.HalfLength = 0.75f;
		T.Center = Pos - H * 0.35;
		// A spinning track digs even when the sled is hardly moving.
		F.PressTrack(T, Odo, Travel + FMath::Max(0.f, Throttle) * 0.8f * Dt, &Thrown);
		T.HalfWidth = 0.15f;
		T.HalfLength = 0.45f;
		for (int32 S = -1; S <= 1; S += 2)
		{
			T.Center = Pos + H * 0.95 + R * S * 0.5;
			F.PressTrack(T, Odo, Travel * 0.4f, nullptr, false);
		}
	}
	for (; Thrown >= FSnowGrains::Volume; Thrown -= FSnowGrains::Volume) Kick(Throttle, Grains);
	// Roost
	if (!bAir) SprayDebt += Dt * FMath::Lerp(75.f, 14.f, Pack) * (FMath::Max(0.f, Throttle) * 0.6f + FMath::Min(1.f, Speed() / 18) * 0.5f + FMath::Abs(YawRate) * 0.3f) * (Speed() > 1 || Throttle > 0 ? 1 : 0);
	for (; SprayDebt >= 1; SprayDebt -= 1)
		Spray(FVector(Pos - H * 1.35 + R * FMath::FRandRange(-0.25, 0.25), G + 0.12), FVector(Vel * 0.3 - H * 2.5 * FMath::Max(0.f, Throttle) - R * YawRate * 1.5, FMath::FRandRange(1.0, 3.2)), 0.2f);

	if (bStepsGrains) Grains.Step(F, Shape(), Dt);
}

void ASnowmobile::Kick(float Throttle, FSnowGrains& Grains)
{
	const FVector2D H = Heading(Yaw), R(-H.Y, H.X);
	++Kicked;
	Grains.Emit(FVector(Pos - H * FMath::FRandRange(1.2, 1.5) + R * FMath::FRandRange(-0.25, 0.25), Z + 0.2),
		FVector(Vel * 0.35 - H * FMath::FRandRange(1, 3.5) * FMath::Max(0.f, Throttle) + R * FMath::FRandRange(-0.8, 0.8), FMath::FRandRange(0.8, 2.6)));
}

FGrainMachine ASnowmobile::Shape() const
{
	FGrainMachine M;
	M.Frame = Frame();
	M.Velocity = FVector(Vel, VelZ);
	M.bSled = true;
	M.BladeLift = 100;
	M.TrackHalfW = 0.3f;
	M.TrackHalfL = 0.8f;
	return M;
}

void ASnowmobile::Pose(float Dt, bool bRidden, bool bLight)
{
	if (!bOut) return;
	if (!bRidden)
	{
		// Parked: rest on whatever the snow does underneath.
		float G, GA, GL;
		Plane(Pos, G, GA, GL);
		Z = FMath::FInterpTo(Z, G, Dt, 8);
		const FVector2D H = Heading(Yaw), R(-H.Y, H.X);
		Up = FMath::VInterpTo(Up, FVector::CrossProduct(FVector(H, GA), FVector(R, GL)).GetSafeNormal(), Dt, 8).GetSafeNormal();
		Lean = FMath::FInterpTo(Lean, 0, Dt, 6);
	}
	const FTransform X = Frame();
	SetActorLocationAndRotation(X.GetLocation() * 100, X.GetRotation());
	const FQuat Tip = FRotator(0, 0, FMath::RadiansToDegrees(Lean)).Quaternion();
	Body->SetRelativeLocationAndRotation(FVector(0, 0, -Squat * 60), Tip);
	Rider->SetRelativeLocationAndRotation(FVector(-Squat * 40, 0, -Squat * 130), FRotator(0, 0, FMath::RadiansToDegrees(Lean) * 2.6).Quaternion());
	Rider->SetVisibility(bRidden);
	for (int32 I = 0; I < 2; ++I) Skis[I]->SetRelativeLocationAndRotation(Tip.RotateVector(FVector(95, I ? 50 : -50, 2)), Tip * FRotator(0, SteerShown * 24, 0).Quaternion());
	Lamp->SetVisibility(bRidden && bLight);
}

void ASnowmobile::Serialize(FArchive& Ar)
{
	bool bWasOut = bOut;
	Ar << bWasOut << Pos << Yaw << BestJump;
	if (!Ar.IsLoading()) return;
	if (bWasOut) PlaceAt(Pos, Yaw);
	else
	{
		bOut = false;
		SetActorHiddenInGame(true);
	}
}

void ASnowmobile::Net(FArchive& Ar)
{
	const FVector2D P0 = Pos;
	const float Z0 = Z, Yaw0 = Yaw;
	const FVector Up0 = Up;
	const bool bWasOut = bOut;
	const uint8 PlacedBefore = Placed;
	FVector3f U(Up);
	FVector2f V(Vel);
	Ar << bOut << Placed << Kicked << Pos << Z << Yaw << U << V << VelZ << bAir;
	NetPose(Ar);
	if (!Ar.IsLoading()) return;
	Up = FVector(U).GetSafeNormal(1e-6, FVector::UpVector);
	Vel = FVector2D(V);
	AimPos = Pos;
	AimZ = Z;
	AimYaw = Yaw;
	AimUp = Up;
	SetActorHiddenInGame(!bOut);
	if (!bWasOut || Placed != PlacedBefore || FVector2D::Distance(P0, Pos) > 15) return;   // fetched, swapped, or carried up the lift
	Pos = P0;
	Z = Z0;
	Yaw = Yaw0;
	Up = Up0;
}

void ASnowmobile::NetPose(FArchive& Ar) { Ar << Lean << SteerShown << Squat; }

void ASnowmobile::Coast(float Dt)
{
	const float K = 1 - FMath::Exp(-14 * Dt);
	AimPos += Vel * Dt;
	AimZ += VelZ * Dt;
	Pos += Vel * Dt;
	Z += VelZ * Dt;
	Pos += (AimPos - Pos) * K;
	Z += (AimZ - Z) * K;
	Yaw = FRotator::NormalizeAxis(Yaw + FMath::FindDeltaAngleDegrees(Yaw, AimYaw) * K);
	Up = FMath::Lerp(Up, AimUp, K).GetSafeNormal(1e-6, FVector::UpVector);
}
