// Players seeing each other. Everyone drives their own machines and describes them twenty times a second; the others
// carry on along the last known course and ease into each new description.
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineSynth.h"
#include "EngineUtils.h"
#include "Groomer.h"
#include "Horse.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Skater.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowGear.h"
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
		for (AActor* A : { (AActor*)MySled, (AActor*)MySkis, (AActor*)MyHorse, (AActor*)MyFeet, (AActor*)MySkates }) if (A) A->Destroy();
	Super::EndPlay(Reason);
}

FVector2D AGroomer::Home() const { return Snow::BaseStation + FVector2D(4 - 8 * Bay, 0); }

/** What can be heard of a machine. Wind, distance and lamps are for each listener to work out. */
static float EngineDsp::FInputs::* const Sounds[] = {
	&EngineDsp::FInputs::Rpm, &EngineDsp::FInputs::Load, &EngineDsp::FInputs::Speed, &EngineDsp::FInputs::TrackL, &EngineDsp::FInputs::TrackR, &EngineDsp::FInputs::Drive,
	&EngineDsp::FInputs::Flow, &EngineDsp::FInputs::Pressure, &EngineDsp::FInputs::Relief, &EngineDsp::FInputs::Drum, &EngineDsp::FInputs::DrumLoad,
	&EngineDsp::FInputs::Cut, &EngineDsp::FInputs::Push, &EngineDsp::FInputs::Skis, &EngineDsp::FInputs::Hard, &EngineDsp::FInputs::StepHard };

/** Everything about the machines that can be seen or heard, in either direction. */
bool AGroomer::NetPose(FArchive& Ar)
{
	uint32 Count = PoseCount;
	uint8 On = (uint8)Vehicle();
	uint16 Is = bTiller | bLights << 1 | bWinch << 2 | bRope << 3 | bPartner << 4;
	uint8 Hold = Tied.IsValid() ? Tied->Bay + 1 : 0;
	FVector3f U(Up);
	Ar << Count << On << Is << Hold << Placed << Pos << Z << U << Yaw << Speed << YawRate << BladeLift << BladeTilt << BladeAngle << TillerYaw << Load;
	if (Ar.IsLoading())
	{
		if (Ar.IsError() || On > (uint8)EVehicle::Skates || (bPosed && int32(Count - PoseCount) <= 0)) return false;   // overtaken by a newer one
		PoseCount = Count;
		bRiding = On != (uint8)EVehicle::Groomer;
		bSkiing = On == (uint8)EVehicle::Skis;
		bWalking = On == (uint8)EVehicle::Foot;
		bSkating = On == (uint8)EVehicle::Skates;
		bTiller = Is & 1;
		bLights = Is & 2;
		bWinch = Is & 4;
		bRope = Is & 8;
		bPartner = Is & 16;
		Up = FVector(U).GetSafeNormal(1e-6, FVector::UpVector);
		AGroomer* Was = Tied.Get();
		Tied = nullptr;
		if (Hold && bSkiing)
			for (TActorIterator<AGroomer> It(GetWorld()); It; ++It) if (*It != this && It->Mode && It->Bay == Hold - 1) Tied = *It;
		if (AGroomer* Me = Mode->Groomer; Me && Tied.Get() != Was)
		{
			if (Tied.Get() == Me) Me->Say(PlayerName() + TEXT(" is on your rope - G lets it go"));
			else if (Was == Me && Me->Vehicle() == EVehicle::Snowmobile) Me->Say(PlayerName() + TEXT(" is off the rope"));
		}
	}
	if (Hold) Ar << Tug;
	if (!Hold || !(Tug >= 0 && Tug <= 45)) Tug = 0;
	if (bWinch) Ar << WinchAnchor;
	MySled->Net(Ar);
	if (bSkiing || bPartner) MySkis->Net(Ar);
	if (bSkiing && bPartner) MyHorse->Net(Ar);
	if (bWalking) MyFeet->Net(Ar);
	if (bSkating) MySkates->Net(Ar);

	// Loose snow: how much is heaped along the blade, and how much was thrown since the last time.
	Ar << Flung << Churned;
	if (!bRiding)
		for (int32 B = 0; B < FSnowGrains::Bins; ++B)
		{
			uint8 N = FMath::Min(255, Grains.Ahead[B]);
			Ar << N;
			if (Ar.IsLoading()) Grains.Want[B] = N;
		}

	EngineDsp::FInputs& H = Ar.IsLoading() ? Told : Heard;
	uint8 Machine = H.Machine, Valves = H.Valves, Steps = H.Steps, Left = (uint8)LeftRunning;
	Ar << Machine << Valves << Steps << Left;
	for (float EngineDsp::FInputs::* const S : Sounds)
	{
		FFloat16 V = H.*S;
		Ar << V;
		if (Ar.IsLoading()) H.*S = FMath::IsFinite(V.GetFloat()) ? FMath::Clamp(V.GetFloat(), -60.f, 60.f) : 0;
	}
	if (Ar.IsLoading())
	{
		H.Machine = FMath::Min<uint8>(Machine, 2);
		H.Valves = Valves;
		H.Steps = Steps;
		H.Rpm = FMath::Clamp(H.Rpm, 0.f, 1.2f);
		H.Load = FMath::Clamp(H.Load, 0.f, 1.2f);
	}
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
	const FVector Up0 = Up, Blade0(BladeLift, BladeTilt, BladeAngle);
	const float Z0 = Z, Yaw0 = Yaw, Tiller0 = TillerYaw;
	const uint8 Placed0 = Placed;
	auto Back = [&]
	{
		Pos = P0; Z = Z0; Yaw = Yaw0; TillerYaw = Tiller0; Up = Up0;
		BladeLift = Blade0.X; BladeTilt = Blade0.Y; BladeAngle = Blade0.Z;
	};
	FMemoryReader Ar(Bytes);
	if (!NetPose(Ar)) { Back(); return; }
	auto Sane = [](const FVector2D& P) { return FMath::Abs(P.X) <= Snow::WorldHalf && FMath::Abs(P.Y) <= Snow::WorldHalf; };
	if (!Sane(Pos) || !(FMath::Abs(Z) < 10000) || !FMath::IsFinite(Yaw) || !FMath::IsFinite(TillerYaw) || !(FMath::Abs(Speed) < 100) || !(FMath::Abs(YawRate) < 100) || !(FMath::Abs(Load) < 100)
		|| !(FMath::Abs(BladeLift) < 3) || !(FMath::Abs(BladeTilt) < 2) || !(FMath::Abs(BladeAngle) < 90) || !Sane(MySled->Pos) || !Sane(MySkis->Pos) || !Sane(MyHorse->Pos) || !Sane(MyFeet->Pos) || !Sane(MySkates->Pos))
	{
		Back();
		Speed = YawRate = Load = 0;
		return;
	}
	AimPos = Pos;
	AimZ = Z;
	AimYaw = Yaw;
	AimTiller = TillerYaw;
	AimUp = Up;
	AimBlade = FVector(BladeLift, BladeTilt, BladeAngle);
	const bool bJump = !bPosed || Placed != Placed0 || FVector2D::Distance(P0, Pos) > 15;
	bPosed = true;
	if (!bJump) Back();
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
	BladeLift += (AimBlade.X - BladeLift) * K;
	BladeTilt += (AimBlade.Y - BladeTilt) * K;
	BladeAngle += (AimBlade.Z - BladeAngle) * K;
	if (Vehicle() == EVehicle::Snowmobile) MySled->Coast(Dt);
	if (bSkiing && bPartner) MyHorse->Coast(Dt);
	if (bSkiing || bPartner) MySkis->Coast(Dt);
	if (bWalking) MyFeet->Coast(Dt);
	if (bSkating) MySkates->Coast(Dt);

	// Dust, where their own screen has it.
	const FTransform X = Frame();
	const FVector Fwd = X.GetUnitAxis(EAxis::X), Right = X.GetUnitAxis(EAxis::Y);
	const bool bTilling = !bRiding && Tilling();
	PuffDebt = FMath::Min(3.f, PuffDebt + Dt * ((bTilling ? 22.f : 0.f) + (!bRiding && Speed > 0.1f ? FMath::Min(18.f, Load * 8) : 0.f)));
	for (; PuffDebt > 1; PuffDebt -= 1)
	{
		const bool bRear = bTilling && FMath::FRand() < 0.5f;
		const FVector L = bRear ? FVector(-3.1, FMath::FRandRange(-2.6, 2.6), 0.4) : FVector(3.75, FMath::FRandRange(-2.8, 2.8), BladeLift + 0.3);
		Spray(X.TransformPosition(L), Fwd * Speed * (bRear ? -0.1 : 0.8) + Right * FMath::Sign(L.Y) * 0.6 + FVector(0, 0, 1.4), 0.21f);
	}
	if (bSkating && MySkates->Scrape() > 0.5f && FMath::FRand() < Dt * 40)
		Spray(FVector(MySkates->Pos, MySkates->Z + 0.04), FVector(MySkates->Vel, FMath::FRandRange(0.3, 1.6)), 0.09f);
	if (bRiding && !bWalking && !bSkating && !Ride().bAir && Ride().Speed() > 4 && FMath::FRand() < Dt * 25)
		Spray(FVector(Ride().Pos - Toward(Ride().Yaw) * (bSkiing ? 0.5 : 1.35), Ride().Z + 0.1), FVector(Ride().Vel * 0.3, FMath::FRandRange(0.8, 2.4)), bSkiing ? 0.13f : 0.2f);
}

/** Their machine, from where the player stands: fainter, duller and to one side. */
void AGroomer::Overhear(float Dt)
{
	const AGroomer* Me = Mode->Groomer;
	EngineDsp::FInputs& H = Heard;
	if (!Me || !Me->Mode || !bPosed) return;
	// Twenty reports a second would be heard as steps, so ease from one to the next.
	const float K = 1 - FMath::Exp(-18 * Dt);
	for (float EngineDsp::FInputs::* const S : Sounds) H.*S += (Told.*S - H.*S) * K;
	H.Machine = Told.Machine;
	H.Valves = Told.Valves;
	H.Steps = Told.Steps;
	const FVector E = Me->Ear(), Feet = Here3(), Engine = H.Machine == 0 ? FVector(Pos, Z) : H.Machine == 1 ? FVector(MySled->Pos, MySled->Z) : Feet;
	auto Loud = [&](const FVector& At, float Reach, float Half) { const float D = FVector::Distance(E, At); return FMath::Square(FMath::Clamp(1 - D / Reach, 0.f, 1.f)) / (1 + D / Half); };
	const float ByEngine = H.Machine == 2 ? 0 : 0.8f * Loud(Engine, 260, 14), ByFeet = 0.8f * Loud(Feet, 60, 5);
	FSoundPlace At;
	At.Volume = FMath::Max(ByEngine, ByFeet);
	H.Near = ByEngine / FMath::Max(1e-6f, At.Volume);
	H.StepNear = ByFeet / FMath::Max(1e-6f, At.Volume);
	H.Skis = Told.Skis * H.StepNear;
	const FVector To = (ByEngine >= ByFeet ? Engine : Feet) - E;
	// Beside the player it is all round them; further off it has a side.
	At.Pan = FVector::DotProduct(To, Me->Camera->GetRightVector()) / FMath::Max(12.0, To.Size());
	At.Clear = FMath::Clamp(1.1f / (1 + (float)To.Size() / 60), 0.2f, 1.f);
	Synth->Send(H, At);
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
		const double R = bWalking || bSkating ? 0.35 : 0.8;
		bool bHit = false;
		for (const float B : { 1.8f, -1.8f }) bHit |= Push(Me.Pos, O.Pos + Toward(O.Yaw) * B, 2.3 + R);
		if (O.bRiding) bHit |= Push(Me.Pos, O.Ride().Pos, (O.bWalking || O.bSkating ? 0.35 : 0.8) + R);
		if (O.bSkiing && O.bPartner) bHit |= Push(Me.Pos, O.MyHorse->Pos, 0.9 + R);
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

// --- Getting into each other's machines

FString AGroomer::WithinName() const
{
	AGroomer* Whose = nullptr;
	const FString What = Within(&Whose) == EVehicle::Groomer ? TEXT("groomer") : TEXT("snowmobile");
	return Whose && Whose != this ? Whose->PlayerName() + TEXT("'s ") + What : What;
}

bool AGroomer::FMachine::Serialize(FArchive& Ar)
{
	Ar << Pos << Up << Z << Yaw << TillerYaw << Lift << Cmd << Tilt << Angle << Range << bTiller << bOut << Cannon;
	auto Within = [](double V, double Most) { return FMath::Abs(V) <= Most; };   // false for NaN as well
	return !Ar.IsError() && Within(Pos.X, Snow::WorldHalf) && Within(Pos.Y, Snow::WorldHalf) && Within(Z, 10000) && Within(Yaw, 1000) && Within(TillerYaw, 1000)
		&& Within(Lift, 2) && Within(Cmd, 2) && Within(Tilt, 1) && Within(Angle, 90) && Up.IsNormalized() && Up.Z > 0;
}

AGroomer::FMachine AGroomer::Parked(EVehicle Machine) const
{
	FMachine M;
	if (Machine == EVehicle::Snowmobile)
	{
		const FTransform X = MySled->Frame();
		M.Pos = MySled->Pos; M.Z = MySled->Z; M.Yaw = MySled->Yaw; M.Up = X.GetUnitAxis(EAxis::Z); M.bOut = MySled->bOut;
		return M;
	}
	M.Pos = Pos; M.Z = Z; M.Yaw = Yaw; M.Up = Up; M.TillerYaw = TillerYaw;
	M.Lift = BladeLift; M.Cmd = BladeCmd; M.Tilt = BladeTilt; M.Angle = BladeAngle; M.Range = Range; M.bTiller = bTiller;
	const ASnowGear& Gear = *Mode->Gear;
	if (bLocal && Gear.Cannons.IsValidIndex(Gear.Towed)) M.Cannon = Gear.Cannons[Gear.Towed].Id;
	return M;
}

void AGroomer::Put(EVehicle Machine, const FMachine& M)
{
	if (Machine == EVehicle::Snowmobile)
	{
		MySled->PlaceAt(M.Pos, M.Yaw);
		MySled->bOut = M.bOut;
		MySled->SetActorHiddenInGame(!M.bOut);
		return;
	}
	Pos = AimPos = M.Pos;
	Z = AimZ = M.Z;
	Yaw = AimYaw = M.Yaw;
	TillerYaw = AimTiller = M.TillerYaw;
	Up = AimUp = M.Up;
	BladeLift = M.Lift; BladeTilt = M.Tilt; BladeAngle = M.Angle;
	AimBlade = FVector(M.Lift, M.Tilt, M.Angle);
	BladeCmd = M.Cmd;
	Range = FMath::Clamp(M.Range, 1, 3);
	bTiller = M.bTiller;
	Speed = YawRate = SlideRight = VelZ = 0;
	++Placed;
	if (bLocal) Mode->Gear->Towed = M.Cannon ? Mode->Gear->Cannons.IndexOfByPredicate([&](const FSnowCannon& C) { return C.Id == M.Cannon; }) : INDEX_NONE;
}

void AGroomer::Borrow(AGroomer& From, EVehicle Machine)
{
	if (Asked.IsValid()) return;
	Asked = &From;
	AskedFor = Machine;
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	uint8 K = (uint8)Machine;
	Ar << K;
	FMachine Mine = Parked(Machine);
	Mine.Serialize(Ar);
	Call(From, ECall::AskMachine, Bytes);
}

void AGroomer::Call(AGroomer& To, ECall What, const TArray<uint8>& Bytes)
{
	if (HasAuthority()) To.ClientCall(this, (uint8)What, Bytes);
	else ServerCall(&To, (uint8)What, Bytes);
}

void AGroomer::ServerCall_Implementation(AGroomer* To, uint8 What, const TArray<uint8>& Bytes)
{
	if (Bytes.Num() > 500) return;
	if (IsValid(To) && To != this && To->Mode) To->ClientCall(this, What, Bytes);
	else if ((ECall)What == ECall::AskMachine) ClientCall(To, (uint8)ECall::KeepMachine, Bytes);   // gone home in the meantime
}

void AGroomer::ClientCall_Implementation(AGroomer* From, uint8 What, const TArray<uint8>& Bytes)
{
	if (Mode && bLocal) Hear(From, (ECall)What, Bytes);
}

void AGroomer::Hear(AGroomer* From, ECall What, const TArray<uint8>& Bytes)
{
	if (What == ECall::KeepMachine)
	{
		if (Asked.IsValid() && Asked.Get() == From) Say(From->PlayerName() + TEXT(" is using that one"));
		Asked = nullptr;
		return;
	}
	if (!From || !From->Mode) return;
	if (What == ECall::TakeRope)
	{
		if (bSkiing && !bRope && !Tied.IsValid() && RopeMate() == From) Grab(*From);
		return;
	}
	if (What == ECall::DropRope)
	{
		if (Tied.Get() == From) LetGo(From->PlayerName() + TEXT(" let the rope go"));
		return;
	}
	FMemoryReader Ar(Bytes);
	uint8 K = 0;
	uint32 Count = 0;
	FMachine Theirs;
	Ar << K;
	if (What == ECall::GiveMachine) Ar << Count;
	const EVehicle Machine = (EVehicle)K;
	const bool bOk = Theirs.Serialize(Ar) && (Machine == EVehicle::Groomer || Machine == EVehicle::Snowmobile);
	if (What == ECall::AskMachine)
	{
		if (!bOk || InUse(Machine) || Asked.IsValid() || (Machine == EVehicle::Snowmobile && !MySled->bOut)) { Call(*From, ECall::KeepMachine); return; }
		TArray<uint8> Out;
		FMemoryWriter Aw(Out);
		FMachine Mine = Parked(Machine);
		Aw << K << PoseCount;
		Mine.Serialize(Aw);
		Put(Machine, Theirs);
		Call(*From, ECall::GiveMachine, Out);
		Say(From->PlayerName() + (Machine == EVehicle::Groomer ? TEXT(" took your groomer - theirs is yours now") : TEXT(" took your snowmobile - theirs is yours now")));
		return;
	}
	if (What != ECall::GiveMachine || Asked.Get() != From || Machine != AskedFor || !bOk) return;
	Asked = nullptr;
	const FMachine Mine = Parked(Machine);
	Put(Machine, Theirs);
	// Theirs is where mine was from this moment; anything they sent before they knew is out of date.
	From->Put(Machine, Mine);
	From->PoseCount = Count;
	SwitchTo(Machine, true);
	Say(FString::Printf(TEXT("In %s's %s"), *From->PlayerName(), Machine == EVehicle::Groomer ? TEXT("groomer") : TEXT("snowmobile")));
}
