#pragma once
// Engine sounds, computed sample by sample. Plain C++ so Tools/sounds.sh can render and measure them without the game.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "EngineIr.h"

namespace EngineDsp
{
	constexpr float Pi2 = 6.2831853f;

	struct FNoise
	{
		uint32_t S = 1;
		float operator()() { S = S * 1664525u + 1013904223u; return float(S >> 8) / 8388608.f - 1.f; }
	};

	/** Two-pole resonator, unity gain at its peak. Rings like a pipe, a chamber or a casting. */
	struct FRing
	{
		float A1 = 0, A2 = 0, G = 0, Y1 = 0, Y2 = 0, X1 = 0, X2 = 0;
		void Set(float Hz, float Q, float Rate)
		{
			const float W = Pi2 * Hz / Rate, Al = std::sin(W) / (2 * Q), N = 1 + Al;
			G = Al / N;
			A1 = -2 * std::cos(W) / N;
			A2 = (1 - Al) / N;
		}
		float operator()(float X)
		{
			const float Y = G * (X - X2) - A1 * Y1 - A2 * Y2;
			X2 = X1; X1 = X; Y2 = Y1; Y1 = Y;
			return Y;
		}
	};

	inline float Toward(float V, float Want, float Seconds, float Rate) { return V + (Want - V) * (1 - std::exp(-1 / (Seconds * Rate))); }
	inline float Mix(float A, float B, float T) { return A + (B - A) * T; }
	inline float Clamp01(float V) { return V < 0 ? 0 : V > 1 ? 1 : V; }

	/** A recorded impulse response played by whatever goes in: the real pipe, or the real steel. */
	struct FConv
	{
		std::vector<float> H, Acc;
		int At = 0, Len = 0;
		void Set(const int16_t* Data, int Num, float Gain, float Rate)
		{
			Len = int(Num * Rate / 48000) - 1;
			H.assign(Len, 0.f);
			for (int I = 0; I < Len; ++I)
			{
				const float P = I * 48000 / Rate;
				const int K = int(P);
				if (K + 1 < Num) H[I] = (Data[K] + (Data[K + 1] - Data[K]) * (P - K)) * Gain * std::sqrt(48000 / Rate);
			}
			Acc.assign(Len + 1024, 0.f);
			At = 0;
		}
		float operator()(float X)
		{
			// Every input sample adds its whole ringing to what is still to come, which the compiler turns into wide vector adds.
			float* __restrict A = Acc.data() + At;
			const float* __restrict B = H.data();
			if (std::fabs(X) > 1e-7f) for (int I = 0; I < Len; ++I) A[I] += X * B[I];
			const float Y = *A;
			if (++At == 1024)
			{
				std::memmove(Acc.data(), Acc.data() + 1024, Len * sizeof(float));
				std::memset(Acc.data() + Len, 0, 1024 * sizeof(float));
				At = 0;
			}
			return Y;
		}
	};
	/** One-pole low-pass. */
	struct FSoft
	{
		float Y = 0, K = 1;
		void Set(float Hz, float Rate) { K = 1 - std::exp(-Pi2 * Hz / Rate); }
		float operator()(float X) { Y += (X - Y) * K; return Y; }
	};
	inline float Frac(float V) { return V - std::floor(V); }

	/** What a cylinder pushes out of its port, by the share of its cycle gone since the valve opened: the burst, then the piston sweeping the rest. */
	inline float PortFlow(float P, float Sharp)
	{
		const float Burst = (1 - std::exp(-P * 260 * Sharp)) * std::exp(-P * 34 * Sharp);
		const float Sweep = P < 0.28f ? std::sin(Pi2 * 0.5f * P / 0.28f) : 0;
		return Burst + 0.16f * Sweep;
	}

	/** A real engine on tape, with its speed and effort known all the way through. Made by Tools/sound/make_recording.py. */
	struct FRecording
	{
		struct FMark { float Rpm, Load, Gain, Ok; };
		float Rate = 24000;
		int Hop = 1200;
		/** The speeds there is plenty of, and how many seconds a stretch must stay clean. */
		float Lo = 0, Hi = 0, Need = 1;
		std::vector<FMark> Marks;
		std::vector<int16_t> Pcm;
		bool Parse(const uint8_t* Data, size_t Size)
		{
			uint32_t H[8];
			if (Size < sizeof(H)) return false;
			std::memcpy(H, Data, sizeof(H));
			const size_t MarkBytes = size_t(H[3]) * sizeof(FMark), PcmBytes = size_t(H[2]) * 2;
			if (std::memcmp(Data, "SGR2", 4) != 0 || H[3] < 100 || H[4] == 0 || Size < sizeof(H) + MarkBytes + PcmBytes || size_t(H[3]) * H[4] > H[2]) return false;
			Rate = float(H[1]);
			Hop = int(H[4]);
			std::memcpy(&Lo, &H[5], 4);
			std::memcpy(&Hi, &H[6], 4);
			std::memcpy(&Need, &H[7], 4);
			if (!(Lo > 100 && Hi > Lo && Need > 0.2f && Need < 5)) return false;
			Marks.resize(H[3]);
			Pcm.resize(H[2]);
			std::memcpy(Marks.data(), Data + sizeof(H), MarkBytes);
			std::memcpy(Pcm.data(), Data + sizeof(H) + MarkBytes, PcmBytes);
			return true;
		}
		FMark At(double P) const
		{
			const double F = P / Hop;
			const int N = int(Marks.size()) - 2, I = F < 0 ? 0 : F > N ? N : int(F);
			const float T = Clamp01(float(F - I));
			const FMark &A = Marks[I], &B = Marks[I + 1];
			return { Mix(A.Rpm, B.Rpm, T), Mix(A.Load, B.Load, T), Mix(A.Gain, B.Gain, T), A.Ok };
		}
		float Sample(double P) const
		{
			const int I = int(P);
			if (I < 1 || I + 2 >= int(Pcm.size())) return 0;
			const float T = float(P - I), A = Pcm[I - 1], B = Pcm[I], C = Pcm[I + 1], D = Pcm[I + 2];
			return (B + 0.5f * T * (C - A + T * (2 * A - 5 * B + 4 * C - D + T * (3 * (B - C) + D - A)))) / 32768;
		}
	};
	/** Plays the recording at any speed and effort: always from a stretch where the real engine was doing much the same, joined on the beat. */
	struct FPlayer
	{
		const FRecording* Tape = nullptr;
		struct FVoice { double At = 0; float Step = 1, Gain = 1, Load = 0; } Now, Next;
		float Rate = 48000, Age = 0, Fade = -1, Alike = 0;
		int Beat = 0;
		std::vector<float> Tired;
		FNoise N;
		static constexpr float Join = 0.14f;

		void Init(const FRecording* InTape, float InRate)
		{
			Tape = InTape;
			Rate = InRate;
			N.S = 2024;
			Tired.assign(Tape->Marks.size(), 0.f);
			Now = Next = FVoice();
			Fade = -1;
			Beat = 0;
			Now.At = Pick(Tape->Lo, 0.2f) * double(Tape->Hop);
			Set(Now, Tape->Lo);
		}
		/** The nearest speed there is plenty of on the tape; beyond it, the playing speed makes up the rest. */
		float Within(float Rpm) const { return Rpm < Tape->Lo ? Tape->Lo : Rpm > Tape->Hi ? Tape->Hi : Rpm; }
		void Set(FVoice& V, float Rpm) const
		{
			const FRecording::FMark M = Tape->At(V.At);
			const float R = Rpm / M.Rpm;
			V.Step = (R < 0.4f ? 0.4f : R > 2.4f ? 2.4f : R) * Tape->Rate / Rate;
			V.Gain = M.Gain;
			V.Load = M.Load;
		}
		int Pick(float Rpm, float Load)
		{
			const int Need = int(Tape->Need * Tape->Rate / Tape->Hop), Num = int(Tape->Marks.size());
			int Best = 10, Run = 0;
			float Low = 1e9f;
			for (float& T : Tired) T *= 0.86f;
			// Backwards, so the length of clean tape ahead of each spot is known.
			for (int I = Num - 1; I >= 4; --I)
			{
				const FRecording::FMark& M = Tape->Marks[I];
				Run = M.Ok > 0.5f ? Run + 1 : 0;
				if (Run < Need) continue;
				const float Off = std::fabs(std::log(Within(Rpm) / M.Rpm)), Cost = 5 * Off + 0.8f * std::fabs(Load - M.Load) + Tired[I] + 0.12f * std::fabs(N());
				if (Cost < Low) { Low = Cost; Best = I; }
			}
			for (int I = Best - 14; I < Best + 26; ++I) if (I >= 0 && I < Num) Tired[I] += 0.9f;
			return Best;
		}
		void Switch(float Rpm, float Load)
		{
			Next.At = Pick(Rpm, Load) * double(Tape->Hop);
			Set(Next, Rpm);
			// Slide the new stretch until its strokes fall on the old one's: search one whole engine cycle.
			const int Lags = int(Tape->Rate * 120 / Tape->At(Next.At).Rpm);
			const auto Match = [&](double From)
			{
				double AB = 0, AA = 1e-9, BB = 1e-9;
				for (int K = 0; K < 170; ++K)
				{
					const float A = Tape->Sample(Now.At + K * 40.0 * Now.Step), B = Tape->Sample(From + K * 40.0 * Next.Step);
					AB += A * B; AA += A * A; BB += B * B;
				}
				return float(AB / std::sqrt(AA * BB));
			};
			double Best = Next.At;
			Alike = -1;
			for (int L = 0; L < Lags; L += 10) { const float M = Match(Next.At + L); if (M > Alike) { Alike = M; Best = Next.At + L; } }
			const double Mid = Best;
			for (int L = -9; L < 10; L += 3) { const float M = Match(Mid + L); if (M > Alike) { Alike = M; Best = Mid + L; } }
			Next.At = Best;
			Alike = Clamp01(Alike);
			Fade = 0;
		}
		float Tick(float Rpm, float Load)
		{
			if ((Beat++ & 31) == 0)
			{
				Set(Now, Rpm);
				if (Fade >= 0) Set(Next, Rpm);
				else
				{
					const FRecording::FMark M = Tape->At(Now.At + 0.3 * Tape->Rate);
					const float Off = std::fabs(std::log(Within(Rpm) / Tape->At(Now.At).Rpm));
					if (Age > 1.5f || (Age > 0.12f && M.Ok < 0.5f) || (Age > 0.08f && Off > 0.45f) || (Age > 0.30f && (std::fabs(Load - Now.Load) > 0.5f || Off > 0.22f)) || Now.At + Tape->Rate > double(Tape->Pcm.size())) Switch(Rpm, Load);
				}
			}
			Age += 1 / Rate;
			float Y = Now.Gain * Tape->Sample(Now.At);
			Now.At += Now.Step;
			if (Fade >= 0)
			{
				const float B = 0.5f - 0.5f * std::cos(0.5f * Pi2 * Fade), A = 1 - B;
				Y = (A * Y + B * Next.Gain * Tape->Sample(Next.At)) / std::sqrt(A * A + B * B + 2 * A * B * Alike);
				Next.At += Next.Step;
				Fade += 1 / (Join * Rate);
				if (Fade >= 1) { Now = Next; Fade = -1; Age = N() * 0.35f; }
			}
			return Y;
		}
	};

	/** Straight-six turbo diesel, 700 to 2000 rpm, with tracks underneath. Plays a real one if there is a recording, else works it out. */
	struct FDiesel
	{
		float Rate = 48000, Cycle = 0, Rpm = 0, Load = 0, Spool = 0, Was = 0, TurboPh = 0, Fan = 0, Cleat = 0, Dc = 0, Wander = 0, Tick2 = 0;
		float Amp[6] = {}, Late[6] = {}, Last[6] = {}, Slap = 0, SlapV = 0, Clank = 0;
		FNoise N;
		FConv Pipe, Open, Steel;
		/** The knock alone, kept apart so the last stage can let it through untouched. */
		float Knock = 0;
		float Bang = 0, BangV = 0, Hard = 1;
		static constexpr float ThumpLevel = 1.6f, SnapLevel = 0.8f, KnockHz = 1500;
		FRing Clack[3];
		FSoft KnockTop, Air, Body, Body2, FanLo, FanHi, Whistle, Crack;

		void Init(float InRate)
		{
			Rate = InRate;
			Pipe.Set(EngineIr::Mild, sizeof(EngineIr::Mild) / 2, EngineIr::MildGain, Rate);
			Open.Set(EngineIr::Open, sizeof(EngineIr::Open) / 2, EngineIr::OpenGain, Rate);
			Steel.Set(EngineIr::Steel, sizeof(EngineIr::Steel) / 2, EngineIr::SteelGain, Rate);
			Clack[0].Set(68, 0.8f, Rate); Clack[1].Set(105, 0.7f, Rate); Clack[2].Set(1150, 0.45f, Rate);   // a deep thump under a snap too short and wide to have a note of its own
			KnockTop.Set(KnockHz, Rate);
			Air.Set(1100, Rate); Body.Set(1300, Rate); Body2.Set(2200, Rate); FanLo.Set(520, Rate); FanHi.Set(110, Rate); Whistle.Set(60, Rate); Crack.Set(2600, Rate);
			for (float& A : Amp) A = 0.4f;
		}
		FPlayer Player;
		FSoft Shut, Shut2;
		void Use(const FRecording* Tape)
		{
			Player.Init(Tape, Rate);
		}
		/** The recorded engine. Throttle opens it up: brighter and stronger, never just louder. */
		float Recorded()
		{
			const float X = Player.Tick(Mix(700, 2000, Rpm), Load);
			if ((Player.Beat & 63) == 1) { const float Hz = 1500 * std::pow(4.5f, Clamp01(0.55f * Load + 0.55f * Rpm)); Shut.Set(Hz, Rate); Shut2.Set(Hz * 1.4f, Rate); }
			const float Y = Shut2(Shut(X));
			return RecordedLevel * Mix(0.50f, 1.25f, Clamp01(0.7f * Load + 0.45f * Rpm)) * Y;
		}
		static constexpr float RecordedLevel = 2.1f;
		float Speed01() const { return Mix(700, 2000, Rpm); }
		/** InRpm and InLoad 0..1, Speed in m/s, Frame is anything else knocking on the machine's steel. */
		float Tick(float InRpm, float InLoad, float Speed, float Frame = 0)
		{
			// Heavy flywheel: slow to answer, and it labours before the turbo catches up.
			Rpm = Toward(Rpm, InRpm - 0.16f * InLoad * (1 - Spool), InRpm > Rpm ? Mix(0.35f, 0.8f, Clamp01(InLoad)) : 0.5f, Rate);
			if (Rpm < -0.12f) Rpm = -0.12f;
			Load = Toward(Load, InLoad, 0.18f, Rate);
			Spool = Toward(Spool, Clamp01(0.25f * Rpm + 0.85f * Load * (0.4f + 0.6f * Rpm)), 0.9f, Rate);

			// The governor never quite settles.
			const bool bTape = Player.Tape != nullptr;
			Wander += (N() - Wander) * (4.f / Rate);
			const float Turns = Mix(700, 2000, Rpm) / 60 * (1 + 1.6f * Wander);
			Cycle = Frac(Cycle + Turns * 0.5f / Rate);

			// No two cylinders are alike, and no cylinder fires the same way twice.
			static const float Trim[6] = { 1.f, 0.86f, 1.09f, 0.93f, 1.12f, 0.88f }, Runner[6] = { 0.f, 0.012f, 0.021f, 0.005f, 0.026f, 0.015f };
			float Flow = 0;
			for (int I = 0; I < 6; ++I)
			{
				const float P = Frac(Cycle + I / 6.f - Runner[I] - Late[I]);
				if (P < Last[I] - 0.5f)
				{
					const float Even = Mix(1.2f, 1.0f, Rpm);
					Amp[I] = (1 + (Trim[I] - 1) * Even) * (0.42f + 0.90f * Load) * (1 + 0.11f * N());
				}
				// Injection lights the next charge a little before the port opens: that is the knock.
				if (P >= 0.62f && Last[I] < 0.62f)
				{
					// Charge burning all at once: hardest when cold and slow, or when the pedal is down.
					Hard = (0.72f + 0.55f * Load) * Mix(1.05f, 0.85f, Clamp01(Rpm)) * (Trim[I] * Trim[I]) * (1 + 0.22f * N());
					BangV += Hard;
					SlapV += Amp[I] * Mix(1.0f, 0.62f, Rpm) * (0.8f + 0.5f * std::fabs(N()));
					Late[I] = 0.0022f * N();
				}
				// Valves and injectors, small and never quite in step.
				if (P >= 0.31f && Last[I] < 0.31f) Tick2 += 0.20f * (0.5f + 0.5f * std::fabs(N()));
				Last[I] = P;
				Flow += Amp[I] * PortFlow(P, 1);
			}
			// Gas is turbulent, and rougher the harder it is driven. The pipe answers mostly to how fast the flow changes.
			const float Rough = Air(N()) * 5.0f, Gas = Flow * (1 + (0.05f + 0.09f * Load) * Rough);
			const float Jump = (Gas - Was) * Rate * 0.00055f;
			Was = Gas;
			const float Push = 0.55f * Crack(Jump) + 0.45f * (Gas - Dc);
			Dc += (Gas - Dc) * (25.f / Rate);
			const float Exh = bTape ? 0 : 0.62f * Pipe(Push) + Mix(0.10f, 0.24f, Load) * Open(Push);

			// Everything structural rings the same recorded steel: combustion, valves, track cleats, pumps.
			Slap += (SlapV - Slap) * 0.22f;
			SlapV *= 1 - 1500 / Rate;
			Tick2 *= 1 - 5200 / Rate;
			const float V = std::fabs(Speed);
			Cleat += V / 0.283f / Rate;
			if (Cleat >= 1)
			{
				Cleat -= 1 + 0.12f * N();
				Clank += (0.25f + 0.75f * std::fabs(N())) * Clamp01(V / 4);
			}
			Clank *= 1 - 900 / Rate;
			const float Struck = Body2(Body(Steel((bTape ? 0 : 0.18f * Slap * (1 + 0.30f * N()) + 0.20f * Tick2 * N()) + 0.30f * Clank * N() + Frame)));

			if (bTape)
			{
				Knock = 0;   // the recording brings its own
				return Recorded() + 0.70f * Struck;
			}
			Bang += (BangV - Bang) * 0.45f;
			BangV *= 1 - 2200 / Rate;
			const float Crackle = Bang * (0.75f + 0.45f * N());
			Knock = KnockTop(ThumpLevel * (Clack[0](Bang) + 0.8f * Clack[1](Bang)) + SnapLevel * Clack[2](Crackle));

			// The cooling fan stays well behind the engine.
			Fan = Frac(Fan + Turns * 7 / Rate);
			const float Wash = FanLo(N()), Blow = (Wash - FanHi(Wash)) * (1 + 0.35f * std::sin(Pi2 * Fan)) * Mix(0.04f, 0.24f, Clamp01(Rpm));
			// The turbo is a thread of pitched air, not a tone.
			TurboPh = Frac(TurboPh + (950 + 1500 * Spool) * (1 + 0.5f * Wander) / Rate);
			const float Turbo = std::sin(Pi2 * TurboPh) * (0.004f + 0.25f * std::fabs(Whistle(N()))) * Spool * Spool;
			return Mix(0.50f, 0.56f, Load) * Exh + 0.55f * Struck + 0.42f * Blow + 0.30f * Turbo;
		}
	};

	/** Big twin-cylinder two-stroke, 1150 to 6300 rpm: thumps and misses at idle, growls on the pipe. */
	struct FTwoStroke
	{
		float Rate = 48000, Turn = 0, Rpm = 0, Load = 0, Was = 0, Dc = 0, Wander = 0, Belt = 0, Lug = 0, LugHit = 0;
		float Amp[2] = { 0.5f, 0.5f }, Last[2] = {}, Rattle = 0;
		FNoise N;
		FConv Can, Open;
		FSoft Air, Crack, Top, Top2, Rub, RubLow, Intake;
		FRing Case[3];

		FPlayer Player;
		FSoft Shut, Shut2;
		/** It was recorded from a distance, which thins it out: the low end is put back. */
		FSoft Deep, Deep2;
		static constexpr float RecordedLevel = 2.3f, BodyLevel = 2.4f;
		void Use(const FRecording* Tape) { Player.Init(Tape, Rate); Deep.Set(170, Rate); Deep2.Set(260, Rate); }
		void Init(float InRate)
		{
			Rate = InRate;
			Can.Set(EngineIr::Can, sizeof(EngineIr::Can) / 2, EngineIr::CanGain, Rate);
			Open.Set(EngineIr::Mild, sizeof(EngineIr::Mild) / 2, EngineIr::MildGain, Rate);
			Air.Set(1500, Rate); Crack.Set(3200, Rate); Top.Set(1700, Rate); Top2.Set(2600, Rate); Rub.Set(700, Rate); RubLow.Set(120, Rate); Intake.Set(650, Rate);
			Case[0].Set(410, 3, Rate); Case[1].Set(735, 4, Rate); Case[2].Set(1190, 4, Rate);
		}
		float Track(float Speed)
		{
			// The track slaps its lugs down; the belt just rubs.
			const float V = std::fabs(Speed), V01 = Clamp01(V / 26);
			Lug += V / 0.073f / Rate;
			if (Lug >= 1) { Lug -= 1; LugHit = 0.5f + 0.5f * std::fabs(N()); }
			LugHit *= 1 - 420 / Rate;
			const float Hiss = Rub(N());
			return (Hiss - RubLow(Hiss)) * V01 * (0.8f + 1.1f * LugHit);
		}
		float Tick(float InRpm, float InLoad, float Speed)
		{
			Rpm = Toward(Rpm, InRpm, InRpm > Rpm ? 0.10f : 0.24f, Rate);   // almost no flywheel
			Load = Toward(Load, InLoad, 0.04f, Rate);
			Wander += (N() - Wander) * (9.f / Rate);
			const float Turns = Mix(1150, 6300, Rpm) / 60 * (1 + 2.6f * Wander * Mix(1.6f, 0.6f, Clamp01(Rpm * 2)));
			Turn = Frac(Turn + Turns / Rate);
			if (Player.Tape)
			{
				// The real thing, from its own idle to its own top speed. Shutting the throttle takes the edge off at once.
				const float X = Player.Tick(Mix(Player.Tape->Lo, Player.Tape->Hi, Rpm < 0 ? 0 : Rpm) * (1 + Wander), Load);
				if ((Player.Beat & 63) == 1) { const float Hz = 1200 * std::pow(1.8f, Clamp01(0.65f * Load + 0.4f * Rpm)); Shut.Set(Hz, Rate); Shut2.Set(Hz * 1.4f, Rate); }
				return RecordedLevel * Mix(0.46f, 1.25f, std::sqrt(Clamp01(0.6f * Load + 0.5f * Rpm))) * (0.75f * Shut2(Shut(X)) + BodyLevel * Clamp01(2.5f * Rpm) * Deep2(Deep(X))) + 0.18f * Track(Speed);
			}
			// Off the pipe a two-stroke only lights properly every other time, and not even that reliably.
			const float Clean = Clamp01(Load * 1.3f + (Rpm - 0.45f));
			float Flow = 0;
			for (int I = 0; I < 2; ++I)
			{
				const float P = Frac(Turn + I * 0.5f + I * 0.012f);
				if (P < Last[I] - 0.5f)
				{
					Amp[I] = (0.55f + 0.65f * Load) * (I ? Mix(0.62f, 0.92f, Clean) : 1) * (1 + Mix(0.30f, 0.08f, Clean) * N());
					if (N() > Mix(0.55f, 1.1f, Clean)) Amp[I] *= 0.22f;
					Rattle += Amp[I] * (0.6f + 0.4f * std::fabs(N()));
				}
				Last[I] = P;
				Flow += Amp[I] * PortFlow(P, 0.42f);
			}
			const float Gas = Flow * (1 + (0.18f + 0.18f * Load) * 4.4f * Air(N()));
			const float Jump = (Gas - Was) * Rate * Mix(0.00050f, 0.00016f, Clamp01(Rpm));
			Was = Gas;
			const float Push = 0.6f * Crack(Jump) + 0.5f * (Gas - Dc);
			Dc += (Gas - Dc) * (40.f / Rate);
			const float Exh = 0.60f * Can(Push) + 0.55f * Open(Push);

			// Thin crankcase and the carburettors gulping under the hood.
			Rattle *= 1 - 1700 / Rate;
			const float R = Rattle * N(), Hood = Case[0](R) + 0.8f * Case[1](R) + 0.6f * Case[2](R);
			const float Gulp = Intake(N()) * Flow * Load;
			const float Run = Track(Speed);
			const float Raw = 0.80f * Exh + 0.55f * Hood * Mix(1, 0.6f, Rpm) + 0.45f * Gulp + 0.60f * Run;
			return Top2(Top(Raw));
		}
	};

	/** An axial piston pump or motor: nine pistons, each worn its own way, pushing rough oil. */
	struct FPump
	{
		float Ph = 0, Hold = 1;
		int Piston = 0;
		float Tick(float Hz, float Rate, FNoise& N)
		{
			static const float Worn[9] = { 1.f, 0.82f, 1.12f, 0.94f, 1.06f, 0.78f, 1.15f, 0.90f, 1.02f };
			Ph += Hz / Rate;
			if (Ph >= 1)
			{
				Ph -= std::floor(Ph);
				Piston = (Piston + 1) % 9;
				Hold = Worn[Piston] * (1 + 0.14f * N());
			}
			// The port opens with a snap and the pressure falls away, which gives it a growl rather than a hum.
			const float Stroke = Hold * (0.45f * (std::sin(Pi2 * 0.5f * Ph) - 0.6366f) + 1.3f * (std::exp(-9 * Ph) - 0.1111f));
			return Stroke * (1 + 0.35f * N()) + 0.10f * Hold * N();
		}
	};
	/** Everything the hydraulics say: track drive, implement pump, valves, relief, and the drum motor. It all reaches you through the machine's steel. */
	struct FHydraulics
	{
		float Rate = 48000, Flow = 0, Press = 0, Relief = 0, Clack = 0, Drum = 0, DrumLoad = 0, Drive = 0, Tl = 0, Tr = 0, Chat = 0, Gurgle = 0, Knock = 0;
		FNoise N;
		FPump Left, Right, Main, Motor;
		FSoft Hiss, HissLow, Oil, Slow;
		/** Straight to the ear, beside what Tick sends into the steel. */
		float Aloud = 0;
		void Init(float InRate)
		{
			Rate = InRate;
			N.S = 4711;
			Hiss.Set(1500, Rate); HissLow.Set(260, Rate); Oil.Set(900, Rate); Slow.Set(14, Rate);
		}
		void Valve(float Hard) { Clack = Hard; Knock = Hard; }

		/** Tracks in m/s, InDrive 0..1 track effort, InFlow -1 (lowering) .. 1 (lifting), EngineRpm turns the pump, the rest 0..1. */
		float Tick(float TrackL, float TrackR, float InDrive, float InFlow, float InPress, float InRelief, float InDrum, float InDrumLoad, float EngineRpm)
		{
			Tl = Toward(Tl, std::fabs(TrackL), 0.06f, Rate);
			Tr = Toward(Tr, std::fabs(TrackR), 0.06f, Rate);
			Drive = Toward(Drive, InDrive, 0.12f, Rate);
			Flow = Toward(Flow, InFlow, 0.035f, Rate);
			Press = Toward(Press, InPress, 0.05f, Rate);
			Relief = Toward(Relief, InRelief, 0.04f, Rate);
			Drum = Toward(Drum, InDrum, 0.5f, Rate);
			DrumLoad = Toward(DrumLoad, InDrumLoad, 0.15f, Rate);

			// One motor a side, so turning pulls the two apart.
			float Y = (0.05f + 0.13f * Drive) * (Clamp01(Tl * 2) * Left.Tick(24 + 52 * Tl, Rate, N) + Clamp01(Tr * 2) * Right.Tick(24 + 52 * Tr, Rate, N));
			// The implement pump sits on the engine: it speeds up and bogs down with it.
			const float Up = Flow > 0 ? Flow : 0, Dn = Flow < 0 ? -Flow : 0;
			Y += (Up * (0.22f + 0.30f * Press) + 0.30f * Relief) * Main.Tick(9 * EngineRpm / 60 * (1.25f - 0.12f * Press), Rate, N);
			// Drum motor, pulled down when it bites.
			Y += Drum * (0.09f + 0.16f * DrumLoad) * Motor.Tick((74 + 30 * Drum) * (1 - 0.20f * DrumLoad), Rate, N);

			// Oil through a throttle: a rough, wandering rush.
			Gurgle = 1 + 9 * Slow(N());
			const float Raw = Hiss(N()), Rush = (Raw - HissLow(Raw)) * (Gurgle > 0.2f ? Gurgle : 0.2f);
			// The relief valve chatters on its seat.
			Chat = Frac(Chat + (83 + 260 * Slow.Y) / Rate);
			Aloud = Oil(Rush * (0.95f * Dn + 0.22f * Up + 0.9f * Relief * (0.4f + 1.2f * (1 - Chat))));
			// Spool valve: steel on steel, then the hose jumps.
			Knock *= 1 - 300 / Rate;
			Clack *= 1 - 2600 / Rate;
			return Y + 1.5f * Clack * (1 + N()) + 0.55f * Knock * Knock;
		}
	};

	/** The groomer's belts: cleats knocking over the road wheels, wheels rumbling along inside, and slack that bangs when the pull changes. */
	struct FTracks
	{
		static constexpr float Level = 1.0f, RumbleLevel = 3.4f, KnockLevel = 1.2f, BonkLevel = 1.7f;
		struct FSide
		{
			float V = 0, Cleat = 0, Wheel = 0, Hit = 0, Bonk = 0;
			bool bRolling = false;
			FRing Low, Mid, Big, Big2;
		} Side[2];
		float Rate = 48000, Hard = 1;
		FNoise N;
		FSoft Rough, Rough2, Dull;
		void Init(float R)
		{
			Rate = R;
			N.S = 31337;
			for (int I = 0; I < 2; ++I)
			{
				// The two sides are never quite the same.
				const float K = I ? 1.07f : 0.96f;
				Side[I].Low.Set(74 * K, 1.6f, R); Side[I].Mid.Set(168 * K, 1.5f, R); Side[I].Big.Set(118 * K, 2.4f, R); Side[I].Big2.Set(265 * K, 2.0f, R);
			}
			Rough.Set(150, R); Rough2.Set(210, R); Dull.Set(900, R);
		}
		/** Belt speeds in m/s, InHard 1 on packed snow and 0 in powder. */
		float Tick(float L, float R, float InHard)
		{
			Hard = Toward(Hard, InHard, 0.2f, Rate);
			const float In[2] = { L, R }, Wash = Rough2(Rough(N()));
			float Y = 0;
			for (int I = 0; I < 2; ++I)
			{
				FSide& S = Side[I];
				S.V = Toward(S.V, In[I], 0.09f, Rate);
				// Setting off, stopping or changing direction takes up the slack.
				const bool bNow = std::fabs(S.V) > (S.bRolling ? 0.12f : 0.25f);
				if (bNow != S.bRolling) S.Bonk += bNow ? 1.0f : 0.6f;
				S.bRolling = bNow;
				const float A = std::fabs(S.V), Go = Clamp01(A / 3.5f);
				S.Cleat += A / 0.283f / Rate;
				if (S.Cleat >= 1)
				{
					S.Cleat -= 1 + 0.10f * N();
					const float U = 0.5f * (N() + 1);
					S.Hit += (0.35f + 0.65f * U) * std::sqrt(Go) * Mix(0.45f, 1, Hard);
					// Now and then a wheel drops off a lump, more often on hard ground.
					if (0.5f * (N() + 1) < Mix(0.02f, 0.085f, Hard)) S.Bonk += (0.45f + 0.55f * U) * std::sqrt(Go) * Mix(0.5f, 1, Hard);
				}
				S.Wheel = Frac(S.Wheel + A / 1.9f / Rate);
				const float Grit = 1 + 0.4f * N(), H = S.Hit * Grit, B = S.Bonk * Grit;
				S.Hit *= 1 - 420 / Rate;
				S.Bonk *= 1 - 260 / Rate;
				Y += KnockLevel * (1.1f * S.Low(H) + 1.7f * S.Mid(H)) + BonkLevel * (1.0f * S.Big(B) + 1.9f * S.Big2(B));
				Y += RumbleLevel * Wash * Go * Mix(0.55f, 1, Hard) * (0.75f + 0.35f * std::sin(Pi2 * S.Wheel));
			}
			// The hardest bangs are rounded off, or they would push the engine down every time.
			return 0.75f * std::tanh(Level * Dull(Y) / 0.75f);
		}
	};

	/** What the machines are doing, written by the game once a frame. */
	struct FInputs
	{
		int Machine = 0;             // 0 groomer, 1 snowmobile, 2 none
		float Rpm = 0, Load = 0, Speed = 0;
		float TrackL = 0, TrackR = 0, Drive = 0;                     // m/s, m/s, effort 0..1
		float Flow = 0, Pressure = 0, Relief = 0;
		float Drum = 0, DrumLoad = 0;
		float Cut = 0, Push = 0, Skis = 0;                           // snow noise: m3/s cut, 0..1 pushed, 0..1 under skis
		float Wind = 0, Blow = 0;
		int Valves = 0, Clunks = 0;  // running counts
		float Near = 1;              // how loud the machine is from where the player stands
		int Steps = 0;               // footfalls, a running count
		float StepHard = 1;          // firmness of the snow under the last
		float StepNear = 1;          // how loud they are; quieter when the feet are someone else's
		float Hard = 1;              // how firmly packed the snow under the belts is
	};

	/** Snow is grains breaking, not hiss: random little cracks, more of them the more snow is moved. */
	struct FCrunch
	{
		float Rate = 48000, Hit = 0;
		FNoise N;
		FRing A, B, C;
		void Init(float R, uint32_t Seed) { Rate = R; N.S = Seed; A.Set(310, 0.9f, R); B.Set(690, 1.0f, R); C.Set(1350, 1.0f, R); }
		float Tick(float Amount)
		{
			if (Amount > 0.002f && 0.5f * (N() + 1) < (120 + 900 * Amount) / Rate)
			{
				const float U = std::fabs(N());
				Hit += (N() > 0 ? 1 : -1) * (0.25f + 2.4f * U * U * U * U);   // mostly small, now and then a lump
			}
			Hit *= 1 - 2100 / Rate;
			const float X = Hit * (1 + 0.5f * N());
			return std::sqrt(Amount) * (1.0f * A(X) + 0.9f * B(X) + 0.5f * C(X));
		}
	};

	/** Out in the open but over hard ground: a handful of early bounces, different for each ear. */
	struct FSpace
	{
		std::vector<float> Line;
		int At = 0, Tap[2][5] = {};
		FSoft Dull[2];
		void Init(float R)
		{
			Line.assign(8192, 0.f);
			const float Ms[2][5] = { { 2.9f, 7.3f, 13.1f, 24.7f, 41.3f }, { 4.1f, 9.7f, 16.9f, 29.3f, 47.9f } };
			for (int E = 0; E < 2; ++E) { Dull[E].Set(700, R); for (int I = 0; I < 5; ++I) Tap[E][I] = int(Ms[E][I] * R / 1000); }
		}
		void Tick(float X, float& L, float& R)
		{
			At = (At + 1) & 8191;
			Line[At] = X;
			static const float Gain[5] = { 0.10f, -0.10f, 0.12f, 0.11f, -0.09f };
			float Out[2];
			for (int E = 0; E < 2; ++E)
			{
				float S = 0;
				for (int I = 0; I < 5; ++I) S += Gain[I] * Line[(At - Tap[E][I]) & 8191];
				Out[E] = X * 0.85f + 1.25f * Dull[E](S);
			}
			L = Out[0]; R = Out[1];
		}
	};

	/** Last stage: makes the mix carry on small speakers, which play next to nothing below 200 Hz. */
	struct FMaster
	{
		struct FEar { FSoft L1, L2, Dc, Top; } Ear[2];
		static constexpr float LowLevel = 0.9f, MidLevel = 2.2f, TopHz = 1700, Ceiling = 0.90f;
		static constexpr int Ahead = 224;
		float Env = 0, Fast = 1, Slow = 1, Peak = 0, Hold = 0, Turn = 1, Ease = 0, Wait[2][Ahead] = {};
		int At = 0;
		void Init(float R)
		{
			for (FEar& E : Ear) { E.L1.Set(150, R); E.L2.Set(150, R); E.Dc.Set(130, R); E.Top.Set(TopHz, R); }
			Hold = std::exp(-1 / (0.10f * R));
			Ease = 1 - std::exp(-1 / (0.0011f * R));
			Fast = 1 - std::exp(-Pi2 * 60 / R);
			Slow = 1 - std::exp(-Pi2 * 1.2f / R);
		}
		/** Crack goes past the levelling: strokes must stand out from the rest, not be evened into it. */
		void Tick(float& L, float& R, float Crack)
		{
			float* X[2] = { &L, &R };
			float Y[2];
			for (int I = 0; I < 2; ++I)
			{
				FEar& E = Ear[I];
				const float Low = E.L2(E.L1(*X[I]));
				// Overtones of the bass: the ear puts the missing low note back by itself.
				const float Bent = std::fabs(Low);
				const float Mid = E.Top(*X[I] - Low) + 0.15f * (Bent - E.Dc(Bent));
				Y[I] = LowLevel * Low + MidLevel * Mid;
			}
			// Ride the level down when it gets dense, so heavy work stays louder than idle without breaking up.
			const float A = std::fmax(std::fabs(Y[0]), std::fabs(Y[1]));
			Env += (A - Env) * (A > Env ? Fast : Slow);
			const float Gain = Env > 0.40f ? std::pow(0.40f / Env, 0.55f) : 1;
			Y[0] = 1.25f * Y[0] * Gain + Crack;
			Y[1] = 1.25f * Y[1] * Gain + 0.92f * Crack;
			// See peaks coming and turn down just before them. Bending them flat instead is what sounds like a tin can.
			Peak = std::fmax(std::fmax(std::fabs(Y[0]), std::fabs(Y[1])), Peak * Hold);
			Turn += ((Peak > Ceiling ? Ceiling / Peak : 1) - Turn) * Ease;
			for (int I = 0; I < 2; ++I)
			{
				const float V = Wait[I][At] * Turn;
				Wait[I][At] = Y[I];
				*X[I] = V > 0.98f ? 0.98f : V < -0.98f ? -0.98f : V;
			}
			At = (At + 1) % Ahead;
		}
	};

	/** The whole mix. */
	struct FMixer
	{
		float Rate = 48000, Vol[2] = { 1, 0 }, Cut = 0, Push = 0, Skis = 0, Wind = 0, DrumSnow = 0, Under = 0, Thud = 0, ThPh = 0, Teeth = 0;
		static constexpr float KnockLevel = 1.1f;
		int HeardValves = -1, HeardClunks = -1, HeardSteps = -1;
		float Step = 0, StepPh = 0, StepHard = 1;
		FDiesel Groomer; FTwoStroke Sled; FHydraulics Oil; FSpace Space; FMaster Master; FTracks Tracks; FCrunch Blade, Drum, Belt, Foot; FNoise N;
		FSoft Churn, Churn2, Gust, Gust2, Slide, SlideLow;
		void Init(float R)
		{
			Rate = R;
			Groomer.Init(R); Sled.Init(R); Oil.Init(R); Space.Init(R); Tracks.Init(R); Master.Init(R);
			Blade.Init(R, 77); Drum.Init(R, 1234); Belt.Init(R, 9021); Foot.Init(R, 555);
			N.S = 99;
			Churn.Set(170, R); Churn2.Set(240, R); Gust.Set(340, R); Gust2.Set(0.7f, R); Slide.Set(1300, R); SlideLow.Set(260, R);
		}
		void Events(const FInputs& I)
		{
			if (HeardValves >= 0 && I.Valves != HeardValves) Oil.Valve(1);
			if (HeardClunks >= 0 && I.Clunks != HeardClunks) { Thud = 1; ThPh = 0; }
			if (HeardSteps >= 0 && I.Steps != HeardSteps) { Step = 1; StepPh = 0; StepHard = I.StepHard; }
			HeardSteps = I.Steps;
			HeardValves = I.Valves;
			HeardClunks = I.Clunks;
		}
		void Tick(const FInputs& I, float& L, float& R)
		{
			for (int K = 0; K < 2; ++K) Vol[K] += ((I.Machine == K ? I.Near : 0.f) - Vol[K]) * 0.00025f;
			float Y = 0;
			const bool bCat = I.Machine == 0, bSled = I.Machine == 1;
			if (Vol[0] > 0.001f)
			{
				const float Frame = Oil.Tick(bCat ? I.TrackL : 0, bCat ? I.TrackR : 0, bCat ? I.Drive : 0, I.Flow, I.Pressure, I.Relief, I.Drum, I.DrumLoad, Groomer.Speed01());
				Y += Vol[0] * Tracks.Tick(bCat ? I.TrackL : 0, bCat ? I.TrackR : 0, I.Hard);
				Y += Vol[0] * (Groomer.Tick(bCat ? I.Rpm : 0, bCat ? I.Load : 0, bCat ? I.Speed : 0, Frame) + 0.75f * Oil.Aloud);
			}
			if (Vol[1] > 0.001f) Y += Vol[1] * Sled.Tick(bSled ? I.Rpm : 0, bSled ? I.Load : 0, bSled ? I.Speed : 0);

			Cut = Toward(Cut, Clamp01(I.Cut / 9), 0.07f, Rate);
			Push = Toward(Push, I.Push, 0.12f, Rate);
			Skis = Toward(Skis, I.Skis, 0.05f, Rate);
			Wind = Toward(Wind, I.Wind + I.Blow, 0.3f, Rate);
			DrumSnow = Toward(DrumSnow, I.Drum * I.DrumLoad, 0.12f, Rate);
			Under = Toward(Under, I.Machine == 2 ? 0 : (bSled ? 0.09f : 0.35f) * Clamp01(std::fabs(I.Speed) / 6), 0.1f, Rate);
			// The drum's teeth throw it up in beats.
			Teeth = Frac(Teeth + 20.5f / Rate);
			Y += 0.20f * Blade.Tick(Cut) + 0.13f * Drum.Tick(DrumSnow) * (0.5f + std::sin(Pi2 * Teeth) * std::sin(Pi2 * Teeth)) + 0.11f * Belt.Tick(Under);
			Y += 0.6f * Push * Churn2(Churn(N()));
			const float S = Slide(N()), Swish = S - SlideLow(S);
			Y += 0.28f * Skis * Swish;
			const float Gusty = 1 + 28 * Gust2(N());
			Y += 0.75f * Wind * Gust(N()) * (Gusty > 0.3f ? Gusty : 0.3f);

			// A boot: packed snow creaks short and crisp, powder gives way in a long soft crush.
			if (Step > 0.001f)
			{
				Step *= 1 - Mix(7.f, 13.f, StepHard) / Rate;
				StepPh += (60 + 50 * Step) / Rate;
				Y += I.StepNear * (Mix(0.15f, 0.22f, StepHard) * Foot.Tick(Step * Step) + Mix(0.12f, 0.05f, StepHard) * Step * Step * Swish + 0.05f * Step * Step * Step * std::sin(Pi2 * StepPh));
			}

			ThPh += (150 * Thud + 48) / Rate;
			Y += 0.50f * Thud * (std::sin(Pi2 * ThPh) + 0.7f * N() * (Thud * 5 - 4 > 0 ? Thud * 5 - 4 : 0));
			Thud *= 1 - 14 / Rate;
			Space.Tick(Y, L, R);
			Master.Tick(L, R, KnockLevel * Vol[0] * Groomer.Knock);
		}
	};
}
