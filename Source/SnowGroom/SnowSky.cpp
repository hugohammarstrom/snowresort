#include "SnowSky.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshKit.h"

const ASnowSky::FLook ASnowSky::Looks[4] = {
	// Clear day
	{ FRotator(-36, 60, 0), FLinearColor(1.f, 0.94f, 0.82f), 5.2f, 1.15f, FLinearColor(0.07f, 0.24f, 0.62f), FLinearColor(0.50f, 0.70f, 0.90f), 0, 0.0035f },
	// Golden hour
	{ FRotator(-11, 20, 0), FLinearColor(1.f, 0.56f, 0.26f), 6.0f, 0.95f, FLinearColor(0.10f, 0.17f, 0.45f), FLinearColor(0.95f, 0.50f, 0.27f), 0, 0.005f },
	// Blue dusk
	{ FRotator(-14, -40, 0), FLinearColor(0.55f, 0.50f, 0.95f), 0.9f, 0.65f, FLinearColor(0.025f, 0.05f, 0.20f), FLinearColor(0.40f, 0.24f, 0.42f), 0.35f, 0.006f },
	// Night, moonlit
	{ FRotator(-42, 130, 0), FLinearColor(0.45f, 0.62f, 1.f), 0.32f, 0.55f, FLinearColor(0.006f, 0.012f, 0.045f), FLinearColor(0.03f, 0.055f, 0.13f), 1, 0.005f },
};

const TCHAR* ASnowSky::TimeName() const
{
	static const TCHAR* N[] = { TEXT("DAY"), TEXT("GOLDEN HOUR"), TEXT("DUSK"), TEXT("NIGHT") };
	return N[Time];
}

ASnowSky::ASnowSky()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
	RootComponent->SetMobility(EComponentMobility::Movable);

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>("Sun");
	Sun->SetupAttachment(RootComponent);
	Sun->DynamicShadowDistanceMovableLight = 45000;
	Sun->DynamicShadowCascades = 4;
	Sun->CascadeDistributionExponent = 3.2f;
	Sun->LightSourceAngle = 0.4f;
	Sun->bAtmosphereSunLight = false;

	SkyLight = CreateDefaultSubobject<USkyLightComponent>("SkyLight");
	SkyLight->SetupAttachment(RootComponent);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->SourceType = SLS_CapturedScene;
	SkyLight->bLowerHemisphereIsBlack = false;

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>("Fog");
	Fog->SetupAttachment(RootComponent);

	Post = CreateDefaultSubobject<UPostProcessComponent>("Post");
	Post->SetupAttachment(RootComponent);
	Post->bUnbound = true;

	Dome = CreateDefaultSubobject<UStaticMeshComponent>("Dome");
	Dome->SetupAttachment(RootComponent);
	Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Dome->SetCastShadow(false);

	Flakes = CreateDefaultSubobject<UInstancedStaticMeshComponent>("Flakes");
	Flakes->SetupAttachment(RootComponent);
	Flakes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flakes->SetCastShadow(false);
}

void ASnowSky::BeginPlay()
{
	Super::BeginPlay();
	// A sphere seen from inside: normals and winding face the centre.
	FMeshKit K;
	constexpr int32 U = 32, V = 16;
	auto P = [&](int32 I, int32 J)
	{
		const double A = 2 * PI * I / U, B = PI * J / V - PI / 2;
		return FVector(FMath::Cos(A) * FMath::Cos(B), FMath::Sin(A) * FMath::Cos(B), FMath::Sin(B)) * 200.0;
	};
	for (int32 J = 0; J < V; ++J)
		for (int32 I = 0; I < U; ++I) K.Quad(P(I, J), P(I + 1, J), P(I + 1, J + 1), P(I, J + 1), FColor::White, -P(I, J) - P(I + 1, J + 1));
	Dome->SetStaticMesh(K.Build(this, nullptr));
	Dome->SetWorldScale3D(FVector(100));
	DomeMat = UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Sky.M_Sky")), this);
	Dome->SetMaterial(0, DomeMat);

	FMeshKit F;
	F.Box(FVector::ZeroVector, FVector(0.022), FColor(255, 255, 255, 60), 0.008f, FVector2D(1, 1), FRotator(45, 45, 0));
	Flakes->SetStaticMesh(F.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Puff.M_Puff"))));
	FlakeXf.SetNum(1600);
	for (int32 I = 0; I < FlakeXf.Num(); ++I) FlakePos.Add(FVector(FMath::FRand(), FMath::FRand(), FMath::FRand()) * 3600.0);
	Flakes->AddInstances(FlakeXf, false, true);
	Flakes->SetVisibility(false);

	FPostProcessSettings& S = Post->Settings;
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Manual;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = false;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = 0;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 0.35f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.2f;
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(1.12, 1.12, 1.12, 1);
	S.bOverride_AmbientOcclusionIntensity = true;
	S.AmbientOcclusionIntensity = 0.5f;
	S.bOverride_AmbientOcclusionRadius = true;
	S.AmbientOcclusionRadius = 120;
	S.AddBlendable(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/PP_Toon.PP_Toon")), 1);
	SetTime(0, true);
}

void ASnowSky::SetTime(int32 T, bool bInstant)
{
	Time = T & 3;
	From = Now;
	Blend = bInstant ? 1 : 0;
	if (bInstant)
	{
		Now = Looks[Time];
		Apply();
		SkyLight->RecaptureSky();
	}
}

void ASnowSky::Apply()
{
	Sun->SetWorldRotation(Now.Sun);
	Sun->SetLightColor(Now.SunCol);
	Sun->SetIntensity(Now.SunInt * (1 - 0.6f * SnowAmount));
	SkyLight->SetIntensity(Now.Ambient);
	SkyLight->SetLowerHemisphereColor(Now.Horizon * 0.8f);
	const FLinearColor Overcast = FMath::Lerp(Now.Horizon, FLinearColor(0.6f, 0.68f, 0.76f) * Now.Horizon.GetLuminance() * 1.3f, 0.8f);
	const FLinearColor Horizon = FMath::Lerp(Now.Horizon, Overcast, SnowAmount);
	DomeMat->SetVectorParameterValue("Zenith", FMath::Lerp(Now.Zenith, Overcast * 0.8f, SnowAmount));
	DomeMat->SetVectorParameterValue("Horizon", Horizon);
	DomeMat->SetVectorParameterValue("SunDir", FLinearColor(-Now.Sun.Vector()));
	DomeMat->SetVectorParameterValue("SunCol", Now.SunCol * Now.SunInt * (1 - SnowAmount));
	DomeMat->SetScalarParameterValue("Stars", Now.Stars * (1 - SnowAmount));
	Fog->SetFogDensity(Now.Fog + 0.09f * SnowAmount);
	Fog->SetFogHeightFalloff(0.012f);
	Fog->SetFogInscatteringColor(Horizon);
	Fog->SetStartDistance(3000);
	Fog->SetFogMaxOpacity(0.92f);
	Fog->SetFogCutoffDistance(1500000);
}

void ASnowSky::Tick(float Dt)
{
	Super::Tick(Dt);
	const float OldSnow = SnowAmount;
	SnowAmount = FMath::FInterpConstantTo(SnowAmount, bSnowing ? 1 : 0, Dt, 0.3f);
	if (Blend < 1 || OldSnow != SnowAmount)
	{
		Blend = FMath::Min(1.f, Blend + Dt / 3);
		const FLook& To = Looks[Time];
		const float A = FMath::SmoothStep(0.f, 1.f, Blend);
		if (Blend < 1)
		{
			Now.Sun = FQuat::Slerp(From.Sun.Quaternion(), To.Sun.Quaternion(), A).Rotator();
			Now.SunCol = FMath::Lerp(From.SunCol, To.SunCol, A);
			Now.SunInt = FMath::Lerp(From.SunInt, To.SunInt, A);
			Now.Ambient = FMath::Lerp(From.Ambient, To.Ambient, A);
			Now.Zenith = FMath::Lerp(From.Zenith, To.Zenith, A);
			Now.Horizon = FMath::Lerp(From.Horizon, To.Horizon, A);
			Now.Stars = FMath::Lerp(From.Stars, To.Stars, A);
			Now.Fog = FMath::Lerp(From.Fog, To.Fog, A);
		}
		else Now = To;
		Apply();
		Recapture = FMath::Max(Recapture, 0.01f);
	}
	// The first capture can come before there is a sky to capture, above all for a guest, and leaves every shadow black.
	const float WasUp = Up;
	Up += Dt;
	for (const float At : { 0.3f, 2.f }) if (WasUp < At && Up >= At) Recapture = FMath::Max(Recapture, 0.4f);
	if (Recapture > 0 && (Recapture += Dt) > 0.4f)
	{
		SkyLight->RecaptureSky();
		Recapture = 0;
	}

	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
	Dome->SetWorldLocation(FVector(Cam.X, Cam.Y, 0));
	Flakes->SetVisibility(SnowAmount > 0);
	if (SnowAmount <= 0) return;
	// Flakes live in a box that wraps around the camera.
	const FVector Half(1800);
	for (int32 I = 0; I < FlakePos.Num(); ++I)
	{
		FlakePos[I] += FVector(140 + 40 * FMath::Sin(I * 1.7f), 60, -230 - (I % 7) * 22) * Dt;
		FVector D = FlakePos[I] - Cam + Half;
		for (int32 A = 0; A < 3; ++A) D[A] -= FMath::FloorToDouble(D[A] / 3600) * 3600;
		FlakePos[I] = Cam - Half + D;
		FlakeXf[I] = FTransform(FQuat::Identity, FlakePos[I], FVector(I < FlakePos.Num() * SnowAmount ? 1 : 0.001));
	}
	Flakes->BatchUpdateInstancesTransforms(0, FlakeXf, true, true, true);
}
