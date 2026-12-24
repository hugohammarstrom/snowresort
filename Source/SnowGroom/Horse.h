#pragma once
#include "CoreMinimal.h"
#include "Snowmobile.h"
#include "Horse.generated.h"

/** A horse and its rider, pulling a skier. Walks, trots and gallops, and leaves hoofprints. Shares ground contact and collisions with the snowmobile. */
UCLASS()
class AHorse : public ASnowmobile
{
	GENERATED_BODY()
public:
	AHorse();
	virtual void Init(ASnowGameState* InMode) override;
	virtual void Pose(float Dt, bool bOutNow, bool bLight) override;
	virtual void Coast(float Dt) override;
	/** The swingletree behind the hocks, where the traces meet. */
	virtual FVector Hitch() const override;
	static constexpr float TopSpeed = 16;   // m/s, flat out on packed snow
	int32 Steps = 0;              // hoofbeats so far
	float Firmness = 1;           // of the snow under the last one

protected:
	virtual void NetPose(FArchive& Ar) override;
	virtual void Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side) override;
	virtual void Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray) override;

private:
	// Legs: front left, front right, hind left, hind right
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Uppers;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Lowers;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Neck;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Tail;
	float Stride = 0, Amp = 0, Run = 0;           // Run: 0 at a trot, 1 at full gallop
	float Beat[4] = { 0.25f, 0.75f, 0, 0.5f };    // where in the stride each leg lands
};
