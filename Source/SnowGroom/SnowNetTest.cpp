#include "SnowNetTest.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Groomer.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryWriter.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowPark.h"
#include "SnowPlayerController.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"
#include "UnrealClient.h"

struct FNetTest
{
	float Clock = 0, Alone = 0, Gap = 0, Blade = 0;
	int32 Step = 0;
	bool bHost = false, bSaw = false;
	const FVector2D OldLamp = Snow::BaseStation + FVector2D(16, 10);

	static void Check(const TCHAR* What, bool bOk) { UE_LOG(LogTemp, Display, TEXT("TEST %s: %s"), What, bOk ? TEXT("OK") : TEXT("FAILED")); }
	bool At(int32 S, float T) { return Step == S && Clock >= T && ++Step; }
	static AGroomer* Other(ASnowGameState& M)
	{
		for (TActorIterator<AGroomer> It(M.GetWorld()); It; ++It) if (*It != M.Groomer && It->bPosed) return *It;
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

	void Run(ASnowGameState& M, float Dt)
	{
		static FString Role;
		if (Role.IsEmpty())
		{
			FParse::Value(FCommandLine::Get(), TEXT("NetTest="), Role);
			bHost = Role == TEXT("host");
		}
		if ((Alone += Dt) > 100) { Check(TEXT("finishes in time"), false); FPlatformMisc::RequestExit(false); Alone = -1e9f; return; }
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
			Check(TEXT("a running game opens to others"), M.Host());
			UE_LOG(LogTemp, Display, TEXT("NETTEST listening"));
			++Step;
		}
		AGroomer* Friend = Other(M);
		if (!Friend)
		{
			if (bHost && Step >= 19)
			{
				int32 Left = 0;
				for (TActorIterator<ASnowmobile> It(M.GetWorld()); It; ++It) ++Left;
				Check(TEXT("a guest who leaves takes their machines along"), Left == 3);
				Step = 100;
				FPlatformMisc::RequestExit(false);
			}
			return;
		}
		Clock += Dt;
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
