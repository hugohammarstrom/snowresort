#include "EngineSynth.h"

int32 UEngineSynth::OnGenerateAudio(float* Out, int32 Num)
{
	// Never wait on the game: if it is writing this instant, carry on with the last state.
	if (Gate.TryLock())
	{
		Now = Shared;
		Gate.Unlock();
	}
	Mixer.Events(Now);
	for (int32 I = 0; I + 1 < Num; I += 2) Mixer.Tick(Now, Out[I], Out[I + 1]);
	return Num;
}
