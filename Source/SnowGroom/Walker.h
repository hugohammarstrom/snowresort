#pragma once
#include "CoreMinimal.h"
#include "Snowmobile.h"
#include "Walker.generated.h"

/** The player on foot. Walks where the camera points, sinks into powder and leaves footprints in the same snow as everything else. */
UCLASS()
class AWalker : public ASnowmobile
{
	GENERATED_BODY()
public:
	AWalker();
	virtual void Init(ASnowGameState* InMode) override;
	virtual void Drive(float Dt, float Throttle, float Steer, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray) override;
	virtual void Pose(float Dt, bool bRidden, bool bLight) override;
	virtual void Coast(float Dt) override;
	void Hop() { bLaunch = !bAir; }
	float LookYaw = 0;            // forward means this way
	bool bRun = false;
	bool bHidden = false;         // seen through their own eyes
	int32 Steps = 0;              // footfalls so far
	float Firmness = 1;           // of the snow under the last one

protected:
	virtual void NetPose(FArchive& Ar) override;
	static constexpr float Thigh = 0.42f, Shin = 0.44f, Sole = 0.05f;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shins;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Arms;

private:
	float Stride = 0, Amp = 0, Sink = 0;
	/** Machines are solid, and shaped like machines rather than circles. */
	void KeepOut(FVector2D& At) const;
};
