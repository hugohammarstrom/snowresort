#include "SnowScenery.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "MeshKit.h"
#include "SnowTerrain.h"

ASnowScenery::ASnowScenery()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");
}

int32 ASnowScenery::CellIndex(const FVector2D& P) const
{
	const int32 X = FMath::FloorToInt32(P.X / CellSize) + CellsPerSide / 2, Y = FMath::FloorToInt32(P.Y / CellSize) + CellsPerSide / 2;
	return X < 0 || Y < 0 || X >= CellsPerSide || Y >= CellsPerSide ? -1 : Y * CellsPerSide + X;
}

void ASnowScenery::BuildMeshes()
{
	Meshes.SetNum(Kinds * 2);
	const FColor NoUnder(0, 0, 0, 0);
	for (int32 K = 0; K < 2; ++K)
	{
		const bool bTall = K == SpruceA;
		const float H = bTall ? 11.f : 7.f, R = bTall ? 2.3f : 2.0f;
		FMeshKit Near, Far;
		Near.Cyl(FVector(0, 0, -1), FVector(0, 0, H * 0.8f), 0.24f, 0.06f, 7, Pal::Trunk);
		Far.Cyl(FVector(0, 0, -1), FVector(0, 0, H * 0.25f), 0.24f, 0.2f, 3, Pal::Trunk);
		const int32 Tiers = bTall ? 6 : 5;
		for (int32 T = 0; T < Tiers; ++T)
		{
			const float F = T / float(Tiers), Z = H * (0.16f + 0.76f * F), TR = R * (1.f - 0.82f * F), TH = H * 0.24f * (1.f - 0.35f * F);
			Near.Bough(Z, TR, TH, 7, T & 1 ? Pal::Pine : FColor(34, 98, 62), Pal::PineDk, T * 0.9f);
			// Snow sits on the upper part of each tier.
			Near.Bough(Z + TH * 0.36f, TR * 0.66f, TH * 0.70f, 7, Pal::Snow, NoUnder, T * 0.9f);
		}
		for (int32 T = 0; T < 3; ++T)
		{
			const float F = T / 3.f, Z = H * (0.18f + 0.72f * F), TR = R * (0.95f - 0.72f * F), TH = H * 0.38f * (1.f - 0.3f * F);
			Far.Bough(Z, TR, TH, 3, Pal::Pine, NoUnder, T);
			Far.Bough(Z + TH * 0.36f, TR * 0.66f, TH * 0.70f, 3, Pal::Snow, NoUnder, T);
		}
		Meshes[K * 2] = Near.Build(this, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Tree.M_Tree")));
		Meshes[K * 2 + 1] = Far.Build(this, Toon);
	}
	FMeshKit Rk;
	Rk.Box(FVector(0, 0, 0.5), FVector(1.5, 1.1, 1.0), Pal::Rock, 0.35f, FVector2D(0.6, 0.7), FRotator(8, 0, 6));
	Rk.Box(FVector(0.9, 0.9, 0.1), FVector(0.8, 0.7, 0.7), FColor(104, 106, 120), 0.25f, FVector2D(0.6, 0.6), FRotator(0, 35, 0));
	Rk.Box(FVector(-0.05, 0, 1.5), FVector(0.95, 0.75, 0.16), Pal::Snow, 0.14f, FVector2D(0.7, 0.7), FRotator(8, 0, 6));
	Meshes[RockKind * 2] = Meshes[RockKind * 2 + 1] = Rk.Build(this, Toon);
}

void ASnowScenery::Build(ASnowTerrain* InTerrain, int32 Seed)
{
	Terrain = InTerrain;
	Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Toon.M_Toon"));
	const FSnowField& F = Terrain->Field;
	BuildMeshes();

	LiftBottom = Snow::BaseStation + FVector2D(45, 40);
	LiftTop = LiftBottom + FVector2D(260, 1750);
	BuildLift();
	BuildBase();

	Cells.SetNum(CellsPerSide * CellsPerSide);
	ParallelFor(Cells.Num(), [&](int32 C)
	{
		FRandomStream R(Seed * 7919 + C);
		const FVector2D Org((C % CellsPerSide - CellsPerSide / 2) * CellSize, (C / CellsPerSide - CellsPerSide / 2) * CellSize);
		constexpr float Step = 6.4f;
		for (float Y = 0; Y < CellSize; Y += Step)
			for (float X = 0; X < CellSize; X += Step)
			{
				const FVector2D P = Org + FVector2D(X + R.FRandRange(0, Step), Y + R.FRandRange(0, Step));
				const float Roll = R.FRand(), Slope = F.SlopeAt(P.X, P.Y), H = F.CoarseHeight(P.X, P.Y);
				const FThing T{ FVector2f(P), R.FRandRange(0.7f, 1.45f), R.FRandRange(0, 360), false };
				if (FVector2D::Distance(P, Snow::BaseStation) < 95) continue;
				const float OnLift = FMath::PointDistToSegment(FVector(P, 0), FVector(LiftBottom, 0), FVector(LiftTop, 0));
				if (OnLift < 13) continue;
				const float Patches = 0.5f + 0.9f * FMath::PerlinNoise2D(P / 210.0) + 0.45f * FMath::PerlinNoise2D(P / 60.0);
				const float TreeLine = 1.f - FMath::SmoothStep(520.f, 760.f, H + 90 * (float)FMath::PerlinNoise2D(P / 130.0));
				const float Density = FMath::Clamp(Patches, 0.f, 1.f) * TreeLine * (1.f - FMath::SmoothStep(0.7f, 1.0f, Slope)) * 0.62f;
				if (Roll < Density) Cells[C].Things[Roll < Density * 0.62f ? SpruceA : SpruceB].Add(T);
				else if (Roll > 0.9965f - 0.012f * FMath::Clamp(Slope - 0.45f, 0.f, 0.6f)) Cells[C].Things[RockKind].Add(T);
			}
	});

	Comps.SetNum(Cells.Num() * Kinds);
	int32 Trees = 0;
	for (int32 C = 0; C < Cells.Num(); ++C)
		for (int32 K = 0; K < Kinds; ++K)
		{
			const TArray<FThing>& Th = Cells[C].Things[K];
			if (!Th.Num()) continue;
			Trees += K != RockKind ? Th.Num() : 0;
			TArray<FTransform> Xf;
			Xf.SetNum(Th.Num());
			ParallelFor(Th.Num(), [&](int32 I)
			{
				const FThing& T = Th[I];
				Xf[I] = FTransform(FRotator(0, T.Yaw, 0), FVector(T.P.X, T.P.Y, F.GroundAt(T.P.X, T.P.Y) + F.BaseSnowAt(T.P.X, T.P.Y) * 0.7f) * 100.0, FVector(T.Scale));
			});
			UInstancedStaticMeshComponent* M = NewObject<UInstancedStaticMeshComponent>(this);
			M->SetupAttachment(RootComponent);
			M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			M->SetStaticMesh(Meshes[K * 2 + 1]);
			M->RegisterComponent();
			M->AddInstances(Xf, false, true);
			Comps[C * Kinds + K] = M;
		}
	UE_LOG(LogTemp, Display, TEXT("Scenery: %d trees"), Trees);
}

UStaticMeshComponent* ASnowScenery::Place(UStaticMesh* M, const FTransform& T)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetupAttachment(RootComponent);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetStaticMesh(M);
	C->SetWorldTransform(T);
	C->RegisterComponent();
	return C;
}

FVector ASnowScenery::CableAt(float Metres, float Side) const
{
	const FVector2D Dir = (LiftTop - LiftBottom).GetSafeNormal();
	const float Span = FVector2D::Distance(LiftTop, LiftBottom) / (Cable.Num() - 1);
	const float T = FMath::Clamp(Metres / Span, 0.f, Cable.Num() - 1.001f);
	const int32 I = (int32)T;
	const float U = T - I;
	FVector P = FMath::Lerp(Cable[I], Cable[I + 1], U);
	P.Z -= 100 * 5.0 * U * (1 - U);   // sag
	return P + FVector(-Dir.Y, Dir.X, 0) * Side * 280;
}

void ASnowScenery::BuildLift()
{
	const FSnowField& F = Terrain->Field;
	const FVector2D Dir = (LiftTop - LiftBottom).GetSafeNormal();
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	const float Length = FVector2D::Distance(LiftBottom, LiftTop);
	const int32 Spans = FMath::CeilToInt(Length / 85.f);

	FMeshKit Tower;
	Tower.Cyl(FVector(0, 0, -4), FVector(0, 0, 11), 0.42f, 0.3f, 10, Pal::Steel);
	Tower.Box(FVector(0, 0, 11), FVector(0.22, 3.2, 0.2), Pal::Navy);
	for (int32 S = -1; S <= 1; S += 2) Tower.Box(FVector(0, S * 2.8, 11.25), FVector(1.3, 0.12, 0.14), Pal::Dark);
	Tower.Box(FVector(-0.43, 0, 2.6), FVector(0.05, 0.4, 0.4), Pal::Orange, 0.02f);
	UStaticMesh* TowerMesh = Tower.Build(this, Toon);

	FMeshKit Station;
	Station.Box(FVector(0, 0, 4.4), FVector(5, 4.2, 0.9), Pal::Red, 0.3f, FVector2D(0.9, 0.85));
	Station.Box(FVector(0, 0, 5.4), FVector(4.6, 3.7, 0.22), Pal::Snow, 0.18f);
	Station.Box(FVector(0, 0, 0.8), FVector(0.8, 0.8, 3.2), Pal::Steel, 0.1f);
	Station.Box(FVector(-3, 6.2, 1.2), FVector(1.5, 1.2, 1.5), Pal::Wood, 0.05f);
	Station.Box(FVector(-3, 6.2, 2.9), FVector(1.8, 1.5, 0.2), Pal::Snow, 0.15f);
	Station.Box(FVector(-1.48, 6.2, 1.7), FVector(0.05, 0.8, 0.5), Pal::Glass, 0.02f);
	UStaticMesh* StationMesh = Station.Build(this, Toon);

	for (int32 I = 0; I <= Spans; ++I)
	{
		const FVector2D P = FMath::Lerp(LiftBottom, LiftTop, I / double(Spans));
		const float Z = F.GroundAt(P.X, P.Y) + F.BaseSnowAt(P.X, P.Y);
		const bool bEnd = I == 0 || I == Spans;
		Cable.Add(FVector(P, Z + (bEnd ? 4.4 : 11.3)) * 100.0);
		Obstacles.Add({ P, bEnd ? 5.5f : 0.7f });
		Place(bEnd ? StationMesh : TowerMesh, FTransform(FRotator(0, I == 0 ? Yaw : I == Spans ? Yaw + 180 : Yaw, 0), FVector(P, Z) * 100.0));
	}

	FMeshKit Rope;
	Rope.Cyl(FVector(0, 0, 0), FVector(1, 0, 0), 0.035f, 0.035f, 4, Pal::Dark);
	UInstancedStaticMeshComponent* Ropes = NewObject<UInstancedStaticMeshComponent>(this);
	Ropes->SetupAttachment(RootComponent);
	Ropes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ropes->SetCastShadow(false);
	Ropes->SetStaticMesh(Rope.Build(this, Toon));
	Ropes->RegisterComponent();
	const float Seg = Length / (Spans * 6);
	for (int32 S = -1; S <= 1; S += 2)
		for (int32 I = 0; I < Spans * 6; ++I)
		{
			const FVector A = CableAt(I * Seg, S), B = CableAt((I + 1) * Seg, S);
			Ropes->AddInstance(FTransform((B - A).Rotation(), A, FVector((B - A).Size() / 100, 1, 1)), true);
		}

	FMeshKit Chair;
	Chair.Cyl(FVector(0, 0, 0), FVector(0, 0, -2.6), 0.04f, 0.04f, 5, Pal::Dark);
	Chair.Box(FVector(0.05, 0, -3.1), FVector(0.3, 1.15, 0.06), Pal::Navy, 0.03f);
	Chair.Box(FVector(-0.28, 0, -2.75), FVector(0.05, 1.15, 0.38), Pal::Navy, 0.03f);
	Chair.Box(FVector(0, 0, -2.45), FVector(0.05, 1.2, 0.05), Pal::Steel, 0.02f);
	Chairs = NewObject<UInstancedStaticMeshComponent>(this);
	Chairs->SetupAttachment(RootComponent);
	Chairs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Chairs->SetStaticMesh(Chair.Build(this, Toon));
	Chairs->RegisterComponent();
	ChairXf.SetNum(2 * FMath::FloorToInt(Length / 24.f));
	Chairs->AddInstances(ChairXf, false, true);
}

void ASnowScenery::BuildBase()
{
	const FSnowField& F = Terrain->Field;
	auto At = [&](const FVector2D& Off, float Yaw)
	{
		const FVector2D P = Snow::BaseStation + Off;
		return FTransform(FRotator(0, Yaw, 0), FVector(P, F.GroundAt(P.X, P.Y) + F.BaseSnowAt(P.X, P.Y) - 0.15) * 100.0);
	};
	auto Gable = [](FMeshKit& K, float X, float Y, float Z, float Rise, FColor Wall)
	{
		K.Prism({ {-X, 0}, {X, 0}, {X, Z}, {0, Z + Rise}, {-X, Z} }, -Y, Y, Wall);
		for (int32 S = -1; S <= 1; S += 2)
		{
			const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Rise, X));
			const float L = FMath::Sqrt(X * X + Rise * Rise) * 0.5f + 0.45f;
			K.Box(FVector(S * (X * 0.5f + 0.2f), 0, Z + Rise * 0.5f + 0.02f), FVector(L, Y + 0.7, 0.1), Pal::Dark, 0.03f, FVector2D(1, 1), FRotator(-S * Pitch, 0, 0));
			K.Box(FVector(S * (X * 0.5f + 0.15f), 0, Z + Rise * 0.5f + 0.3f), FVector(L - 0.1, Y + 0.6, 0.22), Pal::Snow, 0.16f, FVector2D(1, 1), FRotator(-S * Pitch, 0, 0));
		}
	};

	FMeshKit Lodge;
	Gable(Lodge, 6, 9, 5, 3.6f, Pal::Red);
	for (int32 I = -2; I <= 2; ++I)
	{
		Lodge.Box(FVector(6.02, I * 3.2, 3.4), FVector(0.08, 0.95, 0.75), Pal::Snow, 0.02f);
		Lodge.Box(FVector(6.08, I * 3.2, 3.4), FVector(0.08, 0.8, 0.6), FColor(255, 206, 120, 60), 0.02f);
	}
	Lodge.Box(FVector(7.3, 0, 0.5), FVector(1.6, 8.6, 0.12), Pal::Wood, 0.03f);
	Lodge.Box(FVector(6.05, 0, 1.4), FVector(0.1, 0.7, 1.1), Pal::Wood, 0.02f);
	Lodge.Box(FVector(-2.5, 5, 9), FVector(0.5, 0.5, 1.6), Pal::Rock, 0.04f);
	Place(Lodge.Build(this, Toon), At(FVector2D(-38, 28), -35));
	Obstacles.Add({ Snow::BaseStation + FVector2D(-38, 28), 10.5f });

	FMeshKit Garage;
	Gable(Garage, 7, 6.5, 5.2f, 1.9f, Pal::Steel);
	for (int32 S = -1; S <= 1; S += 2)
	{
		Garage.Box(FVector(S * 3.3, 6.52, 2.2), FVector(2.7, 0.08, 2.2), Pal::Orange, 0.02f);
		for (int32 I = 0; I < 4; ++I) Garage.Box(FVector(S * 3.3, 6.6, 0.7 + I), FVector(2.6, 0.04, 0.04), Pal::Dark, 0.01f);
	}
	Place(Garage.Build(this, Toon), At(FVector2D(8, -34), 0));
	Obstacles.Add({ Snow::BaseStation + FVector2D(8, -34), 9.5f });

	FMeshKit Tank;
	Tank.Cyl(FVector(-2.2, 0, 1.5), FVector(2.2, 0, 1.5), 1.0f, 1.0f, 16, Pal::Orange);
	for (int32 S = -1; S <= 1; S += 2) Tank.Box(FVector(S * 1.5, 0, 0.35), FVector(0.15, 0.9, 0.5), Pal::Dark);
	Tank.Box(FVector(0, 0, 2.52), FVector(1.9, 0.5, 0.12), Pal::Snow, 0.1f);
	Place(Tank.Build(this, Toon), At(FVector2D(26, -28), 20));
	Obstacles.Add({ Snow::BaseStation + FVector2D(26, -28), 2.6f });
}

void ASnowScenery::Hide(int32 CellIdx, int32 Kind, int32 Thing)
{
	Cells[CellIdx].Things[Kind][Thing].bGone = true;
	UInstancedStaticMeshComponent* M = Comps[CellIdx * Kinds + Kind];
	FTransform T;
	M->GetInstanceTransform(Thing, T, true);
	T.SetScale3D(FVector(0.0001));
	M->UpdateInstanceTransform(Thing, T, true, true, true);
}

int32 ASnowScenery::Fell(const FVector2D& At, float Radius, const FVector2D& Push)
{
	int32 Count = 0;
	TSet<int32, DefaultKeyFuncs<int32>, TInlineSetAllocator<4>> Near;
	for (int32 K = 0; K < 4; ++K) Near.Add(CellIndex(At + FVector2D(K & 1 ? Radius : -Radius, K & 2 ? Radius : -Radius)));
	for (int32 C : Near)
	{
		if (C < 0) continue;
		for (int32 K = 0; K < RockKind; ++K)
			for (int32 I = 0; I < Cells[C].Things[K].Num(); ++I)
			{
				const FThing T = Cells[C].Things[K][I];
				if (T.bGone || FVector2D::DistSquared(FVector2D(T.P), At) > FMath::Square(Radius)) continue;
				FTransform X;
				Comps[C * Kinds + K]->GetInstanceTransform(I, X, true);
				Hide(C, K, I);
				// Topple outwards, clear of the machine.
				const FVector2D Side(-Push.Y, Push.X);
				const FVector Dir = FVector(Push * 0.45 + Side * (((FVector2D(T.P) - At) | Side) < 0 ? -1.0 : 1.0), 0).GetSafeNormal();
				Falling.Add({ Place(Meshes[K * 2], X), X.GetLocation(), FVector::CrossProduct(FVector::UpVector, Dir), T.Yaw, 0.f });
				++Count;
			}
	}
	if (Count && OnFelled) OnFelled(At, Radius, Push);
	return Count;
}

bool ASnowScenery::Collide(FVector2D& At, float Radius, bool bTrees) const
{
	bool bHit = false;
	auto Push = [&](const FVector2D& P, float R)
	{
		const FVector2D D = At - P;
		const double L = D.Size(), Min = R + Radius;
		if (L >= Min || L < 1e-3) return;
		At = P + D / L * Min;
		bHit = true;
	};
	for (const FObstacle& O : Obstacles) Push(O.P, O.R);
	const int32 C = CellIndex(At);
	if (C >= 0) for (const FThing& T : Cells[C].Things[RockKind]) Push(FVector2D(T.P), 1.1f * T.Scale);
	if (C >= 0 && bTrees)
		for (int32 K = 0; K < RockKind; ++K)
			for (const FThing& T : Cells[C].Things[K]) if (!T.bGone) Push(FVector2D(T.P), 0.22f * T.Scale);
	return bHit;
}

void ASnowScenery::Tick(float Dt)
{
	Super::Tick(Dt);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		// Same instances, swapped between the detailed and far mesh by cell distance.
		const FVector2D V = FVector2D(PC->PlayerCameraManager->GetCameraLocation()) / 100.0;
		for (int32 C = 0; C < Cells.Num(); ++C)
		{
			const FVector2D Mid((C % CellsPerSide - CellsPerSide / 2 + 0.5) * CellSize, (C / CellsPerSide - CellsPerSide / 2 + 0.5) * CellSize);
			const float D = FVector2D::Distance(V, Mid);
			const int8 Want = Cells[C].Detail == 1 ? D < 330 : D < 300;
			if (Want == Cells[C].Detail) continue;
			Cells[C].Detail = Want;
			for (int32 K = 0; K < RockKind; ++K)
				if (UInstancedStaticMeshComponent* M = Comps[C * Kinds + K]) M->SetStaticMesh(Meshes[K * 2 + (Want ? 0 : 1)]);
		}
	}

	for (int32 I = Falling.Num() - 1; I >= 0; --I)
	{
		FFalling& T = Falling[I];
		T.Age += Dt;
		UStaticMeshComponent* M = T.Mesh.Get();
		if (!M || T.Age > 6)
		{
			if (M) M->DestroyComponent();
			Falling.RemoveAtSwap(I);
			continue;
		}
		const float A = FMath::Min(1.f, T.Age / 1.1f);
		const float Angle = FMath::DegreesToRadians(86.f) * A * A * A;
		M->SetWorldLocationAndRotation(T.Base - FVector(0, 0, 90 * FMath::Max(0.f, T.Age - 3)), FQuat(T.Axis, Angle) * FRotator(0, T.Yaw, 0).Quaternion());
	}

	if (Chairs)
	{
		ChairPhase += Dt * 2.4f;
		const int32 Per = ChairXf.Num() / 2;
		const float Length = Per * 24.f;
		const FVector2D Dir = (LiftTop - LiftBottom).GetSafeNormal();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		for (int32 I = 0; I < ChairXf.Num(); ++I)
		{
			const bool bUp = I < Per;
			const float D = FMath::Fmod(ChairPhase + (I % Per) * 24.f, Length);
			ChairXf[I] = FTransform(FRotator(0, bUp ? Yaw : Yaw + 180, 0), CableAt(bUp ? D : Length - D, bUp ? 1 : -1));
		}
		Chairs->BatchUpdateInstancesTransforms(0, ChairXf, true, true, true);
	}
}

void ASnowScenery::Serialize(FArchive& Ar)
{
	TArray<FIntVector> Gone;
	if (Ar.IsSaving())
		for (int32 C = 0; C < Cells.Num(); ++C)
			for (int32 K = 0; K < RockKind; ++K)
				for (int32 I = 0; I < Cells[C].Things[K].Num(); ++I)
					if (Cells[C].Things[K][I].bGone) Gone.Add(FIntVector(C, K, I));
	Ar << Gone;
	if (Ar.IsLoading())
		for (const FIntVector& G : Gone)
			if (Cells.IsValidIndex(G.X) && G.Y >= 0 && G.Y < RockKind && Cells[G.X].Things[G.Y].IsValidIndex(G.Z)) Hide(G.X, G.Y, G.Z);
}
