#include "SnowGameState.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Groomer.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/ArchiveLoadCompressedProxy.h"
#include "Serialization/ArchiveSaveCompressedProxy.h"
#include "Net/UnrealNetwork.h"
#include "SnowGear.h"
#include "SnowHud.h"
#include "SnowNetTest.h"
#include "SnowLift.h"
#include "SnowPark.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"

static constexpr int32 SaveV1 = 0x53474D31;      // "SGM1"
static constexpr int32 SaveV2 = 0x53474D32;      // "SGM2" adds park blueprints
static constexpr int32 SaveV3 = 0x53474D33;      // "SGM3" adds grade stakes
static constexpr int32 SaveV4 = 0x53474D34;      // "SGM4" adds cannons and lamps
static constexpr int32 SaveV5 = 0x53474D35;      // "SGM5" adds the snowmobile
static constexpr int32 SaveV6 = 0x53474D36;      // "SGM6" records the mountain's seed
static constexpr int32 SaveV7 = 0x53474D37;      // "SGM7" adds the planned width of trails
static constexpr int32 SaveV8 = 0x53474D38;      // "SGM8" adds the points trails were drawn with
static constexpr int32 SaveV9 = 0x53474D39;      // "SGM9" adds ice rinks
static constexpr int32 SaveMagic = 0x53474D3A;   // "SGM:" adds lifts; bump when the layout changes

ASnowGameState::ASnowGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	FString Role;
	bNetTest = FParse::Value(FCommandLine::Get(), TEXT("NetTest="), Role);
}

void ASnowGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASnowGameState, Site);
	DOREPLIFETIME(ASnowGameState, Seed);
	DOREPLIFETIME(ASnowGameState, Print);
	DOREPLIFETIME(ASnowGameState, Protocol);
}

FString ASnowGameState::SaveDir() { return FPaths::ProjectSavedDir() / TEXT("SaveGames"); }
FString ASnowGameState::SavePath() const { return SaveDir() / FPaths::MakeValidFileName(Site) + TEXT(".sgm"); }

TArray<ASnowGameState::FSite> ASnowGameState::Sites() const
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(SaveDir() / TEXT("*.sgm")), true, false);
	TArray<FSite> Out;
	for (const FString& F : Files)
	{
		FSite S;
		S.Name = FPaths::GetBaseFilename(F);
		if (S.Name == TEXT("Test")) continue;
		S.Time = IFileManager::Get().GetTimeStamp(*(SaveDir() / F));
		const FTimespan Ago = FDateTime::UtcNow() - S.Time;
		S.Saved = Ago.GetTotalDays() >= 1 ? FString::Printf(TEXT("%d d"), (int32)Ago.GetTotalDays()) : Ago.GetTotalHours() >= 1 ? FString::Printf(TEXT("%d h"), (int32)Ago.GetTotalHours()) : FString::Printf(TEXT("%d min"), FMath::Max(0, (int32)Ago.GetTotalMinutes()));
		Out.Add(S);
	}
	Out.Sort([](const FSite& A, const FSite& B) { return A.Time > B.Time; });
	return Out;
}

int32 ASnowGameState::PeekSeed(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent)) return FirstSeed;
	FArchiveLoadCompressedProxy Ar(Bytes, NAME_Zlib);
	int32 Magic = 0, S = FirstSeed;
	Ar << Magic;
	if (Magic >= SaveV6) Ar << S;   // older saves are all on the first mountain
	return Ar.IsError() ? FirstSeed : S;
}

void ASnowGameState::Open(const FString& Options)
{
	WatchConnection();
	bDemo = FParse::Param(FCommandLine::Get(), TEXT("GroomDemo"));
	bTest = FParse::Param(FCommandLine::Get(), TEXT("GroomTest"));
	const TArray<FSite> Known = Sites();
	if (Known.Num()) Site = Known[0].Name;
	const bool bNamed = FParse::Value(FCommandLine::Get(), TEXT("SaveName="), Site);
	const FString Asked = UGameplayStatics::ParseOption(Options, TEXT("Site"));
	if (!Asked.IsEmpty()) Site = Asked;
	if (bTest || bNetTest) Site = TEXT("Test");
	const bool bNetLoad = bNetTest && FParse::Value(FCommandLine::Get(), TEXT("NetLoad="), Site);   // read, never written
	bStartInMenu = !Scripted() && !bNamed && Asked.IsEmpty();
	Seed = Scripted() && !bNetLoad ? FirstSeed : PeekSeed(SavePath());
	const FString NewSeed = UGameplayStatics::ParseOption(Options, TEXT("Seed"));
	if (!NewSeed.IsEmpty()) Seed = FCString::Atoi(*NewSeed);
	FParse::Value(FCommandLine::Get(), TEXT("Seed="), Seed);
	Raise();
	Print = Terrain->Field.Fingerprint();
	Protocol = OurProtocol;
	bArrived = true;

	Groomer = Cast<AGroomer>(UGameplayStatics::GetPlayerPawn(GetWorld(), 0));
	if (!ensure(Groomer)) return;
	Groomer->Init(this, true);
	if (!Scripted() || bNetLoad) Load();
	Groomer->bMenu = bStartInMenu || FParse::Param(FCommandLine::Get(), TEXT("Title"));
	ShowHud();
}

void ASnowGameState::OpenSite(const FString& Name)
{
	// Leaving saves the current mountain on the way out.
	UGameplayStatics::OpenLevel(this, TEXT("Mountain"), true, FString::Printf(TEXT("Site=%s"), *Name));
}

void ASnowGameState::NewSite()
{
	static const TCHAR* Names[] = { TEXT("Storberget"), TEXT("North Face"), TEXT("Blue Ridge"), TEXT("Old Pine"), TEXT("Skarvtopp"), TEXT("Long Valley"), TEXT("Stormkullen"), TEXT("Wolf Peak") };
	const TArray<FSite> Known = Sites();
	FString Name;
	for (int32 I = 0; Name.IsEmpty(); ++I)
	{
		const int32 N = UE_ARRAY_COUNT(Names);
		const FString Try = I < N ? FString(Names[I]) : FString::Printf(TEXT("%s %d"), Names[I % N], I / N + 1);
		if (Try != Site && !Known.ContainsByPredicate([&](const FSite& S) { return S.Name == Try; })) Name = Try;
	}
	UGameplayStatics::OpenLevel(this, TEXT("Mountain"), true, FString::Printf(TEXT("Site=%s?Seed=%d"), *Name, FMath::RandRange(1, 999999)));
}

void ASnowGameState::Raise()
{
	UWorld* W = GetWorld();
	const double T0 = FPlatformTime::Seconds();
	Sky = W->SpawnActor<ASnowSky>();
	Terrain = W->SpawnActor<ASnowTerrain>();
	Terrain->Build(Seed, Snow::BaseStation);
	Scenery = W->SpawnActor<ASnowScenery>();
	Scenery->Build(Terrain, Seed);
	Scenery->OnFelled = [this](const FVector2D& At, float Radius, const FVector2D& Push) { TellTrees(At, Radius, Push); };
	Trails = W->SpawnActor<ATrailNetwork>();
	Trails->Init(Terrain);
	Park = W->SpawnActor<ASnowPark>();
	Park->Init(Terrain);
	Gear = W->SpawnActor<ASnowGear>();
	Gear->Init(Terrain);
	Gear->bLaysSnow = !IsGuest();   // the host's cannons make the snow; a guest's only look the part
	Rink = W->SpawnActor<ASnowRink>();
	Rink->Init(this);
	Lifts = W->SpawnActor<ASnowLift>();
	Lifts->Init(this);
	UE_LOG(LogTemp, Display, TEXT("Mountain built in %.2f s"), FPlatformTime::Seconds() - T0);
}

void ASnowGameState::ShowHud()
{
	if (Hud) return;
	if (UGameViewportClient* V = GetWorld()->GetGameViewport())
	{
		Hud = MakeSnowHud(this);
		V->AddViewportWidgetContent(Hud.ToSharedRef(), 10);
	}
}

void ASnowGameState::Tick(float Dt)
{
	Super::Tick(Dt);
	if (bNetTest) RunNetTest(*this, Dt);
	if (IsGuest() && !bArrived) Visit();
	if (!Terrain) return;
	if (Networked() && bArrived && (SinceTold += Dt) > 0.15f)
	{
		SinceTold = 0;
		TellAll();
	}
	if (!Scripted() && !IsGuest() && Groomer && !Groomer->bMenu && !Groomer->bPaused)
	{
		// Autosave at a quiet moment, so it never lays down a pile being pushed; after a while, regardless.
		SinceSave += Dt;
		const bool bQuiet = Groomer->Load < 0.2f && (Groomer->bRiding ? Groomer->Ride().Speed() < 1 : FMath::Abs(Groomer->Speed) < 0.3f);
		if (SinceSave > (bQuiet ? 90 : 300))
		{
			const double T0 = FPlatformTime::Seconds();
			const bool bOk = Save();
			UE_LOG(LogTemp, Display, TEXT("Autosave %s in %.0f ms"), bOk ? TEXT("ok") : TEXT("FAILED"), (FPlatformTime::Seconds() - T0) * 1000);
		}
	}
	if (Sky && Sky->bSnowing && bArrived) Terrain->Field.Snowfall(Dt * 0.0006f);
}

void ASnowGameState::EndPlay(const EEndPlayReason::Type Reason)
{
	if (!Scripted() && !IsGuest() && Groomer) Save();
	if (Hud && GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Hud.ToSharedRef());
	Hud.Reset();
	Super::EndPlay(Reason);
}

bool ASnowGameState::Save()
{
	if (IsGuest()) return false;   // it is the host's mountain
	SinceSave = 0;
	Groomer->SettleGrains();
	TArray<uint8> Bytes;
	{
		FArchiveSaveCompressedProxy Ar(Bytes, NAME_Zlib);
		int32 Magic = SaveMagic;
		Ar << Magic << Seed;
		Terrain->Field.Serialize(Ar);
		Scenery->Serialize(Ar);
		Trails->Serialize(Ar);
		Groomer->SaveState(Ar);
		Park->Serialize(Ar);
		Park->SerializeStakes(Ar);
		Gear->Serialize(Ar);
		Groomer->MySled->Serialize(Ar);
		Rink->Serialize(Ar);
		Lifts->Serialize(Ar);
		Ar.Flush();
	}
	// Write aside then swap, so a crash mid-write cannot destroy the previous save.
	const FString Tmp = SavePath() + TEXT(".tmp");
	return FFileHelper::SaveArrayToFile(Bytes, *Tmp) && IFileManager::Get().Move(*SavePath(), *Tmp, true, true);
}

bool ASnowGameState::Load()
{
	FParse::Value(FCommandLine::Get(), TEXT("SinceSave="), SinceSave);   // lets a check reach the autosave quickly
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *SavePath(), FILEREAD_Silent)) return false;
	FArchiveLoadCompressedProxy Ar(Bytes, NAME_Zlib);
	int32 Magic = 0;
	Ar << Magic;
	if (Magic < SaveV1 || Magic > SaveMagic)
	{
		UE_LOG(LogTemp, Warning, TEXT("Ignoring save with an unknown format"));
		IFileManager::Get().Move(*(SavePath() + TEXT(".old")), *SavePath());
		return false;
	}
	int32 SavedSeed = FirstSeed;
	if (Magic >= SaveV6) Ar << SavedSeed;
	Terrain->Field.Serialize(Ar);
	Scenery->Serialize(Ar);
	Trails->Format = Magic >= SaveV8 ? 2 : Magic >= SaveV7 ? 1 : 0;
	Trails->Serialize(Ar);
	Trails->Format = 2;
	Groomer->SaveState(Ar);
	if (Magic >= SaveV2) Park->Serialize(Ar);
	if (Magic >= SaveV3) Park->SerializeStakes(Ar);
	if (Magic >= SaveV4) Gear->Serialize(Ar);
	if (Magic >= SaveV5) Groomer->MySled->Serialize(Ar);
	if (Magic >= SaveV9) Rink->Serialize(Ar);
	if (Magic >= SaveMagic) Lifts->Serialize(Ar);   // older mountains keep the chairlift they came with
	Terrain->MarkAllDirty();
	UE_LOG(LogTemp, Display, TEXT("Loaded save v%d: %d pages, %d trails, %d blueprints, cat at (%.1f %.1f), %s"), Magic - SaveV1 + 1, Terrain->Field.NumPages(),
		Trails->Trails.Num(), Park->Designs.Num(), Groomer->Pos.X, Groomer->Pos.Y, Ar.IsError() ? TEXT("ERROR") : TEXT("ok"));
	return !Ar.IsError();
}
