#include "SnowGrains.h"
#include "Async/ParallelFor.h"
#include "SnowField.h"

static constexpr float R = FSnowGrains::Radius;
static constexpr int32 Batch = 256;

/** Blade-local coordinates and moldboard profile. Matches the blade mesh. */
struct FBladeShape
{
	FTransform3f Frame;
	float X, Lift, Tilt, AC, AS;
	explicit FBladeShape(const FGrainMachine& M) : Frame(M.Frame), X(M.BladeX), Lift(M.BladeLift), Tilt(M.BladeTilt), AC(FMath::Cos(M.BladeAngle)), AS(FMath::Sin(M.BladeAngle)) {}
	FVector3f Local(const FVector3f& P) const
	{
		const FVector3f B = Frame.InverseTransformPosition(P) - FVector3f(X, 0, Lift);
		FVector3f Q(B.X * AC + B.Y * AS, B.Y * AC - B.X * AS, B.Z);
		Q.Z -= Q.Y * Tilt;
		return Q;
	}
	/** Curved in section, with the wings angled forward. */
	static float Face(float Y, float Z)
	{
		const float Curve = Z < 0.5f ? FMath::Lerp(0.1f, -0.08f, FMath::Max(Z, 0.f) / 0.5f) : FMath::Lerp(-0.08f, 0.12f, (Z - 0.5f) / 0.6f);
		return Curve + FMath::Max(0.f, FMath::Abs(Y) - 0.93f) * 0.25f;
	}
};

template <typename F> static void Each(int32 Num, F&& Fn)
{
	const int32 Batches = FMath::DivideAndRoundUp(Num, Batch);
	ParallelFor(Batches, [&](int32 B) { for (int32 I = B * Batch, E = FMath::Min(Num, I + Batch); I < E; ++I) Fn(I); }, Batches < 3);
}

void FSnowGrains::Emit(const FVector& At, const FVector& V)
{
	const FVector3f P(At);
	Pos.Add(P);
	Prev.Add(P);
	Next.Add(P);
	Anchor.Add(P);
	AnchorAge.Add(0);
	Vel.Add(FVector3f(V));
	Rot.Add(FQuat4f(FRotator3f(Rand.FRandRange(0, 360), Rand.FRandRange(0, 360), 0)));
	Size.Add(Rand.FRandRange(0.8f, 1.35f));
	Slot.Add(FreeSlots.Num() ? FreeSlots.Pop(EAllowShrinking::No) : SlotsUsed++);
}

void FSnowGrains::Cut(float Lateral, float HalfWidth, float InVolume, const FVector& At, const FVector& V)
{
	float& Bin = Pending[FMath::Clamp(int32((Lateral / HalfWidth * 0.5f + 0.5f) * Bins), 0, Bins - 1)];
	Bin += InVolume;
	for (; Bin >= Volume; Bin -= Volume)
		Emit(At + FVector(Rand.FRandRange(-0.1f, 0.1f), Rand.FRandRange(-0.1f, 0.1f), Rand.FRandRange(0.f, 0.15f)), V + FVector(0, 0, Rand.FRandRange(0.f, 0.6f)));
}

void FSnowGrains::Remove(int32 I)
{
	Pos.RemoveAtSwap(I, EAllowShrinking::No);
	Prev.RemoveAtSwap(I, EAllowShrinking::No);
	Next.RemoveAtSwap(I, EAllowShrinking::No);
	Vel.RemoveAtSwap(I, EAllowShrinking::No);
	Anchor.RemoveAtSwap(I, EAllowShrinking::No);
	AnchorAge.RemoveAtSwap(I, EAllowShrinking::No);
	Rot.RemoveAtSwap(I, EAllowShrinking::No);
	Size.RemoveAtSwap(I, EAllowShrinking::No);
	FreeSlots.Add(Slot[I]);
	Slot.RemoveAtSwap(I, EAllowShrinking::No);
}

double FSnowGrains::LooseVolume() const
{
	double V = double(Pos.Num()) * Volume;
	for (float P : Pending) V += P;
	return V;
}

void FSnowGrains::Clear()
{
	while (Pos.Num()) Remove(Pos.Num() - 1);
	for (float& P : Pending) P = 0;
	for (int32& N : Ahead) N = 0;
	Carried = 0;
}

void FSnowGrains::SettleAll(FSnowField& Field)
{
	if (bShadow) { Clear(); return; }
	const FVector2D Any = Pos.Num() ? FVector2D(Pos[0].X, Pos[0].Y) : FVector2D::ZeroVector;
	float Rest = 0;
	for (float P : Pending) Rest += P;
	if (!Pos.Num()) return;   // a fraction of a grain with nowhere to go stays pending
	for (const FVector3f& P : Pos) Field.Deposit(FVector2D(P.X, P.Y), Volume);
	Field.Deposit(Any, Rest);
	Clear();
}

void FSnowGrains::LoadPatch(const FSnowField& Field, const FVector2D& Center)
{
	constexpr int32 Num = PatchN * PatchN, Mask = PatchN - 1;
	if (PatchKey.Num() != Num)
	{
		PatchKey.Init(FIntPoint(MAX_int32, MAX_int32), Num);
		PatchStatic.SetNumZeroed(Num);
		PatchH.SetNumZeroed(Num);
	}
	PatchMin = FIntPoint(FMath::FloorToInt32(Center.X / Snow::Cell) - PatchN / 2, FMath::FloorToInt32(Center.Y / Snow::Cell) - PatchN / 2);
	// Undisturbed terrain is only evaluated for nodes that just scrolled into view.
	ParallelFor(PatchN, [&](int32 J)
	{
		for (int32 I = 0; I < PatchN; ++I)
		{
			const FIntPoint Key(PatchMin.X + I, PatchMin.Y + J);
			const int32 N = (Key.Y & Mask) * PatchN + (Key.X & Mask);
			if (PatchKey[N] == Key) continue;
			PatchKey[N] = Key;
			const double X = Key.X * (double)Snow::Cell, Y = Key.Y * (double)Snow::Cell;
			PatchStatic[N] = FVector2f(Field.GroundAt(X, Y), Field.BaseSnowAt(X, Y));
		}
	});
	FSnowSample S;
	for (int32 N = 0; N < Num; ++N)
	{
		Field.SampleNode(PatchKey[N].X, PatchKey[N].Y, PatchStatic[N].X, PatchStatic[N].Y, S);
		PatchH[N] = S.Height;
	}
}

bool FSnowGrains::Ground(const FVector3f& P, float& H, FVector3f& N) const
{
	const float GX = P.X / Snow::Cell, GY = P.Y / Snow::Cell;
	const int32 I = FMath::FloorToInt32(GX), J = FMath::FloorToInt32(GY);
	if (I < PatchMin.X || J < PatchMin.Y || I >= PatchMin.X + PatchN - 1 || J >= PatchMin.Y + PatchN - 1) return false;
	auto At = [&](int32 X, int32 Y) { return PatchH[(Y & (PatchN - 1)) * PatchN + (X & (PatchN - 1))]; };
	const float A = At(I, J), B = At(I + 1, J), C = At(I, J + 1), D = At(I + 1, J + 1), U = GX - I, V = GY - J;
	H = FMath::BiLerp(A, B, C, D, U, V);
	N = FVector3f(-FMath::Lerp(B - A, D - C, V) / Snow::Cell, -FMath::Lerp(C - A, D - B, U) / Snow::Cell, 1).GetSafeNormal();
	return true;
}

void FSnowGrains::BuildGrid()
{
	const int32 Num = Pos.Num();
	CellOf.SetNumUninitialized(Num, EAllowShrinking::No);
	Order.SetNumUninitialized(Num, EAllowShrinking::No);
	Start.Reset();
	Start.SetNumZeroed(HashN + 1);
	for (int32 I = 0; I < Num; ++I)
	{
		const FVector3f& P = Pos[I];
		CellOf[I] = FIntVector(FMath::FloorToInt32(P.X / (2 * R)), FMath::FloorToInt32(P.Y / (2 * R)), FMath::FloorToInt32(P.Z / (2 * R)));
		++Start[Hash(CellOf[I]) + 1];
	}
	for (int32 H = 0; H < HashN; ++H) Start[H + 1] += Start[H];
	static TArray<int32> Fill;
	Fill = Start;
	for (int32 I = 0; I < Num; ++I) Order[Fill[Hash(CellOf[I])]++] = I;

	Touch.SetNumUninitialized(Num * MaxTouch, EAllowShrinking::No);
	TouchNum.SetNumUninitialized(Num, EAllowShrinking::No);
	Each(Num, [&](int32 I)
	{
		const FVector3f P = Pos[I];
		const FIntVector C = CellOf[I];
		int32 Found = 0;
		for (int32 Z = -1; Z <= 1; ++Z)
			for (int32 Y = -1; Y <= 1; ++Y)
				for (int32 X = -1; X <= 1; ++X)
				{
					const FIntVector K(C.X + X, C.Y + Y, C.Z + Z);
					const uint32 H = Hash(K);
					for (int32 S = Start[H]; S < Start[H + 1] && Found < MaxTouch; ++S)
					{
						const int32 J = Order[S];
						// A little slack, since grains shift while the contacts are being solved.
						if (J != I && CellOf[J] == K && FVector3f::DistSquared(P, Pos[J]) < FMath::Square(2.3f * R)) Touch[I * MaxTouch + Found++] = J;
					}
				}
		TouchNum[I] = Found;
	});
}

/** Keeps grains that are close in space close in memory. */
void FSnowGrains::Reorder()
{
	const int32 Num = Pos.Num();
	auto Shuffle = [&](auto& A)
	{
		auto B = A;
		for (int32 I = 0; I < Num; ++I) A[I] = B[Order[I]];
	};
	Shuffle(Pos); Shuffle(Prev); Shuffle(Vel); Shuffle(Anchor); Shuffle(AnchorAge); Shuffle(Rot); Shuffle(Size); Shuffle(Slot);
}

void FSnowGrains::Step(FSnowField& Field, const FGrainMachine& M, float Dt)
{
	Carried = 0;
	for (int32& N : Ahead) N = 0;
	Last = M;
	if (!Pos.Num() || Dt <= 0) return;
	const FTransform3f Frame(M.Frame);
	LoadPatch(Field, FVector2D(M.Frame.TransformPosition(FVector(M.BladeX * 0.5, 0, 0))));

	const FBladeShape Shape(M);
	const float AC = Shape.AC, AS = Shape.AS;
	auto ToBlade = [&](const FVector3f& P) { return Shape.Local(P); };
	auto Face = &FBladeShape::Face;

	// Integrate. Snow that the surface has risen through is lifted without gaining speed.
	Each(Pos.Num(), [&](int32 I)
	{
		float H;
		FVector3f N;
		if (Ground(Pos[I], H, N) && Pos[I].Z < H + R * 0.8f) Pos[I].Z = H + R * 0.8f;
		Prev[I] = Pos[I];
		Vel[I].Z -= 9.81f * Dt;
		Vel[I] *= 1 - 0.4f * Dt;
		Pos[I] += Vel[I] * Dt;
	});
	if (++Cursor % 30 == 0 && Order.Num() == Pos.Num())
	{
		BuildGrid();
		Reorder();
	}
	BuildGrid();

	for (int32 Iter = 0; Iter < 4; ++Iter)
	{
		Each(Pos.Num(), [&](int32 I)
		{
			const FVector3f P = Pos[I];
			FVector3f Sum(0, 0, 0);
			float Count = 0;
			for (int32 K = 0; K < TouchNum[I]; ++K)
			{
				const int32 J = Touch[I * MaxTouch + K];
				const FVector3f D = P - Pos[J];
				const float L2 = D.SizeSquared();
				if (L2 >= 4 * R * R) continue;
				const float L = FMath::Sqrt(L2);
				const FVector3f N = L > 1e-5f ? D / L : FVector3f(0, 0, I < J ? 1 : -1);
				const float Pen = 2 * R - L;
				Sum += N * (0.5f * Pen);
				// Friction between grains is what lets a pile stand.
				FVector3f T = (P - Prev[I]) - (Pos[J] - Prev[J]);
				T -= N * (T | N);
				const float TL = T.Size();
				if (TL > 1e-6f) Sum -= T * (0.5f * FMath::Min(1.f, 0.36f * Pen / TL));
				++Count;
			}
			Next[I] = Count > 0 ? P + Sum * FMath::Min(1.f, 1.7f / Count) : P;
		});
		Swap(Pos, Next);

		Each(Pos.Num(), [&](int32 I)
		{
			FVector3f& P = Pos[I];
			// Blade
			const FVector3f Q = ToBlade(P);
			if (FMath::Abs(Q.Y) < M.BladeHalfW && Q.Z > R * 0.3f && Q.Z < 1.12f)
			{
				const float Front = Face(Q.Y, Q.Z) + R;
				if (Q.X < Front && Q.X > Front - 0.45f) P += Frame.TransformVector(FVector3f(AC, AS, 0) * (Front - Q.X));
			}
			// Hull and cab: leave through the nearest side or the top
			const FVector3f B = Frame.InverseTransformPosition(P);
			const float Roof = M.bSled ? 0.95f : B.X > 0.05f && B.X < 2.0f ? 2.8f : B.X > 2.0f ? 1.5f : 2.0f;
			const float HalfY = M.bSled ? 0.4f : 1.1f, Nose = M.bSled ? 1.3f : 2.45f, Tail = M.bSled ? 1.5f : 2.3f;
			if (B.Z > (M.bSled ? 0.2f : 0.36f) && B.Z < Roof + R && B.X > -Tail - R && B.X < Nose + R && FMath::Abs(B.Y) < HalfY + R)
			{
				const float ToTop = Roof + R - B.Z, ToSide = HalfY + R - FMath::Abs(B.Y), ToFront = Nose + R - B.X, ToBack = B.X + Tail + R;
				const float Least = FMath::Min(FMath::Min(ToTop, ToSide), FMath::Min(ToFront, ToBack));
				FVector3f Out(0, 0, 0);
				if (Least == ToTop) Out.Z = ToTop;
				else if (Least == ToSide) Out.Y = B.Y < 0 ? -ToSide : ToSide;
				else if (Least == ToFront) Out.X = ToFront;
				else Out.X = -ToBack;
				P += Frame.TransformVector(Out);
			}
			// Snow surface, with friction
			float H;
			FVector3f N;
			if (!Ground(P, H, N)) return;
			const float Pen = (H - P.Z) * N.Z + R * 0.8f;
			if (Pen <= 0) return;
			P += N * Pen;
			FVector3f T = P - Prev[I];
			T -= N * (T | N);
			const float TL = T.Size();
			if (TL > 1e-6f) P -= T * FMath::Min(1.f, 0.5f * Pen / TL);
		});
	}

	const float Limit = 0.7f + 1.15f * FVector2D(M.Velocity).Size();
	Each(Pos.Num(), [&](int32 I)
	{
		// Being squeezed apart moves a grain but must not launch it: only speed it already had, or a modest heave, survives.
		const FVector3f Was = Vel[I];
		FVector3f V = (Pos[I] - Prev[I]) / Dt;
		V.Z = FMath::Clamp(V.Z, -12.f, FMath::Max(Was.Z, 0.6f));
		const float Side = FMath::Sqrt(V.X * V.X + V.Y * V.Y), Most = FMath::Max(Limit, FMath::Sqrt(Was.X * Was.X + Was.Y * Was.Y));
		if (Side > Most)
		{
			V.X *= Most / Side;
			V.Y *= Most / Side;
		}
		Vel[I] = V;
		const FVector3f W(-Vel[I].Y, Vel[I].X, 0);
		const float S = W.Size();
		if (S > 0.05f) Rot[I] = (FQuat4f(W / S, FMath::Min(1.f, S * Dt / R * 0.6f)) * Rot[I]).GetNormalized();
	});

	// Hand grains back to the surface: run over, passed under the blade, milled, out of range or simply at rest.
	const FVector2f Tl(M.Tiller), Fw(FVector2D(M.Frame.GetUnitAxis(EAxis::X)).GetSafeNormal());
	const bool bCrowded = Pos.Num() > Max * 9 / 10;
	int32 Quota = 160 + FMath::Max(0, Pos.Num() - Max);
	int32 Pushed = 0, Cull = 12;
	for (int32 I = Pos.Num() - 1; I >= 0; --I)
	{
		const FVector3f P = Pos[I], Q = ToBlade(P), B = Frame.InverseTransformPosition(P);
		const bool bPushed = Q.X > -0.1f && Q.X < 2.4f && FMath::Abs(Q.Y) < M.BladeHalfW + 0.1f && Q.Z > 0 && Q.Z < 1.6f && M.BladeLift < 0.8f;
		if (bPushed) Carried += Volume;
		int32& There = Ahead[FMath::Clamp(int32((Q.Y / FMath::Max(0.1f, M.BladeHalfW) * 0.5f + 0.5f) * Bins), 0, Bins - 1)];
		const int32 Most = Want[&There - Ahead];

		bool bSettle = FMath::Abs(FMath::Abs(B.Y) - M.TrackY) < M.TrackHalfW - 0.04f && FMath::Abs(B.X) < M.TrackHalfL && B.Z < 0.3f;
		const bool bLaid = Q.X < 0 && Q.X > -0.8f && FMath::Abs(Q.Y) < M.BladeHalfW && Q.Z < R;
		bSettle |= bLaid;
		const FVector2f D(P.X - Tl.X, P.Y - Tl.Y);
		// The finisher flap presses down whatever the drum has thrown; ahead of it grains tumble freely.
		bSettle |= M.bTilling && (D | Fw) > -0.7f && (D | Fw) < 0.25f && FMath::Abs(D.X * Fw.Y - D.Y * Fw.X) < 2.9f;
		float H;
		FVector3f N;
		bSettle |= !Ground(P, H, N);

		AnchorAge[I] += Dt;
		if (AnchorAge[I] > (bCrowded ? 0.15f : 0.35f))
		{
			if (Quota > 0 && FVector3f::DistSquared(P, Anchor[I]) < FMath::Square(bCrowded && !bPushed ? 0.4f : 0.06f))
			{
				bSettle = true;
				--Quota;
			}
			Anchor[I] = P;
			AnchorAge[I] = 0;
		}
		if (bShadow && bPushed && Cull > 0 && There > Most + Most / 20)
		{
			bSettle = true;
			--Cull;
		}
		// Hard cap: give up whatever is not in front of the blade first.
		// A full blade sheds from its outer edges into windrows.
		FVector3f At = P;
		if (!bSettle && (bPushed ? ++Pushed > BladeMax : Pos.Num() > Max))
		{
			bSettle = true;
			if (bPushed)
			{
				// An angled blade casts everything off its trailing end.
				const float Side = (FMath::Abs(M.BladeAngle) > 0.07f ? M.BladeAngle > 0 : B.Y > 0) ? 1.f : -1.f, L = Side * (M.BladeHalfW + 0.45f);
				At = Frame.TransformPosition(FVector3f(M.BladeX - L * AS, L * AC, 0));
			}
		}
		if (!bSettle)
		{
			There += bPushed;
			continue;
		}
		if (!bShadow) Field.Deposit(FVector2D(At.X, At.Y), Volume, bLaid && M.bBuilding ? 0.85f : 0.45f);
		Remove(I);
	}
}

void FSnowGrains::BuildSkin()
{
	constexpr int32 Num = SkinN * SkinN;
	constexpr float Reach = 0.2f, Hidden = 0.4f;
	const FVector C = Last.Frame.TransformPosition(FVector(Last.BladeX + 0.5, 0, 0));
	SkinMin = FIntPoint(FMath::FloorToInt32(C.X / SkinCell) - SkinN / 2, FMath::FloorToInt32(C.Y / SkinCell) - SkinN / 2);
	SkinCover.Init(0, Num);
	SkinH.Init(-MAX_flt, Num);
	SkinTemp.SetNumUninitialized(Num);
	for (const FVector3f& P : Pos)
	{
		const float GX = P.X / SkinCell - SkinMin.X, GY = P.Y / SkinCell - SkinMin.Y, G = Reach / SkinCell;
		for (int32 J = FMath::Max(0, FMath::CeilToInt32(GY - G)); J <= FMath::Min(SkinN - 1, FMath::FloorToInt32(GY + G)); ++J)
			for (int32 I = FMath::Max(0, FMath::CeilToInt32(GX - G)); I <= FMath::Min(SkinN - 1, FMath::FloorToInt32(GX + G)); ++I)
			{
				const float W = 1 - (FMath::Square(I - GX) + FMath::Square(J - GY)) / (G * G);
				if (W <= 0) continue;
				const int32 N = J * SkinN + I;
				SkinCover[N] += W;
				SkinH[N] = FMath::Max(SkinH[N], P.Z - 0.075f + 0.05f * W);   // a core just under the top grains, which stay visible
			}
	}
	// Scattered chunks stay loose; only real heaps get a skin, easing into the ground at the edges.
	TArray<float>& Base = SkinTemp;
	static TArray<float> Floor;
	Floor.SetNumUninitialized(Num);
	ParallelFor(SkinN, [&](int32 J)
	{
		for (int32 I = 0; I < SkinN; ++I)
		{
			const int32 N = J * SkinN + I;
			float H = 0;
			FVector3f Nr;
			const bool bGround = Ground(FVector3f((SkinMin.X + I) * SkinCell, (SkinMin.Y + J) * SkinCell, 0), H, Nr);
			Floor[N] = bGround ? H : -1e4f;
			const float Heap = bGround ? FMath::SmoothStep(0.9f, 2.2f, SkinCover[N]) : 0.f;
			SkinH[N] = Heap > 0 ? FMath::Lerp(H - 0.03f, FMath::Max(H, SkinH[N]), Heap) : Floor[N] - 0.03f;
		}
	});
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		Base = SkinH;
		ParallelFor(SkinN - 2, [&](int32 R0)
		{
			for (int32 I = 1; I < SkinN - 1; ++I)
			{
				const int32 N = (R0 + 1) * SkinN + I;
				SkinH[N] = 0.25f * Base[N] + 0.125f * (Base[N - 1] + Base[N + 1] + Base[N - SkinN] + Base[N + SkinN])
					+ 0.0625f * (Base[N - SkinN - 1] + Base[N - SkinN + 1] + Base[N + SkinN - 1] + Base[N + SkinN + 1]);
			}
		});
	}
	const FBladeShape Shape(Last);
	ParallelFor(SkinN, [&](int32 J)
	{
		for (int32 I = 0; I < SkinN; ++I)
		{
			const int32 N = J * SkinN + I;
			bool bHide = I < 2 || J < 2 || I > SkinN - 3 || J > SkinN - 3 || SkinH[N] < Floor[N] + 0.005f;
			// The heap ends at the moldboard instead of bleeding through it.
			const FVector3f Q = Shape.Local(FVector3f((SkinMin.X + I) * SkinCell, (SkinMin.Y + J) * SkinCell, SkinH[N]));
			if (FMath::Abs(Q.Y) < Last.BladeHalfW && Q.Z > 0 && Q.X > -0.9f && Q.X < FBladeShape::Face(Q.Y, FMath::Min(Q.Z, 1.1f)) + 0.02f) bHide = true;
			if (bHide) SkinH[N] = Floor[N] - Hidden;
		}
	});
}

float FSnowGrains::Buried(int32 I) const
{
	const int32 X = FMath::RoundToInt32(Pos[I].X / SkinCell) - SkinMin.X, Y = FMath::RoundToInt32(Pos[I].Y / SkinCell) - SkinMin.Y;
	if (X < 1 || Y < 1 || X >= SkinN - 1 || Y >= SkinN - 1 || SkinH.Num() == 0) return -1;
	const int32 N = Y * SkinN + X;
	// Measured out through the slope, so the steep face of a heap shows its crumbs too.
	const float DX = (SkinH[N + 1] - SkinH[N - 1]) / (2 * SkinCell), DY = (SkinH[N + SkinN] - SkinH[N - SkinN]) / (2 * SkinCell);
	return (SkinH[N] - Pos[I].Z) / FMath::Sqrt(1 + DX * DX + DY * DY);
}
