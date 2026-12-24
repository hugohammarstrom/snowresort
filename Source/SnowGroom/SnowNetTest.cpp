#include "SnowNetTest.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "EngineSynth.h"
#include "Groomer.h"
#include "HAL/FileManager.h"
#include "Horse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryWriter.h"
#include "Skater.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowLift.h"
#include "SnowPark.h"
#include "SnowPlayerController.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"
#include "UnrealClient.h"
#include "Walker.h"

struct FNetTest
{
	float Clock = 0, Alone = 0, Gap = 0, Blade = 0;
	int32 Step = 0;
	bool bHost = false, bLead = false, bThird = false, bRide = false, bRink = false, bSaw = false;
	const FVector2D OldLamp = Snow::BaseStation + FVector2D(16, 10);

	static void Check(const TCHAR* What, bool bOk) { UE_LOG(LogTemp, Display, TEXT("TEST %s: %s"), What, bOk ? TEXT("OK") : TEXT("FAILED")); }
	bool At(int32 S, float T) { return Step == S && Clock >= T && ++Step; }
	static AGroomer* Other(ASnowGameState& M)
	{
		for (TActorIterator<AGroomer> It(M.GetWorld()); It; ++It) if (*It != M.Groomer && It->bPosed && (It->Bay || !FParse::Param(FCommandLine::Get(), TEXT("NetThird")))) return *It;
		return nullptr;
	}
	static int32 LampAt(ASnowGameState& M, const FVector2D& P) { return M.Gear->Lamps.IndexOfByPredicate([&](const FSlopeLamp& L) { return FVector2D::Distance(FVector2D(L.Pos), P) < 0.5; }); }
	static int32 TrailTo(ASnowGameState& M, const FVector2D& P) { return M.Trails->Trails.IndexOfByPredicate([&](const FTrail& T) { return FVector2D::Distance(T.Path.Last(), P) < 1; }); }
	/** The state of the hill as numbers, for Tools/nettest.sh to compare between the two games. */
	static void Dump(ASnowGameState& M, const TCHAR* Who)
	{
		FString Out;
		const FSnowField& F = M.Terrain->Field;
		// Round the base, and round wherever anyone has been driving.
		TArray<FVector2D> Spots = { Snow::BaseStation + FVector2D(0, 25) };
		for (TActorIterator<AGroomer> It(M.GetWorld()); It; ++It) { Spots.Add(It->Pos); Spots.Add(It->Here()); }
		for (const FRink& R : M.Rink->Rinks) Spots.Add(R.Pos);
		TSet<FIntPoint> Done;
		for (const FVector2D& Spot : Spots)
			for (int32 J = -120; J <= 120; ++J)
				for (int32 I = -120; I <= 120; ++I)
				{
					const FIntPoint C(FMath::RoundToInt32(Spot.X / Snow::Cell) + I, FMath::RoundToInt32(Spot.Y / Snow::Cell) + J);
					bool bHad = false;
					Done.Add(C, &bHad);
					if (bHad) continue;
					const FVector2D P = FVector2D(C) * Snow::Cell;
					Out += FString::Printf(TEXT("S %d %d %.4f %.3f %.3f\n"), C.X, C.Y, F.SurfaceAt(P.X, P.Y), F.GroomAt(P.X, P.Y), F.PackAt(P.X, P.Y));
				}
		TArray<FString> T;
		for (const FSnowCannon& C : M.Gear->Cannons) T.Add(FString::Printf(TEXT("cannon %.2f %.2f %.1f %d"), C.Pos.X, C.Pos.Y, C.Aim, C.bOn));
		for (const FSlopeLamp& L : M.Gear->Lamps) T.Add(FString::Printf(TEXT("lamp %.2f %.2f %.1f"), L.Pos.X, L.Pos.Y, L.Yaw));
		for (const FSnowDesign& D : M.Park->Designs) T.Add(FString::Printf(TEXT("design %s %.2f %.2f"), *D.Name(), D.Origin.X, D.Origin.Y));
		for (const FGradeLine& L : M.Park->Lines) T.Add(FString::Printf(TEXT("line %d %.2f"), L.Stakes.Num(), L.Stakes.Last().Z));
		for (const FTrail& R : M.Trails->Trails) T.Add(FString::Printf(TEXT("trail %d %.1f %.2f"), R.Path.Num(), R.Plan, R.Path.Last().Y));
		for (const FRink& R : M.Rink->Rinks) T.Add(FString::Printf(TEXT("rink %.2f %.2f %.3f %d %d"), R.Pos.X, R.Pos.Y, R.Z, R.Size, (int32)R.Stage()));
		for (const FLift& L : M.Lifts->Lifts) T.Add(FString::Printf(TEXT("lift %d %.2f %.2f %.2f %.2f %d, %d posts"), (int32)L.Kind, L.Bottom.X, L.Bottom.Y, L.Top.X, L.Top.Y, L.bOn, L.Posts.Num()));
		T.Add(FString::Printf(TEXT("weather %d %d %d"), M.Sky->Time, M.Sky->bSnowing, M.Gear->bLampsOn));
		TArray<uint8> Trees;
		{
			FMemoryWriter Ar(Trees);
			M.Scenery->Serialize(Ar);
		}
		T.Add(FString::Printf(TEXT("trees %d %08x"), Trees.Num(), FCrc::MemCrc32(Trees.GetData(), Trees.Num())));
		T.Sort();
		for (const FString& S : T) Out += S + TEXT("\n");
		FString Name;
		FParse::Value(FCommandLine::Get(), TEXT("NetOut="), Name);
		FFileHelper::SaveStringToFile(Out, *(FPaths::ProjectSavedDir() / TEXT("NetTest") / Name / Who + TEXT(".txt")));
	}

	/** Plays a second of what this player hears of a friend. Loudness in the left and right ear. */
	static FVector2f Listen(const AGroomer& Friend, const FSoundPlace* Place = nullptr)
	{
		UEngineSynth* S = NewObject<UEngineSynth>();
		int32 Rate = 48000;
		S->Init(Rate);
		S->Send(Friend.Heard, Place ? *Place : Friend.Synth->SharedAt);
		TArray<float> Out;
		Out.SetNumZeroed(Rate * 2);
		const double T0 = FPlatformTime::Seconds();
		for (int32 I = 0; I < Out.Num(); I += 960) S->OnGenerateAudio(&Out[I], 960);
		const double Ms = (FPlatformTime::Seconds() - T0) * 1000;
		FVector2f Sum(0, 0);
		for (int32 I = Rate; I < Out.Num(); I += 2) Sum += FVector2f(Out[I] * Out[I], Out[I + 1] * Out[I + 1]);
		Sum = FVector2f(FMath::Sqrt(Sum.X / (Rate / 2)), FMath::Sqrt(Sum.Y / (Rate / 2)));
		UE_LOG(LogTemp, Display, TEXT("NETTEST heard machine %d at rpm %.2f load %.2f: volume %.2f pan %.2f, level %.3f left %.3f right, %.1f ms a second"), Friend.Heard.Machine, Friend.Heard.Rpm, Friend.Heard.Load,
			S->SharedAt.Volume, S->SharedAt.Pan, Sum.X, Sum.Y, Ms);
		return Sum;
	}

	// --- Sharing machines and a rope: nettest.sh ride
	FVector2D CatWas = FVector2D::ZeroVector, MineWas = FVector2D::ZeroVector, SledWas = FVector2D::ZeroVector;
	float Shown = 0, Real = 0, Apart = 0, Close = 1e9f, Fastest = 0;
	int32 Frames = 0, MostGrains = 0, Off = 0;
	void Ride(ASnowGameState& M, AGroomer& G, AGroomer& Friend, float Dt, TFunctionRef<void(FKey, bool)> Press)
	{
		using EV = AGroomer::EVehicle;
		const TCHAR* Who = bLead ? TEXT("host") : TEXT("guest");
		auto Tap = [&](FKey K, int32 S, float T) { if (At(S, T)) Press(K, true); if (At(S + 1, T + 0.2f)) Press(K, false); };
		auto Shot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("ride_%s_%s.png"), Name, Who), true, false); };
		auto LookAt = [&](const FVector2D& P) { const FVector2D D = P - G.Here(); G.CamYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)) - G.CamFollow; };
		if (Step < 200) { Step = 200; Clock = 0; }

		// The guest walks over and takes the host's groomer.
		if (At(200, 0.5f)) { CatWas = bLead ? G.Pos : Friend.Pos; MineWas = bLead ? Friend.Pos : G.Pos; G.SwitchTo(EV::Foot); }
		if (At(201, 1.5f) && !bLead)
		{
			G.MyFeet->PlaceAt(Friend.Pos + FVector2D(3.3, 0.5), 90);
			Check(TEXT("a friend's empty groomer is within reach"), G.WithinName() == Friend.PlayerName() + TEXT("'s groomer"));
		}
		if (!bLead) Tap(EKeys::F, 202, 2);
		else if (Step == 202) Step = 204;
		if (At(204, 3.5f))
		{
			Check(TEXT("the guest drives the host's groomer"), (bLead ? Friend : G).Vehicle() == EV::Groomer && FVector2D::Distance((bLead ? Friend : G).Pos, CatWas) < 0.5);
			Check(TEXT("and the host has the guest's"), FVector2D::Distance((bLead ? G : Friend).Pos, MineWas) < 0.5);
			if (bLead) G.MyFeet->PlaceAt(Friend.Pos + FVector2D(3.3, 0.5), 90);
		}
		if (bLead) Tap(EKeys::F, 205, 3.7f);
		else if (Step == 205) Step = 207;
		if (At(207, 4.5f))
		{
			if (bLead) Check(TEXT("nobody gets into a groomer that is being driven"), G.bWalking && G.Toast == Friend.PlayerName() + TEXT(" is driving that one"));
			else for (const FKey K : { EKeys::W, EKeys::V, EKeys::T }) Press(K, true);
		}
		if (At(208, 5.5f) && !bLead) { Press(EKeys::V, false); Press(EKeys::T, false); Press(EKeys::X, true); }
		if (At(209, 5.8f)) Press(EKeys::X, false);
		if (Clock > 7 && Clock < 11)
		{
			// Alongside, to see and hear it.
			if (bLead) { G.MyFeet->Pos = Friend.Pos + FVector2D(9, 9); LookAt(Friend.Pos + FVector2D(0, 3)); }
			else G.CamYaw = 150;
			++Frames;
			Shown += Friend.Grains.BladeLoad();
			Real += Friend.Load;
			for (int32 B = 0; B < FSnowGrains::Bins; ++B) Off += FMath::Abs(Friend.Grains.Ahead[B] - Friend.Grains.Want[B]);
			MostGrains = FMath::Max(MostGrains, Friend.Grains.Num());
		}
		if (At(210, 10)) Shot(TEXT("blade"));
		if (At(211, 10.8f) && bLead)
		{
			UE_LOG(LogTemp, Display, TEXT("NETTEST their blade shows %.2f m3 of %.2f, %d grains at most, each part of it %.1f grains off; %.2f ms a frame"), Shown / Frames, Real / Frames, MostGrains, float(Off) / Frames / FSnowGrains::Bins, Friend.SnowMs);
			Check(TEXT("their snow is loose grains"), MostGrains > 200);
			Check(TEXT("as much of it as they have"), FMath::Abs(Shown - Real) < 0.12f * Real);
			Check(TEXT("their diesel is heard working"), Friend.Heard.Machine == 0 && Friend.Heard.Rpm > 0.3f && Friend.Heard.Drum > 0.5f);
			const FVector2f Near = Listen(Friend);
			const FSoundPlace Gone{ 0, 0, 1 }, Left{ 0.5f, -1, 1 };
			const FVector2f Side = Listen(Friend, &Left);
			Check(TEXT("loud beside it, silent far away, and from its own side"), Near.GetMax() > 0.02f && Listen(Friend, &Gone).GetMax() == 0 && Side.X > 1.5f * Side.Y);
		}
		if (At(212, 11.5f)) { Press(EKeys::W, false); G.SwitchTo(EV::Foot); }

		// The guest on skis behind the host's snowmobile.
		if (At(213, 12) && bLead)
		{
			G.SwitchTo(EV::Snowmobile);
			G.MySled->PlaceAt(Snow::BaseStation + FVector2D(30, 10), 90);
		}
		if (At(214, 13) && !bLead)
		{
			G.SwitchTo(EV::Skis);
			G.MySkis->PlaceAt(Friend.MySled->Pos - FVector2D(0, 8), 90);
			Check(TEXT("a friend's snowmobile is offered before a made up driver"), G.RopeHint() == TEXT("hold on to ") + Friend.PlayerName());
		}
		if (!bLead) Tap(EKeys::G, 215, 13.5f);
		else if (Step == 215) Step = 217;
		if (At(217, 14.5f) && bLead) { Check(TEXT("the host hears of someone on the rope"), G.Pulls(Friend) && G.RopeHint() == TEXT("let go")); Press(EKeys::W, true); }
		if (Clock > 17 && Clock < 20.5f)
		{
			const float D = FVector2D::Distance((bLead ? G : Friend).MySled->Pos, (bLead ? Friend : G).MySkis->Pos);
			Apart = FMath::Max(Apart, D);
			Close = FMath::Min(Close, D);
			Fastest = FMath::Max(Fastest, (bLead ? Friend : G).MySkis->Speed());
		}
		if (At(218, 17.5f) && bLead) Press(EKeys::D, true);
		if (At(219, 18.2f) && bLead) Press(EKeys::D, false);
		if (Clock > 18.5f && Clock < 20) G.CamYaw = bLead ? 150 : 40;
		if (At(220, 19.5f)) Shot(TEXT("rope"));
		if (At(221, 20.5f))
		{
			UE_LOG(LogTemp, Display, TEXT("NETTEST rope %.1f to %.1f m, skier up to %.1f m/s"), Close, Apart, Fastest);
			Check(TEXT("a player on skis is pulled by another's snowmobile"), (bLead ? Friend : G).Tied.Get() == (bLead ? &G : &Friend) && Fastest > 12);
			Check(TEXT("and stays at the end of the rope"), Apart < 13.5f && Close > 5);
		}
		if (bLead) Tap(EKeys::G, 222, 21);
		else if (Step == 222) Step = 224;
		if (At(224, 22))
		{
			Check(TEXT("the driver can let the rope go"), !(bLead ? Friend : G).Tied.IsValid());
			Press(EKeys::W, false);
			Press(EKeys::S, true);
		}
		if (At(225, 25)) { Press(EKeys::S, false); G.CamYaw = 0; if (bLead) G.MySled->Vel = FVector2D::ZeroVector; }
		if (At(226, 25.5f) && !bLead) G.MySkis->PlaceAt(Friend.MySled->Pos - FVector2D(FRotator(0, Friend.MySled->Yaw, 0).Vector()) * 7, Friend.MySled->Yaw);
		if (bLead) Tap(EKeys::G, 227, 26.2f);
		else if (Step == 227) Step = 229;
		if (At(229, 27.2f)) { Check(TEXT("or throw it to someone on skis"), (bLead ? Friend : G).Tied.Get() == (bLead ? &G : &Friend)); }
		if (At(230, 28) && bLead) G.SwitchTo(EV::Foot);
		if (At(231, 28.8f)) { Check(TEXT("the rope drops when the driver gets off"), !(bLead ? Friend : G).Tied.IsValid()); SledWas = (bLead ? G : Friend).MySled->Pos; }

		// And the snowmobile changes hands as well.
		if (At(232, 29) && !bLead) { G.SwitchTo(EV::Foot); G.MyFeet->PlaceAt(Friend.MySled->Pos + FVector2D(1.2, 0), 90); }
		if (!bLead) Tap(EKeys::F, 233, 29.4f);
		else if (Step == 233) Step = 235;
		if (At(235, 30.4f))
		{
			AGroomer& Driver = bLead ? Friend : G;
			Check(TEXT("the guest is on the host's snowmobile"), Driver.Vehicle() == EV::Snowmobile && FVector2D::Distance(Driver.MySled->Pos, SledWas) < 0.6);
			Check(TEXT("which left the host's hands"), !(bLead ? G : Friend).MySled->bOut);
			if (!bLead) Press(EKeys::W, true);
		}
		if (At(236, 31.9f) && bLead) { Check(TEXT("a two-stroke is heard now"), Friend.Heard.Machine == 1 && Friend.Heard.Rpm > 0.2f && Listen(Friend).GetMax() > 0.002f); }
		if (At(237, 32.4f)) { Press(EKeys::W, false); G.SwitchTo(EV::Foot); }
		if (At(238, 36.4f))
		{
			Dump(M, Who);
			UE_LOG(LogTemp, Display, TEXT("TEST done"));
		}
		if (!bLead && At(239, 38.4f)) FPlatformMisc::RequestExit(false);
	}

	// --- One rink for both, skates and a horse: nettest.sh rink
	const FVector2D OldIce = Snow::BaseStation + FVector2D(-5, 46);
	/** How far the ice is from level, and how much of it is clear. */
	static bool Flat(const ASnowGameState& M, int32 I)
	{
		if (!M.Rink->Rinks.IsValidIndex(I)) return false;
		const FRink& R = M.Rink->Rinks[I];
		float Worst = 0, Least = 1;
		for (float A = -9; A <= 9; A += 0.25f)
			for (float L = -4; L <= 4; L += 0.25f)
				if (const FVector2D P = R.ToWorld(A, L); R.Outside(P) < -0.5f)
				{
					Worst = FMath::Max(Worst, FMath::Abs(M.Terrain->Field.SurfaceAt(P.X, P.Y) - R.Z));
					Least = FMath::Min(Least, M.Terrain->Field.IceAt(P.X, P.Y));
				}
		UE_LOG(LogTemp, Display, TEXT("NETTEST ice within %.1f mm, at least %.2f clear, stage %d"), Worst * 1000, Least, (int32)R.Stage());
		return R.Frozen() && Worst < 0.005f && Least > 0.95f;
	}
	/** Holds the clock at certain times until the other game has got there too. A game may stand still for seconds while it takes a picture. */
	void Meet()
	{
		static constexpr float Times[] = { 2.4f, 5.9f, 12.4f, 13, 13.9f, 16.9f, 17.4f, 20.1f, 23.1f, 23.4f, 24.4f, 25.9f, 27.9f, 35.9f, 37.4f };
		if (Met >= UE_ARRAY_COUNT(Times) || Clock < Times[Met]) return;
		FString Name;
		FParse::Value(FCommandLine::Get(), TEXT("NetOut="), Name);
		auto Mark = [&](const TCHAR* Who) { return FPaths::ProjectSavedDir() / TEXT("NetTest") / Name / FString::Printf(TEXT("%s.met%d"), Who, Met); };
		const FString Mine = Mark(bLead ? TEXT("host") : TEXT("guest"));
		if (!IFileManager::Get().FileExists(*Mine)) FFileHelper::SaveStringToFile(TEXT("here"), *Mine);
		if (IFileManager::Get().FileExists(*Mark(bLead ? TEXT("guest") : TEXT("host")))) ++Met;
		else Clock = Times[Met];
	}
	int32 Met = 0;
	bool bSnowed = false;
	void Skate(ASnowGameState& M, AGroomer& G, AGroomer& Friend, TFunctionRef<void(FKey, bool)> Press)
	{
		using EV = AGroomer::EVehicle;
		const TCHAR* Who = bLead ? TEXT("host") : TEXT("guest");
		FSnowField& F = M.Terrain->Field;
		auto LookAt = [&](const FVector2D& P) { const FVector2D D = P - G.Here(); G.CamYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)) - G.CamFollow; };
		auto Shot = [&](const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots") / FString::Printf(TEXT("rink_%s_%s.png"), Name, Who), true, false); };
		if (Step < 300) { Step = 300; Clock = 0; }
		Meet();
		if (At(300, 1))
		{
			const bool bThere = M.Rink->Rinks.Num() == 1 && M.Rink->Rinks[0].Frozen();
			Check(TEXT("the ice from before is there, under its snow"), bThere && F.IceAt(OldIce.X, OldIce.Y) < 0.1f && F.IceAt(OldIce.X + 7, OldIce.Y) > 0.95f);
			if (bLead)
			{
				M.Rink->Preview.Pos = Snow::BaseStation + FVector2D(-5, 30);
				Check(TEXT("the host plans a rink"), M.Rink->Place().IsEmpty());
			}
		}
		if (At(301, 2.5f) && !bLead)
		{
			Check(TEXT("the guest sees the plan"), M.Rink->Rinks.Num() == 2 && M.Rink->Rinks[1].Stage() == FRink::EStage::Plan);
			if (M.Rink->Rinks.Num() != 2) return;
			const FRink R = M.Rink->Rinks[1];
			for (int32 Pass = 0; Pass < 2; ++Pass)
				for (float A = -11; A <= 11; A += 0.25f)
					for (float L = -6; L <= 6; L += 0.25f)
					{
						FSnowTool T;
						T.Center = R.ToWorld(A, L);
						T.Fwd = FVector2D(1, 0);
						T.HalfWidth = T.HalfLength = 0.13f;
						T.Z = R.Z;
						if (Pass == 0) F.Shave(T, [](const FVector2D&, float, float) {}, [&](const FVector2D&) { return R.Z; });
						else if (const float Low = R.Z - F.SurfaceAt(T.Center.X, T.Center.Y); Low > 0.02f) F.Sprinkle(T.Center, 0.3f, Low * 0.06f, 0.95f);
					}
			Check(TEXT("and lets the water on"), M.Rink->Flood(1));
		}
		if (At(318, 37.5f))
		{
			// What lay on the old one stays as snow.
			Check(TEXT("a rink the guest removes is gone for both"), M.Rink->Rinks.Num() == 1 && F.IceAt(OldIce.X + 7, OldIce.Y) == 0);
			Dump(M, Who);
			UE_LOG(LogTemp, Display, TEXT("TEST done"));
		}
		if (!bLead && At(319, 39.5f)) FPlatformMisc::RequestExit(false);
		if (M.Rink->Rinks.Num() != 2) return;
		FRink& R = M.Rink->Rinks[1];
		if (At(302, 6)) Check(TEXT("it spreads for both, run by the guest"), R.Stage() == FRink::EStage::Wet && R.bTheirs == bLead);
		if (At(303, 12.5f))
		{
			Check(TEXT("both have the same flat ice"), Flat(M, 1));
		}
		if (bLead && !bSnowed && Clock > 13.1f) { bSnowed = true; F.Sprinkle(R.Pos, 2, 1, 0.4f); }
		if (At(304, 14))
		{
			Check(TEXT("snow on it covers it for both"), F.IceAt(R.Pos.X, R.Pos.Y) < 0.1f);
			FSnowTool T;
			T.Center = R.Pos;
			T.Fwd = FVector2D(1, 0);
			T.HalfWidth = T.HalfLength = 3;
			T.Z = R.Z - 0.3f;
			F.Shave(T, [](const FVector2D&, float, float) {});
		}
		if (At(305, 17)) Check(TEXT("cleared by both at once, the ice is whole"), Flat(M, 1));

		// The guest skates; the host looks on, then rides out behind a horse.
		if (At(306, 17.5f))
		{
			if (bLead) { G.SwitchTo(EV::Foot); G.MyFeet->PlaceAt(R.ToWorld(1, -9), 90); }
			else { G.GoSkating(1); Press(EKeys::W, true); Press(EKeys::D, true); }
		}
		if (Clock > 18 && Clock < 20) { if (bLead) LookAt(Friend.Here()); Fastest = FMath::Max(Fastest, (bLead ? Friend : G).MySkates->Speed()); }
		if (At(307, 19.5f)) Shot(TEXT("skates"));
		if (At(308, 20.2f))
		{
			AGroomer& S = bLead ? Friend : G;
			UE_LOG(LogTemp, Display, TEXT("NETTEST skating up to %.1f m/s, %d scratches"), Fastest, M.Rink->CutCursor);
			Check(TEXT("the guest is seen skating"), S.Vehicle() == EV::Skates && !S.MySkates->IsHidden() && Fastest > 2 && S.MySkates->OnIce());
			Check(TEXT("and leaves marks for both"), M.Rink->CutCursor > 10);
			if (bLead) Check(TEXT("the blades are heard"), S.Heard.Machine == 2 && Listen(S).GetMax() > 0.0005f);
			Press(EKeys::W, false);
			Press(EKeys::D, false);
			if (bLead) { G.SwitchTo(EV::Skis); G.MySkis->PlaceAt(Snow::BaseStation + FVector2D(13, 10), 90); }
			else G.MySkates->Vel = FVector2D::ZeroVector;
		}
		if (At(309, 20.8f) && bLead) Press(EKeys::G, true);
		if (At(310, 21.1f) && bLead) { Press(EKeys::G, false); Press(EKeys::W, true); }
		if (!bLead && Clock > 21.5f && Clock < 25) LookAt((Friend.MyHorse->Pos + Friend.MySkis->Pos) / 2);
		if (At(311, 23.2f)) Shot(TEXT("horse"));
		if (At(312, 23.5f))
		{
			AGroomer& S = bLead ? G : Friend;
			UE_LOG(LogTemp, Display, TEXT("NETTEST horse at %.1f m/s, %.1f m ahead"), S.MyHorse->Speed(), FVector2D::Distance(S.MyHorse->Pos, S.MySkis->Pos));
			Check(TEXT("the horse is seen pulling"), S.bRope && !S.MyHorse->IsHidden() && S.MyHorse->Speed() > 4 && FMath::Abs(FVector2D::Distance(S.MyHorse->Pos, S.MySkis->Pos) - 10) < 3);
			Check(TEXT("which leaves the snowmobile free"), !S.InUse(EV::Snowmobile));
			Press(EKeys::W, false);
		}
		if (At(313, 24.5f) && bLead) G.SwitchTo(EV::Foot);
		if (At(314, 25.5f)) Check(TEXT("the horse goes home"), (bLead ? G : Friend).MyHorse->IsHidden());

		// Both let the water on at the same moment.
		if (At(315, 26)) M.Rink->Flood(1);
		if (At(316, 28)) Check(TEXT("one of them runs it, the host"), R.Stage() == FRink::EStage::Wet && R.bTheirs == !bLead);
		if (At(317, 36))
		{
			Check(TEXT("resurfaced for both"), Flat(M, 1));
			if (!bLead) M.Rink->Remove(0);
		}
	}

	void Run(ASnowGameState& M, float Dt)
	{
		static FString Role;
		if (Role.IsEmpty())
		{
			FParse::Value(FCommandLine::Get(), TEXT("NetTest="), Role);
			bHost = Role == TEXT("host");
			bLead = bHost || Role == TEXT("lead");              // a guest who plays the host's part, while
			bThird = FParse::Param(FCommandLine::Get(), TEXT("NetThird"));   // the host only looks on
			bRink = FParse::Param(FCommandLine::Get(), TEXT("NetRink"));
			bRide = FParse::Param(FCommandLine::Get(), TEXT("NetRide"));
		}
		if ((Alone += Dt) > (bRide || bRink ? 150 : 100)) { Check(TEXT("finishes in time"), false); FPlatformMisc::RequestExit(false); Alone = -1e9f; return; }
		if (!M.Groomer || !M.Groomer->Ready()) return;
		AGroomer& G = *M.Groomer;
		APlayerController* PC = Cast<APlayerController>(G.GetController());
		if (!PC) return;
		auto Press = [&](FKey K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
		FSnowField& F = M.Terrain->Field;

		if (Role == TEXT("title"))
		{
			// Visits an address where nobody is: ends up back on the title screen, and is told why.
			Clock += Dt;
			static bool bWent = false;
			if (!bWent && Clock > 1) { bWent = true; M.Join(TEXT("127.0.0.1:7999")); }
			if (bWent && ASnowGameState::Notice.StartsWith(TEXT("Looking"))) Clock = 1;
			if (At(0, 3))
			{
				Check(TEXT("a failed visit ends on the title screen"), G.bMenu && !M.Networked());
				Check(TEXT("and says why"), ASnowGameState::Notice == TEXT("Nobody answered at that address"));
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots/net_title.png"), true, false);
			}
			if (At(1, 4)) { M.Join(TEXT("Mountain?listen")); Check(TEXT("something that is not an address is refused"), ASnowGameState::Notice.StartsWith(TEXT("That is not"))); }
			if (At(2, 5)) { UE_LOG(LogTemp, Display, TEXT("TEST done")); FPlatformMisc::RequestExit(false); }
			return;
		}

		if (bHost && Step == 0)
		{
			// Marks made before anyone joined have to be there when they do.
			for (int32 I = 0; I < 200; ++I) F.Deposit(Snow::BaseStation + FVector2D(12, 20 + (I % 10) * 0.3), 0.05f);
			M.Gear->AddLamp(OldLamp, 45);
			M.Scenery->Fell(FVector2D(300, -1500), 60, FVector2D(0, 1));
			if (bRink)
			{
				// Ice with snow on it, from before anyone came.
				M.Rink->Preview.Size = 0;
				M.Rink->Preview.Pos = OldIce;
				const FString Why = M.Rink->Place();
				Check(*(TEXT("a rink from before") + Why), Why.IsEmpty());
				if (!Why.IsEmpty()) { FPlatformMisc::RequestExit(false); Alone = -1e9f; return; }
				M.Rink->Finish(0);
				F.Sprinkle(OldIce, 2, 1, 0.4f);
			}
			Check(TEXT("a running game opens to others"), M.Host());
			UE_LOG(LogTemp, Display, TEXT("NETTEST listening"));
			++Step;
		}
		if (bHost && bThird)
		{
			int32 Here = M.Players();
			bSaw |= Here == 3;
			if (bSaw && Here == 1) { UE_LOG(LogTemp, Display, TEXT("TEST done")); FPlatformMisc::RequestExit(false); bSaw = false; }
			return;
		}
		AGroomer* Friend = Other(M);
		if (!Friend)
		{
			if (bLead && Step >= 19 && Step != 100)
			{
				int32 Left = 0;
				for (TActorIterator<ASnowmobile> It(M.GetWorld()); It; ++It) ++Left;
				Check(TEXT("a guest who leaves takes their machines along"), Left == (bThird ? 10 : 5));
				Step = 100;
				FPlatformMisc::RequestExit(false);
			}
			return;
		}
		Clock += Dt;
		if (bRink) { Skate(M, G, *Friend, Press); return; }
		if (bRide) { Ride(M, G, *Friend, Dt, Press); return; }
		// Both drive with the blade down, side by side, then the guest crosses into the host's lane.
		if (At(bHost ? 1 : 0, 0.5f)) { Step = 10; Press(EKeys::W, true); Press(EKeys::V, true); if (bHost) Press(EKeys::T, true); }
		if (At(10, 1.6f)) { Press(EKeys::V, false); Press(EKeys::X, true); }
		if (At(11, 2)) Press(EKeys::X, false);
		if (Clock > 3 && Clock < 8)
		{
			Gap = FMath::Max(Gap, (float)FVector2D::Distance(Friend->Pos, Friend->AimPos));
			Blade = FMath::Max(Blade, Friend->Load);
			bSaw |= Friend->Speed > 1;
		}
		if (At(12, 5) && !bHost) Press(EKeys::D, true);
		if (!bHost && Clock > 6 && Clock < 9)
		{
			const FVector2D D = Friend->Pos - G.Pos;   // both in the picture
			G.CamYaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)) - G.CamFollow;
		}
		if (At(13, 8))
		{
			for (const FKey K : { EKeys::W, EKeys::D, EKeys::T }) Press(K, false);
			Check(TEXT("the other groomer is seen driving"), bSaw);
			Check(TEXT("it moves smoothly along its course"), Gap < 1);
			Check(TEXT("snow is seen on its blade"), Blade > 0.2f);
			UE_LOG(LogTemp, Display, TEXT("NETTEST gap %.2f m, their blade %.2f m3, ours %.2f m3"), Gap, Blade, G.Load);
			const FString Shot = FPaths::ProjectSavedDir() / TEXT("Shots") / FString(TEXT("net_")) + Role + TEXT(".png");
			FScreenshotRequest::RequestScreenshot(Shot, true, false);
		}
		if (At(14, 9))
		{
			if (bHost)
			{
				M.Park->PlantStake(FVector(Snow::BaseStation + FVector2D(-14, 30), 100));
				M.Park->PlantStake(FVector(Snow::BaseStation + FVector2D(-14, 45), 101));
				M.Sky->SetTime(2, false);
			}
			else
			{
				Check(TEXT("the host's lamp was there on arrival"), LampAt(M, OldLamp) != INDEX_NONE);
				Check(TEXT("the mountain has its one chairlift"), M.Lifts->Lifts.Num() == 1 && M.Lifts->Lifts[0].Kind == ELift::Chair);
				M.Lifts->Preview.Kind = ELift::Drag;
				auto Around = [](const FVector2D& P, int32 K) { return P + FVector2D(FMath::Cos(K * PI / 4), FMath::Sin(K * PI / 4)) * ((K + 7) / 8) * 8; };
				for (int32 K = 0; K < 57 && !M.Lifts->bStarted; ++K) M.Lifts->Start(Around(FVector2D(-90, -1790), K));
				for (int32 K = 0; K < 57 && M.Lifts->bStarted; ++K) { M.Lifts->Aim(Around(FVector2D(-110, -1450), K)); M.Lifts->Place(); }
				M.Lifts->bPlanning = false;
				Check(TEXT("the guest builds a drag lift"), M.Lifts->Lifts.Num() == 2);
				M.Gear->AddCannon(Snow::BaseStation + FVector2D(24, 40), 90);
				M.Gear->AddLamp(Snow::BaseStation + FVector2D(-20, 12), 10);
				M.Park->Preview.Origin = Snow::BaseStation + FVector2D(20, 60);
				M.Park->Place();
				M.Trails->Toggle(FVector2D(0, -1700));
				M.Trails->Bend(FVector2D(40, -1600));
				M.Trails->Bend(FVector2D(0, -1500));
				M.Trails->Toggle(FVector2D(0, -1500));
				M.Scenery->Fell(FVector2D(-300, -1500), 40, FVector2D(0, 1));
				G.SwitchTo(AGroomer::EVehicle::Snowmobile);
			}
		}
		if (At(15, 11))
		{
			if (bHost)
			{
				Check(TEXT("the guest's trail arrives"), TrailTo(M, FVector2D(0, -1500)) != INDEX_NONE);
				Check(TEXT("the guest is seen on the snowmobile"), Friend->Vehicle() == AGroomer::EVehicle::Snowmobile && Friend->MySled->bOut);
				M.Trails->SetWidth(TrailTo(M, FVector2D(0, -1500)), 20);
				Check(TEXT("so does their lift"), M.Lifts->Lifts.Num() == 2 && M.Lifts->Lifts[1].Kind == ELift::Drag && M.Lifts->Lifts[1].Pace > 0);
				if (M.Lifts->Lifts.Num() == 2) { M.Lifts->Lifts[1].bOn = false; M.Lifts->Remove(0); }
				if (const int32 L = LampAt(M, OldLamp); L != INDEX_NONE) M.Gear->RemoveLamp(L);   // the one from before
				M.Gear->Cannons[0].bOn = true;
			}
			else
			{
				Check(TEXT("the host's stakes arrive"), M.Park->Lines.ContainsByPredicate([](const FGradeLine& L) { return L.Stakes.Num() == 2 && L.Stakes[1].Z == 101; }));
				Check(TEXT("dusk falls for both"), M.Sky->Time == 2);
				Press(EKeys::W, true);
			}
		}
		if (At(16, 13)) { Press(EKeys::W, false); M.Gear->Cannons[0].bOn = bHost ? false : M.Gear->Cannons[0].bOn; }
		if (At(17, 17))
		{
			Check(TEXT("a lamp the host takes down is gone, the guest's still stands"), LampAt(M, OldLamp) == INDEX_NONE && LampAt(M, Snow::BaseStation + FVector2D(-20, 12)) != INDEX_NONE);
			const int32 Tr = TrailTo(M, FVector2D(0, -1500));
			Check(TEXT("the guest's trail is as wide as the host made it"), Tr != INDEX_NONE && M.Trails->Trails[Tr].Plan == 20);
			Check(TEXT("the host stops one lift and takes the other down"), M.Lifts->Lifts.Num() == 1 && !M.Lifts->Lifts[0].bOn && M.Lifts->Lifts[0].Pace == 0);
			G.SettleGrains();
		}
		if (At(18, 21))
		{
			Dump(M, *Role);
			const ASnowPlayerController* Line = Cast<ASnowPlayerController>(bHost ? Friend->GetController() : PC);
			if (Line) UE_LOG(LogTemp, Display, TEXT("NETTEST sent %.0f kB, received %.0f kB"), Line->BytesSent / 1024.f, Line->BytesReceived / 1024.f);
			UE_LOG(LogTemp, Display, TEXT("TEST done"));
		}
		if (bHost && Step == 19 && !G.bPaused)
		{
			G.bPaused = true;
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Shots/net_menu.png"), true, false);
		}
		if (!bHost && At(19, 23)) FPlatformMisc::RequestExit(false);
	}
};

void RunNetTest(ASnowGameState& State, float Dt)
{
	static FNetTest Test;
	Test.Run(State, Dt);
}
