// Skijoring: a rope from a horse to the player on skis. Or from the snowmobile, with the player driving and a friend on skis.
#include "Components/InstancedStaticMeshComponent.h"
#include "Groomer.h"
#include "Horse.h"
#include "Skier.h"
#include "SnowGameMode.h"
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
}

ASnowmobile& AGroomer::Puller() const { return bSkiing ? static_cast<ASnowmobile&>(*Mode->Horse) : *Mode->Sled; }

void AGroomer::ToggleRope()
{
	if (!bRiding || bWalking) return;
	if (bRope)
	{
		DropRope(bSkiing ? TEXT("Let go of the rope - G to grab it again") : TEXT("Your friend let go - G to go again"));
		return;
	}
	ASnowmobile& Me = Ride();
	ASnowmobile& Other = bSkiing ? Puller() : *Mode->Skier;
	if (Me.bAir || ((bSkiing || bPartner) && Mode->Skier->Fallen()))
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
	const ASkier& K = *Mode->Skier;
	UE_LOG(LogTemp, Display, TEXT("Rope dropped: %s (%.1f m, puller %.1f m/s, skis %.1f m/s at %.0f degrees, at %.1f %.1f)"), Why, FVector2D::Distance(S.Pos, K.Pos), S.Speed(), K.Speed(), FMath::FindDeltaAngleDegrees(K.Yaw, YawTo(S.Pos - K.Pos)), K.Pos.X, K.Pos.Y);
	Say(Why);
}

void AGroomer::EndTow()
{
	bRope = bPartner = bOnTrail = false;
	TowPace = DriverThrottle = DriverSteer = 0;
	Mode->Horse->bOut = false;       // trots off home
	Mode->Sled->bStepsGrains = Mode->Skier->bStepsGrains = true;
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
		if (!Mode->Skier->bAir) TowYaw += SledSteer * 24 * Dt;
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
	ASkier& K = *Mode->Skier;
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
		// The skis swing back in behind when left alone, and cannot be turned away from the pull.
		const float Off = FMath::FindDeltaAngleDegrees(K.Yaw, YawTo(Line));
		if (FMath::Abs(SkiTurn) < 0.1f || (Off * SkiTurn < 0 && FMath::Abs(Off) > 65)) SkiTurn = FMath::Clamp(Off / 25, -1.f, 1.f);
		else if (Off * SkiTurn < 0 && FMath::Abs(Off) > 50) SkiTurn = 0;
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
			// An elastic rope can only pull. What is in front is several times the weight, and feels a fraction of it.
			const float Pull = FMath::Clamp(30 * Stretch + 6 * Apart, 0.f, 45.f);
			K.Vel += N * Pull * H;
			S.Vel -= N * Pull * (bSkiing ? 0.15f : 0.25f) * H;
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

void AGroomer::DrawRope()
{
	Rope->SetVisibility(bRope);
	if (!bRope) return;
	const FVector A = Puller().Hitch(), B = Mode->Skier->Handle();
	// Slack hangs down, as far as the snow.
	const double Span = FVector::Distance(A, B), Sag = FMath::Sqrt(0.375 * Span * FMath::Max(0.0, RopeLength - FVector2D::Distance(Puller().Pos, Mode->Skier->Pos))) + 0.05;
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
