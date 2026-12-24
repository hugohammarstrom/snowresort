#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "EngineDsp.h"
#include "SnowGrains.h"
#include "Groomer.generated.h"

class ASnowGameState;
class UInstancedStaticMeshComponent;
class USpotLightComponent;

/** The snowcat. Motion is a custom tracked-vehicle model that rides directly on the FSnowField surface. Metres internally. */
UCLASS()
class AGroomer : public APawn
{
	GENERATED_BODY()
public:
	AGroomer();
	void Init(ASnowGameState* InMode, bool bInLocal);
	virtual void Tick(float Dt) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	/** Each player has machines of their own. */
	UPROPERTY() TObjectPtr<class ASnowmobile> MySled;
	UPROPERTY() TObjectPtr<class ASkier> MySkis;
	UPROPERTY() TObjectPtr<class AHorse> MyHorse;
	UPROPERTY() TObjectPtr<class AWalker> MyFeet;
	UPROPERTY() TObjectPtr<class ASkater> MySkates;
	// --- Other players. See GroomerNet.cpp
	UPROPERTY(Replicated) int32 Bay = 0;      // parking space at the base, and the player's number
	bool bLocal = true;                       // driven here, rather than shown the way someone else drives it
	FVector2D Home() const;
	FString PlayerName() const { return FString::Printf(TEXT("PLAYER %d"), Bay + 1); }
	void SaveState(FArchive& Ar);
	/** Lays all loose snow down, e.g. before saving. */
	void SettleGrains();
	FSnowGrains Grains;

	// Read by the HUD
	static constexpr float BladeCapacity = 7.f;
	static constexpr float MaxAngle = 25.f;   // degrees of yaw; positive casts snow to the right
	static constexpr float MaxTilt = 0.36f;   // slope across the blade, about 20 degrees; positive lifts the right end
	FVector2D Pos = FVector2D::ZeroVector;
	float Yaw = 90, Speed = 0, BladeLift = 0.6f, BladeCmd = 0.6f, BladeTilt = 0, BladeAngle = 0, Load = 0, PitchDeg = 0, Powder = 0;
	int32 Range = 2;
	bool bAutoSteer = false;
	bool bGuided = false;   // the blade is following a blueprint
	bool bTiller = false, bLights = false, bWinch = false, bMap = false, bHelp = true, bPaused = false, bSlipping = false;
	float WinchLength = 0;
	float Height() const { return Z; }
	bool Ready() const { return Mode != nullptr; }
	bool bRiding = false;            // off the groomer, on Ride()
	bool bSkiing = false;            // Ride() is the skis rather than the snowmobile
	bool bWalking = false;           // Ride() is their own two feet
	bool bSkating = false;           // Ride() is the skates
	class ASnowmobile& Ride() const;
	/** Where the player is, whichever machine they are on. */
	FVector Here3() const;
	FVector2D Here() const { return FVector2D(Here3()); }
	float HereYaw() const;
	// --- Mouse tools, also called by the HUD's buttons
	enum class ETool : uint8 { None, Jump, Stake, Trail, Lamp, Cannon, Pile, Remove, Rink, Lift, Reshape };
	enum class EPick : uint8 { None, Cannon, Lamp, Stake, Design, Sled, Groomer, Lift, Rink };
	enum class EAct : uint8 { Toggle, TurnLeft, TurnRight, Hitch, Raise, Lower, Follow, Snow, Use, Remove };
	enum class EVehicle { Groomer, Snowmobile, Skis, Foot, Skates };
	EVehicle Vehicle() const { return !bRiding ? EVehicle::Groomer : bWalking ? EVehicle::Foot : bSkating ? EVehicle::Skates : bSkiing ? EVehicle::Skis : EVehicle::Snowmobile; }
	/** The machine within reach of someone on foot, or Foot if there is none. It may be a friend's: then Whose says who. */
	EVehicle Within(AGroomer** Whose = nullptr, bool bEvenTaken = false) const;
	FString WithinName() const;
	/** Someone is driving it. */
	bool InUse(EVehicle Machine) const { return Machine == EVehicle::Groomer ? !bRiding : Vehicle() == EVehicle::Snowmobile; }
	void GetInOrOut();
	struct FPick
	{
		EPick Kind = EPick::None;
		int32 Index = 0, Line = 0;
		bool operator==(const FPick& O) const { return Kind == O.Kind && Index == O.Index && Line == O.Line; }
	};
	ETool Tool = ETool::None;
	FPick Hover, Selected;
	FVector ToolAt = FVector::ZeroVector;
	bool bMenu = false;              // title screen over the live mountain
	bool bToolAimed = false, bDrawingTrail = false;
	bool bPad = false;               // last touched a controller rather than the keyboard
	void SetTool(ETool To);
	void DoPick(EAct Act);
	bool PickAnchor(const FPick& P, FVector& Out) const;
	FString PickName(const FPick& P) const;
	/** Acts at the point a ray hits. False if there was nothing there to act on. */
	bool ClickWorld(const FVector& Origin, const FVector& Dir);
	void CancelClick();
	void SwitchTo(EVehicle To, bool bWalk = false);
	/** To the top of the given lift, or the nearest one. */
	void RideLift(int32 Lift = INDEX_NONE);
	/** Laces the skates on: where the player stands if that is ice, otherwise on the given rink or the nearest one. */
	void GoSkating(int32 Rink = INDEX_NONE);
	/** On foot, on ice. */
	bool CanLaceUp() const;
	// --- Skijoring: a rope from the horse, or the snowmobile, to the skis. See Skijoring.cpp
	bool bRope = false;              // held at both ends
	bool bPartner = false;           // someone else is out: riding the horse, or on skis behind the snowmobile
	bool bOnTrail = false;           // the horse is following a trail
	float TowPace = 0;               // m/s asked of the horse
	void ToggleRope();
	/** The friend whose snowmobile this skier is holding on to. Theirs to decide; the driver and everyone else hear of it. */
	TWeakObjectPtr<AGroomer> Tied;
	/** What G does with the rope right now, for the HUD. */
	FString RopeHint() const;
	/** Whatever is at the front end of the rope. */
	ASnowmobile& Puller() const;
	// --- Build mode: the view leaves the machine and flies
	bool bFly = false;
	void SetFly(bool bOn, bool bForTool = false);
	float FlyHeight = 0;             // metres over the ground, which it keeps to by itself
	/** The patch of ground being looked at: where the player is, or what they are flying over. */
	FVector2D Eye() const;
	void ToggleCannons();
	void ToggleLamps();
	void NextTime();
	void ToggleSnowfall();
	void TowHome();
	/** Trail being looked at or drawn, or INDEX_NONE. */
	int32 TrailHere() const;
	void WidenTrail(float Metres);
	// --- Editing a trail by its points
	void EditTrail(int32 Trail);     // again to stop
	bool Editing() const;
	void UndoEdit();
	int32 EditIndex = INDEX_NONE, HotPoint = INDEX_NONE, Grabbed = INDEX_NONE;
	TArray<TArray<FVector2D>> EditPast;
	/** The mouse button going down, moving and coming up along a ray. */
	void EditPress(const FVector& O, const FVector& D);
	void EditDrag(const FVector& O, const FVector& D);
	void EditRelease();
	bool EditRemove();
	/** Fells every tree on a trail, top to bottom. */
	void ClearTrail(int32 Trail);
	void ToggleWinch();
	int32 CamMode = 0;
	/** Another player added (1) or removed (-1) a thing at an index, so whatever is selected here may have moved. */
	void Shifted(EPick Kind, int32 Index, int32 By);
	void TrailGone(int32 Index);
	void Say(const FString& S) { Toast = S; ToastAge = 0; }

	FString Toast;
	float ToastAge = 99;

private:
	UPROPERTY() TObjectPtr<class UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Blade;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Arms;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Tiller;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Drum;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> GrainMesh;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> SkinMesh;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Cable;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rope;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cleats;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> Lamps;
	UPROPERTY() TObjectPtr<class UEngineSynth> Synth;
	UPROPERTY() TObjectPtr<ASnowGameState> Mode;
	UPROPERTY() TObjectPtr<class UMaterialParameterCollection> ViewParams;

	UFUNCTION(Server, Unreliable) void ServerPose(const TArray<uint8>& Bytes);
	UFUNCTION(NetMulticast, Unreliable) void OthersPose(const TArray<uint8>& Bytes);
	bool NetPose(FArchive& Ar);
	void TakePose(const TArray<uint8>& Bytes);
	void SendPose(float Dt);
	void Follow(float Dt);
	void FollowSnow(float Dt);
	void Overhear(float Dt);
	void KeepClear();
	/** Something said by one player to another, through the host. */
	enum class ECall : uint8 { AskMachine, GiveMachine, KeepMachine, TakeRope, DropRope };
	void Call(AGroomer& To, ECall What, const TArray<uint8>& Bytes = TArray<uint8>());
	void Hear(AGroomer* From, ECall What, const TArray<uint8>& Bytes);
	UFUNCTION(Server, Reliable) void ServerCall(AGroomer* To, uint8 What, const TArray<uint8>& Bytes);
	UFUNCTION(Client, Reliable) void ClientCall(AGroomer* From, uint8 What, const TArray<uint8>& Bytes);
	// Getting into a friend's machine swaps it for one's own, so everybody always has one of each.
	struct FMachine
	{
		FVector2D Pos = FVector2D::ZeroVector;
		FVector Up = FVector::UpVector;
		float Z = 0, Yaw = 0, TillerYaw = 0, Lift = 0, Cmd = 0, Tilt = 0, Angle = 0;
		int32 Range = 2;
		bool bTiller = false, bOut = true;
		uint32 Cannon = 0;               // on its hitch
		bool Serialize(FArchive& Ar);
	};
	FMachine Parked(EVehicle Machine) const;
	void Put(EVehicle Machine, const FMachine& To);
	void Borrow(AGroomer& From, EVehicle Machine);
	TWeakObjectPtr<AGroomer> Asked;      // for their machine; nothing here may move until they answer
	EVehicle AskedFor = EVehicle::Foot;
	uint8 Placed = 0;                    // counts the times the groomer was put somewhere, rather than driven there
	// Their loose snow, tumbling here: see FSnowGrains::bShadow
	uint16 Flung = 0, Churned = 0, SeenFlung = 0, SeenChurned = 0, SeenKicked = 0;
	EVehicle SnowFor = EVehicle::Foot;
	FTransform SnowFrom;
	float SnowMs = 0;                    // what it costs, a frame
	EngineDsp::FInputs Told;             // what their engine is doing, as last heard; Heard eases after it
	FVector AimBlade = FVector::ZeroVector;   // lift, tilt, angle
	float SincePose = 0;
	uint32 PoseCount = 0;
	bool bPosed = false;
	FVector2D AimPos = FVector2D::ZeroVector;
	float AimZ = 0, AimYaw = 0, AimTiller = 0;
	FVector AimUp = FVector::UpVector;
	friend struct FNetTest;

	float Z = 0, VelZ = 0, YawRate = 0, SlideRight = 0, Throttle = 0, Steer = 0, TillerDrop = 0;
	float TillerYaw = 90;   // world heading of the trailing tiller
	FVector2D TillerAt() const;
	FVector Up = FVector::UpVector;
	float Odo[2] = { 0, 0 };
	FVector WinchAnchor = FVector::ZeroVector;

	void Look(bool bHeld, const FVector2D& Cursor);
	bool bLooking = false;
	bool bFlyForTool = false;        // lands again when the tool is put away
	FVector FlyPos = FVector::ZeroVector, FlyVel = FVector::ZeroVector, FlyShown = FVector::ZeroVector;
	float FlyGround = 0, LandBlend = 0;
	FVector BeforeFly = FVector::ZeroVector;   // camera follow, yaw and pitch to come back to
	void Fly(float Dt, const FVector2D& Move, float Rise, bool bFast);
	FVector2D LookFrom = FVector2D::ZeroVector;
	float CamYaw = 0, CamPitch = -16, CamDist = 13, CamFollow = 90;
	FVector CamSmooth = FVector::ZeroVector;

	struct FPuff { FVector P, V; float Age, Life, Size; };
	TArray<FPuff> Puff;
	TArray<FTransform> PuffXf, CleatXf;
	int32 PuffCursor = 0;
	float PuffDebt = 0;

	void BuildMeshes();
	void ReadInput(float Dt);
	void Drive(float Dt);
	void Work(float Dt);
	// --- What the machine is doing, for the sound
	EngineDsp::FInputs Heard;
	float WasLift = 0, WasAngle = 0, WasTilt = 0, WasTiller = 0, WasSled = 0;
	float CutVol = 0, MillVol = 0, TrackForce = 0;   // m3, m3 and m/s2, gathered over the frame's steps
	float MoveFor[4] = {}, StillFor[4] = {};
	bool bMoving[4] = {}, bEndStop = false;
	float EngineKw = 0, KwParts[4] = {};   // tracks, blade, tiller, hydraulics
	void Listen(float Dt);
	FVector Ear() const { return bFly ? FlyShown : Here3(); }
	FVector Velocity() const;
	bool Tilling() const { return bTiller && Speed > 0.1f && TillerDrop > 0.9f; }
	FGrainMachine Shape() const;
	void FlingTrack(int32 Side);
	void FlingDrum(const FVector2D& At);
	float Thrown[2] = { 0, 0 };
	float Milled = 0;                 // torn out by the drum, not yet a whole grain
	float DrumAngle = 0, DrumRate = 0;
	TArray<FTransform> GrainXf;
	int32 GrainsShown = 0;
	void DrawSkin();
	void Pose(float Dt);
	void MoveCamera(float Dt);
	void Spray(const FVector& At, const FVector& Vel, float Size);
	FTransform Frame() const;   // metres
	void MouseInput(float Dt);
	bool RayGround(const FVector& O, const FVector& D, FVector& Out) const;
	void EachPick(TFunctionRef<void(FPick, const FVector&, float)> Fn) const;
	FPick PickAt(const FVector& O, const FVector& D) const;
	void ToolMove(const FVector& P);
	float ToolYaw(const FVector2D& P) const;
	void FinishTrail();
	float ToolTurn = 0;
	FVector2D RightFrom = FVector2D::ZeroVector;
	void GuideBlade(float Dt);
	FVector2D DropAt = FVector2D::ZeroVector;
	TArray<FVector2D> EditBefore;
	int32 PointAt(const FVector& O, const FVector& D) const;
	TArray<FVector2D> Clearing;      // points still to be cleared, next one last
	float ClearHalf = 0, ClearWait = 0;
	int32 Felled = 0;
	float DropLeft = 0;   // m3 still to fall from an ordered delivery
	void Reset();

	// Scripted run used by -GroomDemo to capture screenshots and check the simulation.
	float DemoTime = 0;
	int32 DemoShot = 0;
	bool bDemoDressed = false, bTiltTested = false;
	void Demo(float Dt);
	void JumpDemo(float Dt);
	void StakeDemo(float Dt);
	void FollowLine();
	void ToggleHitch();
	void GearDemo(float Dt);
	void SledDemo(float Dt);
	void SoundDemo(float Dt);
	void SkiDemo(float Dt);
	void SkijorDemo(float Dt);
	void DropRope(const TCHAR* Why);
	void EndTow();
	// The same rope between two players. Each works out the pull on their own end.
	AGroomer* RopeMate() const;
	bool Pulls(const AGroomer& O) const { return O.Tied.Get() == this && O.bSkiing; }
	void Grab(AGroomer& O);
	void LetGo(const FString& Why);
	void HangOn(float Dt);
	void FeelPull(float Dt);
	float Tug = 0;                   // how hard the rope pulls this skier, m/s2
	/** Both ends of the rope, and the pull between them. */
	void DriveTow(float Dt);
	void SteerDriver(float Dt);
	void DrawRope();
	/** The parked groomer is solid. */
	void KeepOff(ASnowmobile& R) const;
	float TowYaw = 0, DriverThrottle = 0, DriverSteer = 0, DriverStuck = 0, Dodge = 1;
	void UiDemo(float Dt);
	float SledThrottle = 0, SledSteer = 0;
	EVehicle LeftRunning = EVehicle::Groomer;   // idling where it was parked
	float PadHeld = 0;
	void WalkDemo(float Dt);
	void RinkDemo(float Dt);
	void LiftDemo(float Dt);
	void FlyDemo(float Dt);
	int32 JumpsSeen = 0, CrashesSeen = 0;
	float SledTop = 0;
	int32 JumpPass = 0;
	double RinkNet = 0;
	float StopFromPole = 0, StakeZ = 0, StakeCmd = 0;
	bool bPadTest = false, bSawOne = false, bFlowClick = false;
	int32 FlowWait = 0;
	FVector2D SledFrom = FVector2D::ZeroVector;
	bool bJumpBack = false;
	void RutDemo(float Dt);
	void PlowDemo(float Dt);
	void InputTest(float Dt);
	void RinkTest(float Dt);
	void LiftTest(float Dt);
	double DemoReal = 0, DemoLast = 0;
	int32 DemoFrames = 0;
};
