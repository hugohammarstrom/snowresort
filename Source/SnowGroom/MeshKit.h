#pragma once
#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"

/**
 * Builds flat-shaded, vertex-coloured static meshes in code. Units are metres.
 * Vertex alpha below 1 marks emissive surfaces.
 */
class FMeshKit
{
public:
	FTransform Xf = FTransform::Identity;   // applied to everything added

	/** Taper scales the top face in X/Y. */
	void Box(const FVector& C, const FVector& Half, FColor Col, float Bevel = 0.03f, FVector2D Taper = FVector2D(1, 1), FRotator Rot = FRotator::ZeroRotator);
	/** Extrudes a convex X/Z outline along Y. */
	void Prism(const TArray<FVector2D>& XZ, float Y0, float Y1, FColor Col);
	void Cyl(const FVector& A, const FVector& B, float RA, float RB, int32 Seg, FColor Col);
	/** Jagged drooping cone, one tier of a conifer. */
	void Bough(float Z, float R, float H, int32 Points, FColor Top, FColor Under, float Twist);
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, FColor Col, const FVector& Out);
	void Tri(const FVector& A, const FVector& B, const FVector& C, FColor Col, const FVector& Out);

	UStaticMesh* Build(UObject* Outer, class UMaterialInterface* Mat) const;

private:
	struct FTri { FVector3f P[3]; FVector3f N; FColor C; };
	TArray<FTri> Tris;
};

namespace Pal
{
	inline const FColor Yellow(245, 176, 22), YellowDk(214, 140, 12), Orange(236, 98, 28), Red(206, 52, 38), Dark(38, 41, 50), Steel(112, 120, 134),
		Glass(52, 72, 92), GlassHi(118, 148, 170), Snow(240, 246, 255), Trunk(122, 76, 48), Pine(42, 112, 66), PineDk(24, 74, 54), Rock(122, 124, 136),
		Wood(168, 108, 62), Lamp(255, 240, 200, 0), Beacon(255, 140, 20, 0), TailLamp(255, 40, 30, 0), Navy(44, 62, 108);
}
