#include "Horse.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowGameState.h"
#include "SnowGrains.h"
#include "SnowTerrain.h"

namespace
{
	constexpr float HipZ = 1.06f, UpperLeg = 0.52f, LowerLeg = 0.54f, FrontX = 0.5f, HindX = -0.62f, LegY = 0.17f;
	FVector2D Facing(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
}

AHorse::AHorse()
{
	auto Part = [&](const FString& Name, USceneComponent* Parent)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	};
	Neck = Part(TEXT("Neck"), Body);
	Tail = Part(TEXT("Tail"), Body);
	Rider->SetupAttachment(Body);
	for (int32 I = 0; I < 4; ++I)
	{
		Uppers.Add(Part(FString::Printf(TEXT("Upper%d"), I), Body));
		Lowers.Add(Part(FString::Printf(TEXT("Lower%d"), I), Uppers[I]));
	}
}

void AHorse::Init(ASnowGameState* InMode)
{
	Mode = InMode;
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	const FColor Coat(158, 92, 48), CoatDk(134, 74, 38), Mane(44, 32, 30), Sock(240, 238, 232), Hoof(52, 46, 46), Leather(58, 38, 30), Jacket(34, 132, 128), Breeches(232, 224, 204);

	FMeshKit B;   // trunk
	B.Prism({ {-0.86, 1.12}, {-0.6, 0.98}, {0.3, 0.92}, {0.66, 1.05}, {0.76, 1.3}, {0.6, 1.56}, {0.1, 1.52}, {-0.5, 1.58}, {-0.82, 1.44} }, -0.2f, 0.2f, Coat);
	B.Box(FVector(-0.05, 0, 1.24), FVector(0.55, 0.29, 0.25), Coat, 0.13f);
	B.Box(FVector(-0.56, 0, 1.3), FVector(0.27, 0.28, 0.24), Coat, 0.13f);
	B.Box(FVector(0.5, 0, 1.24), FVector(0.22, 0.26, 0.26), Coat, 0.12f);
	B.Box(FVector(-0.06, 0, 1.55), FVector(0.3, 0.27, 0.035), Pal::Red, 0.02f);       // blanket and saddle
	B.Box(FVector(-0.06, 0, 1.6), FVector(0.22, 0.17, 0.04), Leather, 0.03f, FVector2D(0.9, 0.8));
	B.Box(FVector(0.08, 0, 1.24), FVector(0.035, 0.3, 0.29), Leather, 0.02f);          // girth
	B.Box(FVector(0.735, 0, 1.24), FVector(0.03, 0.22, 0.05), Leather, 0.015f);        // breast collar
	for (int32 S = -1; S <= 1; S += 2)
	{
		// Traces along the flanks to the swingletree, and the reins
		B.Cyl(FVector(0.73, S * 0.22, 1.24), FVector(0.4, S * 0.31, 1.2), 0.02f, 0.02f, 5, Leather);
		B.Cyl(FVector(0.4, S * 0.31, 1.2), FVector(-0.7, S * 0.33, 1.08), 0.02f, 0.02f, 5, Leather);
		B.Cyl(FVector(-0.7, S * 0.33, 1.08), FVector(-1.4, S * 0.3, 0.8), 0.02f, 0.02f, 5, Leather);
		B.Cyl(FVector(0.24, S * 0.1, 1.93), FVector(1.18, S * 0.09, 1.76), 0.012f, 0.012f, 5, Leather);
	}
	B.Cyl(FVector(-1.4, -0.33, 0.8), FVector(-1.4, 0.33, 0.8), 0.03f, 0.03f, 6, Pal::Wood);
	Body->SetStaticMesh(B.Build(this, Toon));

	FMeshKit N;   // neck and head, nodding about the withers
	N.Prism({ {-0.16, 0.12}, {0.08, -0.24}, {0.2, -0.12}, {0.6, 0.38}, {0.5, 0.64}, {0.38, 0.62} }, -0.1f, 0.1f, Coat);
	N.Box(FVector(0.55, 0, 0.5), FVector(0.17, 0.1, 0.13), Coat, 0.05f, FVector2D(1, 1), FRotator(-32, 0, 0));
	N.Box(FVector(0.76, 0, 0.35), FVector(0.18, 0.075, 0.085), CoatDk, 0.04f, FVector2D(1, 1), FRotator(-38, 0, 0));
	N.Box(FVector(0.7, 0, 0.47), FVector(0.17, 0.03, 0.02), Sock, 0.01f, FVector2D(1, 1), FRotator(-38, 0, 0));      // blaze
	N.Box(FVector(0.75, 0, 0.36), FVector(0.02, 0.082, 0.095), Leather, 0.01f, FVector2D(1, 1), FRotator(-38, 0, 0)); // noseband
	for (int32 S = -1; S <= 1; S += 2)
	{
		N.Box(FVector(0.44, S * 0.06, 0.7), FVector(0.03, 0.022, 0.08), CoatDk, 0.01f, FVector2D(0.4, 0.4));
		N.Box(FVector(0.6, S * 0.1, 0.52), FVector(0.024, 0.012, 0.024), Hoof, 0.008f);
	}
	for (int32 I = 0; I < 6; ++I)
		N.Box(FVector(-0.12 + 0.095 * I, 0, 0.22 + 0.088 * I), FVector(0.085, 0.035, 0.1), Mane, 0.02f, FVector2D(0.6, 0.6), FRotator(44, 0, 0));
	N.Box(FVector(0.5, 0, 0.66), FVector(0.07, 0.035, 0.05), Mane, 0.02f);
	Neck->SetStaticMesh(N.Build(this, Toon));
	Neck->SetRelativeLocation(FVector(55, 0, 140));

	FMeshKit T;
	T.Cyl(FVector(0, 0, 0), FVector(-0.16, 0, -0.18), 0.05f, 0.085f, 7, Mane);
	T.Cyl(FVector(-0.16, 0, -0.18), FVector(-0.24, 0, -0.72), 0.085f, 0.03f, 7, Mane);
	Tail->SetStaticMesh(T.Build(this, Toon));
	Tail->SetRelativeLocation(FVector(-82, 0, 146));

	for (int32 I = 0; I < 4; ++I)
	{
		const bool bHind = I > 1;
		FMeshKit U, L;
		U.Cyl(FVector(0, 0, 0.12), FVector(0, 0, -UpperLeg), bHind ? 0.15f : 0.115f, 0.062f, 8, Coat);
		L.Cyl(FVector(0, 0, 0.03), FVector(0, 0, -LowerLeg + 0.2), 0.062f, 0.045f, 8, CoatDk);
		L.Cyl(FVector(0, 0, -LowerLeg + 0.24), FVector(0, 0, -LowerLeg + 0.08), 0.05f, 0.055f, 8, Sock);
		L.Cyl(FVector(0, 0, -LowerLeg + 0.1), FVector(0.015, 0, -LowerLeg), 0.06f, 0.08f, 8, Hoof);
		Uppers[I]->SetStaticMesh(U.Build(this, Toon));
		Uppers[I]->SetRelativeLocation(FVector(bHind ? HindX : FrontX, I & 1 ? LegY : -LegY, HipZ) * 100);
		Lowers[I]->SetStaticMesh(L.Build(this, Toon));
		Lowers[I]->SetRelativeLocation(FVector(0, 0, -UpperLeg * 100));
	}

	FMeshKit R;   // the rider, from the seat up
	R.Box(FVector(0, 0, 0.08), FVector(0.13, 0.16, 0.09), Breeches, 0.05f);
	R.Box(FVector(0.02, 0, 0.38), FVector(0.13, 0.19, 0.26), Jacket, 0.07f, FVector2D(0.95, 1.12), FRotator(-8, 0, 0));
	R.Box(FVector(0.07, 0, 0.78), FVector(0.11, 0.1, 0.13), FColor(238, 190, 158), 0.06f);
	R.Box(FVector(0.06, 0, 0.87), FVector(0.14, 0.125, 0.085), Pal::Dark, 0.06f);
	R.Box(FVector(0.21, 0, 0.83), FVector(0.05, 0.09, 0.012), Pal::Dark, 0.005f);
	for (int32 S = -1; S <= 1; S += 2)
	{
		R.Cyl(FVector(0.06, S * 0.23, 0.56), FVector(0.03, S * 0.29, 0.32), 0.065f, 0.055f, 8, Jacket);
		R.Cyl(FVector(0.03, S * 0.29, 0.32), FVector(0.28, S * 0.11, 0.31), 0.055f, 0.045f, 8, Jacket);
		R.Box(FVector(0.3, S * 0.1, 0.31), FVector(0.045, 0.04, 0.045), Hoof, 0.02f);
		R.Cyl(FVector(0, S * 0.13, 0.06), FVector(0.3, S * 0.33, -0.12), 0.1f, 0.075f, 8, Breeches);
		R.Cyl(FVector(0.3, S * 0.33, -0.12), FVector(0.14, S * 0.36, -0.5), 0.075f, 0.055f, 8, Pal::Dark);
		R.Box(FVector(0.19, S * 0.36, -0.54), FVector(0.12, 0.05, 0.045), Pal::Dark, 0.02f);
	}
	Rider->SetStaticMesh(R.Build(this, Toon));
	Lamp->SetRelativeLocation(FVector(35, 0, 245));
	Lamp->SetIntensity(22000);
	SetActorHiddenInGame(true);
}

FVector AHorse::Hitch() const { return Body->GetComponentTransform().TransformPosition(FVector(-140, 0, 80)) / 100; }

void AHorse::Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side)
{
	if (bAir)
	{
		YawRate *= FMath::Exp(-Dt * 0.6f);
		return;
	}
	// Deep powder is heavy going; four legs mind a hill less than a belt does.
	const float Top = FMath::Lerp(12.f, TopSpeed + 1, G.Pack), Hill = -9.81f * G.Along / FMath::Sqrt(1 + G.Along * G.Along);
	float Push = 0.45f * Hill - 0.4f * FMath::Sign(Fwd);
	if (Throttle > 0) Push += Throttle * 6.5f * (1 - FMath::Square(FMath::Clamp(Fwd / Top, 0.f, 1.f)));
	else Push += Throttle * 8;
	Fwd = FMath::Max(0.f, Fwd + Push * Dt);          // never backwards
	if (Throttle <= 0 && Fwd < 0.4f) Fwd = 0;
	Side *= FMath::Exp(-Dt * 9);
	const float Turn = FMath::Min(1.7f, 0.6f + 0.3f * Fwd) * (1 - 0.45f * FMath::Clamp(Fwd / TopSpeed, 0.f, 1.f));
	YawRate = FMath::FInterpTo(YawRate, Throttle > 0 || Fwd > 0.4f ? Steer * Turn : 0.f, Dt, 5);
}

void AHorse::Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray)
{
	const float V = Speed();
	// Walk: one leg at a time. Trot: diagonal pairs. Gallop: hind legs, then front, then all four off the ground.
	static const float Gaits[3][4] = { { 0.25f, 0.75f, 0, 0.5f }, { 0.5f, 0, 0, 0.5f }, { 0.36f, 0.5f, 0, 0.12f } };
	const float* Gait = Gaits[V < 2.2f ? 0 : V < 6.5f ? 1 : 2];
	const float Was = Stride;
	float WasBeat[4];
	for (int32 I = 0; I < 4; ++I)
	{
		WasBeat[I] = Beat[I];
		Beat[I] = FMath::FInterpTo(Beat[I], Gait[I], Dt, 5);
	}
	Run = FMath::FInterpTo(Run, FMath::Clamp((V - 5.5f) / 4, 0.f, 1.f), Dt, 4);
	Amp = FMath::FInterpTo(Amp, V < 0.2f ? 0.f : FMath::Min(0.66f, 0.24f + 0.036f * V), Dt, 7);
	if (bAir || V < 0.2f) return;
	Stride += V * Dt / (1.5f + 0.36f * V);

	FSnowField& F = Mode->Terrain->Field;
	const FVector2D H = Facing(Yaw), R(-H.Y, H.X);
	for (int32 I = 0; I < 4; ++I)
		if (FMath::FloorToInt(Stride - Beat[I]) > FMath::FloorToInt(Was - WasBeat[I]))
		{
			++Steps;
			const FVector2D At = Pos + H * ((I > 1 ? HindX : FrontX) + 0.5 * Amp) + R * (I & 1 ? LegY : -LegY);
			Firmness = F.PackAt(At.X, At.Y);
			FSnowTool T;   // one cell, as for a boot, but half a tonne on it
			T.Fwd = FVector2D(1, 0);
			T.HalfWidth = T.HalfLength = 0.13f;
			T.Center = FVector2D(FMath::RoundToDouble(At.X / Snow::Cell), FMath::RoundToDouble(At.Y / Snow::Cell)) * Snow::Cell;
			F.PressTrack(T, 0, 2.6f, nullptr, false);
			for (int32 K = 0; K < 3 + int32(5 * (1 - Firmness) + 4 * Run); ++K)
				Spray(FVector(At, Z + 0.06), FVector(Vel * 0.3 - H * FMath::FRandRange(0.0, 2.5) * Run + R * FMath::FRandRange(-0.9, 0.9), FMath::FRandRange(0.6, 1.6 + 1.4 * Run)), 0.13f);
		}
	Stride = Stride > 1000 ? Stride - 1000 : Stride;
}

void AHorse::Pose(float Dt, bool bOutNow, bool bLight)
{
	SetActorHiddenInGame(!bOutNow);
	Lamp->SetVisibility(bOutNow && bLight);
	if (!bOutNow) return;
	const FTransform X = Frame();
	SetActorLocationAndRotation(X.GetLocation() * 100, X.GetRotation());
	const float Move = FMath::Clamp(Amp / 0.4f, 0.f, 1.f), Turn = 2 * PI * Stride;
	// Rocks nose to tail at a gallop, bobs twice a stride at a trot.
	const float Rock = 5.5f * Run * FMath::Sin(Turn), Bob = Move * (Run * 5 * FMath::Sin(Turn + 1.2f) + (1 - Run) * 2 * FMath::Sin(2 * Turn));
	Body->SetRelativeLocationAndRotation(FVector(0, 0, Bob - Squat * 60), FRotator(Rock, 0, FMath::RadiansToDegrees(Lean) * 0.8f));
	Neck->SetRelativeRotation(FRotator(-12 * Run - Rock * 1.3f + 3 * Move * FMath::Sin(2 * Turn), SteerShown * 9, 0));
	Tail->SetRelativeRotation(FRotator(-10 * Move - 32 * Run + 5 * FMath::Sin(Turn), 6 * FMath::Sin(Turn * 0.5f), 0));
	// Up out of the saddle and forward when it gets fast.
	Rider->SetRelativeLocationAndRotation(FVector(-6 + 4 * Run, 0, 160 + 4 * Run + Move * 2 * FMath::Abs(FMath::Sin(Turn))), FRotator(-16 * Run - Rock, 0, 0));
	for (int32 I = 0; I < 4; ++I)
	{
		const bool bHind = I > 1;
		const float Ph = FMath::Frac(Stride - Beat[I] + 4), Carry = 0.5f - 0.12f * Run;   // on the ground for this much of the stride
		// Forward to back while it carries, then folded through.
		const float Swing = bAir ? (bHind ? -0.5f : 0.5f) : Amp * (Ph < Carry ? FMath::Cos(PI * Ph / Carry) : -FMath::Cos(PI * (Ph - Carry) / (1 - Carry)));
		const float Fold = bAir ? 0.9f : Ph < Carry ? 0 : (bHind ? 1.5f : 2.0f) * Amp * FMath::Sin(PI * (Ph - Carry) / (1 - Carry));
		// Standing, a hind leg already has its angle at the hock.
		const float Hock = bHind ? 0.16f : 0;
		Uppers[I]->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Swing + 0.35f * Fold - Hock), 0, 0));
		Lowers[I]->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(2 * Hock - Fold), 0, 0));
	}
}

void AHorse::NetPose(FArchive& Ar)
{
	Super::NetPose(Ar);
	Ar << Stride << Amp << Run;
	for (float& B : Beat) Ar << B;
}

void AHorse::Coast(float Dt)
{
	Super::Coast(Dt);
	// The legs keep going between two messages.
	if (const float V = Speed(); !bAir && V > 0.2f) Stride += V * Dt / (1.5f + 0.36f * V);
}
