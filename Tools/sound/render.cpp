// Renders short test drives of the engine sounds to WAV and measures them.
#include "../../Source/SnowGroom/EngineDsp.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
using namespace EngineDsp;
constexpr int Rate = 48000;

static void Wav(const std::string& Path, const std::vector<float>& X, int Ears = 1)
{
	FILE* F = std::fopen(Path.c_str(), "wb");
	auto U32 = [&](uint32_t V) { std::fwrite(&V, 4, 1, F); };
	auto U16 = [&](uint16_t V) { std::fwrite(&V, 2, 1, F); };
	std::fwrite("RIFF", 1, 4, F); U32(36 + X.size() * 2); std::fwrite("WAVEfmt ", 1, 8, F); U32(16); U16(1); U16(Ears); U32(Rate); U32(Rate * 2 * Ears); U16(2 * Ears); U16(16);
	std::fwrite("data", 1, 4, F); U32(X.size() * 2);
	for (float V : X) { const int16_t S = int16_t(std::max(-1.f, std::min(1.f, V)) * 32767); std::fwrite(&S, 2, 1, F); }
	std::fclose(F);
}
static float Band(const std::vector<float>& X, float Lo, float Hi)
{
	// Energy in a band, by Goertzel at a spread of frequencies.
	double Sum = 0; int N = 0;
	for (float Hz = Lo; Hz < Hi; Hz *= 1.03f, ++N)
	{
		double W = Pi2 * Hz / Rate, C = 2 * std::cos(W), A = 0, B = 0;
		for (float V : X) { const double T = V + C * A - B; B = A; A = T; }
		Sum += (A * A + B * B - C * A * B) / X.size();
	}
	return std::sqrt(Sum / N / X.size());
}
template <typename M> static void Report(const char* Name, float Rpm, float Load, float Speed, float FireHz)
{
	M E; E.Init(Rate);
	for (int I = 0; I < Rate * 3; ++I) E.Tick(Rpm, Load, Speed);
	std::vector<float> X(Rate);
	double Sq = 0, Dc = 0; float Peak = 0;
	for (float& V : X) { V = E.Tick(Rpm, Load, Speed); Sq += V * V; Dc += V; Peak = std::max(Peak, std::fabs(V)); }
	// Strongest repetition rate, from the autocorrelation of the envelope.
	std::vector<float> Env(Rate / 8);
	for (size_t I = 0; I < Env.size(); ++I) { float S = 0; for (int K = 0; K < 8; ++K) S += std::fabs(X[I * 8 + K]); Env[I] = S; }
	float Mean = 0; for (float V : Env) Mean += V / Env.size(); for (float& V : Env) V -= Mean;
	int Best = 0; double Top = 0;
	for (int L = 12; L < 400; ++L) { double S = 0; for (size_t I = 0; I + L < Env.size(); ++I) S += Env[I] * Env[I + L]; if (S > Top * 1.08) { Top = S; Best = L; } }
	double Num = 0, Den = 0;
	for (float Hz = 30; Hz < 9000; Hz *= 1.06f) { const double B = Band(X, Hz, Hz * 1.02f), P = B * B * Hz; Num += P * Hz; Den += P; }
	const float Lo = Band(X, 40, 160), Mid = Band(X, 160, 800), Hi = Band(X, 800, 4000), All = Lo + Mid + Hi;
	std::printf("%-22s rms %.3f peak %.2f dc %+.4f  low %2.0f%% mid %2.0f%% high %2.0f%%  centre %4.0f Hz  pulses %.0f Hz (firing %.0f Hz)\n", Name, std::sqrt(Sq / Rate), Peak, Dc / Rate, Lo / All * 100, Mid / All * 100, Hi / All * 100, Num / Den, 6000.f / Best, FireHz);
}
int main(int Argc, char** Arg)
{
	const std::string Out = Arg[1];
	Report<FDiesel>("diesel idle", 0, 0, 0, 35);
	Report<FDiesel>("diesel driving", 0.5f, 0.35f, 3, 67.5f);
	Report<FDiesel>("diesel full push", 0.85f, 1, 2, 90);
	Report<FTwoStroke>("sled idle", 0, 0, 0, 38);
	Report<FTwoStroke>("sled cruising", 0.5f, 0.4f, 13, 124);
	Report<FTwoStroke>("sled flat out", 1, 1, 27, 210);
	std::vector<float> D, S;
	FDiesel A; A.Init(Rate); FTwoStroke B; B.Init(Rate);
	for (int I = 0; I < Rate * 13; ++I)
	{
		const float T = I / float(Rate);   // idle, pull away, load the blade, ease off, idle
		const bool On = T > 3 && T < 10.5f;
		D.push_back(A.Tick(On ? 0.55f + 0.3f * Clamp01((T - 6) / 1.5f) : 0, On ? 0.35f + 0.65f * Clamp01((T - 6) / 1.5f) : 0, On ? 3 : 0));
	}
	float V = 0;
	for (int I = 0; I < Rate * 11; ++I)
	{
		const float T = I / float(Rate);   // idle, two blips, then flat out and off
		const bool Blip = (T > 2.2f && T < 2.5f) || (T > 3.1f && T < 3.45f), Go = T > 4.5f && T < 8.5f;
		V += ((Go ? 27.f : 0.f) - V) * (Go ? 0.8f : 0.5f) / Rate;
		S.push_back(B.Tick(Go ? 0.6f + 0.4f * V / 27 : Blip ? 0.65f : V / 28 * 0.5f, Go || Blip ? 1 : 0, V));
	}
	Wav(Out + "/engine_groomer.wav", D);
	Wav(Out + "/engine_snowmobile.wav", S);
	FRecording Tapes[2];
	const char* Names[2] = { "Diesel", "Snowmobile" };
	for (int T = 0; T < 2; ++T)
		if (FILE* F = std::fopen((Out + "/../../Content/Sounds/" + Names[T] + ".bin").c_str(), "rb"))
		{
			std::vector<uint8_t> B; uint8_t Buf[65536];
			while (size_t N = std::fread(Buf, 1, sizeof(Buf), F)) B.insert(B.end(), Buf, Buf + N);
			std::fclose(F);
			std::printf("recording %s: %s\n", Names[T], Tapes[T].Parse(B.data(), B.size()) ? "ok" : "BROKEN");
		}
	for (int K = 2; K + 1 < Argc; K += 2)
	{
		// Arg pairs: tape recorded by the game, name of the result.
		FILE* F = std::fopen(Arg[K], "r");
		if (!F) { std::printf("no tape %s\n", Arg[K]); return 1; }
		FMixer M; M.Init(Rate); if (!Tapes[0].Pcm.empty()) M.Groomer.Use(&Tapes[0]); if (!Tapes[1].Pcm.empty()) M.Sled.Use(&Tapes[1]);
		std::vector<float> X;
		FInputs I; float Dt; double Debt = 0;
		while (std::fscanf(F, "%f %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d %d %f", &Dt, &I.Machine, &I.Rpm, &I.Load, &I.Speed, &I.TrackL, &I.TrackR, &I.Drive, &I.Flow, &I.Pressure, &I.Relief, &I.Drum, &I.DrumLoad, &I.Cut, &I.Push, &I.Skis, &I.Wind, &I.Blow, &I.Valves, &I.Clunks, &I.Hard) == 21)
		{
			M.Events(I);
			for (Debt += Dt * Rate; Debt >= 1; Debt -= 1) { float L, R; M.Tick(I, L, R); X.push_back(L); X.push_back(R); }
		}
		std::fclose(F);
		float Peak = 0; for (float V : X) Peak = std::max(Peak, std::fabs(V));
		std::printf("%s: %.1f s, peak %.2f\n", Arg[K + 1], X.size() / 2.f / Rate, Peak);
		Wav(Out + "/" + Arg[K + 1] + ".wav", X, 2);
	}
}
