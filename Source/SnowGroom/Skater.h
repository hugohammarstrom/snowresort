#pragma once
#include "CoreMinimal.h"
#include "Walker.h"
#include "Skater.generated.h"

/** The player on skates: strides, leans into turns, stops in a spray of ice and spins in the air. Off the ice the blades are only in the way. */
UCLASS()
class ASkater : public AWalker
{
	GENERATED_BODY()
public:
	ASkater();
	virtual void Init(ASnowGameState* InMode) override;
	virtual void Drive(float Dt, float Throttle, float Steer, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray) override { ASnowmobile::Drive(Dt, Throttle, Steer, Grains, Spray); }
	virtual void Pose(float Dt, bool bRidden, bool bLight) override;
	virtual void Coast(float Dt) override;
	virtual void PlaceAt(const FVector2D& P, float InYaw) override;
	void Jump() { bHop = true; }
	bool Fallen() const { return Down > 0; }
	bool OnIce() const { return Ice > 0.5f; }
	/** How loud the blades are, 0..1. */
	float Scrape() const;
	int32 HalfTurns = 0;          // of the latest jump

protected:
	virtual void NetPose(FArchive& Ar) override;
	virtual void Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side) override;
	virtual void Landed(float Impact) override;
	virtual void Crashed() override;
	virtual void Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray) override;

private:
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Blades;
	static constexpr float BladeH = 0.065f, FallTime = 1.6f;
	/** 0..1: how far leg I is into its push. The legs take turns. */
	float Push(int32 I) const;
	float Ice = 0, Glide = 0, Power = 0, Skid = 0, SkidSide = 1, Edge = 0, Down = 0, Spin = 0;   // Glide: 0..1 through one stride with each leg; Power: how hard
	bool bHop = false, bBack = false;
	/** The blades scratch the ice wherever this player is seen to skate. */
	void Carve();
	FVector Cut[2];
	bool bCutting[2] = { false, false };
};
