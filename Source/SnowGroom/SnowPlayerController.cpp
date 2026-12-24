#include "SnowPlayerController.h"
#include "Engine/NetConnection.h"
#include "Misc/Compression.h"
#include "SnowGameState.h"

ASnowPlayerController::ASnowPlayerController() { PrimaryActorTick.bCanEverTick = true; }

void ASnowPlayerController::Post(ESnowNews Kind, const TArray<uint8>& Body)
{
	uint32 Raw = Body.Num(), Packed = Raw;
	TArray<uint8> Small;
	if (Raw > 200)
	{
		int32 Size = FCompression::CompressMemoryBound(NAME_Oodle, Raw);
		Small.SetNumUninitialized(Size);
		if (FCompression::CompressMemory(NAME_Oodle, Small.GetData(), Size, Body.GetData(), Raw) && Size < (int32)Raw) Packed = Size;
	}
	Out.Add((uint8)Kind);
	Out.Append((const uint8*)&Raw, 4);
	Out.Append((const uint8*)&Packed, 4);
	Out.Append(Packed < Raw ? Small.GetData() : Body.GetData(), Packed);
	Pump();
}

void ASnowPlayerController::Pump()
{
	while (OutAt < Out.Num() && Unconfirmed - Told < Window)
	{
		const int32 N = FMath::Min(Piece, Out.Num() - OutAt);
		const TArray<uint8> Bytes(Out.GetData() + OutAt, N);
		OutAt += N;
		Unconfirmed += N;
		BytesSent += N;
		if (HasAuthority()) ClientPiece(Bytes);
		else ServerPiece(Bytes);
	}
	if (OutAt == Out.Num()) { Out.Reset(); OutAt = 0; }
	else if (OutAt > 4 * 1024 * 1024) { Out.RemoveAt(0, OutAt); OutAt = 0; }
}

void ASnowPlayerController::Tick(float Dt)
{
	Super::Tick(Dt);
	if (GetNetMode() != NM_Standalone) Pump();
}

float ASnowPlayerController::Progress() const
{
	if (In.Num() < Head) return 0;
	uint32 Packed;
	FMemory::Memcpy(&Packed, &In[5], 4);
	return FMath::Clamp(In.Num() / float(Packed + Head), 0.f, 1.f);
}

void ASnowPlayerController::Drop(const TCHAR* Why)
{
	UE_LOG(LogTemp, Warning, TEXT("Closing a connection: %s"), Why);
	In.Reset();
	if (UNetConnection* C = GetNetConnection()) C->Close();
}

void ASnowPlayerController::Take(const TArray<uint8>& Bytes)
{
	In.Append(Bytes);
	BytesReceived += Bytes.Num();
	Heard += Bytes.Num();
	if (HasAuthority()) ClientHeard(Heard);
	else ServerHeard(Heard);

	// The host sends whole mountains. Nobody has reason to send the host anything near that.
	const uint32 Most = HasAuthority() ? 8u << 20 : 1u << 30;
	int32 At = 0;
	while (In.Num() - At >= Head)
	{
		const uint8 Kind = In[At];
		uint32 Raw, Packed;
		FMemory::Memcpy(&Raw, &In[At + 1], 4);
		FMemory::Memcpy(&Packed, &In[At + 5], 4);
		if (Kind >= (uint8)ESnowNews::Count || Raw > Most || Packed > Raw) { Drop(TEXT("a message that makes no sense")); return; }
		if (uint32(In.Num() - At - Head) < Packed) break;
		TArray<uint8> Body;
		Body.SetNumUninitialized(Raw);
		if (Packed == Raw) FMemory::Memcpy(Body.GetData(), In.GetData() + At + Head, Raw);
		else if (!FCompression::UncompressMemory(NAME_Oodle, Body.GetData(), Raw, In.GetData() + At + Head, Packed)) { Drop(TEXT("a damaged message")); return; }
		At += Head + Packed;
		ASnowGameState* State = GetWorld()->GetGameState<ASnowGameState>();
		if (!State || !State->Hear(*this, (ESnowNews)Kind, Body)) { Drop(TEXT("a message that could not be used")); return; }
	}
	if (At) In.RemoveAt(0, At);
}

void ASnowPlayerController::Confirm(int64 Total)
{
	if (Total > Told && Total <= Unconfirmed) Told = Total;
	Pump();
}

void ASnowPlayerController::ServerPiece_Implementation(const TArray<uint8>& Bytes) { Take(Bytes); }
void ASnowPlayerController::ClientPiece_Implementation(const TArray<uint8>& Bytes) { Take(Bytes); }
void ASnowPlayerController::ServerHeard_Implementation(int64 Total) { Confirm(Total); }
void ASnowPlayerController::ClientHeard_Implementation(int64 Total) { Confirm(Total); }
