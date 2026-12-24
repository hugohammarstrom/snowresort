#include "SnowTerrain.h"
#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

ASnowTerrain::ASnowTerrain()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>("Root");

	for (int32 J = 0; J < Side - 1; ++J)
		for (int32 I = 0; I < Side - 1; ++I)
		{
			const int32 A = J * Side + I, B = A + 1, C = A + Side, D = C + 1;
			Indices.Append({ A, C, B, B, C, D });
		}
}

void ASnowTerrain::Build(int32 Seed, const FVector2D& Viewer)
{
	Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_Snow.M_Snow"));
	Field.Generate(Seed);
	for (int32 Pass = 0; Pass < 400; ++Pass)
	{
		MeshBudget = 1000;
		Update(Viewer);
		if (!Jobs) break;
		FPlatformProcess::Sleep(0.005f);
	}
}

void ASnowTerrain::EndPlay(const EEndPlayReason::Type Reason)
{
	// Running jobs read Field, which dies with this actor.
	for (auto& It : Chunks) if (It.Value->Job.IsValid()) It.Value->Job.Wait();
	Super::EndPlay(Reason);
}

int32 ASnowTerrain::VisibleLevelAt(const FVector2D& P) const
{
	for (int32 L = 0; L <= RootLevel; ++L)
	{
		const FIntVector Key(FMath::FloorToInt32((P.X + Snow::WorldHalf) / SizeOf(L)), FMath::FloorToInt32((P.Y + Snow::WorldHalf) / SizeOf(L)), L);
		const TUniquePtr<FChunk>* C = Chunks.Find(Key);
		if (C && (*C)->Mesh.IsValid() && (*C)->Mesh->GetVisibleFlag()) return L;
	}
	return -1;
}

void ASnowTerrain::MarkAllDirty()
{
	for (auto& It : Chunks) It.Value->bDirty = true;
}

ASnowTerrain::FChunk* ASnowTerrain::Request(const FIntVector& Key)
{
	TUniquePtr<FChunk>& Slot = Chunks.FindOrAdd(Key);
	if (!Slot)
	{
		if (Jobs >= 16)
		{
			Chunks.Remove(Key);
			return nullptr;
		}
		Slot = MakeUnique<FChunk>();
		Slot->Key = Key;
		Slot->Data = MakeShared<FStatic, ESPMode::ThreadSafe>();
		++Jobs;
		Slot->Job = Async(EAsyncExecution::ThreadPool, [Data = Slot->Data, Key, F = &Field]
		{
			const float Size = SizeOf(Key.Z);
			const double Step = Size / Quads;
			Data->Ground.SetNumUninitialized(Side * Side);
			Data->Snow.SetNumUninitialized(Side * Side);
			// One extra ring all round, used for border normals.
			for (int32 J = 0; J < Side; ++J)
				for (int32 I = 0; I < Side; ++I)
				{
					const double X = Key.X * (double)Size - Snow::WorldHalf + (I - 1) * Step, Y = Key.Y * (double)Size - Snow::WorldHalf + (J - 1) * Step;
					Data->Ground[J * Side + I] = F->GroundAt(X, Y);
					Data->Snow[J * Side + I] = F->BaseSnowAt(X, Y);
				}
		});
	}
	FChunk* C = Slot.Get();
	C->LastUsed = Frame;
	if (!C->bMeshed && C->Job.IsReady() && MeshBudget > 0)
	{
		--Jobs;
		--MeshBudget;
		MeshChunk(*C);
	}
	return C->bMeshed ? C : nullptr;
}

void ASnowTerrain::Visit(const FIntVector& Key, const FVector2D& Viewer, TArray<FChunk*>& Show)
{
	FChunk* Self = Request(Key);
	if (!Self) return;
	const float Size = SizeOf(Key.Z);
	const FVector2D Min(Key.X * Size - Snow::WorldHalf, Key.Y * Size - Snow::WorldHalf);
	const float Dist = FMath::Sqrt(FBox2D(Min, Min + FVector2D(Size)).ComputeSquaredDistanceToPoint(Viewer));
	if (Key.Z > 0 && Dist < Size * 1.6f)
	{
		bool bReady = true;
		FIntVector Kids[4];
		for (int32 K = 0; K < 4; ++K)
		{
			Kids[K] = FIntVector(Key.X * 2 + (K & 1), Key.Y * 2 + (K >> 1), Key.Z - 1);
			bReady &= Request(Kids[K]) != nullptr;
		}
		if (bReady)
		{
			for (const FIntVector& Kid : Kids) Visit(Kid, Viewer, Show);
			return;
		}
	}
	Show.Add(Self);
}

void ASnowTerrain::MeshChunk(FChunk& C)
{
	const float Size = SizeOf(C.Key.Z);
	const int32 Stride = 1 << C.Key.Z;   // in 25 cm nodes
	const FIntPoint Node0(C.Key.X * Quads * Stride - int32(Snow::WorldHalf / Snow::Cell), C.Key.Y * Quads * Stride - int32(Snow::WorldHalf / Snow::Cell));
	const float Step = Size / Quads;

	static TArray<FSnowSample> S;
	static TArray<FVector> Pos, Nrm;
	static TArray<FVector2D> UV;
	static TArray<FColor> Col;
	static TArray<FProcMeshTangent> Tan;
	constexpr int32 Num = Side * Side;
	S.SetNumUninitialized(Num); Pos.SetNumUninitialized(Num); Nrm.SetNumUninitialized(Num); UV.SetNumUninitialized(Num); Col.SetNumUninitialized(Num);
	Tan.SetNum(Num);

	for (int32 J = 0; J < Side; ++J)
		for (int32 I = 0; I < Side; ++I)
		{
			const int32 N = J * Side + I;
			Field.SampleNode(Node0.X + (I - 1) * Stride, Node0.Y + (J - 1) * Stride, C.Data->Ground[N], C.Data->Snow[N], S[N]);
		}
	for (int32 J = 0; J < Side; ++J)
		for (int32 I = 0; I < Side; ++I)
		{
			// Skirt vertices copy the border, dropped straight down to hide cracks between levels.
			const int32 CI = FMath::Clamp(I, 1, Side - 2), CJ = FMath::Clamp(J, 1, Side - 2);
			const bool bSkirt = CI != I || CJ != J;
			const int32 N = J * Side + I, M = CJ * Side + CI;
			const FSnowSample& P = S[M];
			Pos[N] = FVector((CI - 1) * Step, (CJ - 1) * Step, P.Height - (bSkirt ? Step * 1.5f : 0.f)) * 100.0;
			Nrm[N] = FVector(S[M - 1].Height - S[M + 1].Height, S[M - Side].Height - S[M + Side].Height, 2 * Step).GetSafeNormal();
			UV[N] = FVector2D(P.Lat, P.Odo);
			const float Rock = 1.f - FMath::SmoothStep(0.03f, 0.2f, P.Depth);
			Col[N] = FColor(FMath::RoundToInt(255 * P.Groom), FMath::RoundToInt(255 * P.Track), FMath::RoundToInt(255 * Rock), 255 - FMath::RoundToInt(255 * P.Ice));
		}

	UProceduralMeshComponent* Mesh = C.Mesh.Get();
	if (!Mesh)
	{
		if (Pool.Num()) Mesh = Pool.Pop();
		else
		{
			Mesh = NewObject<UProceduralMeshComponent>(this);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetupAttachment(RootComponent);
			Mesh->RegisterComponent();
			Mesh->SetMaterial(0, Material);
		}
		Mesh->SetVisibility(false);
		Mesh->SetWorldLocation(FVector(C.Key.X * Size - Snow::WorldHalf, C.Key.Y * Size - Snow::WorldHalf, 0) * 100.0);
		C.Mesh = Mesh;
	}
	if (Mesh->GetNumSections()) Mesh->UpdateMeshSection(0, Pos, Nrm, UV, Col, Tan);
	else Mesh->CreateMeshSection(0, Pos, Indices, Nrm, UV, Col, Tan, false);
	C.bMeshed = true;
	C.bDirty = false;
}

void ASnowTerrain::Update(const FVector2D& Viewer)
{
	++Frame;
	Field.TakeDirty([&](const FBox2D& B)
	{
		// Every chunk that touches this spot, at each level; borders reach one cell over for their normals.
		for (int32 L = 0; L <= RootLevel; ++L)
		{
			const float Size = SizeOf(L), Pad = Size / Quads;
			auto At = [&](double V) { return FMath::FloorToInt32((V + Snow::WorldHalf) / Size); };
			for (int32 Y = At(B.Min.Y - Pad); Y <= At(B.Max.Y + Pad); ++Y)
				for (int32 X = At(B.Min.X - Pad); X <= At(B.Max.X + Pad); ++X)
					if (TUniquePtr<FChunk>* C = Chunks.Find(FIntVector(X, Y, L))) (*C)->bDirty = true;
		}
	});

	TArray<FChunk*> Show;
	Visit(FIntVector(0, 0, RootLevel), Viewer, Show);

	TSet<FChunk*> Visible(Show);
	int32 CoarseBudget = 4;
	for (auto It = Chunks.CreateIterator(); It; ++It)
	{
		FChunk& C = *It.Value();
		const bool bShow = Visible.Contains(&C);
		// Fine chunks track the implements every frame; coarse ones catch up a few at a time.
		if (bShow && C.bDirty && (C.Key.Z <= 1 || CoarseBudget-- > 0)) MeshChunk(C);
		if (UProceduralMeshComponent* M = C.Mesh.Get()) if (M->GetVisibleFlag() != bShow) M->SetVisibility(bShow);
		// The viewer moved on before this one was needed: hand its job slot back, or streaming eventually starves.
		if (!C.bMeshed && Frame - C.LastUsed > 30 && C.Job.IsReady())
		{
			--Jobs;
			It.RemoveCurrent();
			continue;
		}
		if (Frame - C.LastUsed > 240 && C.bMeshed)
		{
			if (C.Mesh.IsValid()) Pool.Add(C.Mesh.Get());
			It.RemoveCurrent();
		}
	}
}

void ASnowTerrain::Tick(float Dt)
{
	Super::Tick(Dt);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager || !Chunks.Num()) return;
	MeshBudget = 6;
	Update(FVector2D(PC->PlayerCameraManager->GetCameraLocation()) / 100.0);
}
