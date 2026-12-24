#include "Groomer.h"
#include "Async/ParallelFor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "EngineSynth.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Horse.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Skater.h"
#include "Skier.h"
#include "Walker.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowHud.h"
#include "SnowPark.h"
#include "SnowLift.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"
#include "UnrealClient.h"

namespace
{
	constexpr float TrackY = 1.5f, TrackHalfW = 0.55f, TrackHalfL = 2.1f, WheelR = 0.45f, RunHalf = 1.7f;
	constexpr float BladeX = 3.35f, BladeHalfW = 2.95f, HitchX = -2.4f, TillerArm = 1.35f, DrumX = 0.6f, TillerHalfW = 2.7f;   // the tiller runs inside the bladed lane, clear of the banks
	constexpr float MaxSpeed[] = { 0, 1.6f, 3.4f, 6.8f };
	constexpr int32 CleatsPerSide = 34;
}

AGroomer::AGroomer()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;          // on the map wherever they are
	SetReplicatingMovement(false);   // see GroomerNet.cpp
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
	Camera = CreateDefaultSubobject<UCameraComponent>("Camera");
	Camera->SetupAttachment(RootComponent);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	Camera->SetFieldOfView(72);

	auto Part = [&](const TCHAR* Name, USceneComponent* Parent)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	};
	Body = Part(TEXT("Body"), RootComponent);
	Blade = Part(TEXT("Blade"), RootComponent);
	Arms = Part(TEXT("Arms"), RootComponent);
	Tiller = Part(TEXT("Tiller"), RootComponent);
	Drum = Part(TEXT("Drum"), Tiller);
	Cable = Part(TEXT("Cable"), RootComponent);
	Cable->SetUsingAbsoluteLocation(true);
	Cable->SetUsingAbsoluteRotation(true);
	Cable->SetVisibility(false);

	Rope = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Rope");
	Rope->SetupAttachment(RootComponent);
	Rope->SetUsingAbsoluteLocation(true);
	Rope->SetUsingAbsoluteRotation(true);
	Rope->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rope->SetVisibility(false);

	Cleats = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Cleats");
	Cleats->SetupAttachment(RootComponent);
	Cleats->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GrainMesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Grains");
	GrainMesh->SetupAttachment(RootComponent);
	GrainMesh->SetUsingAbsoluteLocation(true);
	GrainMesh->SetUsingAbsoluteRotation(true);
	GrainMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkinMesh = CreateDefaultSubobject<UProceduralMeshComponent>("Skin");
	SkinMesh->SetupAttachment(RootComponent);
	SkinMesh->SetUsingAbsoluteLocation(true);
	SkinMesh->SetUsingAbsoluteRotation(true);
	SkinMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puffs = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Puffs");
	Puffs->SetupAttachment(RootComponent);
	Puffs->SetUsingAbsoluteLocation(true);
	Puffs->SetUsingAbsoluteRotation(true);
	Puffs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puffs->SetCastShadow(false);

	for (int32 I = 0; I < 3; ++I)
	{
		USpotLightComponent* L = CreateDefaultSubobject<USpotLightComponent>(*FString::Printf(TEXT("Lamp%d"), I));
		L->SetupAttachment(RootComponent);
		const bool bRear = I == 2;
		L->SetRelativeLocation(bRear ? FVector(-120, 0, 300) : FVector(200, I ? 75 : -75, 285));
		L->SetRelativeRotation(bRear ? FRotator(-38, 180, 0) : FRotator(-13, I ? 9 : -9, 0));
		L->IntensityUnits = ELightUnits::Unitless;
		L->SetIntensity(bRear ? 6000 : 60000);
		L->SetAttenuationRadius(bRear ? 2500 : 9000);
		L->SetInnerConeAngle(bRear ? 40 : 18);
		L->SetOuterConeAngle(bRear ? 62 : 38);
		L->SetLightColor(FLinearColor(1.f, 0.9f, 0.7f));
		L->SetVisibility(false);
		L->SetCastShadows(!bRear);
		Lamps.Add(L);
	}
	Synth = CreateDefaultSubobject<UEngineSynth>("Synth");
	Synth->SetupAttachment(RootComponent);
}

void AGroomer::BuildMeshes()
{
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	FMeshKit K;
	// Track frames, belts and wheels
	for (int32 S = -1; S <= 1; S += 2)
	{
		TArray<FVector2D> Belt;
		for (int32 E = 0; E < 2; ++E)
			for (int32 I = 0; I <= 6; ++I)
			{
				const double A = PI * (I / 6.0) + (E ? PI / 2 : -PI / 2);
				Belt.Add(FVector2D((E ? -RunHalf : RunHalf) + FMath::Cos(A) * (WheelR - 0.04), WheelR + 0.02 + FMath::Sin(A) * (WheelR - 0.04)));
			}
		K.Prism(Belt, S * TrackY - TrackHalfW * 0.9f, S * TrackY + TrackHalfW * 0.9f, Pal::Dark);
		for (int32 W = 0; W < 5; ++W)
		{
			const float X = -RunHalf + W * RunHalf / 2, R = 0.34f, Y = S * (TrackY + TrackHalfW * 0.9f);
			K.Cyl(FVector(X, Y - S * 0.05, WheelR), FVector(X, Y + S * 0.05, WheelR), R, R, 16, Pal::Steel);
			K.Cyl(FVector(X, Y, WheelR), FVector(X, Y + S * 0.09, WheelR), 0.2f, 0.16f, 10, Pal::Yellow);
		}
		K.Box(FVector(1.0, S * 1.36, 1.1), FVector(0.95, 0.4, 0.05), Pal::YellowDk, 0.02f);              // cab step
		K.Box(FVector(0.75, S * 1.5, 1.17), FVector(0.4, 0.2, 0.02), Pal::Dark, 0.01f);
	}
	// Hull and engine deck
	K.Box(FVector(0, 0, 0.78), FVector(2.35, 0.92, 0.42), Pal::Dark, 0.08f);
	K.Box(FVector(-1.05, 0, 1.5), FVector(1.05, 1.15, 0.45), Pal::Yellow, 0.1f, FVector2D(0.94, 0.94));
	K.Box(FVector(-1.05, 0, 1.97), FVector(0.75, 0.8, 0.05), Pal::Dark, 0.02f);
	for (int32 I = 0; I < 5; ++I) K.Box(FVector(-1.6 + I * 0.27, 0, 2.03), FVector(0.05, 0.72, 0.03), Pal::Steel, 0.01f);
	K.Box(FVector(-2.13, 0, 1.45), FVector(0.04, 0.8, 0.28), Pal::Dark, 0.02f);
	for (int32 S = -1; S <= 1; S += 2)
	{
		K.Box(FVector(-2.12, S * 0.98, 1.62), FVector(0.05, 0.12, 0.09), Pal::TailLamp, 0.02f);
		K.Box(FVector(-1.05, S * 1.13, 1.5), FVector(0.6, 0.04, 0.22), Pal::YellowDk, 0.02f);
	}
	K.Cyl(FVector(-0.4, -0.95, 1.9), FVector(-0.4, -0.95, 3.0), 0.085f, 0.085f, 10, Pal::Dark);
	K.Cyl(FVector(-0.4, -0.95, 2.95), FVector(-0.55, -0.95, 3.15), 0.085f, 0.1f, 10, Pal::Steel);
	// Nose
	K.Prism({ {1.1, 1.02}, {2.45, 1.02}, {2.4, 1.32}, {1.9, 1.62}, {1.1, 1.62} }, -1.12f, 1.12f, Pal::Yellow);
	K.Box(FVector(2.46, 0, 1.16), FVector(0.03, 0.6, 0.09), Pal::Dark, 0.01f);
	for (int32 S = -1; S <= 1; S += 2) K.Box(FVector(2.44, S * 0.86, 1.17), FVector(0.05, 0.17, 0.09), Pal::Lamp, 0.02f);
	// Cab: glasshouse with pillars and a visored roof
	K.Prism({ {0.05, 1.5}, {2.05, 1.5}, {1.72, 2.62}, {0.15, 2.62} }, -1.02f, 1.02f, Pal::Glass);
	for (int32 S = -1; S <= 1; S += 2)
	{
		const float Y0 = S > 0 ? 0.97f : -1.07f, Y1 = Y0 + 0.1f;
		K.Prism({ {1.95, 1.5}, {2.11, 1.5}, {1.78, 2.64}, {1.64, 2.64} }, Y0, Y1, Pal::Yellow);
		K.Prism({ {0.0, 1.5}, {0.2, 1.5}, {0.28, 2.64}, {0.1, 2.64} }, Y0, Y1, Pal::Yellow);
		K.Prism({ {0.92, 1.5}, {1.04, 1.5}, {1.0, 2.64}, {0.9, 2.64} }, Y0, Y1, Pal::Yellow);
		K.Prism({ {0.05, 1.5}, {2.05, 1.5}, {2.0, 1.78}, {0.05, 1.78} }, Y0, Y1, Pal::Yellow);
		// Painted glass glints
		const float Y = S * 1.026f;
		K.Quad(FVector(1.25, Y, 1.85), FVector(1.42, Y, 1.85), FVector(1.62, Y, 2.5), FVector(1.45, Y, 2.5), Pal::GlassHi, FVector(0, S, 0));
		K.Quad(FVector(0.4, Y, 1.85), FVector(0.5, Y, 1.85), FVector(0.72, Y, 2.5), FVector(0.62, Y, 2.5), Pal::GlassHi, FVector(0, S, 0));
		// Mirrors
		K.Box(FVector(1.95, S * 1.35, 2.2), FVector(0.05, 0.11, 0.2), Pal::Dark, 0.02f);
		K.Cyl(FVector(1.85, S * 1.05, 2.45), FVector(1.95, S * 1.35, 2.35), 0.02f, 0.02f, 5, Pal::Dark);
		// Roof light bar
		for (int32 I = 0; I < 2; ++I) K.Box(FVector(1.86, S * (0.35 + I * 0.42), 2.86), FVector(0.07, 0.14, 0.09), Pal::Lamp, 0.02f);
	}
	auto Shield = [](double T, double Y) { return FVector(FMath::Lerp(2.055, 1.725, T), Y, FMath::Lerp(1.5, 2.62, T)); };
	K.Quad(Shield(0.35, -0.55), Shield(0.35, -0.3), Shield(0.93, -0.02), Shield(0.93, -0.27), Pal::GlassHi, FVector(1, 0, 0.3));
	K.Quad(FVector(0.07, 0.2, 1.9), FVector(0.07, 0.4, 1.9), FVector(0.14, 0.7, 2.5), FVector(0.14, 0.5, 2.5), Pal::GlassHi, FVector(-1, 0, 0));
	K.Box(FVector(0.95, 0, 2.72), FVector(1.02, 1.14, 0.1), Pal::Yellow, 0.06f, FVector2D(0.94, 0.92));
	K.Cyl(FVector(0.35, 0.6, 2.8), FVector(0.35, 0.6, 3.02), 0.1f, 0.08f, 10, Pal::Beacon);
	K.Cyl(FVector(0.3, -0.7, 2.8), FVector(0.22, -0.7, 3.9), 0.012f, 0.008f, 4, Pal::Dark);
	// Hitch
	K.Box(FVector(-2.6, 0, 0.75), FVector(0.4, 0.5, 0.14), Pal::Steel, 0.03f);
	Body->SetStaticMesh(K.Build(this, Toon));

	// Blade: origin is the centre of the cutting edge
	FMeshKit B;
	for (int32 I = -1; I <= 1; ++I)
	{
		B.Xf = FTransform(FRotator(0, I * -14.f, 0), FVector(I ? -0.03 : 0, I * 1.82, 0));
		B.Prism({ {0.0, 0.0}, {0.1, 0.02}, {-0.08, 0.5}, {-0.2, 0.5} }, -0.93f, 0.93f, Pal::Orange);
		B.Prism({ {-0.2, 0.48}, {-0.08, 0.48}, {0.12, 1.08}, {0.0, 1.12} }, -0.93f, 0.93f, Pal::Orange);
		B.Box(FVector(0.05, 0, 0.03), FVector(0.06, 0.93, 0.05), Pal::Steel, 0.01f);
		for (int32 J = -1; J <= 1; ++J) B.Box(FVector(-0.2, J * 0.6, 0.55), FVector(0.07, 0.04, 0.42), Pal::Dark, 0.01f);
	}
	Blade->SetStaticMesh(B.Build(this, Toon));
	// Push arms lift with the blade but do not turn with it.
	B = FMeshKit();
	B.Cyl(FVector(-0.28, 0, 0.3), FVector(-0.28, 0, 0.75), 0.13f, 0.13f, 10, Pal::Steel);
	for (int32 S = -1; S <= 1; S += 2)
	{
		B.Box(FVector(-0.75, S * 0.62, 0.42), FVector(0.6, 0.09, 0.09), Pal::Dark, 0.02f);
		B.Cyl(FVector(-1.1, S * 0.3, 0.75), FVector(-0.25, S * 0.45, 0.8), 0.05f, 0.05f, 8, Pal::Steel);
	}
	Arms->SetStaticMesh(B.Build(this, Toon));
	Blade->SetRelativeScale3D(FVector(1, BladeHalfW / 2.75f, 1));
	Tiller->SetRelativeScale3D(FVector(1, TillerHalfW / 2.9f, 1));

	FMeshKit T;
	T.Box(FVector(0.85, 0, 0.72), FVector(0.55, 0.14, 0.08), Pal::Dark, 0.02f);
	T.Prism({ {-0.2, 0.36}, {0.0, 0.3}, {0.34, 0.68}, {0.3, 0.8}, {0.1, 0.8} }, -2.9f, 2.9f, Pal::Orange);     // hood, open to the front
	T.Prism({ {-0.12, 0.38}, {-0.12, 0.31}, {-1.05, 0.02}, {-1.05, 0.07} }, -2.85f, 2.85f, Pal::Dark);          // finisher flap
	for (int32 I = -9; I <= 9; ++I) T.Box(FVector(-0.98, I * 0.3, 0.07), FVector(0.1, 0.05, 0.03), Pal::Steel, 0.01f);
	for (int32 S = -1; S <= 1; S += 2) T.Prism({ {-0.25, 0.1}, {0.85, 0.05}, {0.95, 0.35}, {0.6, 0.66}, {0.0, 0.7} }, S * 2.93f - 0.04f, S * 2.93f + 0.04f, Pal::Yellow);
	// Rotary drum with cutting teeth set in a helix
	FMeshKit Dr;
	Dr.Cyl(FVector(0, -2.86, 0), FVector(0, 2.86, 0), 0.15f, 0.15f, 12, Pal::Dark);
	for (int32 Row = 0; Row < 27; ++Row)
		for (int32 Tooth = 0; Tooth < 3; ++Tooth)
		{
			Dr.Xf = FTransform(FQuat(FVector::YAxisVector, Row * 0.42 + Tooth * 2 * PI / 3), FVector(0, (Row - 13) * 0.212, 0));
			Dr.Prism({ {-0.05, 0.12}, {0.06, 0.12}, {0.07, 0.25}, {0.03, 0.31} }, -0.04f, 0.04f, Tooth ? Pal::Steel : Pal::Yellow);
		}
	Drum->SetStaticMesh(Dr.Build(this, Toon));
	Drum->SetRelativeLocation(FVector(DrumX, 0, 0.25) * 100);
	Tiller->SetStaticMesh(T.Build(this, Toon));

	UMaterialInterface* PuffMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Puff.M_Puff"));
	FMeshKit P;
	// Each grain is drawn as a handful of sharp, uneven crumbs rather than one lump.
	auto Crumbs = [](FMeshKit& K, int32 Num, float Spread, float Small, float Large, int32 Seed)
	{
		FRandomStream Rs(Seed);
		for (int32 I = 0; I < Num; ++I)
		{
			const float S = FMath::Lerp(Small, Large, FMath::Square(Rs.FRand()));
			K.Box(Rs.GetUnitVector() * Spread * FMath::Sqrt(Rs.FRand()), FVector(S * Rs.FRandRange(0.7f, 1.3f), S * Rs.FRandRange(0.6f, 1.f), S * Rs.FRandRange(0.4f, 0.8f)), Pal::Snow, 0,
				FVector2D(Rs.FRandRange(0.35f, 0.8f), Rs.FRandRange(0.35f, 0.8f)), FRotator(Rs.FRandRange(-60, 60), Rs.FRandRange(0, 360), Rs.FRandRange(-60, 60)));
		}
	};
	Crumbs(P, 12, 0.105f, 0.016f, 0.046f, 11);
	GrainMesh->SetStaticMesh(P.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Grain.M_Grain"))));
	GrainXf.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001)), FSnowGrains::Slots);
	GrainMesh->AddInstances(GrainXf, false, true);

	FMeshKit C;
	C.Box(FVector(0, 0, 0), FVector(0.05, TrackHalfW, 0.055), Pal::Steel, 0.015f);
	Cleats->SetStaticMesh(C.Build(this, Toon));
	CleatXf.SetNum(CleatsPerSide * 2);
	Cleats->AddInstances(CleatXf, false);

	FMeshKit F;
	Crumbs(F, 9, 0.9f, 0.04f, 0.13f, 23);
	Puffs->SetStaticMesh(F.Build(this, PuffMat));
	Puff.SetNumZeroed(220);
	PuffXf.SetNum(Puff.Num());
	Puffs->AddInstances(PuffXf, false, true);

	FMeshKit L;
	L.Cyl(FVector::ZeroVector, FVector(1, 0, 0), 0.03f, 0.03f, 5, Pal::Dark);
	Cable->SetStaticMesh(L.Build(this, Toon));
	FMeshKit Tr;
	Tr.Cyl(FVector::ZeroVector, FVector(1, 0, 0), 0.025f, 0.025f, 5, Pal::Orange);
	Rope->SetStaticMesh(Tr.Build(this, Toon));
}

void AGroomer::Init(ASnowGameState* InMode, bool bInLocal)
{
	Mode = InMode;
	bLocal = bInLocal;
	auto Machine = [this]<typename M>(TObjectPtr<M>& Out)
	{
		Out = GetWorld()->SpawnActor<M>();
		Out->Rig = this;
		Out->Init(Mode);
	};
	Machine(MySled);
	Machine(MySkis);
	Machine(MyHorse);
	Machine(MyFeet);
	Machine(MySkates);
	ViewParams = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Materials/MPC_View.MPC_View"));
	BuildMeshes();
	Pos = Home();
	Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
	Synth->Start();
	if (!bLocal)
	{
		Pose(0);
		return;
	}
	float Cut = 0;
	GConfig->GetFloat(TEXT("Audio"), TEXT("PlatformHeadroomDB"), Cut, GEngineIni);
	UE_LOG(LogTemp, Display, TEXT("Sound: platform volume cut %.1f dB"), Cut);
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		// The cursor stays free and visible. Hiding it during capture makes the engine warp it back after every move,
		// and on macOS those warps can return as fresh mouse movement, which spins the camera. See Look().
		FInputModeGameAndUI Input;
		Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Input.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Input);
		PC->bShowMouseCursor = true;
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	Pose(0);
	CamSmooth = GetActorLocation();
	MoveCamera(0);
}

void AGroomer::SaveState(FArchive& Ar)
{
	float OldLoad = 0;   // saves from before grains kept the blade load as a number
	Ar << Pos << Yaw << Range << OldLoad << BladeCmd << Mode->Sky->Time;
	if (!Ar.IsLoading()) return;
	Grains.Clear();
	Load = 0;
	const FVector2D Nose(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
	for (; OldLoad > 0; OldLoad -= 0.05f)
		Mode->Terrain->Field.Deposit(Pos + Nose * FMath::FRandRange(3.9, 5.4) + FVector2D(-Nose.Y, Nose.X) * FMath::FRandRange(-2.4, 2.4), FMath::Min(OldLoad, 0.05f));
	Range = FMath::Clamp(Range, 1, 3);
	Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
	CamFollow = TillerYaw = Yaw;
	CamSmooth = FVector(Pos, Z) * 100.0;
	Mode->Sky->SetTime(Mode->Sky->Time, true);
}

void AGroomer::SettleGrains()
{
	Grains.SettleAll(Mode->Terrain->Field);
	Load = 0;
}

FTransform AGroomer::Frame() const
{
	const float R = FMath::DegreesToRadians(Yaw);
	return FTransform(FRotationMatrix::MakeFromZX(Up, FVector(FMath::Cos(R), FMath::Sin(R), 0)).ToQuat(), FVector(Pos, Z));
}

FVector2D AGroomer::TillerAt() const
{
	const float A = FMath::DegreesToRadians(Yaw), B = FMath::DegreesToRadians(TillerYaw);
	return Pos + FVector2D(FMath::Cos(A), FMath::Sin(A)) * HitchX * Up.Z - FVector2D(FMath::Cos(B), FMath::Sin(B)) * TillerArm * Up.Z;
}

void AGroomer::ToggleWinch()
{
	bWinch = !bWinch;
	if (bWinch) WinchAnchor = FVector(Pos, Z + 1);
	Say(bWinch ? TEXT("Winch anchored - extra grip within 250 m") : TEXT("Winch released"));
}

void AGroomer::Reset()
{
	Pos = Home();
	Yaw = CamFollow = TillerYaw = 90;
	Speed = SlideRight = VelZ = 0;
	++Placed;
	bWinch = false;
	Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
	SettleGrains();
	Say(TEXT("Towed back to base"));
}

void AGroomer::ReadInput(float Dt)
{
	// Machines are driven from the keyboard or a controller. The mouse builds, places and clicks; see GroomerTools.cpp.
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	auto Down = [&](FKey A, FKey B = EKeys::Invalid) { return PC->IsInputKeyDown(A) || (B.IsValid() && PC->IsInputKeyDown(B)); };
	auto Hit = [&](FKey A, FKey B = EKeys::Invalid) { return PC->WasInputKeyJustPressed(A) || (B.IsValid() && PC->WasInputKeyJustPressed(B)); };
	auto Axis = [&](FKey A) { const float V = PC->GetInputAnalogKeyState(A); return FMath::Abs(V) > 0.15f ? V : 0.f; };

	// Hints on screen follow whatever was touched last.
	for (const FKey K : { EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::R, EKeys::V, EKeys::F, EKeys::Q, EKeys::E, EKeys::T, EKeys::SpaceBar }) if (Down(K)) bPad = false;
	for (const FKey K : { EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder }) if (Down(K)) bPad = true;
	for (const FKey K : { EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY, EKeys::Gamepad_RightX, EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis }) if (Axis(K) != 0) bPad = true;

	if (bMenu)
	{
		Throttle = Steer = SledThrottle = SledSteer = 0;
		return;
	}
	if ((Tool != ETool::None || Selected.Kind != EPick::None || bMap || bFly) && !bPaused && Hit(EKeys::Escape))
	{
		// One thing at a time: the tool first, then out of the air.
		if (Tool == ETool::None && Selected.Kind == EPick::None && !bMap) SetFly(false);
		SetTool(ETool::None);
		bMap = false;
	}
	else if (Hit(EKeys::Escape, EKeys::Gamepad_Special_Right)) bPaused = !bPaused;
	if (bPaused)
	{
		Throttle = Steer = SledThrottle = SledSteer = 0;
		return;
	}
	const bool bShift = Down(EKeys::LeftShift, EKeys::RightShift);

	// --- Any machine
	Throttle = FMath::Clamp(Down(EKeys::W, EKeys::Up) - Down(EKeys::S, EKeys::Down) + Axis(EKeys::Gamepad_RightTriggerAxis) - Axis(EKeys::Gamepad_LeftTriggerAxis), -1.f, 1.f);
	Steer = FMath::Clamp(Down(EKeys::D, EKeys::Right) - Down(EKeys::A, EKeys::Left) + Axis(EKeys::Gamepad_LeftX), -1.f, 1.f);
	if (bWalking) Throttle = FMath::Clamp(Throttle + Axis(EKeys::Gamepad_LeftY), -1.f, 1.f);
	if (Hit(EKeys::Enter)) SwitchTo(bShift && !bSkiing ? EVehicle::Skis : bRiding ? EVehicle::Groomer : EVehicle::Snowmobile);
	if (Hit(EKeys::B)) SetFly(!bFly);
	if (bFly)
	{
		Fly(Dt, FVector2D(FMath::Clamp(Down(EKeys::W, EKeys::Up) - Down(EKeys::S, EKeys::Down) + Axis(EKeys::Gamepad_LeftY), -1.f, 1.f), Steer),
			FMath::Clamp(Down(EKeys::E) - Down(EKeys::Q) + Axis(EKeys::Gamepad_RightTriggerAxis) - Axis(EKeys::Gamepad_LeftTriggerAxis), -1.f, 1.f), bShift || Down(EKeys::Gamepad_LeftShoulder));
		Throttle = Steer = SledSteer = 0;
		SledThrottle = bRiding && bSkiing ? -1 : 0;   // skis are held on their edges; everything else stands by itself
	}
	else if (Hit(EKeys::F)) GetInOrOut();
	// Tap Y to change machine, hold it to get out and walk.
	if (!bFly && Down(EKeys::Gamepad_FaceButton_Top))
	{
		const float Was = PadHeld;
		PadHeld += Dt;
		if (Was < 0.35f && PadHeld >= 0.35f && !bWalking) GetInOrOut();
	}
	else
	{
		if (PadHeld > 0 && PadHeld < 0.35f)
		{
			if (bWalking || bSkating) GetInOrOut();
			else SwitchTo(!bRiding ? EVehicle::Snowmobile : bSkiing ? EVehicle::Groomer : EVehicle::Skis);
		}
		PadHeld = 0;
	}
	if (Hit(EKeys::L, EKeys::Gamepad_LeftThumbstick)) bLights = !bLights;
	if (!bFly && Hit(EKeys::C, EKeys::Gamepad_RightThumbstick)) CamMode = (CamMode + 1) % 3;
	if (Hit(EKeys::M, EKeys::Gamepad_Special_Left)) bMap = !bMap;
	if (Hit(EKeys::Tab)) bHelp = !bHelp;

	if (bFly) {}
	else if (bRiding)
	{
		SledThrottle = Throttle;
		SledSteer = Steer;
		Throttle = Steer = 0;
		if (bSkiing && Hit(EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom)) MySkis->Hop();
		if (bSkating && Hit(EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom)) MySkates->Jump();
		if (!bWalking && !bSkating && Hit(EKeys::G, EKeys::Gamepad_FaceButton_Left)) ToggleRope();
		if (bWalking)
		{
			AWalker& Me = *MyFeet;
			Me.bRun = bShift || Down(EKeys::Gamepad_FaceButton_Left);
			if (Hit(EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom)) Me.Hop();
		}
	}
	else
	{
		// --- Groomer: R/V lift, Q/E angle (Shift rolls), X level, T tiller, Z speed, G hitch, H winch
		const float Lift = Down(EKeys::R, EKeys::Gamepad_RightShoulder) - Down(EKeys::V, EKeys::Gamepad_LeftShoulder);
		BladeCmd = FMath::Clamp(BladeCmd + Lift * Dt * (FMath::Abs(BladeCmd) < 0.25f ? 0.22f : 0.7f), -0.35f, 1.1f);
		const float Turn = Down(EKeys::E, EKeys::Gamepad_DPad_Right) - Down(EKeys::Q, EKeys::Gamepad_DPad_Left);
		if (bShift || Down(EKeys::Gamepad_FaceButton_Right)) BladeTilt = FMath::Clamp(BladeTilt - Turn * Dt * 0.28f, -MaxTilt, MaxTilt);
		else BladeAngle = FMath::Clamp(BladeAngle + Turn * Dt * 32, -MaxAngle, MaxAngle);
		// Holding a lever against its stop.
		bEndStop = (Lift > 0 && BladeCmd >= 1.1f) || (Lift < 0 && BladeCmd <= -0.35f) || (Turn != 0 && FMath::Abs(BladeAngle) >= MaxAngle && FMath::Sign(Turn) == FMath::Sign(BladeAngle));
		if (Hit(EKeys::X, EKeys::Gamepad_FaceButton_Left)) { BladeCmd = BladeTilt = BladeAngle = 0; Say(TEXT("Blade straight and level")); }
		if (Hit(EKeys::T, EKeys::Gamepad_FaceButton_Bottom)) bTiller = !bTiller;
		if (Hit(EKeys::Z)) Range = Range % 3 + 1;
		if (Hit(EKeys::Gamepad_DPad_Up)) Range = FMath::Min(3, Range + 1);
		if (Hit(EKeys::Gamepad_DPad_Down)) Range = FMath::Max(1, Range - 1);
		if (Hit(EKeys::H)) ToggleWinch();
		if (Hit(EKeys::G)) ToggleHitch();
		if (Steer != 0 && bAutoSteer) { bAutoSteer = false; Say(TEXT("Manual steering")); }
	}

	// --- Tools and camera
	const FKey Slots[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Slots); ++I) if (Hit(Slots[I]) && Tool != (ETool)I) SetTool((ETool)I);   // slots follow the order of ETool
	MouseInput(Dt);
	CamYaw += Axis(EKeys::Gamepad_RightX) * 110 * Dt;
	CamPitch = FMath::Clamp(CamPitch + Axis(EKeys::Gamepad_RightY) * 70 * Dt, -80.f, 25.f);
}

void AGroomer::ToggleHitch()
{
	ASnowGear& Gear = *Mode->Gear;
	if (Gear.Towed != INDEX_NONE) Gear.Towed = INDEX_NONE;
	else Gear.Towed = Gear.NearestCannon(Pos, 13);
	Say(Gear.Towed != INDEX_NONE ? TEXT("Snow cannon hitched") : Gear.NearestCannon(Pos, 13) != INDEX_NONE ? TEXT("Snow cannon set down") : TEXT("No snow cannon close enough to hitch"));
}

ASnowmobile& AGroomer::Ride() const { return bWalking ? static_cast<ASnowmobile&>(*MyFeet) : bSkating ? static_cast<ASnowmobile&>(*MySkates) : bSkiing ? static_cast<ASnowmobile&>(*MySkis) : *MySled; }
FVector AGroomer::Here3() const { return bRiding ? FVector(Ride().Pos, Ride().Z) : FVector(Pos, Z); }
float AGroomer::HereYaw() const { return bRiding ? Ride().Yaw : Yaw; }

void AGroomer::SwitchTo(EVehicle To, bool bWalk)
{
	const EVehicle Old = Vehicle();
	if (To == Old || Asked.IsValid()) return;
	const FVector2D From = Here();
	const float Facing = HereYaw();
	const FVector2D N(FMath::Cos(FMath::DegreesToRadians(Facing)), FMath::Sin(FMath::DegreesToRadians(Facing)));
	// Whatever is wanted is brought over if it is not already close by. Skis always are.
	auto Fetch = [&](ASnowmobile& R, double Side)
	{
		FVector2D P = From + FVector2D(-N.Y, N.X) * Side;
		Mode->Scenery->Collide(P, 1.2f, true);
		R.PlaceAt(P, Facing);
	};
	SetFly(false);
	EndTow();
	SettleGrains();
	Speed = YawRate = SlideRight = Throttle = Steer = 0;
	bAutoSteer = bWinch = false;
	SetTool(ETool::None);
	MySled->Vel = FVector2D::ZeroVector;
	if (To == EVehicle::Snowmobile && (!MySled->bOut || (!bWalk && FVector2D::Distance(MySled->Pos, From) > 14))) Fetch(*MySled, bRiding ? 2 : 4.2);
	if (To == EVehicle::Skis) Fetch(*MySkis, bRiding ? 1.6 : 3.6);
	if (To == EVehicle::Skates) MySkates->PlaceAt(From, Facing);
	if (To == EVehicle::Foot)
	{
		// Down on the left, beside the door.
		const double Side = Old == EVehicle::Groomer ? -3.3 : Old == EVehicle::Snowmobile ? -0.9 : 0;
		MyFeet->PlaceAt(From + FVector2D(-N.Y, N.X) * Side + N * (Old == EVehicle::Groomer ? 0.9 : 0), Facing);
		LeftRunning = Old;
	}
	bRiding = To != EVehicle::Groomer;
	bSkiing = To == EVehicle::Skis;
	bWalking = To == EVehicle::Foot;
	bSkating = To == EVehicle::Skates;
	if (bRiding)
	{
		JumpsSeen = Ride().Jumps;
		CrashesSeen = Ride().Crashes;
	}
	CamFollow = HereYaw() + (bWalking && Old != EVehicle::Skis && Old != EVehicle::Skates ? 8 : 0);   // on foot, with the machine in the corner of the eye
	CamYaw = 0;
	CamSmooth = Here3() * 100;
	Say(bSkating ? TEXT("Skates on - W strides, A/D carve, S stops, Space jumps and A/D spin, F takes them off") : bWalking ? TEXT("On foot - Shift runs, Space jumps, F gets into the machine beside you") : bSkiing ? TEXT("Skis on - W poles and tucks, A/D carve, S stops, Space jumps, G skijoring") : bRiding ? TEXT("On the snowmobile - G takes a friend on skis in tow") : TEXT("Back in the groomer"));
}

FVector2D AGroomer::Eye() const
{
	if (!bFly) return Here();
	const float Dip = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(-CamPitch, 12.f, 89.f))), A = FMath::DegreesToRadians(CamFollow + CamYaw);
	return FVector2D(FlyPos) + FVector2D(FMath::Cos(A), FMath::Sin(A)) * FMath::Min(80.f, FlyHeight / Dip);
}

void AGroomer::SetFly(bool bOn, bool bForTool)
{
	if (bOn == bFly) return;
	bFly = bOn;
	bFlyForTool = bForTool;
	if (bOn && bSkating) MySkates->Vel = FVector2D::ZeroVector;   // nobody glides off meanwhile
	if (!bOn)
	{
		CamFollow = BeforeFly.X;
		CamYaw = BeforeFly.Y;
		CamPitch = BeforeFly.Z;
		CamSmooth = Here3() * 100;
		// Glides home if that is close; from across the mountain it is quicker to be there.
		LandBlend = FVector::Distance(FlyShown, Here3()) < 160 ? 1 : 0;
		return;
	}
	BeforeFly = FVector(CamFollow, CamYaw, CamPitch);
	bMap = false;
	FlyShown = Camera->GetComponentLocation() / 100;
	const float A = FMath::DegreesToRadians(CamFollow + CamYaw);
	FlyPos = FVector(Here() - FVector2D(FMath::Cos(A), FMath::Sin(A)) * 24, 0);
	FlyHeight = 30;
	FlyGround = Mode->Terrain->Field.SurfaceAt(FlyPos.X, FlyPos.Y);
	FlyPos.Z = FlyGround + FlyHeight;
	FlyVel = FVector::ZeroVector;
	CamPitch = -35;
	Say(bPad ? TEXT("Build mode - left stick flies, triggers rise and sink") : TEXT("Build mode - W A S D flies, E and Q rise and sink, B lands"));
}

void AGroomer::Fly(float Dt, const FVector2D& Move, float Rise, bool bFast)
{
	const float A = FMath::DegreesToRadians(CamFollow + CamYaw);
	const FVector2D F(FMath::Cos(A), FMath::Sin(A)), R(-F.Y, F.X);
	// The higher, the faster: across the mountain in seconds, gently between two lamps.
	const float Pace = FMath::Min(110.f, 9 + 0.75f * FlyHeight) * (bFast ? 2.4f : 1);
	FlyVel = FMath::VInterpTo(FlyVel, FVector((F * Move.X + R * Move.Y).GetClampedToMaxSize(1) * Pace, 0), Dt, 6);
	FlyPos += FlyVel * Dt;
	FlyPos.X = FMath::Clamp(FlyPos.X, -Snow::PlayHalf, Snow::PlayHalf);
	FlyPos.Y = FMath::Clamp(FlyPos.Y, -Snow::PlayHalf, Snow::PlayHalf);
	FlyHeight = FMath::Clamp(FlyHeight * FMath::Exp(Rise * Dt * (bFast ? 2.2f : 1.3f)), 2.5f, 420.f);
	const float Ground = Mode->Terrain->Field.SurfaceAt(FlyPos.X, FlyPos.Y);
	FlyGround = FMath::FInterpTo(FlyGround, Ground, Dt, 3);
	FlyPos.Z = FMath::Max(FlyGround + FlyHeight, Ground + 2);
}

AGroomer::EVehicle AGroomer::Within(AGroomer** Whose, bool bEvenTaken) const
{
	if (!bWalking) return EVehicle::Foot;
	const FVector2D Me = MyFeet->Pos;
	EVehicle Best = EVehicle::Foot;
	double Near = 1e9;
	auto Try = [&](const AGroomer& O)
	{
		// A sled beside a groomer is the one that was walked up to.
		const double S = FVector2D::Distance(Me, O.MySled->Pos), C = 10 + FVector2D::Distance(Me, O.Pos);
		const FVector2D N(FMath::Cos(FMath::DegreesToRadians(O.Yaw)), FMath::Sin(FMath::DegreesToRadians(O.Yaw))), D = Me - O.Pos;
		const bool bCat = FMath::Abs(D | N) < 5.5 && FMath::Abs(D | FVector2D(-N.Y, N.X)) < 4;
		for (const EVehicle V : { EVehicle::Snowmobile, EVehicle::Groomer })
		{
			const bool bSled = V == EVehicle::Snowmobile;
			if ((&O != this && !bEvenTaken && O.InUse(V)) || !(bSled ? O.MySled->bOut && S < 2.4 : bCat) || (bSled ? S : C) >= Near) continue;
			Near = bSled ? S : C;
			Best = V;
			if (Whose) *Whose = const_cast<AGroomer*>(&O);
		}
	};
	Try(*this);
	if (Mode->Networked())
		for (TActorIterator<AGroomer> It(GetWorld()); It; ++It) if (*It != this && It->Mode && It->bPosed) Try(**It);
	return Best;
}

void AGroomer::GetInOrOut()
{
	if (bWalking)
	{
		AGroomer* Whose = nullptr;
		const EVehicle To = Within(&Whose);
		if (To == EVehicle::Foot && CanLaceUp()) GoSkating();
		else if (To == EVehicle::Foot)
		{
			Within(&Whose, true);
			Say(Whose ? Whose->PlayerName() + TEXT(" is driving that one") : FString(TEXT("No machine within reach - walk up to one")));
		}
		else if (Whose != this) Borrow(*Whose, To);
		else SwitchTo(To, true);
		return;
	}
	if ((bRiding ? Ride().Speed() : FMath::Abs(Speed)) > 3 || (bRiding && Ride().bAir)) Say(TEXT("Slow down before you hop off"));
	else SwitchTo(EVehicle::Foot);
}

bool AGroomer::CanLaceUp() const { return bWalking && Mode->Terrain->Field.IceAt(MyFeet->Pos.X, MyFeet->Pos.Y) > 0.5f; }

void AGroomer::GoSkating(int32 I)
{
	const FVector2D Me = Here();
	const bool bHere = I == INDEX_NONE && Mode->Terrain->Field.IceAt(Me.X, Me.Y) > 0.5f && Vehicle() != EVehicle::Groomer;
	if (!bHere)
	{
		if (I == INDEX_NONE) I = Mode->Rink->NearestIce(Me);
		if (!Mode->Rink->Rinks.IsValidIndex(I) || !Mode->Rink->Rinks[I].Frozen())
		{
			Say(TEXT("No ice to skate on yet - build a rink with the Rink tool"));
			return;
		}
	}
	SwitchTo(EVehicle::Skates);
	if (bHere || !bSkating) return;
	// In at the end, with the whole sheet ahead.
	const FRink& R = Mode->Rink->Rinks[I];
	MySkates->PlaceAt(R.ToWorld(-R.HalfLength() + 2.5f, 0), R.Yaw);
	CamFollow = HereYaw();
	CamSmooth = Here3() * 100;
}

void AGroomer::FollowLine()
{
	const int32 I = Mode->Park->NearestLine(Pos, 20);
	float Along = 0, Dist, H;
	if (I == INDEX_NONE || !Mode->Park->Lines[I].Project(Pos, Along, Dist, H))
	{
		bAutoSteer = false;
		return;
	}
	if (Throttle <= 0) return;
	const FGradeLine& G = Mode->Park->Lines[I];
	const FVector2D Nose(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
	const FVector2D Dir = FVector2D(G.PointAt(Along + 1) - G.PointAt(Along - 1));
	const float Way = (Nose | Dir) >= 0 ? 1.f : -1.f;
	if (Way > 0 ? Along > G.Curve.Num() - 1.6f : Along < 0.6f)
	{
		bAutoSteer = false;
		Say(TEXT("End of the stakes"));
		return;
	}
	const FVector2D To = FVector2D(G.PointAt(Along + Way * 6)) - Pos;
	Steer = FMath::Clamp(FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X))) / 14, -1.f, 1.f);
}

void AGroomer::GuideBlade(float Dt)
{
	// The operator's setting always applies, except that a lowered blade follows any blueprint it is over.
	const FTransform X = Frame();
	const FVector Zero = X.TransformPosition(FVector(BladeX, 0, 0));
	float Want = BladeCmd, H = 0;
	bGuided = BladeCmd < 0.8f && Mode->Park->GuideAt(FVector2D(Zero), H);
	if (bGuided)
	{
		Want = FMath::Clamp((H - (float)Zero.Z) / FMath::Max(0.4f, (float)Up.Z), -0.35f, 1.1f);
		// Match the cross slope too, which is what banks a berm.
		const FVector Rt = X.GetUnitAxis(EAxis::Y);
		const FVector2D R2 = FVector2D(Rt).GetSafeNormal();
		float L = H, R = H;
		Mode->Park->GuideAt(FVector2D(Zero) - R2 * 2.2, L);
		Mode->Park->GuideAt(FVector2D(Zero) + R2 * 2.2, R);
		const float Tilt = (R - L) / 4.4f - Rt.Z / FMath::Max(0.2, FVector2D(Rt).Size());
		BladeTilt = FMath::FInterpConstantTo(BladeTilt, FMath::Clamp(Tilt, -MaxTilt, MaxTilt), Dt, 0.8f);
	}
	BladeLift = FMath::FInterpConstantTo(BladeLift, Want, Dt, 2.f);
}

void AGroomer::Look(bool bHeld, const FVector2D& Cursor)
{
	// Driven by where the cursor is, not by reported deltas: a still cursor can never turn the camera.
	if (bHeld && bLooking)
	{
		const FVector2D D = Cursor - LookFrom;
		CamYaw += D.X * 0.2f;
		CamPitch = FMath::Clamp(CamPitch - D.Y * 0.16f, -80.f, 25.f);
	}
	bLooking = bHeld;
	LookFrom = Cursor;
}

void AGroomer::Drive(float Dt)
{
	FSnowField& F = Mode->Terrain->Field;
	const FTransform X = Frame();
	const FVector Fwd = X.GetUnitAxis(EAxis::X), Right = X.GetUnitAxis(EAxis::Y);
	PitchDeg = FMath::RadiansToDegrees(FMath::Asin(Fwd.Z));

	const float Dist = FVector::Distance(WinchAnchor, FVector(Pos, Z + 1));
	WinchLength = Dist;
	if (bWinch && Dist > 250)
	{
		bWinch = false;
		Say(TEXT("Winch cable at its limit - released"));
	}
	// Tracks hold up to their grip; beyond that the cat spins and slides.
	// Fresh powder ahead of the tracks has to be packed down as they climb onto it, which costs speed and grip.
	const FVector2D Ahead = Pos + FVector2D(Fwd).GetSafeNormal() * (Speed < 0 ? -2.3 : 2.3), Across = FVector2D(Right).GetSafeNormal() * TrackY;
	const float Bite = 0.5f * (F.PackAt(Ahead.X + Across.X, Ahead.Y + Across.Y) + F.PackAt(Ahead.X - Across.X, Ahead.Y - Across.Y));
	Powder = FMath::FInterpTo(Powder, 1 - Bite, Dt, 5);
	const float Mu = bWinch && WinchAnchor.Z > Z ? 1.35f : FMath::Lerp(0.74f, 0.6f, Powder);
	const float Grip = Mu * 9.81f * FMath::Max(0.2f, (float)Up.Z);
	const float Want = Throttle * MaxSpeed[Range] * (Throttle < 0 ? 0.6f : 1.f) * (1 - 0.4f * FMath::Min(1.f, Load / BladeCapacity)) * (1 - 0.22f * Powder);
	const float Gravity = -9.81f * Fwd.Z;
	const float Need = FMath::Clamp((Want - Speed) * 4, -4.f, 3.f) - Gravity;
	const float Force = FMath::Clamp(Need, -Grip, Grip);
	bSlipping = FMath::Abs(Need) > Grip;
	Speed += (Force + Gravity) * Dt;
	TrackForce = Throttle != 0 || FMath::Abs(Speed) > 0.05f ? Force : 0;
	const float SideG = -9.81f * Right.Z, SideHold = Grip * 0.9f;
	SlideRight += (FMath::Max(0.f, FMath::Abs(SideG) - SideHold) * FMath::Sign(SideG)) * Dt;
	SlideRight *= FMath::Exp(-Dt * (FMath::Abs(SideG) > SideHold ? 0.6f : 6.f));

	const float TurnMax = FMath::Lerp(0.62f, 0.4f, FMath::Min(1.f, FMath::Abs(Speed) / 6.8f));
	YawRate = FMath::FInterpTo(YawRate, Steer * TurnMax * (Speed < -0.2f ? -1 : 1), Dt, 4);
	Yaw = FRotator::NormalizeAxis(Yaw + FMath::RadiansToDegrees(YawRate) * Dt);

	FVector2D Next = Pos + FVector2D(Fwd * Speed + Right * SlideRight) * Dt;
	Next.X = FMath::Clamp(Next.X, -Snow::PlayHalf, Snow::PlayHalf);
	Next.Y = FMath::Clamp(Next.Y, -Snow::PlayHalf, Snow::PlayHalf);
	const FVector2D Heading = FVector2D(Fwd).GetSafeNormal();
	for (const float Off : { 1.6f, -1.6f })
	{
		FVector2D P = Next + Heading * Off;
		const bool bScenery = Mode->Scenery->Collide(P, 1.9f);
		if (Mode->Gear->Collide(P, 1.9f) || bScenery)
		{
			Next = P - Heading * Off;
			Speed *= FMath::Exp(-6 * Dt);
		}
	}
	const FVector2D Mid = Next + Heading * (Speed >= 0 ? 2.2f : -2.4f);
	if (const int32 N = Mode->Scenery->Fell(Mid, 2.5f, Heading * FMath::Sign(Speed)))
	{
		Speed *= FMath::Pow(0.72f, N);
		const FVector At(Mid, Z + 1.5);
		for (int32 I = 0; I < 12 * N; ++I) Spray(At + FMath::VRand() * 1.8, FMath::VRand() * 2 + FVector(0, 0, 1), 0.35f);
	}
	// The tiller trails from its hitch like a trailer, so it always travels along its own heading and lays clean ridges.
	const float Rel = FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(TillerYaw, Yaw));
	const float Follow = (Speed * FMath::Sin(Rel) + YawRate * HitchX * FMath::Cos(Rel)) / TillerArm;
	TillerYaw += FMath::RadiansToDegrees(Follow) * Dt;
	TillerYaw = Yaw - FMath::Clamp(FMath::FindDeltaAngleDegrees(TillerYaw, Yaw), -28.f, 28.f);
	if (Speed < -0.1f || TillerDrop < 0.5f) TillerYaw = Yaw - FMath::FindDeltaAngleDegrees(TillerYaw, Yaw) * FMath::Exp(-4 * Dt);   // centred when raised or reversing
	Pos = Next;
	Odo[0] += (Speed + YawRate * TrackY) * Dt;
	Odo[1] += (Speed - YawRate * TrackY) * Dt;

	// Least-squares plane under the two tracks.
	const FVector2D H2 = FVector2D(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw))), R2(-H2.Y, H2.X);
	float SumZ = 0, SA = 0, SL = 0, WA = 0, WL = 0;
	for (int32 S = -1; S <= 1; S += 2)
		for (int32 I = -2; I <= 2; ++I)
			for (int32 J = -1; J <= 1; ++J)
			{
				const float A = I * TrackHalfL / 2, L = S * TrackY + J * 0.35f;
				const FVector2D P = Pos + H2 * A + R2 * L;
				const float Hgt = F.SurfaceAt(P.X, P.Y);
				SumZ += Hgt; SA += Hgt * A; SL += Hgt * L; WA += A * A; WL += L * L;
			}
	const float Ground = SumZ / 30, GA = SA / WA, GL = SL / WL;
	const FVector N = FVector::CrossProduct(FVector(H2, GA), FVector(R2, GL)).GetSafeNormal();
	Up = FMath::VInterpTo(Up, N, Dt, 9).GetSafeNormal();
	if (Z > Ground + 0.25f)
	{
		VelZ -= 9.81f * Dt;
		Z = FMath::Max(Ground, Z + VelZ * Dt);
	}
	else
	{
		VelZ = 0;
		Z = FMath::FInterpTo(Z, Ground, Dt, 14);
	}
}

FVector AGroomer::Velocity() const
{
	const FTransform X = Frame();
	return X.GetUnitAxis(EAxis::X) * Speed + X.GetUnitAxis(EAxis::Y) * SlideRight;
}

/** Snow squeezed out from under the leading end of a track is flung aside as a grain. */
void AGroomer::FlingTrack(int32 S)
{
	const FVector2D H2 = FVector2D(Frame().GetUnitAxis(EAxis::X)).GetSafeNormal(), R2(-H2.Y, H2.X);
	const double Side = FMath::FRand() < 0.6f ? (S ? 1 : -1) : (S ? -1 : 1);
	const FVector2D P = Pos + R2 * (S ? TrackY : -TrackY) + R2 * Side * (TrackHalfW + FMath::FRandRange(0.06, 0.2)) + H2 * FMath::Sign(Speed) * FMath::FRandRange(0.8, 2.1);
	Grains.Emit(FVector(P, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + 0.1), Velocity() * 0.35 + FVector(R2 * Side * FMath::FRandRange(0.4, 1.3), FMath::FRandRange(0.6, 1.8)));
}

/** Chopped snow is flung up and forward off the drum, then falls back in front of the finisher. */
void AGroomer::FlingDrum(const FVector2D& At)
{
	const FVector Along = FRotator(0, TillerYaw, 0).Vector(), Across(-Along.Y, Along.X, 0);
	Grains.Emit(FVector(At, Mode->Terrain->Field.SurfaceAt(At.X, At.Y) + FMath::FRandRange(0.1, 0.35)),
		Velocity() + Along * FMath::FRandRange(-0.2, 1.3) + Across * FMath::FRandRange(-0.5, 0.5) + FVector(0, 0, FMath::FRandRange(0.8, 2.3)));
}

FGrainMachine AGroomer::Shape() const
{
	FGrainMachine M;
	M.Frame = Frame();
	M.Velocity = Velocity();
	M.BladeX = BladeX;
	M.BladeHalfW = BladeHalfW;
	M.BladeLift = BladeLift;
	M.BladeTilt = BladeTilt;
	M.BladeAngle = FMath::DegreesToRadians(BladeAngle);
	M.TrackY = TrackY;
	M.TrackHalfW = TrackHalfW;
	M.TrackHalfL = TrackHalfL;
	M.Tiller = TillerAt();
	M.bTilling = Tilling();
	M.bBuilding = bGuided;
	return M;
}

/** Another player's loose snow, as grains: as many as they have, where they have them, tumbling by themselves in between. */
void AGroomer::FollowSnow(float Dt)
{
	const double T0 = FPlatformTime::Seconds();
	const AGroomer* Me = Mode->Groomer;
	const FTransform X = bRiding ? Ride().Frame() : Frame();
	const bool bFar = !Me || FVector2D::Distance(FVector2D(Me->Ear()), Here()) > 140;
	const uint16 Kicked = MySled->Kicked;
	Grains.bShadow = true;
	if (bFar || SnowFor != Vehicle() || FVector::Distance(SnowFrom.GetLocation(), X.GetLocation()) > 5)
	{
		// Out of sight, or somewhere else altogether.
		Grains.Clear();
		SnowFor = Vehicle();
		SnowFrom = X;
		SeenFlung = Flung; SeenChurned = Churned; SeenKicked = Kicked;
		if (bFar || Dt <= 0) return;
	}
	auto Since = [](uint16 Now, uint16& Seen) { const int32 N = uint16(Now - Seen); Seen = Now; return FMath::Min(N, 80); };
	for (int32 N = Since(Kicked, SeenKicked); N > 0; --N) MySled->Kick(0.7f, Grains);
	MySled->Kicked = Kicked;
	const int32 ByTracks = Since(Flung, SeenFlung), ByDrum = Since(Churned, SeenChurned);
	if (!bRiding)
	{
		for (int32 N = 0; N < ByTracks; ++N) FlingTrack(FMath::RandRange(0, 1));
		const FVector2D T2 = FVector2D(FRotator(0, TillerYaw, 0).Vector()), Across(-T2.Y, T2.X);
		for (int32 N = 0; N < ByDrum; ++N) FlingDrum(TillerAt() + T2 * DrumX * Up.Z + Across * FMath::FRandRange(-TillerHalfW, TillerHalfW));
		// The cut: whatever each part of the blade is short of boils up along the edge.
		const double Turn = FMath::DegreesToRadians(BladeAngle);
		for (int32 B = 0; B < FSnowGrains::Bins; ++B)
		{
			const int32 Short = Grains.Want[B] - Grains.Ahead[B];
			if (Short <= 0 || BladeLift >= 0.8f) continue;
			const bool bHeap = Short > 25;   // just come into view, so not a cut but the whole pile at once
			for (int32 N = FMath::Min(bHeap ? 12 : 5, FMath::CeilToInt32(Short * FMath::Min(1.f, Dt * 15))); N > 0; --N)
			{
				const double L = ((B + FMath::FRand()) / FSnowGrains::Bins * 2 - 1) * BladeHalfW, F = 0.22 + FMath::Max(0.0, FMath::Abs(L) - 0.93) * 0.25 + FMath::FRandRange(0.0, bHeap ? 1.2 : 0.1);
				FVector P = X.TransformPosition(FVector(BladeX + F * FMath::Cos(Turn) - L * FMath::Sin(Turn), F * FMath::Sin(Turn) + L * FMath::Cos(Turn), BladeLift + L * BladeTilt));
				P.Z = FMath::Max(P.Z, (double)Mode->Terrain->Field.SurfaceAt(P.X, P.Y)) + 0.1 + FMath::FRandRange(0.0, bHeap ? 0.8 : 0.15);
				Grains.Emit(P, Velocity() + FVector(0, 0, FMath::FRandRange(0.0, 0.6)));
			}
		}
	}
	FGrainMachine M = bRiding ? Ride().Shape() : Shape();
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Dt / 0.02f), 1, 4);
	for (int32 I = 1; I <= Steps; ++I)
	{
		M.Frame.Blend(SnowFrom, X, float(I) / Steps);
		Grains.Step(Mode->Terrain->Field, M, Dt / Steps);
	}
	SnowFrom = X;
	SnowMs = FMath::Lerp(SnowMs, float(FPlatformTime::Seconds() - T0) * 1000, 0.05f);
}

void AGroomer::Work(float Dt)
{
	FSnowField& F = Mode->Terrain->Field;
	const FTransform X = Frame();
	const FVector Fwd = X.GetUnitAxis(EAxis::X), Right = X.GetUnitAxis(EAxis::Y);
	const FVector2D H2 = FVector2D(Fwd).GetSafeNormal(), R2(-H2.Y, H2.X);
	const float SlopeF = Fwd.Z / FMath::Max(0.2, FVector2D(Fwd).Size()), SlopeR = Right.Z / FMath::Max(0.2, FVector2D(Right).Size());

	const FVector Edge = X.TransformPosition(FVector(BladeX, 0, BladeLift));
	const float AC = FMath::Cos(FMath::DegreesToRadians(BladeAngle)), AS = FMath::Sin(FMath::DegreesToRadians(BladeAngle));
	const FVector2D BF = H2 * AC + R2 * AS, BR = R2 * AC - H2 * AS;   // the blade's own forward and right
	FSnowTool T;
	T.Fwd = H2;
	float CutNow = 0;
	const FVector Moving = Velocity();
	if (Speed > 0.05f && BladeLift < 0.8f)
	{
		T.Fwd = BF;
		T.Center = FVector2D(Edge);
		T.HalfWidth = BladeHalfW;
		T.HalfLength = 0.4f;
		T.Z = Edge.Z;
		T.SlopeFwd = SlopeF * AC + SlopeR * AS;
		T.SlopeRight = SlopeR * AC - SlopeF * AS + BladeTilt;
		F.Shave(T, [&](const FVector2D& At, float L, float V)
		{
			// Cut snow boils up from the edge, just ahead of the moldboard.
			CutNow += V;
			const FVector2D P = FVector2D(Edge) + BR * L + BF * (0.22 + FMath::Max(0.f, FMath::Abs(L) - 0.93f) * 0.25f);
			Grains.Cut(L, BladeHalfW, V, FVector(P, T.Z + T.SlopeRight * L + 0.1), Moving);
		},
		[&](const FVector2D& At)
		{
			float H = -MAX_flt;
			return Mode->Park->GuideAt(At, H) ? H : -MAX_flt;
		});
	}

	T = FSnowTool();
	T.Fwd = H2;
	T.HalfWidth = TrackHalfW;
	T.HalfLength = TrackHalfL;
	if (FMath::Abs(Speed) > 0.02f || FMath::Abs(YawRate) > 0.02f)
		for (int32 S = 0; S < 2; ++S)
		{
			T.Center = Pos + R2 * (S ? TrackY : -TrackY);
			F.PressTrack(T, Odo[S], (FMath::Abs(Speed + (S ? -1 : 1) * YawRate * TrackY) + FMath::Abs(YawRate) * TrackHalfL * 0.5f) * Dt, &Thrown[S]);
			for (; Thrown[S] >= FSnowGrains::Volume; Thrown[S] -= FSnowGrains::Volume, ++Flung) FlingTrack(S);
		}

	const bool bTilling = Tilling();
	if (bTilling)
	{
		T.Center = TillerAt();
		T.Fwd = FVector2D(FMath::Cos(FMath::DegreesToRadians(TillerYaw)), FMath::Sin(FMath::DegreesToRadians(TillerYaw)));
		T.HalfWidth = TillerHalfW;
		{
			// Held level with the machine, turned to its own heading.
			const double Turn = FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(Yaw, TillerYaw));
			T.SlopeFwd = SlopeF * FMath::Cos(Turn) + SlopeR * FMath::Sin(Turn);
			T.SlopeRight = SlopeR * FMath::Cos(Turn) - SlopeF * FMath::Sin(Turn);
		}
		T.HalfLength = 0.45f;
		F.Till(T);

		FSnowTool D = T;
		D.Center += T.Fwd * DrumX * Up.Z;
		D.HalfLength = 0.22f;
		F.Mill(D, [&](const FVector2D& At, float V)
		{
			MillVol += V;
			for (Milled += V; Milled >= FSnowGrains::Volume; Milled -= FSnowGrains::Volume, ++Churned) FlingDrum(At);
		});
	}

	Grains.Step(F, Shape(), Dt);
	Load = FMath::FInterpTo(Load, Grains.BladeLoad(), Dt, 6);

	// Snow dust: from the blade when it is moving snow, from the tiller when it is spinning.
	PuffDebt += Dt * ((bTilling ? 22.f : 0.f) + FMath::Min(18.f, CutNow / FMath::Max(Dt, 0.001f) * 8));
	while (PuffDebt > 1)
	{
		PuffDebt -= 1;
		const bool bRear = bTilling && FMath::FRand() < 0.45f;
		const FVector L = bRear ? FVector(HitchX - TillerArm + DrumX, FMath::FRandRange(-2.6, 2.6), 0.4) : FVector(BladeX + 0.4, FMath::FRandRange(-2.8, 2.8), BladeLift + 0.3);
		Spray(X.TransformPosition(L), Fwd * Speed * (bRear ? -0.1 : 0.8) + Right * FMath::Sign(L.Y) * 0.6 + FVector(0, 0, bRear ? 1.5 : 1.4), bRear ? 0.2f : 0.22f);
	}
	CutVol += CutNow;
}

void AGroomer::Spray(const FVector& At, const FVector& Vel, float Size)
{
	Puff[PuffCursor] = { At, Vel + FMath::VRand() * 0.5, 0, FMath::FRandRange(0.5f, 1.1f), Size * FMath::FRandRange(0.6f, 1.3f) };
	PuffCursor = (PuffCursor + 1) % Puff.Num();
}

void AGroomer::Listen(float Dt)
{
	const float T = FMath::Max(Dt, 0.001f);
	EngineDsp::FInputs& H = Heard;
	H.Clunks = Mode->Gear->Clunks;
	H.Near = 1;
	H.Flow = H.Pressure = H.Relief = H.Skis = H.Wind = H.Cut = H.Push = H.Drum = H.DrumLoad = 0;
	if (bPaused || bMenu)
	{
		// Everything settles to idle behind a menu.
		H.Rpm = H.Load = H.Speed = H.TrackL = H.TrackR = H.Drive = 0;
	}
	else if (bWalking)
	{
		// The machine stands ticking over where it was left, fainter with every step away from it.
		const AWalker& Me = *MyFeet;
		const bool bCat = LeftRunning == EVehicle::Groomer, bSled = LeftRunning == EVehicle::Snowmobile;
		H.Machine = bCat ? 0 : bSled ? 1 : 2;
		H.Rpm = H.Load = H.Speed = H.TrackL = H.TrackR = H.Drive = 0;
		const float Off = bCat || bSled ? FVector2D::Distance(Me.Pos, bCat ? Pos : MySled->Pos) : 1000;
		H.Near = FMath::Square(FMath::Clamp(1 - Off / 90, 0.f, 1.f)) * 0.75f / (1 + Off / 9);
		H.Steps = Me.Steps;
		H.StepHard = Me.Firmness;
	}
	else if (bRiding)
	{
		ASnowmobile& R = Ride();
		const float Gas = FMath::Max(0.f, SledThrottle), Pace = R.Speed() / 28, Gain = (R.Speed() - WasSled) / T;
		WasSled = R.Speed();
		H.Machine = bSkiing || bSkating ? 2 : 1;
		H.Speed = R.bAir ? 0 : R.Speed();
		// How hard the two-stroke is held down: getting the sled moving, the climb, and bottomless snow.
		const float Climb = R.Frame().GetUnitAxis(EAxis::X).Z, Loose = 1 - Mode->Terrain->Field.PackAt(R.Pos.X, R.Pos.Y);
		const float Work = R.bAir ? 0.1f : FMath::Clamp(0.30f + 0.055f * FMath::Max(0.f, Gain) + 1.3f * FMath::Max(0.f, Climb) + 0.28f * Loose + 0.25f * Pace, 0.f, 1.f);
		H.Load = Gas * Work;
		// The belt drive finds the power band at once and holds it; heavy going drags it down, air lets it run away.
		H.Rpm = Gas > 0 ? FMath::Clamp((0.50f + 0.50f * Pace) * (0.4f + 0.6f * Gas) - 0.16f * FMath::Max(0.f, Work - 0.5f) + (R.bAir ? 0.35f : 0.f), 0.f, 1.f) : 0.5f * Pace;
		if (bSkating)
		{
			H.Wind = FMath::Square(R.Speed() / 30) * 0.7f;
			H.Skis = MySkates->Scrape();
		}
		if (bSkiing)
		{
			if (bPartner)
			{
				H.Steps = MyHorse->Steps;
				H.StepHard = MyHorse->Firmness;
			}
			H.Wind = FMath::Square(R.Speed() / 30) * 0.7f;
			H.Skis = R.bAir ? 0 : FMath::Min(1.2f, 0.7f * MySkis->PolePush() + R.Speed() * (0.03f + 0.05f * FMath::Abs(SledSteer) + (SledThrottle < 0 ? 0.08f : 0.f)));
		}
	}
	else
	{
		// Kilowatts, from what is physically being moved. The cat weighs nine tonnes and has about 300 kW to spend.
		const bool bDrum = bTiller && TillerDrop > 0.05f;
		const float V = FMath::Abs(Speed), Cut = CutVol / T, Mill = MillVol / T;
		const float Tracks = 9 * FMath::Max(0.f, TrackForce * Speed) + V * (4 + 9 * Powder) + 14 * FMath::Abs(YawRate) * (1 + Powder);
		const float BladeKw = 9 * Cut + 2.2f * Load * V;   // the same snow is cut many times over, so the volumes are gross
		const float TillerKw = bDrum ? 22 * DrumRate / 15 + 45 * Mill : 0;
		// Hydraulics: every function that is moving takes oil.
		const float Rate[4] = { (BladeLift - WasLift) / T, (BladeAngle - WasAngle) / T / 32, (BladeTilt - WasTilt) / T / 0.28f, -(TillerDrop - WasTiller) / T / 1.4f };
		WasLift = BladeLift; WasAngle = BladeAngle; WasTilt = BladeTilt; WasTiller = TillerDrop;
		float Raise = 0, Lower = 0;
		for (int32 I = 0; I < 4; ++I)
		{
			const bool bNow = FMath::Abs(Rate[I]) > (bMoving[I] ? 0.02f : 0.05f);
			MoveFor[I] = bNow ? MoveFor[I] + Dt : 0;
			StillFor[I] = bNow ? 0 : StillFor[I] + Dt;
			// A guided blade is always trembling a little; only real movements knock the valve.
			if (!bMoving[I] && MoveFor[I] > 0.06f) { bMoving[I] = true; ++H.Valves; }
			if (bMoving[I] && StillFor[I] > 0.12f) { bMoving[I] = false; ++H.Valves; }
			if (!bMoving[I]) continue;
			const float A = FMath::Min(1.f, FMath::Abs(Rate[I]) / (I == 0 ? 0.7f : 1.f) + 0.25f);
			// Lifting and swinging need pressure; only lowering lets the weight do it.
			((I == 0 || I == 3) && Rate[I] < 0 ? Lower : Raise) += A;
		}
		Raise = FMath::Min(1.f, Raise);
		Lower = FMath::Min(1.f, Lower);
		H.Flow = Raise > 0 ? Raise : -Lower;
		H.Pressure = FMath::Clamp(0.3f + 0.7f * Load / BladeCapacity, 0.f, 1.f) * Raise;   // a full blade is heavy to move
		H.Relief = bEndStop ? 1 : 0;
		const float Oil = 26 * Raise * (0.5f + H.Pressure) + 34 * H.Relief + 3 * Lower, Winch = bWinch && V > 0.1f && Throttle != 0 ? 24 : 0;

		KwParts[0] = Tracks; KwParts[1] = BladeKw; KwParts[2] = TillerKw; KwParts[3] = Oil + Winch;
		EngineKw = FMath::FInterpTo(EngineKw, Tracks + BladeKw + TillerKw + Oil + Winch, Dt, 7);
		H.Load = FMath::Clamp(EngineKw / 300, 0.f, 1.15f);
		// The governor asks for a speed to suit the job; the job drags it down again.
		float Ask = 0;
		if (Throttle != 0 || V > 0.4f) Ask = 0.46f + 0.10f * Range;
		else if (FMath::Abs(Steer) > 0) Ask = 0.34f;
		if (bDrum) Ask = FMath::Max(Ask, 0.60f);
		if (Raise > 0 || bEndStop) Ask = FMath::Max(Ask, 0.20f);
		H.Rpm = Ask * (1 - 0.34f * H.Load) - (bEndStop ? 0.05f : 0.f);

		H.Machine = 0;
		H.Speed = Speed;
		H.Hard = 1 - FMath::Clamp(Powder, 0.f, 1.f);
		H.TrackL = Speed + YawRate * TrackY;
		H.TrackR = Speed - YawRate * TrackY;
		H.Drive = FMath::Clamp(Tracks / 120 + (bSlipping ? 0.3f : 0.f), 0.f, 1.f);
		H.Drum = bDrum ? DrumRate / 15 : 0;
		H.DrumLoad = FMath::Clamp(Mill / 2.4f, 0.f, 1.f);
		H.Cut = Cut;
		H.Push = FMath::Clamp(Load / BladeCapacity, 0.f, 1.f) * FMath::Min(1.f, V / 1.5f);
	}
	if (bFly)
	{
		const float Off = FVector::Distance(FlyShown, Here3());
		H.Near *= FMath::Square(FMath::Clamp(1 - Off / 180, 0.f, 1.f)) / (1 + Off / 18);
	}
	CutVol = MillVol = 0;
	Synth->Send(H);

	static FString TapeName;
	static const bool bTape = FParse::Value(FCommandLine::Get(), TEXT("SoundTape="), TapeName);
	if (bTape)
	{
		// One line per frame, for Tools/sounds.sh to play back through the same mixer.
		static FString Tape;
		Tape += FString::Printf(TEXT("%.5f %d %.4f %.4f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %d %d %.3f\n"), Dt, H.Machine, H.Rpm, H.Load, H.Speed, H.TrackL, H.TrackR, H.Drive, H.Flow, H.Pressure, H.Relief, H.Drum, H.DrumLoad, H.Cut, H.Push, H.Skis, H.Wind, H.Blow, H.Valves, H.Clunks, H.Hard);
		static int32 Lines = 0;
		if (++Lines % 30 == 0) FFileHelper::SaveStringToFile(Tape, *(FPaths::ProjectSavedDir() / TEXT("Sounds") / TapeName + TEXT(".txt")));
	}
}

void AGroomer::Pose(float Dt)
{
	const FTransform X = Frame();
	SetActorLocationAndRotation(X.GetLocation() * 100.0, X.GetRotation());
	TillerDrop = FMath::FInterpConstantTo(TillerDrop, bTiller ? 1 : 0, Dt, 1.4f);
	const float Swing = FMath::FindDeltaAngleDegrees(Yaw, TillerYaw);
	Tiller->SetRelativeLocationAndRotation((FVector(HitchX, 0, FMath::Lerp(0.75f, 0.f, TillerDrop)) - FRotator(0, Swing, 0).Vector() * TillerArm) * 100, FRotator(FMath::Lerp(-14.f, 0.f, TillerDrop), Swing, 0));
	DrumRate = FMath::FInterpTo(DrumRate, bTiller ? 15.f : 0.f, Dt, 2.5f);
	DrumAngle = FMath::Fmod(DrumAngle + DrumRate * Dt, 2 * PI);
	Drum->SetRelativeRotation(FQuat(FVector::YAxisVector, DrumAngle));
	Blade->SetRelativeLocationAndRotation(FVector(BladeX, 0, BladeLift) * 100, FRotator(0, BladeAngle, -FMath::RadiansToDegrees(FMath::Atan(BladeTilt))));
	Arms->SetRelativeLocation(FVector(BladeX, 0, BladeLift) * 100);
	DrawSkin();
	int32 Shown = 0;
	for (FTransform& T : GrainXf) T.SetScale3D(FVector(0.001));
	for (int32 I = 0; I < Grains.Num(); ++I)
	{
		const int32 S = Grains.Slot[I];
		if (S >= GrainXf.Num() || Grains.Buried(I) > 0.07f) continue;
		GrainXf[S] = FTransform(FQuat(Grains.Rot[I]), FVector(Grains.Pos[I]) * 100, FVector(Grains.Size[I]));
		Shown = FMath::Max(Shown, S + 1);
	}
	const int32 Touched = FMath::Max(Shown, GrainsShown);
	if (Touched) GrainMesh->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(GrainXf.GetData(), Touched), true, true, true);
	GrainsShown = Shown;

	const float Arc = PI * WheelR, Run = RunHalf * 2, Loop = 2 * (Arc + Run);
	for (int32 S = 0; S < 2; ++S)
		for (int32 I = 0; I < CleatsPerSide; ++I)
		{
			float D = FMath::Fmod(Odo[S] + I * Loop / CleatsPerSide, Loop);
			if (D < 0) D += Loop;
			// Bottom run, up round the rear wheel, back along the top, down the front.
			float PX, PZ, Tilt = 0;
			if (D < Run) { PX = RunHalf - D; PZ = 0; }
			else if (D < Run + Arc) { Tilt = (D - Run) / WheelR; PX = -RunHalf - FMath::Sin(Tilt) * WheelR; PZ = WheelR * (1 - FMath::Cos(Tilt)); }
			else if (D < 2 * Run + Arc) { PX = -RunHalf + D - Run - Arc; PZ = 2 * WheelR; Tilt = PI; }
			else { Tilt = PI + (D - 2 * Run - Arc) / WheelR; PX = RunHalf - FMath::Sin(Tilt) * WheelR; PZ = WheelR * (1 - FMath::Cos(Tilt)); }
			CleatXf[S * CleatsPerSide + I] = FTransform(FRotator(FMath::RadiansToDegrees(Tilt), 0, 0), FVector(PX, S ? TrackY : -TrackY, PZ + 0.02) * 100);
		}
	Cleats->BatchUpdateInstancesTransforms(0, CleatXf, false, true, true);

	for (int32 I = 0; I < Puff.Num(); ++I)
	{
		FPuff& P = Puff[I];
		P.Age += Dt;
		P.V *= FMath::Exp(-1.8f * Dt);
		P.V.Z -= 1.6f * Dt;
		P.P += P.V * Dt;
		const float A = P.Life > 0 ? P.Age / P.Life : 1;
		PuffXf[I] = FTransform(FRotator(I * 37, I * 71, I * 13), P.P * 100, FVector(A < 1 ? FMath::Max(0.001f, P.Size * FMath::Sin(PI * FMath::Sqrt(A))) : 0.001f));
	}
	Puffs->BatchUpdateInstancesTransforms(0, PuffXf, true, true, true);

	for (USpotLightComponent* L : Lamps) L->SetVisibility(bLights);
	MySled->Pose(Dt, Vehicle() == EVehicle::Snowmobile, bLights);
	MyHorse->Pose(Dt, bSkiing && bPartner, bLights);
	MyFeet->bHidden = CamMode == 1 && !bFly;
	MyFeet->Pose(Dt, bWalking, bLights);
	MySkates->bHidden = MyFeet->bHidden;
	MySkates->Pose(Dt, bSkating, bLights);
	MySkis->bTowed = bRope || Tied.IsValid();
	MySkis->TowAt = (Tied.IsValid() ? *Tied->MySled : Puller()).Hitch();
	MySkis->Pose(Dt, (bRiding && bSkiing) || bPartner, bLights);
	DrawRope();
	Cable->SetVisibility(bWinch);
	if (bWinch)
	{
		const FVector A = X.TransformPosition(FVector(-0.6, 0, 2.15)) * 100, B = WinchAnchor * 100;
		Cable->SetWorldLocationAndRotation(A, (B - A).Rotation());
		Cable->SetWorldScale3D(FVector(FMath::Max(0.01, (B - A).Size() / 100), 1, 1));
	}
}

void AGroomer::DrawSkin()
{
	constexpr int32 N = FSnowGrains::SkinN;
	const bool bShow = Grains.Num() > 20;
	SkinMesh->SetVisibility(bShow);
	if (!bShow)
	{
		Grains.SkinH.Reset();
		return;
	}
	Grains.BuildSkin();
	static TArray<FVector> V, Nr;
	static TArray<FVector2D> UV;
	static TArray<FColor> Col;
	static TArray<FProcMeshTangent> Tan;
	V.SetNumUninitialized(N * N);
	Nr.SetNumUninitialized(N * N);
	UV.Init(FVector2D::ZeroVector, N * N);
	Col.Init(FColor(0, 0, 0, 255), N * N);
	Tan.SetNum(N * N);
	const TArray<float>& H = Grains.SkinH;
	ParallelFor(N, [&](int32 J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const int32 K = J * N + I, L = J * N + FMath::Max(I - 1, 0), R = J * N + FMath::Min(I + 1, N - 1), D = FMath::Max(J - 1, 0) * N + I, U = FMath::Min(J + 1, N - 1) * N + I;
			V[K] = FVector(I * FSnowGrains::SkinCell, J * FSnowGrains::SkinCell, H[K] - Z) * 100;
			Nr[K] = FVector(H[L] - H[R], H[D] - H[U], 2 * FSnowGrains::SkinCell).GetSafeNormal();
		}
	});
	SkinMesh->SetWorldLocation(FVector(Grains.SkinMin.X * FSnowGrains::SkinCell, Grains.SkinMin.Y * FSnowGrains::SkinCell, Z) * 100);
	if (SkinMesh->GetNumSections())
	{
		SkinMesh->UpdateMeshSection(0, V, Nr, UV, Col, Tan);
		return;
	}
	TArray<int32> Tri;
	for (int32 J = 0; J < N - 1; ++J)
		for (int32 I = 0; I < N - 1; ++I)
		{
			const int32 A = J * N + I;
			Tri.Append({ A, A + N, A + 1, A + 1, A + N, A + N + 1 });
		}
	SkinMesh->CreateMeshSection(0, V, Tri, Nr, UV, Col, Tan, false);
	SkinMesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Snow.M_Snow")));
}

void AGroomer::MoveCamera(float Dt)
{
	const float Rush = bRiding ? FMath::Clamp(Ride().Speed() / 28, 0.f, 1.f) : 0;
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, 72 + 20 * Rush, Dt, 4));
	if (bMenu)
	{
		CamYaw += Dt * 2.5f;
		CamPitch = -9;
		CamDist = 15;
	}
	if (bFly)
	{
		FlyShown = FMath::VInterpTo(FlyShown, FlyPos, Dt, 7);
		FlyShown.Z = FMath::Max(FlyShown.Z, Mode->Terrain->Field.SurfaceAt(FlyShown.X, FlyShown.Y) + 1.5);
		if (ViewParams) UKismetMaterialLibrary::SetVectorParameterValue(this, ViewParams, "Cat", FLinearColor((FlyShown + FVector(0, 0, 5)) * 100));   // nothing to clear the view to
		Camera->SetWorldLocationAndRotation(FlyShown * 100, FRotator(CamPitch, CamFollow + CamYaw, 0));
		return;
	}
	const FTransform X = bRiding ? Ride().Frame() : Frame();
	// Trees between the camera and this point dissolve.
	if (ViewParams) UKismetMaterialLibrary::SetVectorParameterValue(this, ViewParams, "Cat", FLinearColor((X.GetLocation() + FVector(0, 0, bRiding ? 0.8 : 1.5)) * 100));
	if (CamMode == 1)
	{
		// Operator's seat
		if (bWalking)
		{
			// Their own eyes, which turn with the view rather than the body.
			CamFollow += SledSteer * 60 * Dt;
			CamSmooth = FMath::VInterpTo(CamSmooth, X.GetLocation() * 100, Dt, 30);
			Camera->SetWorldLocationAndRotation(CamSmooth + FVector(0, 0, 162), FRotator(FMath::Clamp(CamPitch + 12, -80.f, 60.f), CamFollow + CamYaw, 0));
			return;
		}
		Camera->SetWorldLocation(X.TransformPosition(bRiding ? FVector(0.35, 0, bSkiing || bSkating ? 1.68 : 1.5) : FVector(2.15, 0.0, 2.25)) * 100);
		Camera->SetWorldRotation((X.GetRotation() * FRotator(FMath::Clamp(CamPitch + 4, -50.f, 25.f), CamYaw, 0).Quaternion()).Rotator());
		return;
	}
	// On foot the view leads and the body follows; walking sideways swings it gently round.
	if (bWalking) CamFollow += SledSteer * 60 * Dt;
	else CamFollow += FMath::FindDeltaAngleDegrees(CamFollow, (bSkating && (Ride().bAir || MySkates->Fallen())) || (bRiding && bSkiing && (Ride().bAir || MySkis->Fallen())) ? CamFollow : HereYaw()) * (1 - FMath::Exp(-Dt * (bRiding ? 4.f : 2.2f)));
	CamSmooth = FMath::VInterpTo(CamSmooth, X.GetLocation() * 100, Dt, bRiding ? 22 : 12);
	const bool bTop = CamMode == 2;
	const FRotator R(bTop ? -72 : CamPitch, CamFollow + CamYaw, 0);
	const FVector Focus = CamSmooth + FVector(0, 0, bRiding ? 130 : 210);
	FVector P = Focus - R.Vector() * CamDist * (bTop ? 3.2 : 1) * (bWalking ? 0.38 : bRiding ? 0.5 : 1) * 100;
	if (bWalking && !bTop)
	{
		// The parked machine is in the way of the view as well: come in close rather than look through it.
		const FTransform Cat = Frame();
		const FBox Hull(FVector(-4.6, -2.7, -0.5), FVector(4.1, 2.7, 3.3));
		for (int32 I = 1; I <= 24; ++I)
			if (Hull.IsInsideOrOn(Cat.InverseTransformPosition(FMath::Lerp(Focus, P, I / 24.f) / 100)))
			{
				P = FMath::Lerp(Focus, P, FMath::Max(0.12f, (I - 1.5f) / 24));
				break;
			}
	}
	const double Floor = (Mode->Terrain->Field.SurfaceAt(P.X / 100, P.Y / 100) + 0.9) * 100;
	P.Z = FMath::Max(P.Z, Floor);
	FRotator Aim = (Focus - P).Rotation();
	if (LandBlend > 0)
	{
		LandBlend = FMath::Max(0.f, LandBlend - Dt / 0.6f);
		const float A = FMath::SmoothStep(0.f, 1.f, LandBlend);
		P = FMath::Lerp(P, FlyShown * 100, A);
		P.Z = FMath::Max(P.Z, (Mode->Terrain->Field.SurfaceAt(P.X / 100, P.Y / 100) + 0.9) * 100);
	}
	Camera->SetWorldLocationAndRotation(P, Aim);
}

void AGroomer::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!Mode)
	{
		// The player at this machine is set up along with the mountain; the others as soon as there is one to stand on.
		ASnowGameState* State = GetWorld()->GetGameState<ASnowGameState>();
		if (State && State->Groomer && State->Groomer != this) Init(State, false);
		return;
	}
	Dt = FMath::Min(Dt, 0.1f);
	if (!bLocal)
	{
		Follow(Dt);
		if (bPosed) FollowSnow(Dt);
		Overhear(Dt);
		Pose(Dt);
		return;
	}
	ToastAge += Dt;
	if (static const bool bFlow = FParse::Param(FCommandLine::Get(), TEXT("FlowTest")); bFlow && (DemoTime += Dt) > 1.5f)
	{
		// Title screen: make a new mountain, then go back to the first. Runs across three level loads.
		static int32 Step = 0;
		static FString First;
		static float FirstH = 0;
		const float H = Mode->Terrain->Field.CoarseHeight(500, 500);
		UE_LOG(LogTemp, Display, TEXT("FLOW %d: site %s seed %d height %.2f snow pages %d"), Step, *Mode->Site, Mode->Seed, H, Mode->Terrain->Field.NumPages());
		DemoTime = -1e9f;
		if (Step == 0) { First = Mode->Site; FirstH = H; bMenu = true; bFlowClick = true; }
		if (Step == 1) Mode->OpenSite(First);
		if (Step == 2) { UE_LOG(LogTemp, Display, TEXT("FLOW back on the first mountain: %s"), FMath::IsNearlyEqual(H, FirstH, 0.001f) ? TEXT("OK") : TEXT("FAILED")); FPlatformMisc::RequestExit(false); }
		++Step;
	}
	else if (bFlowClick && DemoTime < -1e8f && ++FlowWait > 20) { bFlowClick = false; UE_LOG(LogTemp, Display, TEXT("FLOW New mountain button: %s"), ClickHudButton(TEXT("NewSite")) ? TEXT("ok") : TEXT("MISSED")); return; }
	if (Mode->bTest) InputTest(Dt);
	if (!Mode) return;
	if (Mode->bDemo) Demo(Dt);
	else ReadInput(Dt);
	if (!Mode) return;
	Mode->Park->Viewer = Eye();
	if (!bPaused)
	{
		if (bAutoSteer) FollowLine();
		if (bRiding)
		{
			ASnowmobile& Sled = Ride();
			MyFeet->LookYaw = CamFollow + CamYaw;
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Max(Sled.Speed() * Dt / 0.25f, Dt / 0.012f)), 1, 10);
			if (bPartner) DriveTow(Dt);
			else if (bSkiing && Tied.IsValid()) HangOn(Dt);
			else for (int32 I = 0; I < Steps; ++I) Sled.Drive(Dt / Steps, SledThrottle, SledSteer, Grains, [this](const FVector& At, const FVector& V, float Size) { Spray(At, V, Size); });
			if (Vehicle() == EVehicle::Snowmobile) FeelPull(Dt);
			if (!bWalking) KeepOff(Sled);
			if (Sled.Jumps != JumpsSeen)
			{
				JumpsSeen = Sled.Jumps;
				Say(FString::Printf(TEXT("Jump! %.0f m, %.1f s in the air%s"), Sled.JumpLength, Sled.JumpTime, Sled.JumpLength >= Sled.BestJump ? TEXT(" - best yet") : TEXT("")));
				if (bSkiing && MySkis->HalfTurns > 0) Say(FString::Printf(TEXT("%d! %.0f m, %.1f s"), MySkis->HalfTurns * 180, Sled.JumpLength, Sled.JumpTime));
				if (bSkating && MySkates->HalfTurns > 0) Say(FString::Printf(TEXT("%d on the ice!"), MySkates->HalfTurns * 180));
			}
			if (Sled.Crashes != CrashesSeen)
			{
				CrashesSeen = Sled.Crashes;
				if (!bPartner && !Tied.IsValid()) Say(TEXT("Ouch!"));   // otherwise the rope has had its say
			}
			SledTop = FMath::Max(SledTop, Sled.Speed());
		}
		else if (ASnowmobile& Sled = *MySled; Sled.bOut && Sled.bAir == false)
		{
			// The groomer shoves a parked sled out of its way.
			if (const double D = FVector2D::Distance(Sled.Pos, Pos); D < 3.2 && D > 0.01) Sled.Pos = Pos + (Sled.Pos - Pos) / D * 3.2;
		}
		// Implements need sub-cell steps, whatever the frame rate.
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Max(FMath::Abs(Speed) * Dt / 0.1f, Dt / 0.012f)), 1, 8);
		for (int32 I = 0; I < (bRiding ? 0 : Steps); ++I)
		{
			Drive(Dt / Steps);
			GuideBlade(Dt / Steps);
			Mode->Gear->Tow(TillerAt() - FVector2D(FMath::Cos(FMath::DegreesToRadians(TillerYaw)), FMath::Sin(FMath::DegreesToRadians(TillerYaw))) * 1.1, TillerYaw);
			Work(Dt / Steps);
		}
		for (ClearWait += Dt; Clearing.Num() && ClearWait > 0.04f; ClearWait -= 0.04f)
		{
			// A few metres at a time, so the forest goes down like a row of dominoes.
			const FVector2D At = Clearing.Pop(), Next = Clearing.Num() ? Clearing.Last() : At + FVector2D(1, 0);
			Felled += Mode->Scenery->Fell(At, ClearHalf, (Next - At).GetSafeNormal());
			if (!Clearing.Num()) Say(FString::Printf(TEXT("%d trees cleared"), Felled));
		}
		if (!Clearing.Num()) ClearWait = 0;
		if (DropLeft > 0)
		{
			const float Now = FMath::Min(DropLeft, 12 * Dt);
			DropLeft -= Now;
			for (int32 I = 0; I < 6; ++I) Mode->Terrain->Field.Deposit(DropAt + FVector2D(FMath::VRand()) * 1.8, Now / 6);
			for (int32 I = 0; I < 3; ++I) Spray(FVector(DropAt + FVector2D(FMath::VRand()) * 1.5, Mode->Terrain->Field.SurfaceAt(DropAt.X, DropAt.Y) + FMath::FRandRange(0.5, 3.0)), FVector(0, 0, -3), 0.4f);
			if (DropLeft <= 0) Mode->Terrain->Field.Relax(DropAt, 5);
		}
		Mode->Terrain->Field.Relax(Pos, 7);
		Mode->Trails->Extend(bDrawingTrail ? Mode->Trails->Trails.Last().Path.Last() : Here());
	}
	KeepClear();
	SendPose(Dt);
	Mode->Gear->bPaused = Mode->Rink->bPaused = Mode->Lifts->bPaused = bPaused && !Mode->Networked();
	float Blow = 0;
	for (const FSnowCannon& C : Mode->Gear->Cannons) if (C.bOn) Blow = FMath::Max(Blow, 1 / (1 + FMath::Square((float)FVector2D::Distance(C.Pos, Here()) / 22)));
	Heard.Blow = Blow;
	Listen(Dt);
	Pose(bPaused ? 0 : Dt);
	MoveCamera(Dt);
}

void AGroomer::InputTest(float Dt)
{
	if (FParse::Param(FCommandLine::Get(), TEXT("Rink"))) return RinkTest(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Lifts"))) return LiftTest(Dt);
	// Presses real keys through the player controller, then checks what the game did with them.
	APlayerController* PC = CastChecked<APlayerController>(GetController());
	auto Press = [&](FKey K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	auto Check = [](const TCHAR* What, bool bOk) { UE_LOG(LogTemp, Display, TEXT("TEST %s: %s"), What, bOk ? TEXT("OK") : TEXT("FAILED")); };
	DemoTime += Dt;
	auto Once = [&](int32 Step, float At) { return DemoShot == Step && DemoTime >= At && ++DemoShot; };
	if (Once(0, 0.5f)) for (FKey K : { EKeys::W, EKeys::V, EKeys::T, EKeys::Z }) Press(K, true);
	if (DemoShot == 1 && !Mode->Trails->Active()) Mode->Trails->Toggle(Here());   // a trail recorded by driving it
	if (Once(1, 0.7f)) for (FKey K : { EKeys::T, EKeys::Z }) Press(K, false);
	if (Once(2, 1.6f))
	{
		Press(EKeys::V, false);
		Press(EKeys::X, true);   // level: cuts powder down to the packed tracks
	}
	if (Once(3, 10))
	{
		Check(TEXT("W drives forward"), Speed > 2);
		Check(TEXT("Z steps up to range 3"), Range == 3);
		Check(TEXT("V lowers blade"), BladeLift < 0.3f);
		Check(TEXT("T drops tiller"), bTiller);
		{
			const FVector2D At = TillerAt() + FVector2D(FMath::Cos(FMath::DegreesToRadians(TillerYaw)), FMath::Sin(FMath::DegreesToRadians(TillerYaw))) * DrumX;
			int32 Near = 0;
			for (const FVector3f& P : Grains.Pos) Near += FVector2D::Distance(FVector2D(P.X, P.Y), At) < 2.7 && P.Z > Z + 0.1f;
			Check(TEXT("the spinning drum throws up snow"), DrumRate > 10 && Near > 15);
		}
		Check(TEXT("snow is groomed behind the cat"), Mode->Terrain->Field.GroomAt(Pos.X, Pos.Y - 8) > 0.5f);
		Mode->Trails->Toggle(Here());
		Press(EKeys::A, true);
	}
	if (DemoShot == 4 && !bTiltTested)
	{
		bTiltTested = true;
		Press(EKeys::E, true);
		Press(EKeys::LeftShift, true);
	}
	if (DemoShot == 4 && !bLooking && DemoTime < 10.5f)
	{
		const float Y0 = CamYaw;
		const FVector2D C(500, 500);
		for (int32 I = 0; I < 60; ++I) Look(true, C);
		Check(TEXT("holding the mouse still does not turn the camera"), CamYaw == Y0);
		Look(true, C + FVector2D(100, 0));
		Check(TEXT("dragging turns it by the distance dragged"), FMath::IsNearlyEqual(CamYaw, Y0 + 20, 0.01f));
		Look(false, C);
		Look(false, C + FVector2D(300, 0));
		Check(TEXT("moving after release does nothing"), FMath::IsNearlyEqual(CamYaw, Y0 + 20, 0.01f));
		DemoTime = 10.5f;
	}
	if (Once(4, 11))
	{
		Check(TEXT("a driven trail opens"), Mode->Trails->Trails.Num() == 1 && Mode->Trails->Trails[0].bOpen);
		Check(TEXT("A steers left"), YawRate < -0.1f);
		Check(TEXT("E drops the right end of the blade"), BladeTilt < -0.02f && Blade->GetComponentTransform().TransformPosition(FVector(0, 200, 0)).Z < Blade->GetComponentTransform().TransformPosition(FVector(0, -200, 0)).Z + GetActorRightVector().Z * 400);
		Check(TEXT("rolling leaves the angle alone"), BladeAngle == 0);
		Press(EKeys::LeftShift, false);
		Press(EKeys::A, false);
		const FVector2D P = Pos;
		Check(TEXT("blade breaks snow into grains"), Grains.Num() > 200 && Load > 0.3f);
		{
			const FSnowField& Fd = Mode->Terrain->Field;
			Check(TEXT("grains conserve snow"), FMath::Abs(Fd.TotalSnowVolume() + Fd.Compacted() + Grains.LooseVolume() + Thrown[0] + Thrown[1] + Milled) < 0.05);
		}
		Mode->Park->Preview.Origin = Pos + FVector2D(0, 30);
		Mode->Park->Place();
		Mode->Park->PlantStake(FVector(Pos, Z));
		Mode->Park->PlantStake(FVector(Pos + FVector2D(0, 20), Z + 3));
		Mode->Gear->AddCannon(Pos + FVector2D(20, 0), 30);
		Mode->Gear->AddLamp(Pos + FVector2D(25, 0), 180);
		Mode->Gear->AddLamp(Pos + FVector2D(30, 0), 180);
		Check(TEXT("save"), Mode->Save());
		while (Mode->Gear->RemoveNearest(Pos, 1000)) {}
		Mode->Park->RemoveStake(0, 1);
		Mode->Park->RemoveStake(0, 0);
		while (Mode->Park->RemoveNearest(Pos + FVector2D(0, 30))) {}
		Check(TEXT("saving settles the loose snow"), Grains.Num() == 0);
		const double V = Mode->Terrain->Field.TotalSnowVolume();
		Reset();
		Mode->Terrain->Field.Deposit(Pos, 5);
		Mode->Trails->Trails.Reset();
		Check(TEXT("load restores cat, snow and trails"), Mode->Load() && FVector2D::Distance(P, Pos) < 0.01 && FMath::IsNearlyEqual(V, Mode->Terrain->Field.TotalSnowVolume(), 0.01) && Mode->Trails->Trails.Num() == 1);
		float Mid = 0;
		Check(TEXT("load restores cannon and lamps"), Mode->Gear->Cannons.Num() == 1 && Mode->Gear->Lamps.Num() == 2 && FMath::IsNearlyEqual(Mode->Gear->Cannons[0].Yaw, 30.f));
		while (Mode->Gear->RemoveNearest(Pos, 1000)) {}
		Check(TEXT("load restores blueprints"), Mode->Park->Designs.Num() == 1);
		Check(TEXT("load restores stakes and their grade"), Mode->Park->Lines.Num() == 1 && Mode->Park->Lines[0].HeightAt(Pos + FVector2D(0, 10), Mid) && FMath::IsNearlyEqual(Mid, Z + 1.5f, 0.05f));
		Mode->Park->Lines.Reset();
	}
	if (DemoShot == 5 && DemoTime < 14)
	{
		// Hop round the mountain, abandoning half-loaded terrain each time.
		if (++DemoFrames % 3 == 0)
		{
			const float A = DemoFrames * 0.7f;
			Pos = FVector2D(FMath::Cos(A), FMath::Sin(A)) * 2200;
			Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
			CamSmooth = FVector(Pos, Z) * 100;
		}
	}
	if (Once(5, 14))
	{
		Check(TEXT("E angles the blade right"), BladeAngle == MaxAngle);
		Press(EKeys::E, false);
		{
			// Roll one track over untouched and then groomed snow and measure what it leaves.
			FSnowField& Fd = Mode->Terrain->Field;
			auto Roll = [&](double X, double Y)
			{
				FSnowTool Tk;
				Tk.Fwd = FVector2D(1, 0);
				Tk.HalfWidth = TrackHalfW;
				Tk.HalfLength = TrackHalfL;
				const float Before = Fd.SurfaceAt(X, Y);
				for (float D = -5; D <= 5; D += 0.1f)
				{
					Tk.Center = FVector2D(X + D, Y);
					Fd.PressTrack(Tk, D, 0.1f);
				}
				return Before - Fd.SurfaceAt(X, Y);
			};
			const double Net = Fd.TotalSnowVolume() + Fd.Compacted();
			const float First = Roll(20, -1880), Lip = Fd.SurfaceAt(20, -1880 + 0.8) - Fd.SurfaceAt(20, -1880), Second = Roll(20, -1880);
			FSnowTool Tl;
			Tl.Fwd = FVector2D(1, 0);
			Tl.HalfWidth = 2.9f;
			Tl.HalfLength = 0.45f;
			for (float D = -8; D <= 8; D += 0.15f) { Tl.Center = FVector2D(20 + D, -1870); Fd.Till(Tl); }
			const float Groomed = Roll(20, -1870);
			UE_LOG(LogTemp, Display, TEXT("TEST ruts: powder %.3f m, lip to floor %.3f m, second pass %.3f m, groomed %.3f m: OK"), First, Lip, Second, Groomed);
			Check(TEXT("powder ruts deeply"), First > 0.25f && Lip > First);
			Check(TEXT("a second pass sinks much less"), Second > 0 && Second < First * 0.35f);
			Check(TEXT("groomed snow barely marks"), Groomed < 0.04f && Groomed < First * 0.15f);
			for (int32 I = 0; I < 900; ++I) Fd.Sprinkle(FVector2D(20 + FMath::FRandRange(-6.0, 6.0), -1855 + FMath::FRandRange(-2.0, 2.0)), 1.5f, 0.05f, ASnowGear::Hardness);
			const float MadeRut = Roll(20, -1855);
			UE_LOG(LogTemp, Display, TEXT("TEST made snow ruts %.3f m: OK"), MadeRut);
			Check(TEXT("made snow is firmer than powder, softer than groomed"), MadeRut < First * 0.5f && MadeRut > Groomed);
			Check(TEXT("ruts conserve snow"), FMath::IsNearlyEqual(Net + 45, Fd.TotalSnowVolume() + Fd.Compacted(), 0.05));
		}
		Check(TEXT("releasing A stops the turn"), FMath::Abs(YawRate) < 0.01f);
		Reset();
	}
	if (DemoShot == 6 && DemoTime > 15.2f && JumpPass < 1)
	{
		JumpPass = 1;
		Check(TEXT("HUD: Jump button picks the tool"), ClickHudButton(TEXT("Jump")) && Tool == ETool::Jump);
	}
	if (DemoShot == 6 && DemoTime > 15.5f && DemoTime < 15.7f && JumpPass < 10)
	{
		// The mouse: real HUD buttons, then clicks on the snow along a ray, as the cursor would send them.
		JumpPass = 10;
		const FSnowField& Fd = Mode->Terrain->Field;
		auto ClickAt = [&](const FVector2D& P, float H = 0)
		{
			const FVector To(P, Fd.SurfaceAt(P.X, P.Y) + H), From = Here3() + FVector(-6, -8, 14);
			return ClickWorld(From, (To - From).GetSafeNormal());
		};
		const FVector2D Spot = Here() + FVector2D(24, 14);
		Check(TEXT("HUD: shape and size buttons"), ClickHudButton(TEXT("Tabletop")) && ClickHudButton(TEXT("L")) && Mode->Park->Preview.Kind == EFeature::Tabletop && Mode->Park->Preview.Size == 2);
		ClickAt(Spot);
		Check(TEXT("click places the jump where pointed"), Mode->Park->Designs.Num() == 2 && FVector2D::Distance(Mode->Park->Designs[1].ToWorld(Mode->Park->Designs[1].Length() / 2, 0), Spot) < 0.5);
		Check(TEXT("HUD: Lamp button"), ClickHudButton(TEXT("Lamp")) && Tool == ETool::Lamp);
		const FVector2D Lp = Here() + FVector2D(-20, 6);
		ClickAt(Lp);
		Check(TEXT("click places a lamp"), Mode->Gear->Lamps.Num() == 1 && FVector2D::Distance(FVector2D(Mode->Gear->Lamps[0].Pos), Lp) < 0.3);
		CancelClick();
		Check(TEXT("right click puts the tool away"), Tool == ETool::None);
		ClickAt(Lp, 5);
		Check(TEXT("clicking the lamp selects it"), Selected.Kind == EPick::Lamp);
		DoPick(EAct::Remove);
		Check(TEXT("and its menu removes it"), Mode->Gear->Lamps.Num() == 0 && Selected.Kind == EPick::None);
		SetTool(ETool::Trail);
		ClickAt(Here() + FVector2D(12, 10));
		ClickAt(Here() + FVector2D(14, 34));
		ClickAt(Here() + FVector2D(4, 52));
		const int32 Had = Mode->Trails->Trails.Num();
		CancelClick();
		{
			// A right-angled corner at two widths.
			float Worst = 0, Off = 1e9f, Ends = 0;
			bool bEdge = true;
			for (const float Wd : { 12.f, 40.f })
			{
				const TArray<FVector2D> C = { FVector2D(0, 0), FVector2D(100, 0), FVector2D(100, 100) }, Q = ATrailNetwork::Round(C, Wd);
				for (int32 I = 1; I + 1 < Q.Num(); ++I) Worst = FMath::Max(Worst, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((Q[I] - Q[I - 1]).GetSafeNormal() | (Q[I + 1] - Q[I]).GetSafeNormal(), -1.0, 1.0))));
				Ends += FVector2D::Distance(Q[0], C[0]) + FVector2D::Distance(Q.Last(), C[2]);
				TArray<FVector2D> Side[2];
				ATrailNetwork::Sides(Q, Wd / 2, Side[0], Side[1]);
				// Neither edge may ever double back.
				for (const TArray<FVector2D>& E : Side) for (int32 I = 2; I < E.Num(); ++I) if (((E[I] - E[I - 1]) | (E[I - 1] - E[I - 2])) <= 0)
				{
					bEdge = false;
					UE_LOG(LogTemp, Display, TEXT("TEST   width %.0f edge turns back at (%.1f %.1f) (%.1f %.1f) (%.1f %.1f)"), Wd, E[I - 2].X, E[I - 2].Y, E[I - 1].X, E[I - 1].Y, E[I].X, E[I].Y);
				}
				float Near = 1e9f;
				for (const FVector2D& P : Q) Near = FMath::Min(Near, (float)FVector2D::Distance(P, C[1]));
				Off = Wd == 40 ? Near : Off;
			}
			UE_LOG(LogTemp, Display, TEXT("TEST sharpest bend %.0f degrees per 4 m, widest run passes %.0f m from the corner, ends off by %.2f m: OK"), Worst, Off, Ends);
			Check(TEXT("trail corners are rounded, ends stay put, edges never cross"), Worst < 35 && Ends < 0.1f && bEdge && Off < 20);
		}
		{
			ATrailNetwork& Net = *Mode->Trails;
			const int32 Last = Net.Trails.Num() - 1;
			Net.SetWidth(Last, 30);
			TArray<FVector2D> L, R;
			ATrailNetwork::Sides(Net.Trails[Last].Path, Net.Trails[Last].Plan / 2, L, R);
			TArray<uint8> Raw;
			FMemoryWriter Wr(Raw);
			Net.Serialize(Wr);
			FMemoryReader Rd(Raw);
			Net.Serialize(Rd);
			Check(TEXT("a trail can be made wide, and stays so when saved"), FMath::IsNearlyEqual(FVector2D::Distance(L[3], R[3]), 30, 0.1) && Net.Trails[Last].Plan == 30);
		}
		{
			// Pull a point aside, add one, take it away, change your mind.
			ATrailNetwork& Net = *Mode->Trails;
			const int32 I = Net.Trails.Num() - 1;
			auto Ray = [&](const FVector2D& P, FVector& Org, FVector& Dir) { Org = FVector(P.X - 6, P.Y - 8, Fd.SurfaceAt(P.X, P.Y) + 30); Dir = (FVector(P, Fd.SurfaceAt(P.X, P.Y) + 0.3) - Org).GetSafeNormal(); };
			FVector Org, Dir;
			EditTrail(I);
			const bool bOn = Editing() && bFly;
			const TArray<FVector2D> C0 = Net.Trails[I].Clicks;
			const FVector2D Goal = C0[1] + FVector2D(9, 3);
			Ray(C0[1], Org, Dir);
			EditPress(Org, Dir);
			Ray(Goal, Org, Dir);
			EditDrag(Org, Dir);
			EditRelease();
			const bool bMoved = Net.Trails[I].Clicks.Num() == C0.Num() && FVector2D::Distance(Net.Trails[I].Clicks[1], Goal) < 1;
			const FVector2D Halfway = (Net.Trails[I].Clicks[0] + Net.Trails[I].Clicks[1]) / 2, Past = Net.Trails[I].Clicks.Last() + (Net.Trails[I].Clicks.Last() - Net.Trails[I].Clicks[Net.Trails[I].Clicks.Num() - 2]).GetSafeNormal() * 20;
			Ray(Halfway, Org, Dir);
			ClickWorld(Org, Dir);
			const bool bAdded = Net.Trails[I].Clicks.Num() == C0.Num() + 1 && FVector2D::Distance(Net.Trails[I].Clicks[1], Halfway) < 1;
			Ray(Past, Org, Dir);
			ClickWorld(Org, Dir);
			const bool bLonger = Net.Trails[I].Clicks.Num() == C0.Num() + 2 && FVector2D::Distance(Net.Trails[I].Path.Last(), Past) < 1;
			HotPoint = 1;
			CancelClick();
			const bool bRemoved = Editing() && Net.Trails[I].Clicks.Num() == C0.Num() + 1;
			for (int32 K = 0; K < 4; ++K) UndoEdit();
			const bool bBack = Net.Trails[I].Clicks == C0;
			CancelClick();
			UE_LOG(LogTemp, Display, TEXT("TEST edit: on %d moved %d added %d longer %d removed %d undone %d: OK"), bOn, bMoved, bAdded, bLonger, bRemoved, bBack);
			Check(TEXT("a trail is edited by its points, and undone"), bOn && bMoved && bAdded && bLonger && bRemoved && bBack && !Editing() && !bFly);
			Net.Trails[I].Clicks.Reset();
			Net.FindClicks(I);
			Check(TEXT("an older trail gets points to edit"), Net.Trails[I].Clicks.Num() >= 2 && Net.Trails[I].Clicks.Num() < 8);
			Net.Trails[I].Clicks = C0;
		}
		Check(TEXT("a trail is drawn by clicking"), Had == Mode->Trails->Trails.Num() && Mode->Trails->Trails.Last().bOpen && Mode->Trails->Trails.Last().Path.Num() > 9);
		SetTool(ETool::None);
		Press(EKeys::Five, true);
		Check(TEXT("clicking open snow does nothing"), !ClickAt(Here() + FVector2D(-9, -14)));
	}
	if (DemoShot == 6 && JumpPass == 10 && DemoTime > 15.8f)
	{
		JumpPass = 11;
		Check(TEXT("number 5 picks the fifth slot"), Tool == ETool::Lamp);
		Press(EKeys::Five, false);
		SetTool(ETool::None);
	}
	if (DemoShot == 6 && JumpPass == 11 && DemoTime > 17)
	{
		JumpPass = 12;
		const FSnowField& Fd = Mode->Terrain->Field;
		auto ClickAt = [&](const FVector2D& P, float H = 0)
		{
			const FVector To(P, Fd.SurfaceAt(P.X, P.Y) + H), From = Here3() + FVector(-6, -8, 14);
			return ClickWorld(From, (To - From).GetSafeNormal());
		};
		const FVector2D At = Here() + FVector2D(-16, 12);
		SetTool(ETool::Stake);
		ClickAt(At);
		ClickAt(At + FVector2D(0, 22));
		SetTool(ETool::None);
		const float Was = Mode->Park->Lines[0].Stakes[0].Z, Cmd = BladeCmd;
		ClickAt(At, 0.8f);
		DoPick(EAct::Raise);
		Mode->Park->DrawGrade();
		{
			const FVector& St = Mode->Park->Lines[0].Stakes.Last();
			Check(TEXT("a stake is planted on the surface"), FMath::Abs(St.Z - Mode->Terrain->Field.SurfaceAt(St.X, St.Y)) < 0.02);
		}
		Check(TEXT("height map covers the staked lane"), Mode->Park->High + Mode->Park->Low + Mode->Park->OnIt > 100);
		Check(TEXT("stakes are clicked in, and one is raised from its menu"), Mode->Park->Lines[0].Stakes.Num() == 2 && FMath::IsNearlyEqual(Mode->Park->Lines[0].Stakes[0].Z, Was + 0.1f, 0.001f) && BladeCmd == Cmd);
		const FVector2D Cn = Here() + FVector2D(12, -9);
		SetTool(ETool::Cannon);
		ClickAt(Cn);
		SetTool(ETool::None);
		ClickAt(Cn, 1.4f);
		DoPick(EAct::Toggle);
		Check(TEXT("cannon is placed and started from its menu"), Mode->Gear->Cannons.Num() == 1 && Mode->Gear->Cannons[0].bOn);
		SetTool(ETool::Lamp);
		ClickAt(Here() + FVector2D(-22, -6));
		ClickAt(Here() + FVector2D(-22, 12));
		SetTool(ETool::None);
		Check(TEXT("HUD: All lamps button"), ClickHudButton(TEXT("All lamps")) && Mode->Gear->bLampsOn);
		// The mouse must not move the blade, however it is dragged.
		Press(EKeys::LeftMouseButton, true);
	}
	if (DemoShot == 6 && JumpPass == 12 && Mode->Gear->LitLamps() == 1) bSawOne = true;
	if (DemoShot == 6 && JumpPass == 12 && DemoTime > 19)
	{
		JumpPass = 13;
		Press(EKeys::LeftMouseButton, false);
		Check(TEXT("lamps light one at a time from one button"), Mode->Gear->LitLamps() == 2 && bSawOne);
		// A controller: right shoulder lifts the blade, A works the tiller, and the hints change with it.
		StakeCmd = BladeCmd;
		bPadTest = bTiller;
		Press(EKeys::Gamepad_RightShoulder, true);
		Press(EKeys::Gamepad_FaceButton_Bottom, true);
	}
	if (DemoShot == 6 && JumpPass == 13 && DemoTime > 20)
	{
		JumpPass = 14;
		Check(TEXT("controller lifts the blade and works the tiller"), BladeCmd > StakeCmd + 0.1f && bTiller != bPadTest && bPad);
		Press(EKeys::Gamepad_RightShoulder, false);
		Press(EKeys::Gamepad_FaceButton_Bottom, false);
	}
	if (DemoShot == 6 && DemoTime > 21)
	{
		if (JumpPass < 100) { JumpPass = 100; SledFrom = Pos; SledTop = 0; Press(EKeys::Enter, true); }
		if (JumpPass == 100 && DemoTime > 21.3f) { JumpPass = 101; Press(EKeys::Enter, false); }
		if (JumpPass == 101 && DemoTime > 23.5f)
		{
			JumpPass = 102;
			const FSnowField& Fd = Mode->Terrain->Field;
			const FVector2D Bk = MySled->Pos - FVector2D(FMath::Cos(FMath::DegreesToRadians(MySled->Yaw)), FMath::Sin(FMath::DegreesToRadians(MySled->Yaw))) * 3;
			UE_LOG(LogTemp, Display, TEXT("TEST sled top %.1f m/s, pack behind %.2f: OK"), SledTop, Fd.PackAt(Bk.X, Bk.Y));
			Check(TEXT("Enter gets on the snowmobile and W drives it"), bRiding && SledTop > 6);
			Check(TEXT("snowmobile packs a rut"), Fd.PackAt(Bk.X, Bk.Y) > 0.3f);
			Check(TEXT("the groomer stays parked"), FVector2D::Distance(Pos, SledFrom) < 1);
			Press(EKeys::Enter, true);
		}
	}
	if (DemoShot == 6 && DemoTime > 24)
	{
		// Shift+Enter puts the skis on; W skates, Space hops.
		if (JumpPass == 102) { JumpPass = 103; Press(EKeys::Enter, false); Press(EKeys::LeftShift, true); }
		if (JumpPass == 103 && DemoTime > 24.2f) { JumpPass = 104; Check(TEXT("Enter returns to the groomer"), !bRiding); Press(EKeys::Enter, true); }
		if (JumpPass == 104 && DemoTime > 24.4f) { JumpPass = 105; Press(EKeys::Enter, false); Press(EKeys::LeftShift, false); }
		if (JumpPass == 105 && DemoTime > 26.6f)
		{
			JumpPass = 106;
			Check(TEXT("Shift+Enter puts skis on and W pushes off"), bRiding && bSkiing && Ride().Speed() > 1);
			Press(EKeys::SpaceBar, true);
		}
		if (JumpPass == 106 && DemoTime > 26.8f)
		{
			JumpPass = 107;
			Check(TEXT("Space jumps"), Ride().bAir);
			Press(EKeys::SpaceBar, false);
			Press(EKeys::Enter, true);
		}
	}
	if (Once(6, 27.2f))
	{
		Check(TEXT("Enter on skis returns to the groomer"), !bRiding && !bSkiing);
		Check(TEXT("terrain recovers full detail after fast travel"), Mode->Terrain->VisibleLevelAt(Pos) == 0);
		Press(EKeys::Enter, false);
		Press(EKeys::W, false);
		SledFrom = Pos;
	}
	if (JumpPass == 107 && DemoTime > 27.6f) { JumpPass = 108; Press(EKeys::F, true); }
	if (JumpPass == 108 && DemoTime > 27.9f)
	{
		JumpPass = 109;
		Check(TEXT("F gets out of the groomer"), bWalking && Within() == EVehicle::Groomer);
		Press(EKeys::F, false);
		SledFrom = MyFeet->Pos;
		StakeCmd = MyFeet->Steps;
		Press(EKeys::W, true);
	}
	if (JumpPass == 109 && DemoTime > 28.9f)
	{
		JumpPass = 110;
		const double Went = FVector2D::Distance(SledFrom, MyFeet->Pos);
		UE_LOG(LogTemp, Display, TEXT("TEST walked %.1f m in %d steps: OK"), Went, MyFeet->Steps - int32(StakeCmd));
		Check(TEXT("W walks, one step after another"), Went > 1 && Went < 4 && MyFeet->Steps - StakeCmd >= 2);
		Press(EKeys::W, false);
		Press(EKeys::D, true);
	}
	if (JumpPass == 110 && DemoTime > 31.2f)
	{
		// Straight at the side of the machine.
		JumpPass = 111;
		const FVector2D N(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw))), D = MyFeet->Pos - Pos;
		Check(TEXT("the groomer is solid"), FMath::Abs(D | N) > 2.6 || FMath::Abs(D | FVector2D(-N.Y, N.X)) > 2.05);
		Press(EKeys::D, false);
		MyFeet->PlaceAt(Pos + FVector2D(N.Y, -N.X) * 2.6, Yaw);
		Press(EKeys::F, true);
	}
	if (JumpPass == 111 && DemoTime > 31.5f)
	{
		JumpPass = 112;
		Check(TEXT("F gets back in"), !bRiding && !bWalking);
		Press(EKeys::F, false);
		Press(EKeys::B, true);
		SledFrom = Pos;
	}
	if (JumpPass == 112 && DemoTime > 31.8f)
	{
		JumpPass = 113;
		Check(TEXT("B takes off"), bFly);
		Press(EKeys::B, false);
		Press(EKeys::W, true);
		Press(EKeys::E, true);
		StakeCmd = FlyHeight;
	}
	if (JumpPass == 113 && DemoTime > 33.f)
	{
		JumpPass = 114;
		Check(TEXT("W flies and E rises while the groomer waits"), FVector2D::Distance(FVector2D(FlyPos), Pos) > 5 && FlyHeight > StakeCmd + 10 && FVector2D::Distance(Pos, SledFrom) < 0.2);
		Press(EKeys::W, false);
		Press(EKeys::E, false);
		Press(EKeys::B, true);
	}
	if (JumpPass == 114 && DemoTime > 33.3f)
	{
		JumpPass = 115;
		const bool bLanded = !bFly;
		Press(EKeys::B, false);
		SetTool(ETool::Lamp);
		const bool bUp = bFly;
		SetTool(ETool::None);
		Check(TEXT("B lands, and the lamp tool takes off and lands by itself"), bLanded && bUp && !bFly);
		SwitchTo(EVehicle::Skis);
		MySkis->PlaceAt(FVector2D(-22, -1930), 90);
		Press(EKeys::G, true);
	}
	const double Gap = FVector2D::Distance(Puller().Pos, MySkis->Pos);
	if (JumpPass == 115 && DemoTime > 33.6f)
	{
		JumpPass = 116;
		Check(TEXT("G on skis brings a horse"), bRope && MyHorse->bOut && !MyHorse->IsHidden() && bPartner && bSkiing && Gap > 5 && Gap < 12);
		Press(EKeys::G, false);
		Press(EKeys::W, true);
	}
	if (JumpPass == 116 && DemoTime > 37.6f)
	{
		JumpPass = 117;
		UE_LOG(LogTemp, Display, TEXT("TEST towed at %.1f m/s, asked for %.1f, rope %.1f m: OK"), MySkis->Speed(), TowPace, Gap);
		Check(TEXT("the rope pulls, and W asks for more"), bRope && MySkis->Speed() > 6 && TowPace > 15 && Gap < 12.5);
		Press(EKeys::W, false);
		Press(EKeys::D, true);
		{
			const AHorse& Hr = *MyHorse;
			const FVector2D Way = Hr.Vel.GetSafeNormal();
			float Print = 0;
			for (float A = 1; A < 6; A += 0.25f) for (float L = -0.5f; L <= 0.5f; L += 0.25f) Print = FMath::Max(Print, Mode->Terrain->Field.PackAt(Hr.Pos.X - Way.X * A - Way.Y * L, Hr.Pos.Y - Way.Y * A + Way.X * L));
			UE_LOG(LogTemp, Display, TEXT("TEST %d hoofbeats, snow under them packed to %.2f: OK"), Hr.Steps, Print);
			Check(TEXT("the horse leaves hoofprints"), Hr.Steps > 15 && Print > 0.2f);
		}
		StakeCmd = MySkis->Yaw;
	}
	if (JumpPass == 117 && DemoTime > 38.3f)
	{
		JumpPass = 118;
		Check(TEXT("D carves out to the side on the rope"), bRope && FMath::FindDeltaAngleDegrees(StakeCmd, MySkis->Yaw) > 8);
		Press(EKeys::D, false);
		Press(EKeys::G, true);
	}
	if (JumpPass == 118 && DemoTime > 38.6f)
	{
		JumpPass = 119;
		Check(TEXT("G lets go"), !bRope && bSkiing);
		Press(EKeys::G, false);
		SwitchTo(EVehicle::Snowmobile);
		MySled->PlaceAt(FVector2D(-14, -1930), 90);
	}
	if (JumpPass == 119 && DemoTime > 38.9f) { JumpPass = 120; Press(EKeys::G, true); Press(EKeys::W, true); }
	if (JumpPass == 120 && DemoTime > 41.5f)
	{
		JumpPass = 121;
		UE_LOG(LogTemp, Display, TEXT("TEST friend at %.1f m/s behind sled at %.1f, rope %.1f m: OK"), MySkis->Speed(), MySled->Speed(), Gap);
		Check(TEXT("G on the sled takes a friend in tow"), bRope && !bSkiing && MySkis->Speed() > 5 && Gap > 5 && Gap < 12.5);
		Press(EKeys::G, false);
		Press(EKeys::W, false);
		SwitchTo(EVehicle::Groomer);
		Check(TEXT("changing machine ends the tow"), !bRope && !bPartner);
		Press(EKeys::Escape, true);
	}
	if (JumpPass == 121 && Once(7, 41.8f))
	{
		Check(TEXT("Esc pauses"), bPaused);
		const UGameViewportClient* V = GetWorld()->GetGameViewport();
		EngineDsp::FRecording Tape;
		Check(TEXT("diesel recording loads"), UEngineSynth::Load(TEXT("Sounds/Diesel.bin"), Tape));
		Check(TEXT("snowmobile recording loads"), UEngineSynth::Load(TEXT("Sounds/Snowmobile.bin"), Tape));
		Check(TEXT("mouse is free"), PC->bShowMouseCursor && V && V->GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringMouseDown && V->GetMouseLockMode() == EMouseLockMode::DoNotLock);
		UE_LOG(LogTemp, Display, TEXT("TEST done"));
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::RinkTest(float Dt)
{
	APlayerController* PC = CastChecked<APlayerController>(GetController());
	auto Press = [&](FKey K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	auto Check = [](const TCHAR* What, bool bOk) { UE_LOG(LogTemp, Display, TEXT("TEST %s: %s"), What, bOk ? TEXT("OK") : TEXT("FAILED")); };
	DemoTime += Dt;
	if (JumpPass == 0 && DemoTime > 0.5f)
	{
		JumpPass = 120;
		Check(TEXT("HUD: Rink button"), ClickHudButton(TEXT("Rink")) && Tool == ETool::Rink && bFly);
	}
	if (JumpPass == 120 && DemoTime > 0.9f)
	{
		JumpPass = 121;
		// A rink: planned by clicking, refused while uneven, levelled, flooded.
		FSnowField& Fd = Mode->Terrain->Field;
		const FVector2D Mid = Snow::BaseStation + FVector2D(-5, 30);
		auto ClickAt = [&](const FVector2D& P)
		{
			const FVector To(P, Fd.SurfaceAt(P.X, P.Y)), From = To + FVector(-6, -8, 30);
			return ClickWorld(From, (To - From).GetSafeNormal());
		};
		Check(TEXT("HUD: Rink sizes"), ClickHudButton(TEXT("RinkS")) && Mode->Rink->Preview.Size == 0);
		ClickAt(Snow::BaseStation + FVector2D(8, -34));
		Check(TEXT("no rink through the garage"), Mode->Rink->Rinks.Num() == 0);
		ClickAt(Mid);
		Check(TEXT("a rink is planned where clicked"), Mode->Rink->Rinks.Num() == 1 && Tool == ETool::None && !bFly);
		if (Mode->Rink->Rinks.Num() != 1) { UE_LOG(LogTemp, Display, TEXT("TEST rink not placed: %s: FAILED"), *Toast); FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
		FRink& Rk = Mode->Rink->Rinks[0];
		float Plan = 0;
		Check(TEXT("the blade is guided to the plan"), Mode->Park->GuideAt(Mid, Plan) && Plan == Rk.Z);
		for (int32 I = 0; I < 240; ++I) Fd.Deposit(Mid + FVector2D(FMath::VRand()) * 3, 0.1f);
		ClickAt(Mid);
		DoPick(EAct::Toggle);
		Check(TEXT("uneven snow does not hold water"), Selected.Kind == EPick::Rink && Rk.Flood == 0);
		for (int32 Pass = 0; Pass < 2; ++Pass)
			for (float A = -11; A <= 11; A += 0.25f)
				for (float L = -6; L <= 6; L += 0.25f)
				{
					const FVector2D P = Rk.ToWorld(A, L);
					FSnowTool Tl;
					Tl.Center = P;
					Tl.Fwd = FVector2D(1, 0);
					Tl.HalfWidth = Tl.HalfLength = 0.13f;
					Tl.Z = Rk.Z;
					if (Pass == 0) Fd.Shave(Tl, [](const FVector2D&, float, float) {}, [&](const FVector2D&) { return Rk.Z; });
					else if (const float Low = Rk.Z - Fd.SurfaceAt(P.X, P.Y); Low > 0.02f) Fd.Sprinkle(P, 0.3f, Low * 0.06f, 0.95f);
				}
		RinkNet = Fd.TotalSnowVolume() + Fd.Compacted();
		DoPick(EAct::Toggle);
		UE_LOG(LogTemp, Display, TEXT("TEST rink level %.0f%%: OK"), Rk.Level * 100);
		Check(TEXT("a level one does"), Rk.Flood > 0);
		Selected = FPick();
	}
	if (JumpPass == 121 && DemoTime > 8.5f)
	{
		JumpPass = 122;
		FSnowField& Fd = Mode->Terrain->Field;
		FRink& Rk = Mode->Rink->Rinks[0];
		float Worst = 0;
		for (float A = -9; A <= 9; A += 0.5f) for (float L = -4; L <= 4; L += 0.5f) { const FVector2D P = Rk.ToWorld(A, L); if (Rk.Outside(P) < -0.5f) Worst = FMath::Max(Worst, FMath::Abs(Fd.SurfaceAt(P.X, P.Y) - Rk.Z)); }
		Check(TEXT("the ice is flat and clear"), Rk.Frozen() && Worst < 0.005f && Rk.Clear > 0.95f);
		Check(TEXT("flooding is booked as water, not snow"), FMath::IsNearlyEqual(RinkNet, Fd.TotalSnowVolume() + Fd.Compacted(), 0.05));
		{
			// Nothing on tracks may hurt it, and a blade takes the snow off again.
			FSnowTool Tl;
			Tl.Center = Rk.Pos;
			Tl.Fwd = FVector2D(1, 0);
			Tl.HalfWidth = 2;
			Tl.HalfLength = 2;
			Fd.PressTrack(Tl, 0, 5);
			Fd.Till(Tl);
			Fd.Mill(Tl, [](const FVector2D&, float) {});
			const bool bWhole = Fd.IceAt(Rk.Pos.X, Rk.Pos.Y) > 0.95f && FMath::IsNearlyEqual(Fd.SurfaceAt(Rk.Pos.X, Rk.Pos.Y), Rk.Z, 0.005f);
			Fd.Sprinkle(Rk.Pos, 2, 1, 0.4f);
			const bool bCovered = Fd.IceAt(Rk.Pos.X, Rk.Pos.Y) < 0.1f;
			TArray<uint8> Raw;
			FMemoryWriter Wr(Raw);
			Fd.Serialize(Wr);
			Mode->Rink->Serialize(Wr);
			FMemoryReader Rd(Raw);
			Fd.Serialize(Rd);
			Mode->Rink->Serialize(Rd);
			const FRink& Back = Mode->Rink->Rinks[0];
			const FVector2D Bare = Back.ToWorld(-7, 0);
			Check(TEXT("a saved rink comes back, with the snow on it"), Mode->Rink->Rinks.Num() == 1 && Back.Frozen() && Fd.IceAt(Bare.X, Bare.Y) > 0.95f && Fd.IceAt(Back.Pos.X, Back.Pos.Y) < 0.1f);
			Tl.HalfWidth = Tl.HalfLength = 3;
			Tl.Z = Back.Z - 0.3f;
			Fd.Shave(Tl, [](const FVector2D&, float, float) {});
			Check(TEXT("tracks and tiller spare the ice, a blade clears it"), bWhole && bCovered && Fd.IceAt(Back.Pos.X, Back.Pos.Y) > 0.95f && FMath::IsNearlyEqual(Fd.SurfaceAt(Back.Pos.X, Back.Pos.Y), Back.Z, 0.005f));
		}
		SwitchTo(EVehicle::Foot);
		MyFeet->PlaceAt(Mode->Rink->Rinks[0].ToWorld(-8, 0), Mode->Rink->Rinks[0].Yaw);
		CamYaw = 0;
		CamFollow = HereYaw();
		Press(EKeys::F, true);
	}
	if (JumpPass == 122 && DemoTime > 8.8f)
	{
		JumpPass = 123;
		Check(TEXT("F on the ice laces the skates on"), bSkating && !bWalking);
		Press(EKeys::F, false);
		Press(EKeys::W, true);
		SledTop = 0;
	}
	if (JumpPass == 123 && DemoTime > 10.8f)
	{
		JumpPass = 124;
		UE_LOG(LogTemp, Display, TEXT("TEST skating at %.1f m/s after 2 s: OK"), Ride().Speed());
		Check(TEXT("W strides away"), Ride().Speed() > 3 && MySkates->OnIce());
		Press(EKeys::W, false);
		Press(EKeys::SpaceBar, true);
	}
	if (JumpPass == 124 && DemoTime > 11.0f)
	{
		JumpPass = 125;
		Check(TEXT("Space jumps on skates"), Ride().bAir);
		Press(EKeys::SpaceBar, false);
	}
	if (JumpPass == 125 && DemoTime > 11.8f)
	{
		JumpPass = 126;
		MySkates->PlaceAt(Mode->Rink->Rinks[0].ToWorld(-8, 0), Mode->Rink->Rinks[0].Yaw);
		MySkates->Vel = (Mode->Rink->Rinks[0].ToWorld(1, 0) - Mode->Rink->Rinks[0].Pos) * 6;
		SledFrom = MySkates->Pos;
	}
	if (JumpPass == 126 && DemoTime > 12.8f)
	{
		JumpPass = 127;
		const double Ran = FVector2D::Distance(SledFrom, MySkates->Pos);
		UE_LOG(LogTemp, Display, TEXT("TEST glided %.1f m in a second, now %.1f m/s: OK"), Ran, Ride().Speed());
		Check(TEXT("skates glide by themselves"), Ran > 4.5 && Ride().Speed() > 4.5f);
		Press(EKeys::S, true);
	}
	if (JumpPass == 127 && DemoTime > 13.6f)
	{
		JumpPass = 128;
		Check(TEXT("S stops them"), Ride().Speed() < 1.5f);
		Press(EKeys::S, false);
		GetInOrOut();
		Check(TEXT("F takes them off again"), bWalking && !bSkating);
		SwitchTo(EVehicle::Groomer);
		Mode->Rink->Remove(0);
		Check(TEXT("a removed rink leaves no ice"), Mode->Rink->Rinks.Num() == 0 && Mode->Terrain->Field.IceAt(SledFrom.X, SledFrom.Y) == 0);
		UE_LOG(LogTemp, Display, TEXT("TEST done"));
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::LiftTest(float Dt)
{
	// Lifts laid out with clicks and buttons, then checked against the ground, the forest and a save.
	APlayerController* PC = CastChecked<APlayerController>(GetController());
	auto Press = [&](FKey K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	auto Check = [](const TCHAR* What, bool bOk) { UE_LOG(LogTemp, Display, TEXT("TEST %s: %s"), What, bOk ? TEXT("OK") : TEXT("FAILED")); };
	FSnowField& Fd = Mode->Terrain->Field;
	ASnowLift& Lf = *Mode->Lifts;
	auto ClickAt = [&](const FVector2D& P)
	{
		const FVector To(P, Fd.SurfaceAt(P.X, P.Y)), From = To + FVector(-6, -8, 30);
		return ClickWorld(From, (To - From).GetSafeNormal());
	};
	// The mountain decides which spots are flat enough, so look around the wanted one.
	auto ClickNear = [&](const FVector2D& P, TFunctionRef<bool()> Done)
	{
		for (int32 R = 0; R < 8; ++R) for (int32 A = 0; A < (R ? 8 : 1); ++A)
		{
			ClickAt(P + FVector2D(FMath::Cos(A * PI / 4), FMath::Sin(A * PI / 4)) * R * 8);
			if (Done()) return true;
		}
		UE_LOG(LogTemp, Display, TEXT("TEST nowhere near (%.0f %.0f) for a station: %s"), P.X, P.Y, *Toast);
		return false;
	};
	auto Build = [&](const FVector2D& A, const FVector2D& B)
	{
		const int32 Was = Lf.Lifts.Num();
		return ClickNear(A, [&] { return Lf.bStarted; }) && ClickNear(B, [&] { return Lf.Lifts.Num() > Was; });
	};
	static double PhaseWas = 0;
	DemoTime += Dt;
	const float T = DemoTime;
	if (JumpPass == 0 && T > 0.5f)
	{
		JumpPass = 1;
		Check(TEXT("the mountain comes with a chairlift"), Lf.Lifts.Num() == 1 && Lf.Lifts[0].Kind == ELift::Chair && !Lf.Lifts[0].bRough);
		PhaseWas = Lf.Lifts[0].Phase;
		Press(EKeys::Zero, true);
	}
	if (JumpPass == 1 && T > 0.9f)
	{
		JumpPass = 2;
		Press(EKeys::Zero, false);
		Check(TEXT("0 takes the lift tool and flies"), Tool == ETool::Lift && bFly);
		Check(TEXT("carriers move"), Lf.Lifts[0].Phase > PhaseWas + 0.5);
		SetTool(ETool::None);
		Check(TEXT("HUD: Lifts button"), ClickHudButton(TEXT("Lifts")) && Tool == ETool::Lift);
	}
	if (JumpPass == 2 && T > 1.3f)
	{
		JumpPass = 3;
		Check(TEXT("HUD: Drag lift"), ClickHudButton(TEXT("LiftDrag")) && Lf.Preview.Kind == ELift::Drag);
		ClickAt(Snow::BaseStation + FVector2D(8, -34));
		Check(TEXT("no station in the garage"), !Lf.bStarted);
		ClickNear(FVector2D(-90, -1790), [&] { return Lf.bStarted; });
		const FVector2D First = Lf.Preview.Bottom;
		ClickAt(First + FVector2D(0, 20));
		Check(TEXT("too short is refused"), Lf.bStarted && Lf.Lifts.Num() == 1);
		ClickAt(FVector2D(330, -1000));
		Check(TEXT("lifts cannot cross"), Lf.bStarted && Lf.Lifts.Num() == 1);
		CancelClick();
		Check(TEXT("right click takes the station up again"), !Lf.bStarted && Tool == ETool::Lift);
		Check(TEXT("a drag lift goes up"), Build(FVector2D(-90, -1790), FVector2D(-110, -1450)));
		Check(TEXT("HUD: Chairlift"), ClickHudButton(TEXT("LiftChair")) && Lf.Preview.Kind == ELift::Chair);
		// From the top down, which must come to the same thing.
		Check(TEXT("a chairlift goes up"), Build(FVector2D(-260, -1100), FVector2D(-220, -1790)));
		Check(TEXT("HUD: Gondola"), ClickHudButton(TEXT("LiftGondola")) && Lf.Preview.Kind == ELift::Gondola);
		Check(TEXT("a gondola goes up"), Build(FVector2D(-360, -1790), FVector2D(-480, -500)));
		for (const FLift& L : Lf.Lifts)
		{
			float Least = MAX_flt, Widest = 0;
			for (float At = 0; At <= L.Length; At += 1)
			{
				const FVector P = L.RopeAt(At, 0);
				Least = FMath::Min(Least, float(P.Z) - Fd.SurfaceAt(P.X, P.Y) - L.Spec().Hang);
			}
			for (int32 I = 1; I < L.Posts.Num(); ++I) Widest = FMath::Max(Widest, L.Posts[I].At - L.Posts[I - 1].At);
			float Jump = 0;
			for (float S = 0; S < L.Loop(); S += 0.5f) Jump = FMath::Max(Jump, FVector::Distance(L.CarrierAt(S).GetLocation(), L.CarrierAt(S + 0.5f).GetLocation()) / 100);
			UE_LOG(LogTemp, Display, TEXT("TEST %s: %.0f m, %.0f m up, %d towers, widest span %.0f m, at least %.1f m under the carriers: OK"), L.Spec().Name, L.Length, L.Drop, L.Posts.Num() - 2, Widest, Least);
			Check(TEXT("  it goes up, clear of the snow, in one unbroken loop"), L.Drop > 0 && Least > -0.2f && Widest <= L.Spec().Span + 0.1f && Jump < 1.2f);
		}
	}
	if (JumpPass == 3 && T > 18)
	{
		JumpPass = 4;
		int32 Left = 0;
		for (const FLift& L : Lf.Lifts) for (float At = 0; At < L.Length; At += 4) Left += Mode->Scenery->Fell(L.Bottom + L.Dir() * At, 3, L.Dir());
		Check(TEXT("the trees along the lines are gone"), Left == 0);
		SetTool(ETool::None);
		const FLift L = Lf.Lifts.Last();
		FVector2D Q = FVector2D(L.Posts[1].Foot) + FVector2D(0.1, 0);
		Check(TEXT("towers are solid"), Mode->Scenery->Collide(Q, 1) && FVector2D::Distance(Q, FVector2D(L.Posts[1].Foot)) > 1.2);
		ClickAt(L.Top);
		Check(TEXT("a click on a station opens its menu"), Selected.Kind == EPick::Lift && Selected.Index == Lf.Lifts.Num() - 1);
		DoPick(EAct::Toggle);
	}
	if (JumpPass == 4 && T > 25.5f)
	{
		JumpPass = 5;
		const int32 I = Lf.Lifts.Num() - 1;
		Check(TEXT("a stopped lift stands still"), !Lf.Lifts[I].bOn && Lf.Lifts[I].Pace == 0);
		RideLift(I);
		Check(TEXT("nobody rides a stopped lift"), !bSkiing);
		TArray<uint8> Bytes;
		FMemoryWriter Wr(Bytes);
		Lf.Serialize(Wr);
		const TArray<FLift> Was = Lf.Lifts;
		FMemoryReader Rd(Bytes);
		Lf.Serialize(Rd);
		bool bSame = !Rd.IsError() && Lf.Lifts.Num() == Was.Num();
		for (int32 K = 0; bSame && K < Was.Num(); ++K) bSame = Lf.Lifts[K].Kind == Was[K].Kind && Lf.Lifts[K].Top == Was[K].Top && Lf.Lifts[K].bOn == Was[K].bOn && Lf.Lifts[K].Posts.Num() == Was[K].Posts.Num();
		Check(TEXT("saved lifts come back as they were"), bSame);
		Selected = { EPick::Lift, I };
		DoPick(EAct::Toggle);
		Selected = { EPick::Lift, I };
		DoPick(EAct::Use);
		Check(TEXT("skis on at the top of the lift"), bSkiing && FVector2D::Distance(Here(), Lf.Lifts[I].Top) < 25);
		const FVector2D Foot(Lf.Lifts[I].Posts[1].Foot);
		SwitchTo(EVehicle::Groomer);
		Selected = { EPick::Lift, I };
		DoPick(EAct::Remove);
		FVector2D Q = Foot + FVector2D(0.1, 0);
		Check(TEXT("a removed lift leaves nothing to run into"), Lf.Lifts.Num() == I && Selected.Kind == EPick::None && !Mode->Scenery->Collide(Q, 1));
		while (Lf.Lifts.Num()) Lf.Remove(0);
		RideLift();
		Check(TEXT("without lifts there is nothing to ride"), !bSkiing);
		UE_LOG(LogTemp, Display, TEXT("TEST done"));
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::LiftDemo(float Dt)
{
	// One of each side by side, seen from the air and close up.
	const float Old = DemoTime;
	DemoTime += Dt;
	const float T = DemoTime;
	ASnowLift& Lf = *Mode->Lifts;
	auto At = [&](float When) { return Old < When && T >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	auto Eyes = [&](const FVector2D& P, float High, const FVector& Goal)
	{
		FlyPos = FVector(P, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + High);
		FlyHeight = High;
		FlyShown = FlyPos;
		const FRotator R = (Goal - FlyPos).Rotation();
		CamYaw = R.Yaw - CamFollow;
		CamPitch = R.Pitch;
	};
	struct FWant { ELift Kind; FVector2D A, B; };
	const FWant Want[] = { { ELift::Drag, { -90, -1790 }, { -110, -1450 } }, { ELift::Chair, { -220, -1790 }, { -260, -1100 } }, { ELift::Gondola, { -360, -1790 }, { -480, -500 } } };
	Throttle = Steer = 0;
	bHelp = false;
	if (At(0.1f))
	{
		SetTool(ETool::Lift);
		for (int32 I = 0; I < 3; ++I)
		{
			Lf.Preview.Kind = Want[I].Kind;
			for (int32 K = 0; K < 57 && !Lf.bStarted; ++K) Lf.Start(Want[I].A + FVector2D(FMath::Cos(K * PI / 4), FMath::Sin(K * PI / 4)) * ((K + 7) / 8) * 8);
			if (I == 2) break;   // the gondola stays a plan for the first picture
			for (int32 K = 0; K < 57 && Lf.bStarted; ++K) { Lf.Aim(Want[I].B + FVector2D(FMath::Cos(K * PI / 4), FMath::Sin(K * PI / 4)) * ((K + 7) / 8) * 8); Lf.Place(); }
		}
	}
	if (T < 4)
	{
		ToolMove(FVector(Want[2].B, 0));
		Eyes(FVector2D(-330, -1900), 45, FVector(-370, -1600, Mode->Terrain->Field.SurfaceAt(-370, -1600)));
		if (At(3)) Shoot(TEXT("a0_plan.png"));
		return;
	}
	if (At(4))
	{
		for (int32 K = 0; K < 57 && Lf.bStarted; ++K) { Lf.Aim(Want[2].B + FVector2D(FMath::Cos(K * PI / 4), FMath::Sin(K * PI / 4)) * ((K + 7) / 8) * 8); Lf.Place(); }
		UE_LOG(LogTemp, Display, TEXT("DEMO %d lifts, last word: %s %s"), Lf.Lifts.Num(), *Lf.Why, *Toast);
		SetTool(ETool::None);
		SetFly(true);
		if (Lf.Lifts.Num() < 4) { FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
	}
	// Bottom station, then a tower, for each.
	const int32 Shot = FMath::FloorToInt32((T - 4) / 2);
	if (Shot < 6)
	{
		const FLift& L = Lf.Lifts[1 + Shot / 2];
		const FVector2D D = L.Dir(), R(-D.Y, D.X);
		const FLift::FPost& P = L.Posts[Shot % 2 ? 2 : 0];
		if (Shot % 2) Eyes(FVector2D(P.Foot) - D * 24 + R * 12, 6, P.Foot + FVector(0, 0, P.Height - 2));
		else Eyes(FVector2D(P.Foot) + D * 17 + R * 17, 7, P.Foot + FVector(0, 0, 3));
		static const TCHAR* Names[] = { TEXT("a1_drag_station.png"), TEXT("a2_drag_line.png"), TEXT("a3_chair_station.png"), TEXT("a4_chair_line.png"), TEXT("a5_gondola_station.png"), TEXT("a6_gondola_line.png") };
		if (At(4 + Shot * 2 + 1.5f)) Shoot(Names[Shot]);
		return;
	}
	if (T < 20)
	{
		Eyes(FVector2D(-200, -1960), 70, FVector(-260, -1400, Mode->Terrain->Field.SurfaceAt(-260, -1400)));
		if (At(19)) Shoot(TEXT("a7_all.png"));
		return;
	}
	const FLift& G = Lf.Lifts[3];
	Eyes(G.Bottom + FVector2D(24, -34), 14, G.Posts[0].Foot + FVector(0, 0, 4));
	if (At(20.2f)) Selected = { EPick::Lift, 3 };
	if (At(21)) Shoot(TEXT("a8_menu.png"));
	if (At(21.5f)) { Selected = FPick(); bMap = true; }
	if (At(22.5f)) Shoot(TEXT("a9_map.png"));
	if (At(23.2f)) { FPlatformMisc::RequestExit(false); Mode = nullptr; }
}

void AGroomer::UiDemo(float Dt)
{
	// Walks through the interface with real button presses.
	const float Old = DemoTime;
	DemoTime += Dt;
	auto At = [&](float When) { return Old < When && DemoTime >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	auto Push = [&](const TCHAR* Name) { UE_LOG(LogTemp, Display, TEXT("DEMO button %s: %s"), Name, ClickHudButton(Name) ? TEXT("ok") : TEXT("MISSED")); };
	auto Point = [&](const FVector2D& P, float H, bool bClick)
	{
		const FVector To(P, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + H), O = Camera->GetComponentLocation() / 100;
		if (bClick) ClickWorld(O, (To - O).GetSafeNormal());
		else ToolMove(To);
	};
	Throttle = Steer = 0;
	CamDist = 17;
	CamPitch = -15;
	CamYaw = 25;
	if (At(0.2f)) bMenu = true;
	if (At(3)) Shoot(TEXT("80_menu.png"));
	if (At(3.6f)) { Push(TEXT("Play")); bHelp = true; }
	if (At(5)) Shoot(TEXT("81_hud.png"));
	if (At(5.5f)) { bHelp = false; Push(TEXT("Jump")); }
	if (DemoTime > 5.6f && DemoTime < 7) Point(Pos + FVector2D(-2, 20), 0, false);
	if (At(6.8f)) Shoot(TEXT("82_jump.png"));
	if (At(7.2f)) { Point(Pos + FVector2D(-2, 20), 0, true); Push(TEXT("Cannon")); }
	if (At(7.6f)) { Point(Pos + FVector2D(9, 12), 0, true); Push(TEXT("Lamp")); }
	if (At(8)) { Point(Pos + FVector2D(-10, 14), 0, true); CancelClick(); }
	if (At(8.3f)) Point(Pos + FVector2D(9, 12), 1.4f, true);
	if (At(9)) Push(TEXT("CannonToggle"));
	if (At(11)) Shoot(TEXT("83_menu_cannon.png"));
	if (At(11.5f)) { Selected = FPick(); Push(TEXT("Trail")); }
	if (At(11.8f)) Point(Pos + FVector2D(4, 9), 0, true);
	if (At(12.1f)) Point(Pos + FVector2D(8, 26), 0, true);
	if (At(12.4f)) Point(Pos + FVector2D(-4, 46), 0, true);
	if (DemoTime > 12.5f && DemoTime < 13.6f) Point(Pos + FVector2D(2, 62), 0, false);
	if (At(13.4f)) Shoot(TEXT("84_trail.png"));
	if (At(14)) { CancelClick(); Push(TEXT("Menu")); }
	if (At(15)) Shoot(TEXT("85_pause.png"));
	if (At(15.6f))
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::RinkDemo(float Dt)
{
	// Builds a rink the way a player would: plan it, blade it level, let the water on. With -Skate it is ready made, and skated on.
	static const bool bSkate = FParse::Param(FCommandLine::Get(), TEXT("Skate"));
	const float Old = DemoTime;
	if (DemoTime == 0)
	{
		bHelp = false;
		Mode->Rink->Preview.Pos = Snow::BaseStation + FVector2D(4, 27);
		Mode->Rink->Preview.Yaw = 90;
		SetTool(ETool::Rink);
	}
	DemoTime += Dt;
	const float T = DemoTime;
	auto At = [&](float When) { return Old < When && T >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	auto Rk = [&]() -> FRink& { return Mode->Rink->Rinks[0]; };
	static int32 Lane = -1, Lanes = 0;
	static float IceAt = -1;
	Throttle = Steer = 0;
	if (T < 2)
	{
		ToolMove(FVector(Mode->Rink->Preview.Pos, 0));
		Mode->Rink->Preview.Yaw = 90;
		FlyPos = FVector(Mode->Rink->Preview.Pos - FVector2D(0, 34), Z + 24);
		FlyHeight = 24;
		CamYaw = 90 - CamFollow;
		CamPitch = -34;
		if (At(1.7f)) Shoot(TEXT("90_plan.png"));
		return;
	}
	if (At(2))
	{
		const FString Why = Mode->Rink->Place();
		SetTool(ETool::None);
		if (!Why.IsEmpty()) { UE_LOG(LogTemp, Display, TEXT("DEMO rink refused: %s"), *Why); FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
		UE_LOG(LogTemp, Display, TEXT("DEMO rink planned: %.0f%% level, %.1f m3 to push off, %.1f m3 to fill"), Rk().Level * 100, Rk().Excess, Rk().Missing);
		if (bSkate) { Mode->Rink->Finish(0); DemoShot = 2; }
	}
	if (Rk().Flood <= 0)
	{
		// Up and down in overlapping lanes.
		constexpr float X[] = { -5.2f, 0, 5.2f, 2.6f, -2.6f };
		const FVector2D In = FVector2D(Pos) - Rk().Pos;
		if (Lane < 0 || FMath::Abs(In.Y) > 24)
		{
			if (Lane >= 0)
			{
				SettleGrains();
				Rk().Measure(Mode->Terrain->Field, 0.5f);
				UE_LOG(LogTemp, Display, TEXT("DEMO lane %d done at %.0f s: %.0f%% level, %.1f m3 to fill"), ++Lanes, T, Rk().Level * 100, Rk().Missing);
				if (Rk().Level >= FRink::Enough || Lanes >= 20)
				{
					Pos = Rk().Pos + FVector2D(-16, -4);
					Selected = { EPick::Rink, 0 };
					DoPick(EAct::Toggle);
					if (Rk().Flood <= 0) { UE_LOG(LogTemp, Display, TEXT("DEMO rink never got level")); FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
					Selected = FPick();
					Speed = 0;
					return;
				}
			}
			Lane = (Lane + 1) % 5;
			const bool bUp = Lanes % 2 == 0;
			Yaw = TillerYaw = CamFollow = bUp ? 90 : -90;
			Pos = Rk().Pos + FVector2D(X[Lane], bUp ? -21 : 21);
			Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
			CamSmooth = FVector(Pos, Z) * 100;
			Speed = 0;
		}
		Range = 2;
		Throttle = 1;
		BladeCmd = 0;
		CamYaw = 24;
		CamPitch = -26;
		CamDist = 17;
		if (Lanes == 2 && DemoShot == 0 && FMath::Abs(In.Y) < 3) { ++DemoShot; Shoot(TEXT("91_level.png")); }
		return;
	}
	if (!Rk().Frozen())
	{
		CamYaw = -30 - CamFollow + 40;
		CamPitch = -20;
		CamDist = 24;
		if (DemoShot == 1 && Rk().Flood > 0.55f) { ++DemoShot; Shoot(TEXT("92_flood.png")); }
		return;
	}
	if (IceAt < 0)
	{
		IceAt = T;
		GoSkating(0);
		UE_LOG(LogTemp, Display, TEXT("DEMO ice ready at %.0f s, %.0f%% clear, skating %d"), T, Rk().Clear * 100, bSkating);
		if (!bSkate) { FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
	}
	// Round and round, then a jump, a stop, and the same at night.
	const float S = T - IceAt, Was = Old - IceAt;
	auto Now = [&](float When) { return Was < When && S >= When; };
	ASkater& K = *MySkates;
	const FVector2D Q = Rk().ToLocal(K.Pos);
	const double Ang = FMath::Atan2(Q.Y / 4.2, Q.X / 10.5) + 0.55;
	const FVector2D Goal = Rk().ToWorld(FMath::Cos(Ang) * 10.5f, FMath::Sin(Ang) * 4.2f) - K.Pos;
	SledSteer = FMath::Clamp(FMath::FindDeltaAngleDegrees(K.Yaw, FMath::RadiansToDegrees(FMath::Atan2(Goal.Y, Goal.X))) / 20, -1.f, 1.f);
	SledThrottle = S < 0.6f ? 0 : 1;
	CamDist = 13;
	CamPitch = -14;
	CamYaw = 35;
	SledTop = FMath::Max(SledTop, K.Speed());
	if (Now(3.f)) { CamPitch = -14; Shoot(TEXT("93_skate.png")); }
	if (S > 5 && S < 9.5f) { CamYaw = 150; CamPitch = -8; CamDist = 9; }
	if (S > 7 && DemoShot == 2 && FMath::Abs(SledSteer) > 0.5f && K.Speed() > 4) { ++DemoShot; Shoot(TEXT("94_carve.png")); }
	if (Now(9.6f)) K.Jump();
	if (S > 9.6f && S < 10.3f) SledSteer = K.bAir ? 1 : 0;
	if (Now(9.95f)) Shoot(TEXT("95_spin.png"));
	if (Now(11)) UE_LOG(LogTemp, Display, TEXT("DEMO spin: %d degrees, %s, top speed %.0f km/h"), K.HalfTurns * 180, K.Fallen() ? TEXT("fell") : TEXT("landed"), SledTop * 3.6f);
	if (S > 13 && S < 13.7f) { SledThrottle = -1; CamYaw = 120; CamPitch = -6; CamDist = 9; }
	if (Now(13.3f)) { UE_LOG(LogTemp, Display, TEXT("DEMO stopping, %.1f m/s left after 0.3 s"), K.Speed()); Shoot(TEXT("96_stop.png")); }
	if (Now(14)) { Mode->Sky->SetTime(3, true); for (const float A : { -13.f, 13.f }) for (const float Sd : { -1.f, 1.f }) Mode->Gear->AddLamp(Rk().ToWorld(A, Sd * 10), Rk().Yaw - Sd * 90); Mode->Gear->SwitchLamps(K.Pos); }
	if (S > 14) { CamYaw = 20; CamPitch = -20; CamDist = 24; }
	if (Now(18)) Shoot(TEXT("97_night.png"));
	if (Now(18.5f))
	{
		Mode->Sky->SetTime(0, true);
		SwitchTo(EVehicle::Groomer);
		SetFly(true);
	}
	if (S > 18.5f)
	{
		SledThrottle = SledSteer = 0;
		FlyPos = FVector(Rk().Pos + FVector2D(-20, -30), Rk().Z + 22);
		FlyHeight = 22;
		CamYaw = 56 - CamFollow;
		CamPitch = -30;
	}
	if (Now(20)) Selected = { EPick::Rink, 0 };
	if (Now(21)) Shoot(TEXT("98_menu.png"));
	if (Now(22)) { FPlatformMisc::RequestExit(false); Mode = nullptr; }
}

void AGroomer::SkiDemo(float Dt)
{
	// Turns down the lift line, then a kicker with a full spin.
	FSnowField& F = Mode->Terrain->Field;
	ASkier& Sk = *MySkis;
	const FVector2D Top = Mode->Scenery->LiftTop, Dn = (Mode->Scenery->LiftBottom - Top).GetSafeNormal(), Rt(-Dn.Y, Dn.X);
	const float Face = FMath::RadiansToDegrees(FMath::Atan2(Dn.Y, Dn.X));
	constexpr float JumpAt = 330;
	static int32 StopShot = 0;
	static float StopFrom = -1, StopSpeed = 0;
	static float Fast = 0, Entry = 0, High = 0, Turned = 0, LastYaw = 0;
	const FVector2D Lane = Rt * 7.5;
	if (FParse::Param(FCommandLine::Get(), TEXT("Pole")))
	{
		// Double-poling across the flat by the base.
		if (DemoTime == 0) { bHelp = false; SwitchTo(EVehicle::Skis); Sk.PlaceAt(FVector2D(-10, -1930), 90); CamFollow = 90; CamSmooth = Here3() * 100; }
		const float Old = DemoTime;
		DemoTime += Dt;
		SledThrottle = 1;
		CamYaw = 100;
		CamPitch = -7;
		CamDist = 10;
		auto Snap = [&](float When, const TCHAR* Name) { if (Old < When && DemoTime >= When) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
		if (Sk.PolePush() > 0.05f && DemoShot == 0 && DemoTime > 4) { DemoShot = 1; Snap(DemoTime, TEXT("73_pole_push.png")); StopFromPole = DemoTime; }
		if (DemoShot == 1 && DemoTime > StopFromPole + 0.62f) { DemoShot = 2; Snap(DemoTime, TEXT("74_pole_reach.png")); }
		if (FMath::FloorToInt(Old) != FMath::FloorToInt(DemoTime)) UE_LOG(LogTemp, Display, TEXT("DEMO poling %d s: %.1f km/h"), FMath::FloorToInt(DemoTime), Sk.Speed() * 3.6f);
		if (DemoTime > 9) { FPlatformMisc::RequestExit(false); Mode = nullptr; }
		return;
	}
	if (DemoTime == 0)
	{
		bHelp = false;
		FSnowDesign& D = Mode->Park->Preview;
		D.Origin = Top + Dn * JumpAt + Lane;
		D.Yaw = Face;
		D.Size = 1;
		Mode->Park->Place();
		const FSnowDesign& K = Mode->Park->Designs[0];
		for (int32 Pass = 0; Pass < 40; ++Pass)
			for (float A = 0; A < K.Length(); A += 0.25f)
				for (float L = -K.Reach(); L <= K.Reach(); L += 0.25f)
				{
					const FVector2D P = K.ToWorld(A, L);
					float H = 0;
					if (K.HeightAt(P, H) && H > F.SurfaceAt(P.X, P.Y)) F.Deposit(P, (H - F.SurfaceAt(P.X, P.Y)) * 0.02f, 0.95f);
				}
		SwitchTo(EVehicle::Skis);
		Sk.PlaceAt(Top + Dn * 60 + Lane, Face);
		CamFollow = Face;
		CamSmooth = Here3() * 100;
	}
	DemoTime += Dt;
	const float Along = (Sk.Pos - Top) | Dn, Off = (Sk.Pos - Top - Lane) | Rt;
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	const bool bRun = Along > JumpAt - 100;
	const float Want = bRun ? -Off * 7 : 44 * FMath::Sin(Along * 0.2f) - Off * 5;
	SledSteer = FMath::Clamp(FMath::FindDeltaAngleDegrees(Sk.Yaw, Face + FMath::Clamp(Want, -45.f, 45.f)) / 16, -1.f, 1.f);
	SledThrottle = Sk.Speed() < 4 ? 1 : bRun && !Sk.bAir && Sk.Speed() > 13.5f ? -1 : 0;
	if (Sk.bAir)
	{
		Turned += FMath::Abs(FMath::FindDeltaAngleDegrees(LastYaw, Sk.Yaw));
		High = FMath::Max(High, Sk.Z - F.SurfaceAt(Sk.Pos.X, Sk.Pos.Y));
		SledSteer = Along > JumpAt && Turned < 300 ? 1.f : 0.f;
	}
	else Turned = 0;
	LastYaw = Sk.Yaw;
	Fast = FMath::Max(Fast, Sk.Speed());
	CamYaw = bRun ? 105 : 158;
	CamPitch = bRun ? -4 : -13;
	CamDist = bRun ? 17 : 13;
	if (DemoShot == 0 && Along > 190 && FMath::Abs(SledSteer) > 0.5f)
	{
		++DemoShot;
		const FVector2D Bk = Sk.Pos - Sk.Vel.GetSafeNormal() * 1.8;
		UE_LOG(LogTemp, Display, TEXT("DEMO ski turns: %.0f km/h, line %.2f m deep"), Sk.Speed() * 3.6f, F.BaseSnowAt(Bk.X, Bk.Y) + F.GroundAt(Bk.X, Bk.Y) - F.SurfaceAt(Bk.X, Bk.Y));
		Shoot(TEXT("70_ski.png"));
	}
	if (Along < JumpAt + 5) Entry = Sk.Speed();
	if (DemoShot == 1 && Sk.bAir && Along > JumpAt + 12) { ++DemoShot; Shoot(TEXT("71_skijump.png")); }
	if (DemoShot == 2 && !Sk.bAir)
	{
		++DemoShot;
		UE_LOG(LogTemp, Display, TEXT("DEMO ski jump: entry %.0f km/h, %.1f m, %.2f s, %.1f m high, %d degrees, %s, top speed %.0f km/h"), Entry * 3.6f, Sk.JumpLength, Sk.JumpTime, High, Sk.HalfTurns * 180,
			Sk.Fallen() ? TEXT("fell") : TEXT("landed"), Fast * 3.6f);
		DemoLast = DemoTime;
	}
	if (StopShot == 0 && DemoShot == 1 && Along > 262)
	{
		// Slam on a hockey stop, take its picture, and carry on.
		SledThrottle = -1;
		if (StopFrom < 0) { StopFrom = DemoTime; StopSpeed = Sk.Speed(); }
		if (DemoTime > StopFrom + 0.8f)
		{
			StopShot = 1;
			UE_LOG(LogTemp, Display, TEXT("DEMO hockey stop: from %.0f to %.0f km/h in 0.8 s"), StopSpeed * 3.6f, Sk.Speed() * 3.6f);
			Shoot(TEXT("72_stop.png"));
		}
	}
	if (DemoTime > 60 || (DemoShot == 3 && DemoTime > DemoLast + 1))
	{
		if (DemoShot < 3) UE_LOG(LogTemp, Display, TEXT("DEMO ski gave up at %.0f m, %.1f m/s, crashes %d, fast %.1f"), Along, Sk.Speed(), Sk.Crashes, Fast);
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::SkijorDemo(float Dt)
{
	// Behind the horse along a winding trail, weaving from side to side; then a friend behind the snowmobile.
	ASnowmobile& S = Puller();
	ASkier& K = *MySkis;
	static float Fast = 0, Longest = 0, Astray = 0, Wide = 0;
	static int32 Lost = 0;
	static int32 Spot = 0;
	FParse::Value(FCommandLine::Get(), TEXT("Spot="), Spot);
	static const bool bFree = FParse::Param(FCommandLine::Get(), TEXT("Free"));   // no trail: through the forest, and the horse has to find the way
	const FVector2D From = bFree ? FVector2D(-150, -1700) + FVector2D(110, 40) * Spot : FVector2D(-14, -1930);
	if (DemoTime == 0)
	{
		bHelp = false;
		if (!bFree)
		{
			Mode->Trails->Toggle(From);
			for (const FVector2D& P : { FVector2D(0, 70), FVector2D(35, 150), FVector2D(-10, 240), FVector2D(0, 330) }) Mode->Trails->Bend(From + P);
			Mode->Trails->Toggle(From + FVector2D(0, 330));
			for (const FVector2D& P : Mode->Trails->Trails.Last().Path) Mode->Scenery->Fell(P, 9, FVector2D(1, 0));
		}
		SwitchTo(EVehicle::Skis);
		K.PlaceAt(From, 90);
		ToggleRope();
		CamFollow = 90;
		CamSmooth = Here3() * 100;
		DemoTime = Dt;
		return;
	}
	const float Old = DemoTime;
	DemoTime += Dt;
	auto At = [&](float When) { return Old < When && DemoTime >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	CamDist = 13;
	CamPitch = -13;
	if (DemoTime < 20)
	{
		SledThrottle = TowPace < 13 ? 1 : 0;
		SledSteer = DemoTime > 5 && !bFree ? FMath::Sign(FMath::Sin((DemoTime - 5) * 1.9f)) : 0;
		CamYaw = DemoTime < 10 ? 0 : 60;
		// Alongside the horse, at a trot and then flat out.
		bFly = !bFree && (DemoTime < 3 || DemoTime > 14);
		if (bFly)
		{
			const FVector2D Side = FVector2D(-FMath::Sin(FMath::DegreesToRadians(S.Yaw)), FMath::Cos(FMath::DegreesToRadians(S.Yaw))) * -5.5;
			FlyPos = FlyShown = FVector(S.Pos + Side, S.Z + 1.5);
			CamYaw = 0;
			CamFollow = S.Yaw + 90;
			CamPitch = -3;
		}
		if (DemoTime < 3) SledThrottle = TowPace > 5 ? -1 : 0;
		if (bOnTrail)
		{
			double Off = 1e9;
			for (const FVector2D& P : Mode->Trails->Trails.Last().Path) Off = FMath::Min(Off, FVector2D::Distance(P, S.Pos));
			Astray = FMath::Max(Astray, (float)Off);
		}
		Wide = FMath::Max(Wide, (float)FMath::Abs((K.Pos - S.Pos) | FVector2D(-FMath::Sin(FMath::DegreesToRadians(S.Yaw)), FMath::Cos(FMath::DegreesToRadians(S.Yaw)))));
		if (At(8.4f)) Shoot(bFree ? TEXT("76_skijor_forest.png") : TEXT("77_skijor.png"));
		if (At(12.f) && !bFree) Shoot(TEXT("78_skijor_side.png"));
		if (At(2.6f) && !bFree) Shoot(TEXT("7a_horse_trot.png"));
		if (At(16.5f) && !bFree) Shoot(TEXT("7b_horse_gallop.png"));
		if (At(16.7f) && !bFree) Shoot(TEXT("7c_horse_gallop.png"));
	}
	if (At(20))
	{
		UE_LOG(LogTemp, Display, TEXT("DEMO skijor: top %.0f km/h, rope at most %.1f m, %.1f m out to the side, horse within %.1f m of the trail, lost the rope %d times, crashes: skier %d, horse %d, travelled %.0f m"), Fast * 3.6f, Longest, Wide, Astray, Lost, K.Crashes, S.Crashes, FVector2D::Distance(K.Pos, From));
		if (bFree) { FPlatformMisc::RequestExit(false); Mode = nullptr; return; }
		SwitchTo(EVehicle::Snowmobile);
		bFly = false;
		MySled->PlaceAt(From, 90);
		ToggleRope();
		CamFollow = 90;
		CamSmooth = Here3() * 100;
		Fast = Longest = Lost = 0;
		return;
	}
	if (DemoTime >= 20)
	{
		SledThrottle = DemoTime < 26 ? 0.5f : -1;
		SledSteer = 0.5f * FMath::Sin((DemoTime - 20) * 1.2f);
		if (DemoTime > 28) SledThrottle = 0;
		CamYaw = 150;
		if (At(24.5f)) Shoot(TEXT("79_friend.png"));
	}
	Fast = FMath::Max(Fast, K.Speed());
	Longest = FMath::Max(Longest, (float)FVector2D::Distance(S.Pos, K.Pos));
	if (!bRope)
	{
		if (!K.Fallen())
		{
			++Lost;
			UE_LOG(LogTemp, Display, TEXT("DEMO skijor took the rope again at %.1f s"), DemoTime);
			ToggleRope();
		}
	}
	if (DemoTime > 30)
	{
		UE_LOG(LogTemp, Display, TEXT("DEMO friend in tow: top %.0f km/h, rope at most %.1f m, now %.1f m behind at %.1f m/s, lost the rope %d times"), Fast * 3.6f, Longest, FVector2D::Distance(S.Pos, K.Pos), K.Speed(), Lost);
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::SoundDemo(float Dt)
{
	// A working routine that visits each thing the machine can be heard doing.
	const float Old = DemoTime;
	DemoTime += Dt;
	const float T = DemoTime;
	if (Old == 0)
	{
		bHelp = false;
		Pos = FVector2D(-10, -1885);
		Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
		BladeCmd = 0.3f;
	}
	struct FAct { float From, To; const TCHAR* Name; };
	static const FAct Acts[] = { { 0, 2.5f, TEXT("idle") }, { 2.5f, 3.7f, TEXT("lift blade") }, { 3.7f, 4.8f, TEXT("hold at the stop") }, { 4.8f, 6.8f, TEXT("lower blade") }, { 7.2f, 8.6f, TEXT("angle right, left") }, { 9.2f, 11, TEXT("tiller down") },
		{ 11, 15, TEXT("drive, blade up") }, { 15, 22, TEXT("push and till") }, { 22, 28, TEXT("push and till uphill") }, { 28, 31, TEXT("stop") } };
	const float Lift = T > 2.5f && T < 4.8f ? 0.7f : T > 4.8f && T < 6.8f ? -0.4f : T > 13.9f && T < 15 ? -0.7f : T > 28.2f && T < 29.4f ? 0.7f : 0;
	BladeCmd = FMath::Clamp(BladeCmd + Lift * Dt, T > 15 && T < 28.2f ? -0.06f : -0.35f, 1.1f);
	if (T > 15 && T < 28) BladeCmd = -0.06f;
	bEndStop = T > 3.7f && T < 4.8f;
	BladeAngle = FMath::Clamp(BladeAngle + (T > 7.2f && T < 7.9f ? 32 : T > 7.9f && T < 8.65f ? -32 : 0) * Dt, 0.f, MaxAngle);
	bTiller = T > 9.2f && T < 29;
	Throttle = T > 11 && T < 28 ? 1 : 0;
	Steer = T > 12.2f && T < 13.2f ? 0.5f : T > 13.2f && T < 14.2f ? -0.5f : 0;
	Range = 2;
	if (T >= 22 && Old < 22)
	{
		// Onto a proper climb, load and all.
		SettleGrains();
		Pos = FVector2D(-40, -1330);
		Yaw = TillerYaw = CamFollow = 90;
		Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
	}
	static float Kw = 0, Rp = 0, Sum[4] = {};
	for (int32 I = 0; I < 4; ++I) Sum[I] += KwParts[I];
	static int32 N = 0;
	Kw += EngineKw; Rp += 700 + 1300 * Heard.Rpm; ++N;
	for (const FAct& A : Acts)
		if (T >= A.To && Old < A.To)
		{
			UE_LOG(LogTemp, Display, TEXT("DEMO sound %-22s %4.0f kW  %4.0f rpm  valves %d  | tracks %.0f blade %.0f tiller %.0f oil %.0f"), A.Name, Kw / N, Rp / N, Heard.Valves, Sum[0] / N, Sum[1] / N, Sum[2] / N, Sum[3] / N);
			for (float& X : Sum) X = 0;
			Kw = Rp = 0;
			N = 0;
		}
	if (T > 31.5f)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::FlyDemo(float Dt)
{
	// Lays out a run from the air, lights it, and lands.
	const float Old = DemoTime;
	DemoTime += Dt;
	auto At = [&](float When) { return Old < When && DemoTime >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	auto ClickMid = [&](float Right)
	{
		const FRotator R(CamPitch, CamFollow + CamYaw + Right, 0);
		ClickWorld(FlyShown, R.Vector());
	};
	static double Real = 0;
	static int32 Frames = 0;
	if (Old == 0) bHelp = false;
	if (At(0.5f)) { SetTool(ETool::Trail); WidenTrail(18); }
	if (At(1.5f)) { UE_LOG(LogTemp, Display, TEXT("DEMO fly: %d, %.0f m over the ground"), bFly, FlyHeight); ClickMid(0); Real = FPlatformTime::Seconds(); Frames = 0; }
	++Frames;
	if (bFly) Fly(Dt, FVector2D(DemoTime > 1.6f && DemoTime < 7.5f ? 1 : 0, 0), DemoTime > 1.6f && DemoTime < 2.6f ? 0.7f : 0, DemoTime > 4 && DemoTime < 5);
	if (At(2.6f)) ClickMid(8);
	if (At(3.8f)) ClickMid(-8);
	if (At(5.2f)) ClickMid(6);
	if (At(6.4f)) ClickMid(-6);
	if (At(6.6f)) Shoot(TEXT("95_trail.png"));
	if (At(7.4f)) UE_LOG(LogTemp, Display, TEXT("DEMO flew %.0f m, height %.0f m, clearance %.0f m, %.1f ms per frame"), FVector2D::Distance(FVector2D(FlyPos), Here()), FlyHeight, FlyPos.Z - Mode->Terrain->Field.SurfaceAt(FlyPos.X, FlyPos.Y), (FPlatformTime::Seconds() - Real) * 1000 / Frames);
	if (At(7.6f)) { CancelClick(); UE_LOG(LogTemp, Display, TEXT("DEMO trails %d, still flying %d"), Mode->Trails->Trails.Num(), bFly); SetTool(ETool::Lamp); ClearTrail(0); }
	if (At(7.8f)) ClickMid(-14);
	if (At(8.0f)) ClickMid(14);
	if (At(8.2f)) ClickMid(0);
	if (DemoTime > 7.6f && DemoTime < 9.4f) { FVector P; if (RayGround(FlyShown, FRotator(CamPitch, CamFollow + CamYaw + 5, 0).Vector(), P)) ToolMove(P); }
	if (At(9.2f)) Shoot(TEXT("96_lamps.png"));
	if (At(9.45f)) { CamYaw += 180; CamPitch = -30; }
	if (At(9.7f)) { FlyPos.Y -= 60; FlyHeight = 100; }
	if (At(13.5f)) UE_LOG(LogTemp, Display, TEXT("DEMO trees felled %d, plan %.0f m wide"), Felled, Mode->Trails->Trails[0].Plan);
	if (At(14.f)) Shoot(TEXT("98_runs.png"));
	if (At(14.2f)) { SetTool(ETool::None); FlyPos = FVector(FVector2D(FlyPos), 0); EditTrail(0); FlyPos = FVector(Mode->Trails->Trails[0].Path[60] + FVector2D(0, 90), 0); FlyShown = FVector(FVector2D(FlyPos), 200); FlyHeight = 80; CamYaw += 180; CamPitch = -38; HotPoint = 2; }
	if (At(15.6f)) Shoot(TEXT("99_edit.png"));
	if (At(16.f)) { SetTool(ETool::None); UE_LOG(LogTemp, Display, TEXT("DEMO lamps %d, flying %d"), Mode->Gear->Lamps.Num(), bFly); }
	if (At(17.f)) Shoot(TEXT("97_landed.png"));
	if (DemoTime > 17.6f)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::WalkDemo(float Dt)
{
	const float Old = DemoTime;
	DemoTime += Dt;
	auto At = [&](float When) { return Old < When && DemoTime >= When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	AWalker& Me = *MyFeet;
	static FVector2D From;
	static int32 Steps0 = 0;
	auto Report = [&](const TCHAR* What, float Secs) { UE_LOG(LogTemp, Display, TEXT("DEMO %s: %.1f m/s, %d steps, firmness %.2f"), What, FVector2D::Distance(From, Me.Pos) / Secs, Me.Steps - Steps0, Me.Firmness); };
	auto Mark = [&] { From = Me.Pos; Steps0 = Me.Steps; };
	if (Old == 0)
	{
		bHelp = false;
		Pos = FVector2D(-10, -1885);
		Z = Mode->Terrain->Field.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
	}
	if (At(0.5f)) { GetInOrOut(); Mark(); }
	if (At(0.95f)) Shoot(TEXT("89_out.png"));
	SledThrottle = DemoTime > 1 && DemoTime < 11 ? 1 : 0;
	SledSteer = 0;
	Me.bRun = DemoTime > 5 && DemoTime < 8;
	if (At(2.2f)) CamYaw = -50;
	if (At(1.6f)) CamYaw = 30;   // the machine between camera and player
	if (At(1.2f)) Mark();
	if (At(2.0f)) Shoot(TEXT("90_walk.png"));
	if (At(5.0f)) { Report(TEXT("walking"), 3.8f); }
	if (At(5.5f)) Mark();
	if (At(7.0f)) Shoot(TEXT("91_run.png"));
	if (At(8.0f)) Report(TEXT("running"), 2.5f);
	if (At(8.2f)) Me.Hop();
	if (At(8.45f)) { UE_LOG(LogTemp, Display, TEXT("DEMO jump: %.2f m up, airborne %d"), Me.Z - Mode->Terrain->Field.SurfaceAt(Me.Pos.X, Me.Pos.Y), Me.bAir); }
	if (At(9.5f)) { CamPitch = -38; }
	if (At(10.8f)) Shoot(TEXT("92_prints.png"));
	if (At(11.5f)) { CamMode = 1; CamYaw += 180; CamPitch = -14; }
	if (At(12.3f)) Shoot(TEXT("93_eyes.png"));
	if (DemoTime > 13)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::SledDemo(float Dt)
{
	// Powder turns, then a run at a finished kicker.
	FSnowField& F = Mode->Terrain->Field;
	ASnowmobile& Sled = *MySled;
	static float Entry = 0, High = 0;
	if (DemoTime == 0)
	{
		bHelp = false;
		Pos = FVector2D(30, -1960);
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		FSnowDesign& D = Mode->Park->Preview;
		D.Origin = FVector2D(-10, -1880);
		D.Yaw = 90;
		D.Size = 1;
		Mode->Park->Place();
		const FSnowDesign& K = Mode->Park->Designs[0];
		for (int32 Pass = 0; Pass < 40; ++Pass)
			for (float A = 0; A < K.Length(); A += 0.25f)
				for (float L = -K.Reach(); L <= K.Reach(); L += 0.25f)
				{
					const FVector2D P = K.ToWorld(A, L);
					float H = 0;
					if (K.HeightAt(P, H) && H > F.SurfaceAt(P.X, P.Y)) F.Deposit(P, (H - F.SurfaceAt(P.X, P.Y)) * 0.02f, 0.95f);
				}
		SwitchTo(EVehicle::Snowmobile);
		Sled.PlaceAt(FVector2D(-22, -1930), 90);
	}
	DemoTime += Dt;
	const float T = DemoTime;
	auto At = [&](float When) { return T >= When && T - Dt < When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	SledThrottle = 1;
	SledSteer = 0;
	CamDist = 13;
	if (T < 6)
	{
		SledThrottle = 0.55f;
		SledSteer = T > 1.2f ? 0.8f * FMath::Sin((T - 1.2f) * 2.2f) : 0;
		CamYaw = 150;
		CamPitch = -16;
		if (At(4.6f)) Shoot(TEXT("60_sled.png"));
		return;
	}
	if (At(6))
	{
		const FVector2D Bk = Sled.Pos - Sled.Vel.GetSafeNormal() * 2.6;
		UE_LOG(LogTemp, Display, TEXT("DEMO sled in powder: %.0f km/h, rut depth %.2f m"), Sled.Speed() * 3.6f,
			F.BaseSnowAt(Bk.X, Bk.Y) + F.GroundAt(Bk.X, Bk.Y) - F.SurfaceAt(Bk.X, Bk.Y));
		Sled.PlaceAt(FVector2D(-10, -1938), 90);
		CamFollow = 90;
		CamSmooth = Here3() * 100;
		DemoLast = FPlatformTime::Seconds();
		DemoFrames = 0;
	}
	++DemoFrames;
	CamYaw = 100;
	CamPitch = -5;
	CamDist = 17;
	if (Sled.Pos.Y < -1873) Entry = Sled.Speed();
	if (Sled.bAir) High = FMath::Max(High, Sled.Z - F.SurfaceAt(Sled.Pos.X, Sled.Pos.Y));
	if (DemoShot == 0 && Sled.bAir && Sled.Pos.Y > -1868) { ++DemoShot; Shoot(TEXT("61_jump.png")); }
	if (DemoShot == 1 && !Sled.bAir)
	{
		++DemoShot;
		UE_LOG(LogTemp, Display, TEXT("DEMO sled jump: entry %.0f km/h, %.1f m long, %.2f s, %.1f m high, landed at %.0f km/h, %.1f ms per frame"), Entry * 3.6f, Sled.JumpLength, Sled.JumpTime, High, Sled.Speed() * 3.6f,
			(FPlatformTime::Seconds() - DemoLast) / DemoFrames * 1000);
		DemoLast = T;
	}
	if (DemoShot >= 1) SledThrottle = -0.5f;
	if (T > 20 || (DemoShot == 2 && T > DemoLast + 1))
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::GearDemo(float Dt)
{
	// A cannon at work by day, then a lit slope at night, switched on lamp by lamp.
	FSnowField& F = Mode->Terrain->Field;
	ASnowGear& Gear = *Mode->Gear;
	static FVector2D Pile;
	static float Before = 0;
	if (DemoTime == 0)
	{
		Pos = FVector2D(6, -1885);
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
		Gear.Towed = Gear.AddCannon(Pos - FVector2D(0, 7.5), 90);
		bHelp = false;
		BladeCmd = 1;
	}
	DemoTime += Dt;
	const float T = DemoTime;
	auto At = [&](float When) { return T >= When && T - Dt < When; };
	auto Shoot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false); };
	Range = 2;
	Throttle = T > 0.5f && T < 9 ? 1 : 0;
	Steer = T > 2 && T < 4.5f ? 0.6f : 0;
	CamYaw = T < 9 ? 140 : 65;
	CamPitch = -18;
	CamDist = T < 9 ? 15 : 26;
	if (At(6)) Shoot(TEXT("50_towing.png"));
	if (At(9))
	{
		Gear.Towed = INDEX_NONE;
		FSnowCannon& C = Gear.Cannons[0];
		C.Aim = 100;
		C.bOn = true;
		const float A = FMath::DegreesToRadians(C.Yaw + C.Aim);
		Pile = C.Pos + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 17;
		Before = F.SurfaceAt(Pile.X, Pile.Y);
		DemoLast = FPlatformTime::Seconds();
		DemoFrames = 0;
	}
	++DemoFrames;
	if (At(24)) Shoot(TEXT("51_cannon.png"));
	if (At(39))
	{
		UE_LOG(LogTemp, Display, TEXT("DEMO cannon: %.1f m3 in 30 s, pile %.2f m high, packed %.2f (powder 0, groomed 0.95), %.1f ms per frame"), Gear.Cannons[0].Made,
			F.SurfaceAt(Pile.X, Pile.Y) - Before, F.PackAt(Pile.X, Pile.Y), (FPlatformTime::Seconds() - DemoLast) / DemoFrames * 1000);
	}
	if (At(40))
	{
		// Eight lamps up both sides of a slope.
		Gear.Cannons[0].bOn = false;
		Mode->Sky->SetTime(3, true);
		for (int32 I = 0; I < 10; ++I)
		{
			const float X = I & 1 ? 9.f : -9.f, Y = -1420 + (I / 2) * 26 + (I & 1) * 13;
			Gear.AddLamp(FVector2D(-40 + X, Y), I & 1 ? 180 : 0);
		}
		Pos = FVector2D(-40, -1432);
		Yaw = TillerYaw = CamFollow = 90;
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
	}
	if (T > 40)
	{
		CamYaw = 14;
		CamPitch = -13;
		CamDist = 24;
	}
	if (At(42)) Gear.SwitchLamps(Pos);
	static int32 Last = 0;
	if (Gear.LitLamps() != Last)
	{
		Last = Gear.LitLamps();
		UE_LOG(LogTemp, Display, TEXT("DEMO lamp %d lit at %.2f s"), Last, T - 42);
	}
	if (At(43.6f)) Shoot(TEXT("52_lamps_half.png"));
	if (At(48.5f))
	{
		Shoot(TEXT("53_lamps_all.png"));
		DemoLast = FPlatformTime::Seconds();
		DemoFrames = 0;
	}
	if (At(50.5f)) UE_LOG(LogTemp, Display, TEXT("DEMO ten lamps lit: %.1f ms per frame"), (FPlatformTime::Seconds() - DemoLast) / FMath::Max(1, DemoFrames) * 1000);
	if (T > 51)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::StakeDemo(float Dt)
{
	// Four stakes over humps and dips on a hillside, driven on auto-steer until the lane is on grade.
	FSnowField& F = Mode->Terrain->Field;
	ASnowPark& Park = *Mode->Park;
	constexpr int32 Passes = 8;
	auto Report = [&](const TCHAR* When)
	{
		FGradeLine& G = Park.Lines[0];
		G.Measure(F);
		float Worst = 0, Mean = 0;
		for (const FVector& P : G.Curve)
		{
			const float E = FMath::Abs(F.SurfaceAt(P.X, P.Y) - P.Z);
			Worst = FMath::Max(Worst, E);
			Mean += E / G.Curve.Num();
		}
		const double T0 = FPlatformTime::Seconds();
		Park.Viewer = Here();
		Park.DrawGrade();
		UE_LOG(LogTemp, Display, TEXT("DEMO height map %s: %d points too high, %d too low, %d on grade, %.1f ms"), When, Park.High, Park.Low, Park.OnIt, (FPlatformTime::Seconds() - T0) * 1000);
		UE_LOG(LogTemp, Display, TEXT("DEMO stakes %s: %.0f%% on grade, average %.0f cm off, worst %.0f cm, imbalance %.4f"), When, G.OnGrade * 100, Mean * 100, Worst * 100,
			F.TotalSnowVolume() + F.Compacted() + Grains.LooseVolume() + Thrown[0] + Thrown[1] + Milled);
	};
	auto Begin = [&]
	{
		SettleGrains();
		const FGradeLine& G = Park.Lines[0];
		const FVector2D A(G.Curve[0]), D = (FVector2D(G.Curve[2]) - A).GetSafeNormal();
		Pos = A - D * 9;
		Yaw = TillerYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		Speed = 0;
		bAutoSteer = true;
	};
	if (DemoTime == 0)
	{
		const FVector2D At[] = { FVector2D(4, -1868), FVector2D(8, -1850), FVector2D(2, -1828), FVector2D(-6, -1808) };
		const FVector2D Humps[] = { FVector2D(6, -1859), FVector2D(4, -1838) };
		for (const FVector2D& P : At) Park.PlantStake(FVector(P, F.SurfaceAt(P.X, P.Y) - 0.3));
		for (const FVector2D& P : Humps) for (int32 I = 0; I < 40; ++I) F.Deposit(P + FVector2D(FMath::VRand()) * 1.5, 0.3f);
		Report(TEXT("before"));
		Begin();
		bHelp = false;
	}
	DemoTime += Dt;
	Range = 3;
	Throttle = 1;
	Steer = 0;
	BladeCmd = 0;
	bTiller = JumpPass == Passes - 1;
	CamYaw = JumpPass < Passes ? 150 : 180;
	CamPitch = JumpPass < Passes ? -18 : -20;
	CamDist = DemoShot == 3 ? 26 : 16;
	if (DemoShot == 3) { CamYaw = 196; CamPitch = -36; }
	if (DemoShot == 0 && JumpPass == 1 && Pos.Y > -1848)
	{
		++DemoShot;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots/40_stakes.png"), true, false);
	}
	if (JumpPass < Passes && !bAutoSteer)
	{
		++JumpPass;
		if (JumpPass == 1 || JumpPass == 4 || JumpPass == Passes) Report(*FString::Printf(TEXT("after pass %d"), JumpPass));
		if (JumpPass < Passes) Begin();
		else DemoLast = DemoTime;
	}
	if (JumpPass < Passes) return;
	Throttle = 0;
	if (DemoShot == 1 && DemoTime > DemoLast + 1.5f)
	{
		++DemoShot;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots/41_graded.png"), true, false);
	}
	if (DemoShot == 2 && DemoTime > DemoLast + 1.8f)
	{
		// Change the plan: one stake up, another down, so the map has something to say.
		++DemoShot;
		Park.MoveStake(0, 1, 0.7f);
		Park.MoveStake(0, 2, -0.5f);
		Park.DrawGrade();
		UE_LOG(LogTemp, Display, TEXT("DEMO height map after moving stakes: %d too high, %d too low, %d on grade"), Park.High, Park.Low, Park.OnIt);
	}
	if (DemoShot == 3 && DemoTime > DemoLast + 2.3f)
	{
		++DemoShot;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots/42_heights.png"), true, false);
	}
	if (DemoTime > DemoLast + 3.f)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::JumpDemo(float Dt)
{
	// Builds a jump the way a player would: gather snow on the way in, push it up the blueprint, back off, repeat.
	FSnowField& F = Mode->Terrain->Field;
	ASnowPark& Park = *Mode->Park;
	int32 Kind = 0;
	FParse::Value(FCommandLine::Get(), TEXT("Kind="), Kind);
	constexpr int32 Passes = 12;
	auto Start = [&]
	{
		const FSnowDesign& D = Park.Designs[0];
		const float Fan = ((JumpPass * 5) % Passes - (Passes - 1) * 0.5f) * 10.f;   // a fresh lane each time
		const float A = FMath::DegreesToRadians(D.Yaw + 180 + Fan);
		SettleGrains();
		Pos = D.ToWorld(-3, 0) + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 20;
		Yaw = TillerYaw = D.Yaw + Fan;
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		Speed = 0;
	};
	if (DemoTime == 0)
	{
		Park.Preview.Kind = (EFeature)FMath::Clamp(Kind, 0, 3);
		Park.Preview.Size = 1;
		Park.Preview.Origin = FVector2D(4, -1868);
		Park.Preview.Yaw = 90;
		Park.Place();
		Start();
		bHelp = false;
	}
	DemoTime += Dt;
	const FSnowDesign& D = Park.Designs[0];
	const FVector2D Q = D.ToLocal(Pos);
	const float Stop = bTiller ? D.Ramp() + 1.5f : D.Kind == EFeature::Kicker ? D.Ramp() - 3.2f : D.Length() - 1;
	const FVector2D Aim = Q.X < -4 ? D.ToWorld(-1, 0) : D.ToWorld(Q.X + 6, 0);
	const float Off = FMath::FindDeltaAngleDegrees(Yaw, FMath::RadiansToDegrees(FMath::Atan2(Aim.Y - Pos.Y, Aim.X - Pos.X)));
	Range = 3;
	Throttle = 1;
	Steer = FMath::Clamp(Off / 12, -1.f, 1.f);
	BladeCmd = -0.1f;
	bTiller = JumpPass >= Passes - 2;   // finish with the tiller, all the way over
	CamDist = 17;
	CamPitch = -16;
	CamYaw = D.Yaw + 125 - CamFollow;
	auto Shoot = [&](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false);
	};
	if (DemoShot == 0 && JumpPass == 0 && Q.X > -9) { ++DemoShot; Shoot(TEXT("30_plan.png")); }
	if (DemoShot == 1 && JumpPass == 5 && Q.X > 1) { ++DemoShot; Shoot(TEXT("31_building.png")); }
	if (JumpPass < Passes && Q.X > Stop)
	{
		Park.Designs[0].Measure(F);
		UE_LOG(LogTemp, Display, TEXT("DEMO %s pass %d: %.0f%% built, %.1f m3 missing, imbalance %.4f"), *D.Name(), JumpPass + 1, D.Built * 100, D.Missing,
			F.TotalSnowVolume() + F.Compacted() + Grains.LooseVolume() + Thrown[0] + Thrown[1] + Milled);
		if (++JumpPass < Passes) Start();
		else DemoLast = DemoTime;
	}
	if (JumpPass < Passes) return;
	// Back off for a look at the result.
	Throttle = Q.X > -9 ? -1 : 0;
	Steer = 0;
	BladeCmd = 1;
	CamYaw = D.Yaw + 60 - CamFollow;
	CamDist = 22;
	if (DemoShot == 2 && DemoTime > DemoLast + 7)
	{
		++DemoShot;
		float Worst = 0;
		for (float A = 0.5f; A < D.Ramp() - 0.5f; A += 0.25f)
		{
			const FVector2D P = D.ToWorld(A, 0);
			float H = 0;
			D.HeightAt(P, H);
			Worst = FMath::Max(Worst, FMath::Abs(F.SurfaceAt(P.X, P.Y) - H));
		}
		UE_LOG(LogTemp, Display, TEXT("DEMO %s finished: worst error along the ramp %.0f cm"), *D.Name(), Worst * 100);
		Shoot(TEXT("32_built.png"));
	}
	if (DemoTime > DemoLast + 8)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::PlowDemo(float Dt)
{
	// Close-ups of the blade working: a full push, a turn, then backing off the pile.
	FSnowField& F = Mode->Terrain->Field;
	if (DemoTime == 0)
	{
		Pos = FVector2D(8, -1893);
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
		bHelp = false;
		DemoLast = FPlatformTime::Seconds();
	}
	DemoTime += Dt;
	const double Now = FPlatformTime::Seconds();
	DemoReal += Now - DemoLast;
	DemoLast = Now;
	++DemoFrames;
	const float T = DemoTime;
	Range = 2;
	BladeCmd = T < 11 ? -0.12f : 0.f;
	Throttle = T < 1 ? 0 : T < 11 ? 1 : T < 14 ? -1 : 0;
	Steer = T > 7 && T < 11 ? 0.5f : 0;
	if (FParse::Param(FCommandLine::Get(), TEXT("Level")))
	{
		BladeCmd = 0;
		bTiller = true;
		FParse::Value(FCommandLine::Get(), TEXT("Lift="), BladeCmd);
		Steer = 0;
		if (T > 10.4f && !bTiltTested)
		{
			bTiltTested = true;
			const FVector2D F2(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw))), Rt(-F2.Y, F2.X);
			float Peak = 0, Bowl = 0, Rough = 0;
			// How far the lane's edges stand above a straight line across it, and how uneven it is overall.
			for (double A = -13; A < -7; A += 0.25)
			{
				auto H = [&](double L) { const FVector2D P = Pos + F2 * A + Rt * L; return F.SurfaceAt(P.X, P.Y); };
				const float Mid = (H(-0.5) + H(0) + H(0.5)) / 3;
				Bowl += ((H(-2.45) + H(2.45)) * 0.5f - Mid) / 24;
				const float Slope = (H(2) - H(-2)) / 4;
				for (double L = -2.25; L <= 2.25; L += 0.25) Rough = FMath::Max(Rough, FMath::Abs(H(L) - Mid - Slope * (float)L));
			}
			UE_LOG(LogTemp, Display, TEXT("DEMO lane: edges %.1f cm above the middle, worst bump %.1f cm"), Bowl * 100, Rough * 100);
			int32 Wide = 0, Rows = 0;
			for (double A = -12; A < -2; A += 0.25, ++Rows)
			{
				float Row = 0;
				for (double L = -8; L <= 8; L += 0.25)
				{
					if (FMath::Abs(L) < 2.3) continue;
					const FVector2D P = Pos + F2 * A + Rt * L;
					const float Over = F.SurfaceAt(P.X, P.Y) - F.GroundAt(P.X, P.Y) - F.BaseSnowAt(P.X, P.Y);
					Row = FMath::Max(Row, Over);
					Wide += Over > 0.05f;
				}
				Peak += Row;
			}
			UE_LOG(LogTemp, Display, TEXT("DEMO banks: %.2f m high, %.2f m wide each; floor %.2f m below the natural surface"), Peak / Rows, Wide * 0.125f / Rows,
				F.GroundAt(Pos.X, Pos.Y) + F.BaseSnowAt(Pos.X, Pos.Y) - F.SurfaceAt(Pos.X, Pos.Y));
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("Angled")))
	{
		BladeAngle = MaxAngle;
		BladeCmd = 0;
		Steer = 0;
		CamYaw = T < 5 ? 160 : 180;
		CamPitch = -28;
		if (T > 10 && !bTiltTested)
		{
			bTiltTested = true;
			// Snow standing above its natural level in a strip along each side of the cleared lane.
			const FVector2D F2(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw))), Rt(-F2.Y, F2.X);
			auto Bank = [&](double Side)
			{
				double V = 0;
				for (double A = -10; A < -2; A += 0.25)
					for (double L = 2.6; L < 7; L += 0.25)
					{
						const FVector2D P = Pos + F2 * A + Rt * Side * L;
						V += FMath::Max(0.f, F.SurfaceAt(P.X, P.Y) - F.GroundAt(P.X, P.Y) - F.BaseSnowAt(P.X, P.Y)) * Snow::CellArea;
					}
				return V;
			};
			UE_LOG(LogTemp, Display, TEXT("DEMO angled right: bank left %.2f m3, right %.2f m3"), Bank(-1), Bank(1));
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("Tilted")))
	{
		BladeTilt = -0.25f;
		BladeCmd = 0.1f;
		CamYaw = 180;
		CamPitch = -12;
		if (T > 6.4f && !bTiltTested)
		{
			bTiltTested = true;
			// Cat faces +Y here, so its right-hand side is -X. Measured just behind the blade, ahead of the tracks.
			const FVector E = Frame().TransformPosition(FVector(BladeX - 0.75, 0, 0));
			const FVector2D Rt(-FMath::Sin(FMath::DegreesToRadians(Yaw)), FMath::Cos(FMath::DegreesToRadians(Yaw)));
			auto H = [&](double S) { return F.SurfaceAt(E.X + Rt.X * S, E.Y + Rt.Y * S); };
			UE_LOG(LogTemp, Display, TEXT("DEMO tilt: cut slopes %.1f deg, blade %.1f deg"), FMath::RadiansToDegrees(FMath::Atan((H(2) - H(-2)) / 4)),
				FMath::RadiansToDegrees(FMath::Atan(BladeTilt + Frame().GetUnitAxis(EAxis::Y).Z)));
		}
	}
	CamYaw = T < 7 ? 145 : 125;
	CamPitch = -20;
	CamDist = 14;
	if (FParse::Param(FCommandLine::Get(), TEXT("Level")))
	{
		CamYaw = T < 4 ? 28 : T < 8 ? 62 : 10;
		CamPitch = -26;
		CamDist = 8.5f;
	}
	auto Shot = [&](int32 I, float At, const TCHAR* Name)
	{
		if (DemoShot != I || T < At) return;
		++DemoShot;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false);
		UE_LOG(LogTemp, Display, TEXT("DEMO %s v=%.2f load=%.2f grains=%d imbalance=%.4f avg=%.1f ms"), Name, Speed, Load, Grains.Num(),
			F.TotalSnowVolume() + F.Compacted() + Grains.LooseVolume() + Thrown[0] + Thrown[1] + Milled, DemoReal / DemoFrames * 1000);
		DemoReal = DemoFrames = 0;
	};
	Shot(0, 2.5f, TEXT("20_plow_start.png"));
	Shot(1, 6.5f, TEXT("21_plow_full.png"));
	Shot(2, 10.5f, TEXT("22_plow_turn.png"));
	Shot(3, 14.5f, TEXT("23_plow_pile.png"));
	if (T > 15)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::RutDemo(float Dt)
{
	// Tools up, from powder straight across a groomed lane and out again.
	FSnowField& F = Mode->Terrain->Field;
	const FVector2D Lane(8, -1868);
	if (DemoTime == 0)
	{
		FSnowTool L;
		L.Fwd = FVector2D(1, 0);
		L.HalfWidth = 2.9f;
		L.HalfLength = 0.45f;
		for (int32 Pass = -1; Pass <= 1; ++Pass)
			for (float X = -16; X < 16; X += 0.15f)
			{
				L.Center = Lane + FVector2D(X, Pass * 5.4f);
				F.Till(L);
			}
		Pos = FVector2D(8, -1893);
		Yaw = CamFollow = TillerYaw = 90;
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
		BladeCmd = 1;
		bHelp = false;
	}
	DemoTime += Dt;
	Range = 2;
	Throttle = Pos.Y < -1846 ? 1 : 0;
	Steer = Pos.Y < -1856 ? 0 : 0.5f;
	CamYaw = 158;
	CamPitch = -24;
	CamDist = 17;
	auto Shot = [&](int32 I, double Y, const TCHAR* Name)
	{
		if (DemoShot != I || Pos.Y < Y) return;
		++DemoShot;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / Name, true, false);
		UE_LOG(LogTemp, Display, TEXT("DEMO %s v=%.2f powder=%.2f rut powder=%.2f m groomed=%.3f m"), Name, Speed, Powder,
			F.SurfaceAt(8, -1886) - F.SurfaceAt(8 + TrackY, -1886), F.SurfaceAt(8, Lane.Y) - F.SurfaceAt(8 + TrackY, Lane.Y));
	};
	Shot(0, -1879, TEXT("10_ruts_powder.png"));
	Shot(1, -1859, TEXT("11_ruts_groomed.png"));
	Shot(2, -1848, TEXT("12_ruts_turn.png"));
	if (DemoShot == 3 && DemoFrames++ > 30)
	{
		FPlatformMisc::RequestExit(false);
		Mode = nullptr;
	}
}

void AGroomer::Demo(float Dt)
{
	if (FParse::Param(FCommandLine::Get(), TEXT("Ruts"))) return RutDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Plow"))) return PlowDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Jump"))) return JumpDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Stakes"))) return StakeDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Gear"))) return GearDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Sled"))) return SledDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Work"))) return SoundDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Walk"))) return WalkDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Fly"))) return FlyDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Ski"))) return SkiDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Skijor"))) return SkijorDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Rink")) || FParse::Param(FCommandLine::Get(), TEXT("Skate"))) return RinkDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Lifts"))) return LiftDemo(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("Ui"))) return UiDemo(Dt);
	FSnowField& F = Mode->Terrain->Field;
	if (DemoTime == 0)
	{
		Pos = FVector2D(-40, -1330);
		Z = F.SurfaceAt(Pos.X, Pos.Y);
		CamSmooth = FVector(Pos, Z) * 100;
		DemoLast = FPlatformTime::Seconds();
	}
	DemoTime += Dt;
	DemoReal += FPlatformTime::Seconds() - DemoLast;
	DemoLast = FPlatformTime::Seconds();
	++DemoFrames;
	const float T = DemoTime;

	// One entry per screenshot: when to take it and how the world is dressed beforehand.
	struct FStage { float At; const TCHAR* Name; TFunction<void()> Dress; };
	const FStage Stages[] = {
		{ 2, TEXT("00_start"), [&] {} },
		{ 13, TEXT("01_groom"), [&] { CamPitch = -18; } },
		{ 16, TEXT("02_front"), [&] { CamYaw = 150; CamPitch = -10; CamDist = 11; } },
		{ 21, TEXT("03_trail"), [&] { CamYaw = 180; CamPitch = -14; CamDist = 18; } },
		{ 25, TEXT("04_top"), [&] { if (Mode->Trails->Active()) Mode->Trails->Toggle(Pos); CamYaw = 0; CamMode = 2; } },
		{ 28, TEXT("05_cab"), [&] { CamMode = 1; CamPitch = -4; } },
		{ 31, TEXT("06_golden"), [&] { CamMode = 0; CamPitch = -3; CamDist = 15; CamYaw = 205; Mode->Sky->SetTime(1, true); } },
		{ 34, TEXT("07_night"), [&] { bLights = true; CamYaw = 25; CamPitch = -12; Mode->Sky->SetTime(3, true); } },
		{ 36, TEXT("08_map"), [&] { bMap = true; Mode->Sky->SetTime(0, true); } },
		{ 42, TEXT("09_snowfall"), [&] { bMap = false; Mode->Sky->bSnowing = true; } },
	};
	constexpr int32 Num = UE_ARRAY_COUNT(Stages);
	bHelp = T < 3;
	if (DemoShot < Num)
	{
		const FStage& S = Stages[DemoShot];
		// Dress a moment after the previous shot, since a capture lands a frame or two late.
		if (!bDemoDressed && T > (DemoShot ? Stages[DemoShot - 1].At + 0.4f : 0.f))
		{
			S.Dress();
			bDemoDressed = true;
		}
		if (T >= S.At)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / S.Name + TEXT(".png"), true, false);
			UE_LOG(LogTemp, Display, TEXT("DEMO %s pos=(%.1f %.1f %.1f) v=%.2f pitch=%.1f load=%.2f imbalance=%.4f m3 trails=%d lod=%d grains=%d avg=%.1f ms"), S.Name, Pos.X, Pos.Y, Z, Speed, PitchDeg, Load,
				Mode->Sky->bSnowing ? 0.0 : F.TotalSnowVolume() + Grains.LooseVolume() + Thrown[0] + Thrown[1] + Milled + F.Compacted(), Mode->Trails->Trails.Num(), Mode->Terrain->VisibleLevelAt(Pos), Grains.Num(), DemoReal / DemoFrames * 1000);
			DemoReal = DemoFrames = 0;
			++DemoShot;
			bDemoDressed = false;
		}
	}
	if (T > 2.5f)
	{
		bTiller = true;
		Range = 3;
		Throttle = 1;
		BladeCmd = T < 16 ? 0.f : T < 21 ? -0.05f : 0.03f;
		Steer = 0.35f * FMath::Sin(T * 0.4f);
		if (!Mode->Trails->Trails.Num()) Mode->Trails->Toggle(Pos);
	}
	if (DemoShot < Num || T < Stages[Num - 1].At + 0.5f) return;

	// Round-trip the save path as part of the run.
	const double Before = F.TotalSnowVolume();
	const int32 Pages = F.NumPages(), Trails = Mode->Trails->Trails.Num();
	TArray<uint8> Bytes;
	FMemoryWriter W(Bytes);
	F.Serialize(W);
	Mode->Scenery->Serialize(W);
	Mode->Trails->Serialize(W);
	FMemoryReader Rd(Bytes);
	F.Serialize(Rd);
	Mode->Scenery->Serialize(Rd);
	Mode->Trails->Serialize(Rd);
	const bool bOk = !Rd.IsError() && Pages == F.NumPages() && Trails == Mode->Trails->Trails.Num() && FMath::IsNearlyEqual(Before, F.TotalSnowVolume(), 0.01);
	UE_LOG(LogTemp, Display, TEXT("DEMO save round-trip: %s (%d pages, %d trails)"), bOk ? TEXT("OK") : TEXT("MISMATCH"), Pages, Trails);
	FPlatformMisc::RequestExit(false);
	Mode = nullptr;
}
