// Skijoring: a rope from a horse to the player on skis. Or from the snowmobile, with the player driving and a friend on skis.
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Groomer.h"
#include "Horse.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowScenery.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"

namespace
{
	constexpr float RopeLength = 10, RopeGive = 2.5f;   // m, m of stretch before hands slip
	constexpr int32 RopeParts = 12;
	FVector2D Toward(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
	float YawTo(const FVector2D& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); }
	constexpr float SledFeels = 0.25f, HorseFeels = 0.15f;   // several times the weight, so they feel a share of the pull
	/** An elastic rope can only pull. In m/s2 on the skier. */
	float RopePull(float Stretch, float Apart) { return Stretch > 0 ? FMath::Clamp(30 * Stretch + 6 * Apart, 0.f, 45.f) : 0.f; }
	/** The skis swing back in behind the sled when left alone, and cannot be turned away from the pull. */
	float SwingIn(float Turn, float Off)
	{
		if (FMath::Abs(Turn) < 0.1f || (Off * Turn < 0 && FMath::Abs(Off) > 65)) return FMath::Clamp(Off / 25, -1.f, 1.f);
		return Off * Turn < 0 && FMath::Abs(Off) > 50 ? 0 : Turn;
	}
}

ASnowmobile& AGroomer::Puller() const { return bSkiing ? static_cast<ASnowmobile&>(*MyHorse) : *MySled; }

void AGroomer::ToggleRope()
{
	if (!bRiding || bWalking) return;
	if (bRope)
	{
		DropRope(bSkiing ? TEXT("Let go of the rope - G to grab it again") : TEXT("Your friend let go - G to go again"));
		return;
	}
	if (bSkiing && Tied.IsValid())
	{
		LetGo(TEXT("Let go of the rope - G to grab it again"));
		return;
	}
	if (Mode->Networked())
	{
		bool bAny = false;
		if (!bSkiing)
			for (TActorIterator<AGroomer> It(GetWorld()); It; ++It)
				if (Pulls(**It)) { Call(**It, ECall::DropRope); bAny = true; }
		if (bAny) return;
		// A friend within reach comes before anyone made up.
		if (AGroomer* O = RopeMate())
		{
			if (bSkiing) Grab(*O);
			else { Call(*O, ECall::TakeRope); Say(TEXT("Threw the rope to ") + O->PlayerName()); }
			return;
		}
	}
	ASnowmobile& Me = Ride();
	ASnowmobile& Other = bSkiing ? Puller() : *MySkis;
	if (Me.bAir || ((bSkiing || bPartner) && MySkis->Fallen()))
	{
		Say(TEXT("Wait until everyone is on their feet"));
		return;
	}
	const FVector2D Way = Toward(Me.Yaw) * (bSkiing ? 1 : -1), Off = Other.Pos - Me.Pos;
	// Taken up where it stands if it is already lined up, otherwise brought over.
	const bool bThere = Other.bOut && (bSkiing || bPartner) && Off.Size() > 3 && Off.Size() < RopeLength + 1 && (Off.GetSafeNormal() | Way) > 0.5;
	if (!bThere)
	{
		FVector2D P = Me.Pos + Way * (RopeLength - 1);
		Mode->Scenery->Collide(P, 1.2f, true);
		Mode->Gear->Collide(P, 1.2f);
		Other.PlaceAt(P, Me.Yaw);
		Other.Vel = Me.Vel;
		KeepOff(Other);
	}
	Me.bStepsGrains = true;
	Other.bStepsGrains = false;
	bRope = bPartner = true;
	bOnTrail = false;
	TowPace = FMath::Clamp(Me.Speed(), 7.f, AHorse::TopSpeed);
	TowYaw = Puller().Yaw;
	DriverStuck = 0;
	Say(bSkiing ? TEXT("Skijoring - W and S ask the horse for more or less speed, A/D carve, G lets go") : TEXT("A friend is on the rope behind you, G lets go"));
}

void AGroomer::DropRope(const TCHAR* Why)
{
	bRope = bOnTrail = false;
	TowPace = 0;
	const ASnowmobile& S = Puller();
	const ASkier& K = *MySkis;
	UE_LOG(LogTemp, Display, TEXT("Rope dropped: %s (%.1f m, puller %.1f m/s, skis %.1f m/s at %.0f degrees, at %.1f %.1f)"), Why, FVector2D::Distance(S.Pos, K.Pos), S.Speed(), K.Speed(), FMath::FindDeltaAngleDegrees(K.Yaw, YawTo(S.Pos - K.Pos)), K.Pos.X, K.Pos.Y);
	Say(Why);
}

void AGroomer::EndTow()
{
	bRope = bPartner = bOnTrail = false;
	Tied = nullptr;
	TowPace = DriverThrottle = DriverSteer = 0;
	MyHorse->bOut = false;       // trots off home
	MySled->bStepsGrains = MySkis->bStepsGrains = true;
}

void AGroomer::KeepOff(ASnowmobile& R) const
{
	const double D = FVector2D::Distance(R.Pos, Pos);
	if (D >= 2.9 || D < 0.01 || R.bAir) return;
	const FVector2D N = (R.Pos - Pos) / D;
	R.Pos = Pos + N * 2.9;
	R.Vel -= N * FMath::Min(0.0, R.Vel | N);
}

void AGroomer::SteerDriver(float Dt)
{
	const ASnowmobile& S = Puller();
	const float V = S.Speed();
	const bool bWas = bOnTrail;
	bOnTrail = false;
	// Along a trail if there is one; elsewhere the horse bends the way the skier carves.
	if (const int32 I = Mode->Trails->Nearest(S.Pos, bWas ? 25 : 12); I != INDEX_NONE)
	{
		const FTrail& T = Mode->Trails->Trails[I];
		int32 K = 0;
		for (int32 J = 1; J < T.Path.Num(); ++J) if (FVector2D::DistSquared(T.Path[J], S.Pos) < FVector2D::DistSquared(T.Path[K], S.Pos)) K = J;
		const FVector2D Dir = (T.Path[FMath::Min(K + 1, T.Path.Num() - 1)] - T.Path[FMath::Max(K - 1, 0)]).GetSafeNormal();
		const double Along = Dir | Toward(S.Yaw);
		const int32 Next = K + (Along > 0 ? 1 : -1) * FMath::CeilToInt((7 + V * 0.9f) / ATrailNetwork::Spacing);
		if (FMath::Abs(Along) > (bWas ? 0.1 : 0.5) && T.Path.IsValidIndex(Next))
		{
			bOnTrail = true;
			TowYaw = YawTo(T.Path[Next] - S.Pos);
			if (!bWas) Say(FString::Printf(TEXT("The horse follows %s"), *T.Name));
		}
	}
	if (!bOnTrail)
	{
		if (!MySkis->bAir) TowYaw += SledSteer * 24 * Dt;
		TowYaw = S.Yaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(S.Yaw, TowYaw), -60.f, 60.f);
	}

	// Look ahead for trees and the like, and take the opening nearest to the wanted way.
	const float Reach = 8 + V * 1.7f;
	auto Free = [&](float Way)
	{
		const FVector2D H = Toward(Way);
		for (float D = 2.5f; D < Reach; D += 1.5f)
		{
			FVector2D Q = S.Pos + H * D;
			if (FMath::Max(FMath::Abs(Q.X), FMath::Abs(Q.Y)) > Snow::PlayHalf - 5 || FVector2D::Distance(Q, Pos) < 4.5 || Mode->Scenery->Collide(Q, 1.5f, true) || Mode->Gear->Collide(Q, 1.5f)) return D;
		}
		return Reach;
	};
	float Best = Free(TowYaw), Way = TowYaw;
	for (const float A : { 10.f, 20.f, 32.f, 46.f, 62.f })
		for (const float Sd : { Dodge, -Dodge })
			if (Best < Reach)
				if (const float F = Free(TowYaw + Sd * A); F > Best)
				{
					Best = F;
					Way = TowYaw + Sd * A;
					if (F >= Reach) Dodge = Sd;   // stay with a side, rather than waver between two
				}

	const float Err = FMath::FindDeltaAngleDegrees(S.Yaw, Way), Fwd = S.Vel | Toward(S.Yaw);
	float Pace = TowPace / (1 + FMath::Abs(Err) / 60);
	if (Best < Reach) Pace = FMath::Min(Pace, FMath::Max(2.f, FMath::Sqrt(12 * FMath::Max(0.f, Best - 3))));
	DriverSteer = FMath::Clamp(Err / 16, -1.f, 1.f);
	DriverThrottle = Pace < 0.5f ? (Fwd > 0.6f ? -0.5f : 0.f) : FMath::Clamp((Pace - Fwd) * 0.6f + 0.15f, -0.6f, 1.f);

	DriverStuck = TowPace > 3 && V < 1 ? DriverStuck + Dt : FMath::Min(DriverStuck, 0.f);
	if (DriverStuck > 4)
	{
		DriverStuck = -10;
		Say(TEXT("The horse will not go on - hold A or D to turn, or G to let go"));
	}
}

void AGroomer::DriveTow(float Dt)
{
	ASnowmobile& S = Puller();
	ASkier& K = *MySkis;
	const FVector2D Line = S.Pos - K.Pos;
	const float Dist = Line.Size(), Closing = (K.Vel - S.Vel) | Line.GetSafeNormal();
	float SkiGas, SkiTurn = bSkiing ? SledSteer : 0;
	if (bSkiing)
	{
		if (bRope)
		{
			TowPace = FMath::Clamp(TowPace + SledThrottle * 6 * Dt, 0.f, AHorse::TopSpeed);
			SteerDriver(Dt);
			// Braking against a tight rope only wears out the arms.
			SkiGas = SledThrottle < 0 && (Dist < RopeLength - 0.5f || TowPace < 1) ? -1 : 0;
		}
		else
		{
			// Left without a skier the horse pulls up and waits.
			DriverSteer = 0;
			DriverThrottle = (S.Vel | Toward(S.Yaw)) > 0.6 ? -0.6f : 0;
			SkiGas = SledThrottle;
		}
	}
	else
	{
		DriverThrottle = SledThrottle;
		DriverSteer = SledSteer;
		SkiGas = !bRope || Dist < 4 || (Dist < RopeLength * 0.75f && Closing > 0.5f) ? -1 : 0;
	}
	if (bRope && !K.bAir)
	{
		SkiTurn = SwingIn(SkiTurn, FMath::FindDeltaAngleDegrees(K.Yaw, YawTo(Line)));
	}

	auto Throw = [this](const FVector& At, const FVector& V, float Size) { Spray(At, V, Size); };
	const float Fast = FMath::Max(S.Speed(), K.Speed());
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Max(Fast * Dt / 0.25f, Dt / 0.012f)), 1, 10);
	const float H = Dt / Steps, Room = bSkiing ? 2.4f : 1.9f;
	for (int32 I = 0; I < Steps; ++I)
	{
		S.Drive(H, DriverThrottle, DriverSteer, Grains, Throw);
		K.Drive(H, SkiGas, SkiTurn, Grains, Throw);
		const FVector2D D = S.Pos - K.Pos, N = D.GetSafeNormal();
		const float Stretch = D.Size() - RopeLength, Apart = (S.Vel - K.Vel) | N;
		if (bRope && Stretch > 0)
		{
			const float Pull = RopePull(Stretch, Apart);
			K.Vel += N * Pull * H;
			S.Vel -= N * Pull * (bSkiing ? HorseFeels : SledFeels) * H;
			// Swinging out is quicker than going straight, but legs only hold so much of it.
			if (K.Speed() > 1.35f * S.Speed() + 2) K.Vel *= FMath::Exp(-3 * H);
			if (Stretch > RopeGive) DropRope(bSkiing ? TEXT("The rope slipped out of your hands - G to grab it again") : TEXT("Your friend lost the rope - G to go again"));
		}
		if (D.Size() < Room && D.Size() > 0.01 && FMath::Abs(S.Z - K.Z) < 1.2f)
		{
			K.Pos = S.Pos - N * Room;
			K.Vel += N * FMath::Min(0.f, Apart);
		}
	}
	KeepOff(S);
	KeepOff(K);
	if (bRope && K.Fallen()) DropRope(bSkiing ? TEXT("Ouch! G to grab the rope again") : TEXT("Your friend fell - G to go again"));
}

// --- Between two players. The skier decides whether the rope is held and works out the pull, and the driver feels a share of it.

/** Someone near enough to pass the rope to, who is on the right machine for it. */
AGroomer* AGroomer::RopeMate() const
{
	AGroomer* Best = nullptr;
	double Near = RopeLength + 3;
	if (!bRiding || bWalking || !Mode->Networked()) return nullptr;
	for (TActorIterator<AGroomer> It(GetWorld()); It; ++It)
	{
		const AGroomer& O = **It;
		if (&O == this || !O.Mode || !O.bPosed || O.bPartner) continue;
		if (bSkiing ? O.Vehicle() != EVehicle::Snowmobile : !O.bSkiing || O.Tied.IsValid()) continue;
		const double D = FVector::Distance(Here3(), O.Here3());
		if (D < Near) { Near = D; Best = *It; }
	}
	return Best;
}

FString AGroomer::RopeHint() const
{
	if (bRope || Tied.IsValid()) return TEXT("let go");
	if (Mode->Networked())
	{
		if (!bSkiing) for (TActorIterator<AGroomer> It(GetWorld()); It; ++It) if (Pulls(**It)) return TEXT("let go");
		if (const AGroomer* O = RopeMate()) return (bSkiing ? TEXT("hold on to ") : TEXT("tow ")) + O->PlayerName();
	}
	return bSkiing ? TEXT("skijoring") : TEXT("tow skier");
}

void AGroomer::Grab(AGroomer& O)
{
	if (MySkis->Fallen() || MySkis->bAir)
	{
		Say(TEXT("Wait until everyone is on their feet"));
		return;
	}
	EndTow();
	Tied = &O;
	Tug = 0;
	Say(FString::Printf(TEXT("On %s's rope - A/D carve, S brakes when it is slack, G lets go"), *O.PlayerName()));
}

void AGroomer::LetGo(const FString& Why)
{
	Tied = nullptr;
	Say(Why);
}

/** Skiing behind a friend's snowmobile. */
void AGroomer::HangOn(float Dt)
{
	AGroomer& O = *Tied;
	const ASnowmobile& S = *O.MySled;
	ASkier& K = *MySkis;
	auto Throw = [this](const FVector& At, const FVector& V, float Size) { Spray(At, V, Size); };
	const FVector2D Line = S.Pos - K.Pos;
	const float Dist = Line.Size();
	const bool bSlack = Dist < RopeLength - 0.5f;
	float Gas = SledThrottle, Turn = SledSteer;
	if (!bSlack) Gas = Gas < 0 && S.Speed() < 1 ? -1 : 0;   // braking against a tight rope only wears out the arms
	if (!K.bAir && Dist > 2) Turn = SwingIn(Turn, FMath::FindDeltaAngleDegrees(K.Yaw, YawTo(Line)));
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Max(FMath::Max(S.Speed(), K.Speed()) * Dt / 0.25f, Dt / 0.012f)), 1, 10);
	const float H = Dt / Steps;
	float Stretch = 0, Pulled = 0;
	for (int32 I = 0; I < Steps; ++I)
	{
		K.Drive(H, Gas, Turn, Grains, Throw);
		const FVector2D D = S.Pos + S.Vel * (H * (I + 1 - Steps)) - K.Pos, N = D.GetSafeNormal();
		Stretch = D.Size() - RopeLength;
		if (Stretch <= 0) continue;
		const float Pull = RopePull(Stretch, (S.Vel - K.Vel) | N);
		K.Vel += N * Pull * H;
		Pulled += Pull / Steps;
		if (K.Speed() > 1.35f * S.Speed() + 2) K.Vel *= FMath::Exp(-3 * H);
	}
	Tug = FMath::FInterpTo(Tug, Pulled, Dt, 10);
	if (O.Vehicle() != EVehicle::Snowmobile) LetGo(O.PlayerName() + TEXT(" got off the snowmobile"));
	else if (K.Fallen()) LetGo(TEXT("Ouch! G to grab the rope again"));
	else if (Stretch > RopeGive + 1.5f) LetGo(TEXT("The rope slipped out of your hands - G to grab it again"));   // more give than alone: the other end is a moment old
}

/** The drag of friends on the rope. They say how hard it is: from here they look further behind than they are, by however long the news takes. */
void AGroomer::FeelPull(float Dt)
{
	if (!Mode->Networked()) return;
	ASnowmobile& S = *MySled;
	for (TActorIterator<AGroomer> It(GetWorld()); It; ++It)
	{
		if (!Pulls(**It)) continue;
		S.Vel -= (S.Pos - It->MySkis->Pos).GetSafeNormal() * It->Tug * SledFeels * Dt;
	}
}

void AGroomer::DrawRope()
{
	const bool bShow = bRope || (Tied.IsValid() && bSkiing);
	Rope->SetVisibility(bShow);
	if (!bShow) return;
	const ASnowmobile& Front = bRope ? Puller() : *Tied->MySled;
	const FVector A = Front.Hitch(), B = MySkis->Handle();
	// Slack hangs down, as far as the snow.
	const double Span = FVector::Distance(A, B), Sag = FMath::Sqrt(0.375 * Span * FMath::Max(0.0, RopeLength - FVector2D::Distance(Front.Pos, MySkis->Pos))) + 0.05;
	auto At = [&](int32 I)
	{
		const double T = double(I) / RopeParts;
		FVector P = FMath::Lerp(A, B, T) - FVector(0, 0, 4 * T * (1 - T) * Sag);
		if (I > 0 && I < RopeParts) P.Z = FMath::Max(P.Z, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + 0.03);
		return P;
	};
	TArray<FTransform> Xf;
	for (int32 I = 0; I < RopeParts; ++I)
	{
		const FVector P = At(I), D = At(I + 1) - P;
		Xf.Add(FTransform(D.Rotation(), P * 100, FVector(FMath::Max(0.01, D.Size()), 1, 1)));
	}
	if (Rope->GetInstanceCount() != RopeParts) { Rope->ClearInstances(); Rope->AddInstances(Xf, false, true); }
	else Rope->BatchUpdateInstancesTransforms(0, Xf, true, true, true);
}
