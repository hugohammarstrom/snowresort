#include "EngineSynth.h"

int32 UEngineSynth::OnGenerateAudio(float* Out, int32 Num)
{
	// Never wait on the game: if it is writing this instant, carry on with the last state.
	if (Gate.TryLock())
	{
		Now = Shared;
		At = SharedAt;
		Gate.Unlock();
	}
	if (At.Volume <= 0 && Heard.Volume < 1e-4f)
	{
		// Someone too far away to hear costs nothing.
		FMemory::Memzero(Out, Num * sizeof(float));
		return Num;
	}
	Mixer.Events(Now);
	for (int32 I = 0; I + 1 < Num; I += 2)
	{
		Mixer.Tick(Now, Out[I], Out[I + 1]);
		Heard.Volume += (At.Volume - Heard.Volume) * 0.0004f;
		Heard.Pan += (At.Pan - Heard.Pan) * 0.0004f;
		Heard.Clear += (At.Clear - Heard.Clear) * 0.0004f;
		for (int32 Ear = 0; Ear < 2; ++Ear)
		{
			Dull[Ear] += (Out[I + Ear] - Dull[Ear]) * Heard.Clear;
			Out[I + Ear] = Dull[Ear] * Heard.Volume * (1 - 0.65f * FMath::Max(0.f, Ear ? -Heard.Pan : Heard.Pan));
		}
	}
	return Num;
}
