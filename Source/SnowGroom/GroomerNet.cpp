// Players seeing each other. Everyone drives their own machines and describes them twenty times a second; the others
// carry on along the last known course and ease into each new description.
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Groomer.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "Walker.h"

static FVector2D Toward(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }

void AGroomer::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AGroomer, Bay, COND_InitialOnly);
}

void AGroomer::EndPlay(const EEndPlayReason::Type Reason)
{
	// A friend going home takes their machines along. When the whole world closes, saving still needs them.
	if (Reason == EEndPlayReason::Destroyed)
		for (AActor* A : { (AActor*)MySled, (AActor*)MySkis, (AActor*)MyFeet }) if (A) A->Destroy();
	Super::EndPlay(Reason);
}

FVector2D AGroomer::Home() const { return Snow::BaseStation + FVector2D(4 - 8 * Bay, 0); }

/** Everything about the machines that can be seen, in either direction. */
bool AGroomer::NetPose(FArchive& Ar)
{
	uint32 Count = PoseCount;
	uint8 On = (uint8)Vehicle();
	uint16 Is = bTiller | bLights << 1 | bWinch << 2 | bRope << 3 | bPartner << 4;
	FVector3f U(Up);
	Ar << Count << On << Is << Pos << Z << U << Yaw << Speed << YawRate << BladeLift << BladeTilt << BladeAngle << TillerYaw << Load;
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || On > (uint8)EVehicle::Foot || (bPosed && int32(Count - PoseCount) <= 0)) return false;   // overtaken by a newer one
		PoseCount = Count;
		bRiding = On != (uint8)EVehicle::Groomer;
		bSkiing = On == (uint8)EVehicle::Skis;
		bWalking = On == (uint8)EVehicle::Foot;
		bTiller = Is & 1;
		bLights = Is & 2;
		bWinch = Is & 4;
		bRope = Is & 8;
		bPartner = Is & 16;
		Up = FVector(U).GetSafeNormal(1e-6, FVector::UpVector);
	}
	if (bWinch) Ar << WinchAnchor;
	MySled->Net(Ar);
	if (bSkiing || bPartner) MySkis->Net(Ar);
	if (bWalking) MyFeet->Net(Ar);
	return !Ar.IsError();
}

void AGroomer::SendPose(float Dt)
{
	if (!Mode->Networked() || (SincePose += Dt) < 0.05f) return;
	SincePose = 0;
	++PoseCount;
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	NetPose(Ar);
	if (HasAuthority()) OthersPose(Bytes);
	else ServerPose(Bytes);
}

void AGroomer::ServerPose_Implementation(const TArray<uint8>& Bytes)
{
	if (Bytes.Num() > 1000) return;
	OthersPose(Bytes);   // which also runs here
}

void AGroomer::OthersPose_Implementation(const TArray<uint8>& Bytes)
{
	if (Mode && !bLocal) TakePose(Bytes);
}

void AGroomer::TakePose(const TArray<uint8>& Bytes)
{
	const FVector2D P0 = Pos;
	const float Z0 = Z, Yaw0 = Yaw, Tiller0 = TillerYaw;
	const FVector Up0 = Up;
	FMemoryReader Ar(Bytes);
	if (!NetPose(Ar))
	{
		Pos = P0; Z = Z0; Yaw = Yaw0; TillerYaw = Tiller0; Up = Up0;
		return;
	}
	auto Sane = [](const FVector2D& P) { return FMath::Abs(P.X) <= Snow::WorldHalf && FMath::Abs(P.Y) <= Snow::WorldHalf; };
	if (!Sane(Pos) || !(FMath::Abs(Z) < 10000) || !FMath::IsFinite(Yaw) || !FMath::IsFinite(TillerYaw) || !(FMath::Abs(Speed) < 100) || !FMath::IsFinite(YawRate) || !(FMath::Abs(Load) < 100)
		|| !Sane(MySled->Pos) || !Sane(MySkis->Pos) || !Sane(MyFeet->Pos))
	{
		Pos = P0; Z = Z0; Yaw = Yaw0; TillerYaw = Tiller0; Up = Up0; Speed = YawRate = Load = 0;
		return;
	}
	AimPos = Pos;
	AimZ = Z;
	AimYaw = Yaw;
	AimTiller = TillerYaw;
	AimUp = Up;
	const bool bJump = !bPosed || FVector2D::Distance(P0, Pos) > 15;
	bPosed = true;
	if (bJump) return;
	Pos = P0; Z = Z0; Yaw = Yaw0; TillerYaw = Tiller0; Up = Up0;
}

void AGroomer::Follow(float Dt)
{
	if (!bPosed) return;
	const float K = 1 - FMath::Exp(-14 * Dt), Turn = FMath::RadiansToDegrees(YawRate) * Dt;
	const FVector2D Step = Toward(Yaw) * Speed * Dt;
	if (!bRiding)
	{
		AimPos += Step;
		AimYaw += Turn;
		Pos += Step;
		Yaw += Turn;
		Odo[0] += (Speed + YawRate * 1.5f) * Dt;
		Odo[1] += (Speed - YawRate * 1.5f) * Dt;
	}
	Pos += (AimPos - Pos) * K;
	Z += (AimZ - Z) * K;
	Yaw = FRotator::NormalizeAxis(Yaw + FMath::FindDeltaAngleDegrees(Yaw, AimYaw) * K);
	TillerYaw = FRotator::NormalizeAxis(TillerYaw + FMath::FindDeltaAngleDegrees(TillerYaw, AimTiller) * K);
	Up = FMath::Lerp(Up, AimUp, K).GetSafeNormal(1e-6, FVector::UpVector);
	if (Vehicle() == EVehicle::Snowmobile || (bSkiing && bPartner)) MySled->Coast(Dt);
	if (bSkiing || bPartner) MySkis->Coast(Dt);
	if (bWalking) MyFeet->Coast(Dt);

	// Dust, where their own screen has it.
	const FTransform X = Frame();
	const FVector Fwd = X.GetUnitAxis(EAxis::X), Right = X.GetUnitAxis(EAxis::Y);
	const bool bTilling = !bRiding && bTiller && Speed > 0.1f && TillerDrop > 0.9f;
	PuffDebt = FMath::Min(3.f, PuffDebt + Dt * ((bTilling ? 22.f : 0.f) + (!bRiding && Speed > 0.1f ? FMath::Min(18.f, Load * 8) : 0.f)));
	for (; PuffDebt > 1; PuffDebt -= 1)
	{
		const bool bRear = bTilling && FMath::FRand() < 0.5f;
		const FVector L = bRear ? FVector(-3.1, FMath::FRandRange(-2.6, 2.6), 0.4) : FVector(3.75, FMath::FRandRange(-2.8, 2.8), BladeLift + 0.3);
		Spray(X.TransformPosition(L), Fwd * Speed * (bRear ? -0.1 : 0.8) + Right * FMath::Sign(L.Y) * 0.6 + FVector(0, 0, 1.4), 0.21f);
	}
	if (bRiding && !bWalking && !Ride().bAir && Ride().Speed() > 4 && FMath::FRand() < Dt * 25)
		Spray(FVector(Ride().Pos - Toward(Ride().Yaw) * (bSkiing ? 0.5 : 1.35), Ride().Z + 0.1), FVector(Ride().Vel * 0.3, FMath::FRandRange(0.8, 2.4)), bSkiing ? 0.13f : 0.2f);
}

/** Their loose grains are not sent, only how much snow is on the blade: heap that much up in front of it. */
void AGroomer::ShowLoad()
{
	const int32 Want = bRiding ? 0 : FMath::Clamp(FMath::RoundToInt32(Load / FSnowGrains::Volume), 0, FMath::Min(FSnowGrains::BladeMax, GrainXf.Num()));
	const int32 Touched = FMath::Max(Want, GrainsShown);
	GrainsShown = Want;
	if (!Touched) return;
	const FTransform X = Frame();
	const float High = FMath::Clamp(FMath::Sqrt(Load * 0.3f), 0.15f, 1.3f);
	const FQuat Turn = FRotator(0, BladeAngle, 0).Quaternion();
	for (int32 I = 0; I < Want; ++I)
	{
		// Fixed places in the heap, so it swells and shrinks rather than flickers.
		FRandomStream R(I * 7919 + 13);
		const float Up01 = 1 - FMath::Sqrt(R.FRand());
		FVector P = X.TransformPosition(FVector(3.35, 0, 0) + Turn.RotateVector(FVector(0.15 + R.FRand() * High * 1.5f * (1 - Up01), R.FRandRange(-2.8, 2.8), 0)));
		P.Z = Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + High * Up01 + 0.03;
		GrainXf[I] = FTransform(FRotator(R.FRandRange(0, 360), R.FRandRange(0, 360), 0), P * 100, FVector(R.FRandRange(0.8f, 1.25f)));
	}
	GrainMesh->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(GrainXf.GetData(), Touched), true, true, true);
}

/** Other players' machines are solid. Everyone gives way on their own screen, the lighter one to the heavier. */
void AGroomer::KeepClear()
{
	if (!Mode->Networked() || bPaused) return;
	auto Push = [](FVector2D& Me, const FVector2D& Other, double Reach)
	{
		const FVector2D D = Me - Other;
		const double L = D.Size();
		if (L >= Reach || L < 1e-3) return false;
		Me = Other + D / L * Reach;
		return true;
	};
	for (TActorIterator<AGroomer> It(GetWorld()); It; ++It)
	{
		const AGroomer& O = **It;
		if (&O == this || !O.Mode || !O.bPosed) continue;
		if (!bRiding)
		{
			// Two circles each, narrow enough to groom in echelon.
			for (const float A : { 1.6f, -1.6f })
				for (const float B : { 1.6f, -1.6f })
				{
					FVector2D P = Pos + Toward(Yaw) * A;
					if (Push(P, O.Pos + Toward(O.Yaw) * B, 3.8)) { Pos = P - Toward(Yaw) * A; Speed *= 0.9f; }
				}
			continue;
		}
		ASnowmobile& Me = Ride();
		if (Me.bAir) continue;
		const double R = bWalking ? 0.35 : 0.8;
		bool bHit = false;
		for (const float B : { 1.8f, -1.8f }) bHit |= Push(Me.Pos, O.Pos + Toward(O.Yaw) * B, 2.3 + R);
		if (O.bRiding) bHit |= Push(Me.Pos, O.Ride().Pos, (O.bWalking ? 0.35 : 0.8) + R);
		if (O.MySled->bOut) bHit |= Push(Me.Pos, O.MySled->Pos, 0.8 + R);
		if (bHit) Me.Vel *= 0.85;
	}
}

void AGroomer::Shifted(EPick Kind, int32 Index, int32 By)
{
	Hover = FPick();
	if (Selected.Kind != Kind) return;
	int32& Mine = Kind == EPick::Stake ? Selected.Line : Selected.Index;
	if (By < 0 && Mine == Index) Selected = FPick();
	else if (Mine >= Index) Mine += By;
}

void AGroomer::TrailGone(int32 Index)
{
	if (EditIndex == INDEX_NONE || Index > EditIndex) return;
	if (Index < EditIndex) { --EditIndex; return; }
	Grabbed = HotPoint = INDEX_NONE;
	if (Tool == ETool::Reshape) SetTool(ETool::None);
	EditIndex = INDEX_NONE;
	Say(TEXT("Someone removed that trail"));
}
