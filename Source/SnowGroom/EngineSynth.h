#pragma once
#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EngineDsp.h"
#include "EngineSynth.generated.h"

/** Where a sound comes from: 0..1 loud, -1 left to 1 right, 0..1 of the treble left by the distance. */
struct FSoundPlace { float Volume = 1, Pan = 0, Clear = 1; };

/** Plays EngineDsp::FMixer from what the game says the machines are doing. All synthesized, no audio assets. */
UCLASS()
class UEngineSynth : public USynthComponent
{
	GENERATED_BODY()
public:
	static bool Load(const TCHAR* File, EngineDsp::FRecording& Out)
	{
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *(FPaths::ProjectContentDir() / File)) && Out.Parse(Bytes.GetData(), Bytes.Num())) return true;
		UE_LOG(LogTemp, Warning, TEXT("Sound: no recording %s, using the synthesized engine"), File);
		return false;
	}
	/** Game thread, once a frame. */
	void Send(const EngineDsp::FInputs& In, const FSoundPlace& From = FSoundPlace())
	{
		FScopeLock Lock(&Gate);
		Shared = In;
		SharedAt = From;
	}
protected:
	virtual bool Init(int32& SampleRate) override
	{
		NumChannels = 2;
		Mixer.Init(SampleRate);
		// Several players' engines share the recordings, which are never written to once loaded.
		struct FTapes
		{
			EngineDsp::FRecording Diesel, TwoStroke;
			bool bDiesel = Load(TEXT("Sounds/Diesel.bin"), Diesel), bTwoStroke = Load(TEXT("Sounds/Snowmobile.bin"), TwoStroke);
		};
		static FTapes Tapes;
		if (Tapes.bDiesel) Mixer.Groomer.Use(&Tapes.Diesel);
		if (Tapes.bTwoStroke) Mixer.Sled.Use(&Tapes.TwoStroke);
		return true;
	}
	virtual int32 OnGenerateAudio(float* Out, int32 Num) override;
private:
	friend struct FNetTest;
	FCriticalSection Gate;
	EngineDsp::FInputs Shared, Now;
	FSoundPlace SharedAt, At, Heard;       // Heard eases after At, so nothing clicks
	float Dull[2] = { 0, 0 };
	EngineDsp::FMixer Mixer;
};
