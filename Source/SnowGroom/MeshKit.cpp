#include "MeshKit.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Materials/MaterialInterface.h"

void FMeshKit::Tri(const FVector& A, const FVector& B, const FVector& C, FColor Col, const FVector& Out)
{
	FVector P[3] = { Xf.TransformPosition(A), Xf.TransformPosition(B), Xf.TransformPosition(C) };
	FVector N = FVector::CrossProduct(P[2] - P[0], P[1] - P[0]);
	if (!N.Normalize()) return;
	if ((N | Xf.TransformVector(Out)) < 0)
	{
		Swap(P[1], P[2]);
		N = -N;
	}
	Tris.Add({ { FVector3f(P[0]), FVector3f(P[1]), FVector3f(P[2]) }, FVector3f(N), Col });
}

void FMeshKit::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, FColor Col, const FVector& Out)
{
	Tri(A, B, C, Col, Out);
	Tri(A, C, D, Col, Out);
}

void FMeshKit::Box(const FVector& Ctr, const FVector& H, FColor Col, float Bevel, FVector2D Taper, FRotator Rot)
{
	const float B = FMath::Min(Bevel, 0.45f * (float)H.GetMin());
	const FQuat Q = Rot.Quaternion();
	// Each corner is chamfered into three points, one lying on each adjacent face.
	auto P = [&](int32 X, int32 Y, int32 Z, int32 Axis)
	{
		FVector V((H.X - (Axis == 0 ? 0 : B)) * X, (H.Y - (Axis == 1 ? 0 : B)) * Y, (H.Z - (Axis == 2 ? 0 : B)) * Z);
		const float T = (V.Z + H.Z) / (2 * H.Z);
		V.X *= FMath::Lerp(1.0, Taper.X, T);
		V.Y *= FMath::Lerp(1.0, Taper.Y, T);
		return Ctr + Q.RotateVector(V);
	};
	auto O = [&](double X, double Y, double Z) { return Q.RotateVector(FVector(X, Y, Z)); };
	for (int32 S = -1; S <= 1; S += 2)
	{
		Quad(P(S, -1, -1, 0), P(S, 1, -1, 0), P(S, 1, 1, 0), P(S, -1, 1, 0), Col, O(S, 0, 0));
		Quad(P(-1, S, -1, 1), P(1, S, -1, 1), P(1, S, 1, 1), P(-1, S, 1, 1), Col, O(0, S, 0));
		Quad(P(-1, -1, S, 2), P(1, -1, S, 2), P(1, 1, S, 2), P(-1, 1, S, 2), Col, O(0, 0, S));
		for (int32 T = -1; T <= 1; T += 2)
		{
			Quad(P(S, T, -1, 0), P(S, T, 1, 0), P(S, T, 1, 1), P(S, T, -1, 1), Col, O(S, T, 0));
			Quad(P(S, -1, T, 0), P(S, 1, T, 0), P(S, 1, T, 2), P(S, -1, T, 2), Col, O(S, 0, T));
			Quad(P(-1, S, T, 1), P(1, S, T, 1), P(1, S, T, 2), P(-1, S, T, 2), Col, O(0, S, T));
			for (int32 U = -1; U <= 1; U += 2) Tri(P(S, T, U, 0), P(S, T, U, 1), P(S, T, U, 2), Col, O(S, T, U));
		}
	}
}

void FMeshKit::Prism(const TArray<FVector2D>& XZ, float Y0, float Y1, FColor Col)
{
	FVector2D Mid(0, 0);
	for (const FVector2D& V : XZ) Mid += V / XZ.Num();
	auto P = [](const FVector2D& V, float Y) { return FVector(V.X, Y, V.Y); };
	for (int32 I = 0; I < XZ.Num(); ++I)
	{
		const FVector2D &A = XZ[I], &B = XZ[(I + 1) % XZ.Num()];
		const FVector2D O = (A + B) * 0.5 - Mid;
		Quad(P(A, Y0), P(B, Y0), P(B, Y1), P(A, Y1), Col, FVector(O.X, 0, O.Y));
		Tri(P(Mid, Y0), P(A, Y0), P(B, Y0), Col, FVector(0, Y0 - Y1, 0));
		Tri(P(Mid, Y1), P(A, Y1), P(B, Y1), Col, FVector(0, Y1 - Y0, 0));
	}
}

void FMeshKit::Cyl(const FVector& A, const FVector& B, float RA, float RB, int32 Seg, FColor Col)
{
	const FVector Ax = (B - A).GetSafeNormal();
	FVector U, V;
	Ax.FindBestAxisVectors(U, V);
	for (int32 I = 0; I < Seg; ++I)
	{
		const double T0 = 2 * PI * I / Seg, T1 = 2 * PI * (I + 1) / Seg;
		const FVector D0 = U * FMath::Cos(T0) + V * FMath::Sin(T0), D1 = U * FMath::Cos(T1) + V * FMath::Sin(T1);
		Quad(A + D0 * RA, A + D1 * RA, B + D1 * RB, B + D0 * RB, Col, D0 + D1);
		Tri(A, A + D0 * RA, A + D1 * RA, Col, -Ax);
		Tri(B, B + D0 * RB, B + D1 * RB, Col, Ax);
	}
}

void FMeshKit::Bough(float Z, float R, float H, int32 Points, FColor Top, FColor Under, float Twist)
{
	const FVector Apex(0, 0, Z + H);
	auto P = [&](int32 K)
	{
		const double T = Twist + PI * K / Points;
		const bool bTip = !(K & 1);
		const double Rad = R * (bTip ? 1.0 : 0.62);
		return FVector(FMath::Cos(T) * Rad, FMath::Sin(T) * Rad, Z + (bTip ? -0.16 * H : 0.1 * H));
	};
	for (int32 K = 0; K < Points * 2; ++K)
	{
		const FVector A = P(K), B = P(K + 1), Out = (A + B) * 0.5 - FVector(0, 0, Z) + FVector(0, 0, H);
		Tri(Apex, A, B, Top, Out);
		if (Under.A) Tri(FVector(0, 0, Z + H * 0.25), A, B, Under, FVector(0, 0, -1));
	}
}

UStaticMesh* FMeshKit::Build(UObject* Outer, UMaterialInterface* Mat) const
{
	FMeshDescription D;
	FStaticMeshAttributes At(D);
	At.Register();
	const FPolygonGroupID G = D.CreatePolygonGroup();
	At.GetPolygonGroupMaterialSlotNames()[G] = "Main";
	D.ReserveNewVertices(Tris.Num() * 3);
	D.ReserveNewVertexInstances(Tris.Num() * 3);
	D.ReserveNewTriangles(Tris.Num());
	auto Pos = At.GetVertexPositions();
	auto Nrm = At.GetVertexInstanceNormals();
	auto Tan = At.GetVertexInstanceTangents();
	auto Sgn = At.GetVertexInstanceBinormalSigns();
	auto Col = At.GetVertexInstanceColors();
	auto UV = At.GetVertexInstanceUVs();
	for (const FTri& T : Tris)
	{
		FVertexInstanceID I[3];
		const FVector3f Tg = (T.P[1] - T.P[0]).GetSafeNormal();
		for (int32 K = 0; K < 3; ++K)
		{
			const FVertexID V = D.CreateVertex();
			Pos[V] = T.P[K] * 100.f;
			I[K] = D.CreateVertexInstance(V);
			Nrm[I[K]] = T.N;
			Tan[I[K]] = Tg;
			Sgn[I[K]] = 1;
			Col[I[K]] = FVector4f(FLinearColor(T.C));
			UV.Set(I[K], 0, FVector2f::ZeroVector);
		}
		D.CreateTriangle(G, { I[0], I[1], I[2] });
	}
	UStaticMesh* M = NewObject<UStaticMesh>(Outer);
	M->GetStaticMaterials().Add(FStaticMaterial(Mat, "Main", "Main"));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	M->BuildFromMeshDescriptions({ &D }, Params);
	return M;
}
