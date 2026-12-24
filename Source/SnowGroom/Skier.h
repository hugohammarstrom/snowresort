#pragma once
#include "CoreMinimal.h"
#include "Snowmobile.h"
#include "Skier.generated.h"

/** The player on alpine skis: carves, tucks and hockey-stops. Shares ground contact, jumps and collisions with the snowmobile; gravity does the driving. */
UCLASS()
class ASkier : public ASnowmobile
{
	GENERATED_BODY()
public:
	ASkier();
	virtual void Init(ASnowGameState* InMode) override;
	virtual void Pose(float Dt, bool bRidden, bool bLight) override;
	virtual void PlaceAt(const FVector2D& P, float InYaw) override;
	void Hop() { bHop = true; }
	bool Fallen() const { return Down > 0; }
	/** How hard the poles are being pushed right now, 0..1. */
	float PolePush() const { return Thrust; }
	bool bTowed = false;          // holding on to a rope
	FVector TowAt = FVector::ZeroVector;   // its other end
	/** Where the rope meets the bar in their hands. */
	FVector Handle() const;
	int32 HalfTurns = 0;          // of the latest jump

protected:
	virtual void NetPose(FArchive& Ar) override;
	virtual void Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side) override;
	virtual void Landed(float Impact) override;
	virtual void Crashed() override;
	virtual void Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray) override;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Arms;
	UPROPERTY() TObjectPtr<UStaticMesh> PoleArms;
	UPROPERTY() TObjectPtr<UStaticMesh> TowArms;
	float Stroke = 0;             // 0..1 through one double-pole stroke
	float Thrust = 0, Swing = 0;  // Swing: arms, 1 reaching forward, -1 finished behind
	bool bPoling = false, bPlanted = false;
	bool bHop = false;
	float Down = 0, Spin = 0, Tuck = 0, Skid = 0, SkidSide = 1, Edge = 0, Hang = 0;
};
