#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowSky.generated.h"

class UInstancedStaticMeshComponent;

/** Sun, sky dome, fog, toon post-process, time of day and snowfall flakes. */
UCLASS()
class ASnowSky : public AActor
{
	GENERATED_BODY()
public:
	ASnowSky();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	void NextTime() { SetTime(Time + 1, false); }
	void SetTime(int32 T, bool bInstant);
	bool IsDark() const { return Time == 3; }
	const TCHAR* TimeName() const;

	int32 Time = 0;
	bool bSnowing = false;

private:
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<class USkyLightComponent> SkyLight;
	UPROPERTY() TObjectPtr<class UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<class UPostProcessComponent> Post;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Flakes;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> DomeMat;

	struct FLook { FRotator Sun; FLinearColor SunCol; float SunInt, Ambient; FLinearColor Zenith, Horizon; float Stars, Fog; };
	static const FLook Looks[4];
	FLook Now, From;
	float Blend = 1, Recapture = 0, Up = 0, SnowAmount = 0;
	TArray<FVector> FlakePos;
	TArray<FTransform> FlakeXf;
	void Apply();
};
