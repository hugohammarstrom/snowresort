#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Snowmobile.generated.h"

class ASnowGameState;
class FSnowGrains;
class USpotLightComponent;
class UStaticMeshComponent;

/** A light, quick sled that rides on, ruts and leaves the same snow as the groomer. Metres. Driven by AGroomer while the player is on it. */
UCLASS()
class ASnowmobile : public AActor
{
	GENERATED_BODY()
public:
	ASnowmobile();
	virtual void Init(ASnowGameState* InMode);
	virtual void Drive(float Dt, float Throttle, float Steer, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray);
	virtual void Pose(float Dt, bool bRidden, bool bLight);
	virtual void PlaceAt(const FVector2D& P, float InYaw);
	FTransform Frame() const;
	/** Where a rope is tied on, at the back. */
	virtual FVector Hitch() const { return Frame().TransformPosition(FVector(-1.55, 0, 0.5)); }
	void Serialize(FArchive& Ar);
	/** What another player needs to see this machine. Reading aims for it, and Coast gets there smoothly. */
	void Net(FArchive& Ar);
	virtual void Coast(float Dt);
	uint8 Placed = 0;             // counts the times it was put somewhere, rather than driven there
	uint16 Kicked = 0;            // counts grains thrown by the track, so others can throw as many
	void Kick(float Throttle, FSnowGrains& Grains);
	/** What loose snow bumps into. */
	struct FGrainMachine Shape() const;
	UPROPERTY() TObjectPtr<class AGroomer> Rig;   // whose it is

	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	float Z = 0, VelZ = 0, Yaw = 90;
	bool bOut = false;            // has been fetched from the garage
	bool bAir = false;
	bool bStepsGrains = true;     // loose snow moves once a step, however many machines are out
	float Speed() const { return Vel.Size(); }
	// The latest jump, for the HUD
	float JumpLength = 0, JumpTime = 0, BestJump = 0;
	int32 Jumps = 0, Crashes = 0;

protected:
	struct FGround { float Height = 0, Along = 0, Across = 0, Pack = 0, Ice = 0; };
	/** Turns input into speed along and across the heading, and a turn rate. */
	virtual void Control(float Dt, float Throttle, float Steer, const FGround& G, float& Fwd, float& Side);
	virtual void Landed(float Impact) {}
	virtual void Crashed() { ++Crashes; }
	/** Leaves its marks in the snow. */
	virtual void Mark(float Dt, float Throttle, FSnowGrains& Grains, TFunctionRef<void(const FVector&, const FVector&, float)> Spray);
	virtual void NetPose(FArchive& Ar);
	FVector2D AimPos = FVector2D::ZeroVector;
	float AimZ = 0, AimYaw = 0;
	FVector AimUp = FVector::UpVector;
	bool bLaunch = false;         // push off the ground this step

	UPROPERTY() TObjectPtr<ASnowGameState> Mode;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Rider;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Skis;
	UPROPERTY() TObjectPtr<USpotLightComponent> Lamp;
	FVector Up = FVector::UpVector;
	FVector2D TakeOff = FVector2D::ZeroVector;
	float YawRate = 0, Lean = 0, SteerShown = 0, AirTime = 0, Odo = 0, Thrown = 0, SprayDebt = 0, Squat = 0, ClimbHeld = 0;
	void Plane(const FVector2D& P, float& G, float& Along, float& Across) const;
};
