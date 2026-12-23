#pragma once
#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EngineDsp.h"
#include "EngineSynth.generated.h"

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
	void Send(const EngineDsp::FInputs& In)
	{
		FScopeLock Lock(&Gate);
		Shared = In;
	}
protected:
	virtual bool Init(int32& SampleRate) override
	{
		NumChannels = 2;
		Mixer.Init(SampleRate);
		if (Load(TEXT("Sounds/Diesel.bin"), Diesel)) Mixer.Groomer.Use(&Diesel);
		if (Load(TEXT("Sounds/Snowmobile.bin"), TwoStroke)) Mixer.Sled.Use(&TwoStroke);
		return true;
	}
	virtual int32 OnGenerateAudio(float* Out, int32 Num) override;
private:
	FCriticalSection Gate;
	EngineDsp::FInputs Shared, Now;
	EngineDsp::FRecording Diesel, TwoStroke;
	EngineDsp::FMixer Mixer;
};
