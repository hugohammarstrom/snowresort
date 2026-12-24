#pragma once
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SnowPlayerController.generated.h"

/** What travels between players, apart from where their machines are. */
enum class ESnowNews : uint8 { Hello, World, Snow, Thing, Gone, Trees, Count };

/**
 * One player's line to the host: an ordered stream of messages of any size, in both directions. A whole mountain is
 * megabytes, far more than fits in a remote call, so messages are cut up and only so much is under way at a time.
 */
UCLASS()
class ASnowPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	ASnowPlayerController();
	virtual void Tick(float Dt) override;
	void Post(ESnowNews Kind, const TArray<uint8>& Body);
	/** Has the whole mountain, and hears about changes. */
	bool bCaughtUp = false;
	/** Of the message being received, 0..1. */
	float Progress() const;
	int64 BytesSent = 0, BytesReceived = 0;

private:
	static constexpr int32 Piece = 900, Window = 96 * Piece, Head = 9;
	TArray<uint8> Out, In;
	int32 OutAt = 0;                 // of Out already sent
	int64 Heard = 0, Told = 0, Unconfirmed = 0;
	void Pump();
	void Take(const TArray<uint8>& Bytes);
	void Confirm(int64 Total);
	void Drop(const TCHAR* Why);

	UFUNCTION(Server, Reliable) void ServerPiece(const TArray<uint8>& Bytes);
	UFUNCTION(Client, Reliable) void ClientPiece(const TArray<uint8>& Bytes);
	UFUNCTION(Server, Reliable) void ServerHeard(int64 Total);
	UFUNCTION(Client, Reliable) void ClientHeard(int64 Total);
};
