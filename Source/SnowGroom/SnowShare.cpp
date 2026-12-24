// Several players on one mountain. Everyone simulates their own machine on their own copy, and a few times a second tells
// the host what they changed; the host works it in and passes it on. Placed things are compared with how they were last
// described, so nothing that edits them needs to know that anyone is listening.
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "EngineUtils.h"
#include "Groomer.h"
#include "IPAddress.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "SnowGameMode.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowLift.h"
#include "SnowPark.h"
#include "SnowPlayerController.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "SocketSubsystem.h"
#include "TrailNetwork.h"

FString ASnowGameState::Notice;

namespace
{
	constexpr int32 Port = 7777;
	uint64 KeyOf(uint8 Kind, uint32 Id) { return uint64(Kind) << 32 | Id; }
	bool Sane(const FVector2D& P) { return FMath::Abs(P.X) <= Snow::WorldHalf && FMath::Abs(P.Y) <= Snow::WorldHalf; }   // false for NaN as well
	bool Sane(const FVector& P) { return Sane(FVector2D(P)) && FMath::Abs(P.Z) < 10000; }
	bool Sane(float V) { return FMath::Abs(V) < 1e6f; }
	/** Reads a list, refusing lengths nobody could have drawn. */
	template <typename V> bool ReadList(FArchive& Ar, TArray<V>& Out)
	{
		int32 N = 0;
		Ar << N;
		if (Ar.IsError() || N < 0 || N > 20000) return false;
		Out.SetNum(N);
		for (V& P : Out)
		{
			Ar << P;
			if (Ar.IsError() || !Sane(P)) return false;
		}
		return true;
	}
	template <typename V> void WriteList(FArchive& Ar, const TArray<V>& In)
	{
		int32 N = In.Num();
		Ar << N;
		for (V P : In) Ar << P;
	}
}

// --- Coming and going

bool ASnowGameState::Host()
{
	if (Networked()) return IsHosting();
	FURL Url;
	Url.Port = Port;
	FParse::Value(FCommandLine::Get(), TEXT("HostPort="), Url.Port);
	return GetWorld()->Listen(Url);
}

FString ASnowGameState::Address() const
{
	bool bAll = false;
	const TSharedPtr<FInternetAddr> Here = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->GetLocalHostAddr(*GLog, bAll);
	const UNetDriver* Net = GetWorld()->GetNetDriver();
	const int32 P = Net && Net->LocalAddr ? Net->LocalAddr->GetPort() : Port;
	const FString Ip = Here ? Here->ToString(false) : TEXT("?");
	return P == Port ? Ip : FString::Printf(TEXT("%s:%d"), *Ip, P);
}

FString ASnowGameState::LastHost()
{
	FString Out;
	GConfig->GetString(TEXT("SnowGroom"), TEXT("LastHost"), Out, GGameUserSettingsIni);
	return Out;
}

void ASnowGameState::Join(const FString& Where)
{
	FString To = Where.TrimStartAndEnd();
	// An address and nothing else: a travel URL can carry options, or name a local map.
	bool bOk = To.Len() > 0 && To.Len() < 200 && (To.Contains(TEXT(".")) || To.Contains(TEXT(":")) || To == TEXT("localhost"));
	for (const TCHAR C : To) bOk &= FChar::IsAlnum(C) || C == '.' || C == ':' || C == '-' || C == '[' || C == ']';
	if (!bOk)
	{
		Notice = TEXT("That is not an address. Try 192.168.1.20");
		return;
	}
	GConfig->SetString(TEXT("SnowGroom"), TEXT("LastHost"), *To, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	Notice = TEXT("Looking for ") + To + TEXT("...");
	if (To == TEXT("localhost")) To = TEXT("127.0.0.1");
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->ClientTravel(To, TRAVEL_Absolute);
}

/** The engine goes back to the title screen by itself when a connection fails. This makes it say why. */
void ASnowGameState::WatchConnection()
{
	static bool bWatching = false;
	if (bWatching || !GEngine) return;
	bWatching = true;
	GEngine->OnNetworkFailure().AddLambda([](UWorld*, UNetDriver* Net, ENetworkFailure::Type Kind, const FString& Error)
	{
		UE_LOG(LogTemp, Display, TEXT("NET failure: %s (%s)"), ENetworkFailure::ToString(Kind), *Error);
		if (Kind == ENetworkFailure::NetDriverListenFailure || Kind == ENetworkFailure::NetDriverCreateFailure) return;   // hosting; said there
		if (Kind == ENetworkFailure::PendingConnectionFailure || (Net && Net->NetDriverName == NAME_PendingNetDriver)) Notice = Error.Contains(TEXT("full")) ? TEXT("That mountain is full") : TEXT("Nobody answered at that address");
		else if (Kind == ENetworkFailure::OutdatedClient || Kind == ENetworkFailure::OutdatedServer) Notice = TEXT("The host has another version of the game");
		else Notice = TEXT("Lost the connection to the host");
	});
	GEngine->OnTravelFailure().AddLambda([](UWorld*, ETravelFailure::Type Kind, const FString& Error)
	{
		UE_LOG(LogTemp, Display, TEXT("NET travel failure: %s (%s)"), ETravelFailure::ToString(Kind), *Error);
		Notice = TEXT("Could not get there");
	});
}

void ASnowGameState::Leave()
{
	Notice.Reset();
	UGameplayStatics::OpenLevel(this, TEXT("Mountain"));
}

ASnowPlayerController* ASnowGameState::Me() const { return Cast<ASnowPlayerController>(GetWorld()->GetFirstPlayerController()); }

int32 ASnowGameState::Players() const { return PlayerArray.Num(); }

float ASnowGameState::FetchProgress() const { return Me() ? Me()->Progress() : 0; }

void ASnowGameState::Visit()
{
	ASnowPlayerController* PC = Me();
	if (!PC || !Protocol) return;   // the host's description has not come through yet
	if (Protocol != OurProtocol)
	{
		Leave();
		Notice = TEXT("The host has another version of the game");
		return;
	}
	if (!Terrain)
	{
		Raise();
		ShowHud();
		if (Terrain->Field.Fingerprint() != Print)
		{
			Leave();
			Notice = TEXT("This computer builds that mountain differently from the host's");
		}
		return;
	}
	if (bAsked) return;
	bAsked = true;
	PC->Post(ESnowNews::Hello, {});
}

/** Everything as it stands, for a new player; after this they hear about changes like everyone else. */
void ASnowGameState::Welcome(ASnowPlayerController& New)
{
	const double T0 = FPlatformTime::Seconds();
	if (!Terrain->Field.Shared()) Described.Reset();
	Terrain->Field.Share(true);
	// First bring those already here up to this moment.
	Terrain->Field.TakeChanges([this](const TArray<uint8>& Bytes) { Tell(ESnowNews::Snow, Bytes); });
	TellThings();
	TArray<uint8> Body;
	FMemoryWriter Ar(Body);
	Terrain->Field.Snapshot(Ar);
	Scenery->Serialize(Ar);
	New.Post(ESnowNews::World, Body);
	for (const auto& It : Described)
	{
		TArray<uint8> Thing;
		FMemoryWriter Tw(Thing);
		uint8 Kind = It.Key >> 32;
		uint32 Id = (uint32)It.Key;
		Tw << Kind << Id;
		Thing.Append(It.Value);
		New.Post(ESnowNews::Thing, Thing);
	}
	New.bCaughtUp = true;
	UE_LOG(LogTemp, Display, TEXT("NET welcomed a player: %d pages, %.1f MB, %d things, %.0f ms"), Terrain->Field.NumPages(), Body.Num() / 1048576.f, Described.Num(), (FPlatformTime::Seconds() - T0) * 1000);
	if (Groomer) Groomer->Say(TEXT("A friend is here"));
}

// --- Telling

bool ASnowGameState::AnyoneElse() const
{
	if (IsGuest()) return bArrived;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (const ASnowPlayerController* PC = Cast<ASnowPlayerController>(It->Get()); PC && PC->bCaughtUp) return true;
	return false;
}

void ASnowGameState::Tell(ESnowNews Kind, const TArray<uint8>& Body, const ASnowPlayerController* Except)
{
	if (IsGuest())
	{
		if (Me()) Me()->Post(Kind, Body);
		return;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (ASnowPlayerController* PC = Cast<ASnowPlayerController>(It->Get()); PC && PC->bCaughtUp && PC != Except) PC->Post(Kind, Body);
}

void ASnowGameState::TellAll()
{
	if (!Terrain->Field.Shared()) return;
	if (!IsGuest() && !AnyoneElse() && Described.Num())
	{
		// The last one left: no need to keep notes.
		Terrain->Field.Share(false);
		Described.Reset();
		return;
	}
	Terrain->Field.TakeChanges([this](const TArray<uint8>& Bytes) { Tell(ESnowNews::Snow, Bytes); });
	TellThings();
}

void ASnowGameState::TellTrees(const FVector2D& At, float Radius, const FVector2D& Push)
{
	if (bHearing || !Terrain->Field.Shared()) return;
	TArray<uint8> Body;
	FMemoryWriter Ar(Body);
	FVector2D A = At, P = Push;
	Ar << A << Radius << P;
	Tell(ESnowNews::Trees, Body);
}

void ASnowGameState::WriteThing(EThing Kind, int32 I, FArchive& Ar) const
{
	switch (Kind)
	{
	case EThing::Cannon: { FSnowCannon C = Gear->Cannons[I]; if (C.bGliding) C.Pos = C.Goal; Ar << C.Pos << C.Yaw << C.Aim << C.bOn; break; }
	case EThing::Lamp: { FSlopeLamp L = Gear->Lamps[I]; Ar << L.Pos << L.Yaw; break; }
	case EThing::Design: { FSnowDesign D = Park->Designs[I]; D.Serialize(Ar); break; }
	case EThing::Line: WriteList(Ar, Park->Lines[I].Stakes); break;
	case EThing::Trail: { FTrail T = Trails->Trails[I]; Ar << T.Name << T.Plan; WriteList(Ar, T.Path); WriteList(Ar, T.Clicks); break; }
	case EThing::Rink: { FRink R = Rink->Rinks[I]; uint8 Stage = (uint8)R.Stage(); Ar << R.Pos << R.Yaw << R.Z << R.Size << Stage; break; }
	case EThing::Lift: { FLift L = Lifts->Lifts[I]; uint8 K = (uint8)L.Kind; Ar << K << L.Bottom << L.Top << L.bOn; break; }
	case EThing::Weather: { int32 Time = Sky->Time; bool bSnow = Sky->bSnowing, bLamps = Gear->bLampsOn; Ar << Time << bSnow << bLamps; break; }
	default: break;
	}
}

void ASnowGameState::TellThings()
{
	TSet<uint64> Seen;
	auto Look = [&](EThing Kind, int32 I, uint32& Id)
	{
		while (!Id || Seen.Contains(KeyOf((uint8)Kind, Id))) Id = GetTypeHash(FGuid::NewGuid());
		const uint64 Key = KeyOf((uint8)Kind, Id);
		Seen.Add(Key);
		TArray<uint8> Now;
		FMemoryWriter Ar(Now);
		WriteThing(Kind, I, Ar);
		TArray<uint8>* Was = Described.Find(Key);
		if (Was && *Was == Now) return;
		TArray<uint8> Body;
		FMemoryWriter Bw(Body);
		uint8 K = (uint8)Kind;
		Bw << K << Id;
		Body.Append(Now);
		Described.Add(Key, MoveTemp(Now));
		Tell(ESnowNews::Thing, Body);
	};
	for (int32 I = 0; I < Gear->Cannons.Num(); ++I) Look(EThing::Cannon, I, Gear->Cannons[I].Id);
	for (int32 I = 0; I < Gear->Lamps.Num(); ++I) Look(EThing::Lamp, I, Gear->Lamps[I].Id);
	for (int32 I = 0; I < Park->Designs.Num(); ++I) Look(EThing::Design, I, Park->Designs[I].Id);
	for (int32 I = 0; I < Park->Lines.Num(); ++I) Look(EThing::Line, I, Park->Lines[I].Id);
	for (int32 I = 0; I < Trails->Trails.Num(); ++I) if (Trails->Trails[I].bOpen) Look(EThing::Trail, I, Trails->Trails[I].Id);   // one being drawn is private
	for (int32 I = 0; I < Rink->Rinks.Num(); ++I) Look(EThing::Rink, I, Rink->Rinks[I].Id);
	for (int32 I = 0; I < Lifts->Lifts.Num(); ++I) Look(EThing::Lift, I, Lifts->Lifts[I].Id);
	uint32 One = 1;
	Look(EThing::Weather, 0, One);
	for (auto It = Described.CreateIterator(); It; ++It)
	{
		if (Seen.Contains(It.Key())) continue;
		TArray<uint8> Body;
		FMemoryWriter Ar(Body);
		uint8 K = It.Key() >> 32;
		uint32 Id = (uint32)It.Key();
		Ar << K << Id;
		Tell(ESnowNews::Gone, Body);
		It.RemoveCurrent();
	}
}

// --- Hearing

bool ASnowGameState::Hear(ASnowPlayerController& From, ESnowNews Kind, const TArray<uint8>& Body)
{
	if (!Terrain) return false;
	TGuardValue<bool> Guard(bHearing, true);
	if (!IsGuest())
	{
		if (Kind == ESnowNews::Hello)
		{
			if (!From.bCaughtUp) Welcome(From);
			return true;
		}
		if (!From.bCaughtUp || Kind == ESnowNews::World) return false;
	}
	else if (Kind == ESnowNews::World)
	{
		FMemoryReader Ar(Body);
		Terrain->Field.Snapshot(Ar);
		Scenery->Serialize(Ar);
		if (Ar.IsError()) return false;
		while (Lifts->Lifts.Num()) Lifts->Remove(0);   // the host may have taken down the one the mountain came with
		Terrain->Field.Share(true);
		Terrain->MarkAllDirty();
		Described.Reset();
		Groomer = Cast<AGroomer>(From.GetPawn());
		if (!Groomer) return false;
		bArrived = true;
		Notice.Reset();
		Groomer->Init(this, true);
		Groomer->Say(TEXT("Welcome to ") + Site);
		UE_LOG(LogTemp, Display, TEXT("NET arrived: %d pages"), Terrain->Field.NumPages());
		return true;
	}
	else if (!bArrived) return false;

	bool bOk = false;
	if (Kind == ESnowNews::Snow) bOk = Terrain->Field.ApplyChanges(Body);
	if (Kind == ESnowNews::Thing) bOk = HearThing(Body);
	if (Kind == ESnowNews::Gone) bOk = HearGone(Body);
	if (Kind == ESnowNews::Trees)
	{
		FMemoryReader Ar(Body);
		FVector2D At, Push;
		float Radius = 0;
		Ar << At << Radius << Push;
		bOk = !Ar.IsError() && Sane(At) && Sane(Push) && Radius > 0 && Radius < 100;
		if (bOk) Scenery->Fell(At, Radius, Push);
	}
	if (bOk && !IsGuest()) Tell(Kind, Body, &From);
	return bOk;
}

bool ASnowGameState::HearThing(const TArray<uint8>& Body)
{
	FMemoryReader Ar(Body);
	uint8 K = 0;
	uint32 Id = 0;
	Ar << K << Id;
	if (Ar.IsError() || K >= (uint8)EThing::Count || !Id) return false;
	const EThing Kind = (EThing)K;
	int32 At = INDEX_NONE;
	switch (Kind)
	{
	case EThing::Cannon:
	{
		FSnowCannon C;
		Ar << C.Pos << C.Yaw << C.Aim << C.bOn;
		if (Ar.IsError() || !Sane(C.Pos) || !Sane(C.Yaw) || !Sane(C.Aim)) return false;
		At = Gear->SetCannon(Id, C);
		break;
	}
	case EThing::Lamp:
	{
		FVector P;
		float Yaw = 0;
		Ar << P << Yaw;
		if (Ar.IsError() || !Sane(P) || !Sane(Yaw)) return false;
		At = Gear->SetLamp(Id, P, Yaw);
		break;
	}
	case EThing::Design:
	{
		FSnowDesign D;
		D.Serialize(Ar);
		if (Ar.IsError() || !Sane(D.Origin) || !Sane(D.Yaw) || !Sane(FVector(D.Plane))) return false;
		D.Id = Id;
		At = Park->SetDesign(D);
		break;
	}
	case EThing::Line:
	{
		TArray<FVector> Stakes;
		if (!ReadList(Ar, Stakes) || !Stakes.Num()) return false;
		const int32 Was = Park->Lines.Num();
		At = Park->SetLine(Id, Stakes);
		if (Park->Lines.Num() > Was && Groomer) Groomer->Shifted(AGroomer::EPick::Stake, At, 1);
		break;
	}
	case EThing::Trail:
	{
		FTrail T;
		int32 Chars = 0;
		// The name's length comes first; look at it before believing it.
		const int64 From = Ar.Tell();
		Ar << Chars;
		if (Ar.IsError() || FMath::Abs((int64)Chars) > 200) return false;
		Ar.Seek(From);
		Ar << T.Name << T.Plan;
		if (Ar.IsError() || !(T.Plan >= 1 && T.Plan <= ATrailNetwork::MaxWidth) || !ReadList(Ar, T.Path) || !ReadList(Ar, T.Clicks) || T.Path.Num() < 2) return false;
		T.Id = Id;
		At = Trails->SetTrail(T);
		break;
	}
	case EThing::Rink:
	{
		FRink R;
		uint8 Stage = 0;
		Ar << R.Pos << R.Yaw << R.Z << R.Size << Stage;
		if (Ar.IsError() || !Sane(FVector(R.Pos, R.Z)) || !Sane(R.Yaw) || R.Size < 0 || R.Size > 2 || Stage > (uint8)FRink::EStage::Ice) return false;
		At = Rink->SetRink(Id, R, (FRink::EStage)Stage);
		break;
	}
	case EThing::Lift:
	{
		FLift L;
		uint8 Haul = 0;
		Ar << Haul << L.Bottom << L.Top << L.bOn;
		if (Ar.IsError() || Haul >= (uint8)ELift::Num || !Sane(L.Bottom) || !Sane(L.Top)) return false;
		L.Kind = (ELift)Haul;
		L.Id = Id;
		if (const double D = FVector2D::Distance(L.Bottom, L.Top); D < FLift::Shortest - 1 || D > L.Spec().Longest + 1) return false;
		At = Lifts->SetLift(L);
		break;
	}
	case EThing::Weather:
	{
		int32 Time = 0;
		bool bSnow = false, bLamps = false;
		Ar << Time << bSnow << bLamps;
		if (Ar.IsError() || Id != 1) return false;
		if (Sky->Time != (Time & 3))
		{
			Sky->SetTime(Time, false);
			if (Groomer) Groomer->bLights = Sky->Time >= 2;
		}
		Sky->bSnowing = bSnow;
		if (Gear->bLampsOn != bLamps) Gear->SwitchLamps(Groomer ? Groomer->Here() : Snow::BaseStation);
		At = 0;
		break;
	}
	default: return false;
	}
	// Remember it the way it is described from here. If there was no room for it, the next round tells the others it is gone.
	TArray<uint8> Now;
	FMemoryWriter Aw(Now);
	if (At != INDEX_NONE) WriteThing(Kind, At, Aw);
	Described.Add(KeyOf(K, Id), MoveTemp(Now));
	return true;
}

bool ASnowGameState::HearGone(const TArray<uint8>& Body)
{
	FMemoryReader Ar(Body);
	uint8 K = 0;
	uint32 Id = 0;
	Ar << K << Id;
	if (Ar.IsError() || K >= (uint8)EThing::Count) return false;
	Described.Remove(KeyOf(K, Id));
	auto Find = [Id](const auto& List) { return List.IndexOfByPredicate([Id](const auto& T) { return T.Id == Id; }); };
	int32 I = INDEX_NONE;
	AGroomer::EPick Pick = AGroomer::EPick::None;
	switch ((EThing)K)
	{
	case EThing::Cannon: if ((I = Find(Gear->Cannons)) != INDEX_NONE) { Gear->RemoveCannon(I); Pick = AGroomer::EPick::Cannon; } break;
	case EThing::Lamp: if ((I = Find(Gear->Lamps)) != INDEX_NONE) { Gear->RemoveLamp(I); Pick = AGroomer::EPick::Lamp; } break;
	case EThing::Design: if ((I = Find(Park->Designs)) != INDEX_NONE) { Park->RemoveDesign(I); Pick = AGroomer::EPick::Design; } break;
	case EThing::Line: if ((I = Find(Park->Lines)) != INDEX_NONE) { Park->RemoveLine(I); Pick = AGroomer::EPick::Stake; } break;
	case EThing::Rink: if ((I = Find(Rink->Rinks)) != INDEX_NONE) { Rink->Remove(I); Pick = AGroomer::EPick::Rink; } break;
	case EThing::Lift: if ((I = Find(Lifts->Lifts)) != INDEX_NONE) { Lifts->Remove(I); Pick = AGroomer::EPick::Lift; } break;
	case EThing::Trail: if ((I = Find(Trails->Trails)) != INDEX_NONE) { Trails->RemoveTrail(I); if (Groomer) Groomer->TrailGone(I); } break;
	default: break;
	}
	if (Pick != AGroomer::EPick::None && Groomer) Groomer->Shifted(Pick, I, -1);
	return true;
}
