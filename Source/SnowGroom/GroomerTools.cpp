// Mouse tools: pointing at the world, placing things, and acting on what is already there.
#include "Groomer.h"
#include "Framework/Application/SlateApplication.h"
#include "Algo/Reverse.h"
#include "GameFramework/PlayerController.h"
#include "Skier.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowLift.h"
#include "SnowPark.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "TrailNetwork.h"

static FVector2D Heading(float Yaw) { const double R = FMath::DegreesToRadians(Yaw); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
static float YawOf(const FVector2D& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); }

bool AGroomer::RayGround(const FVector& O, const FVector& D, FVector& Out) const
{
	const FSnowField& F = Mode->Terrain->Field;
	float Prev = 0;
	for (float T = 0.5f; T < (bFly ? 1500 : 450);)
	{
		const FVector P = O + D * T;
		const float Over = P.Z - F.SurfaceAt(P.X, P.Y);
		if (Over < 0)
		{
			float A = Prev, B = T;
			for (int32 I = 0; I < 12; ++I)
			{
				const float M = (A + B) / 2;
				const FVector Q = O + D * M;
				(Q.Z < F.SurfaceAt(Q.X, Q.Y) ? B : A) = M;
			}
			Out = O + D * B;
			return FMath::Abs(Out.X) < Snow::PlayHalf && FMath::Abs(Out.Y) < Snow::PlayHalf;
		}
		Prev = T;
		T += FMath::Clamp(Over * 0.4f, 0.25f, bFly ? 30.f : 12.f);
	}
	return false;
}

void AGroomer::EachPick(TFunctionRef<void(FPick, const FVector&, float)> Fn) const
{
	const FSnowField& F = Mode->Terrain->Field;
	for (int32 I = 0; I < Mode->Gear->Cannons.Num(); ++I)
	{
		const FSnowCannon& C = Mode->Gear->Cannons[I];
		Fn({ EPick::Cannon, I }, FVector(C.Pos, C.Z + 1.4), 1.3f);
	}
	for (int32 I = 0; I < Mode->Gear->Lamps.Num(); ++I)
		for (const float H : { 9.f, 7.f, 5.f, 3.f, 1.f }) Fn({ EPick::Lamp, I }, Mode->Gear->Lamps[I].Pos + FVector(0, 0, H), 1.1f);
	for (int32 L = 0; L < Mode->Park->Lines.Num(); ++L)
		for (int32 S = 0; S < Mode->Park->Lines[L].Stakes.Num(); ++S) Fn({ EPick::Stake, S, L }, Mode->Park->Lines[L].Stakes[S] + FVector(0, 0, 0.9), 0.9f);
	for (int32 I = 0; I < Mode->Park->Designs.Num(); ++I)
	{
		const FSnowDesign& D = Mode->Park->Designs[I];
		const FVector2D P = D.ToWorld(D.Length() * 0.6f, 0);
		Fn({ EPick::Design, I }, FVector(P, F.SurfaceAt(P.X, P.Y) + 0.4), 2.6f);
	}
	if (MySled->bOut && Vehicle() != EVehicle::Snowmobile) Fn({ EPick::Sled, 0 }, FVector(MySled->Pos, MySled->Z + 0.6), 1.4f);
	if (bRiding) Fn({ EPick::Groomer, 0 }, FVector(Pos, Z + 1.6), 2.8f);
	// Only their middles; the whole sheet can be clicked, see PickAt.
	for (int32 I = 0; I < Mode->Rink->Rinks.Num(); ++I) Fn({ EPick::Rink, I }, FVector(Mode->Rink->Rinks[I].Pos, Mode->Rink->Rinks[I].Z + 0.3), 0.01f);
	for (int32 I = 0; I < Mode->Lifts->Lifts.Num(); ++I)
	{
		// Line says which tower; the first and last are the stations.
		const FLift& L = Mode->Lifts->Lifts[I];
		for (int32 K = 0; K < L.Posts.Num(); ++K)
		{
			const FLift::FPost& P = L.Posts[K];
			if (K == 0 || K + 1 == L.Posts.Num()) Fn({ EPick::Lift, I, K }, P.Foot + FVector(0, 0, 3.5), FMath::Max(3.f, L.Spec().StationR * 0.8f));
			else for (float H = P.Height; H > 0; H -= 2.5f) Fn({ EPick::Lift, I, K }, P.Foot + FVector(0, 0, H), 1.3f);
		}
	}
}

bool AGroomer::PickAnchor(const FPick& Want, FVector& Out) const
{
	bool bFound = false;
	EachPick([&](FPick P, const FVector& At, float)
	{
		if (bFound || !(P == Want)) return;
		bFound = true;
		Out = At;
	});
	return bFound;
}

AGroomer::FPick AGroomer::PickAt(const FVector& O, const FVector& D) const
{
	FVector Hit;
	const bool bGround = RayGround(O, D, Hit);
	const double Wall = bGround ? FVector::Distance(O, Hit) + 3 : 1e9;
	FPick Best;
	double Score = 1;
	EachPick([&](FPick P, const FVector& At, float Radius)
	{
		const double T = (At - O) | D;
		if (T < 1 || T > Wall + Radius || T > (bFly ? 600 : 260)) return;
		// Far things get a little extra room, so they stay easy to click.
		const double Miss = FVector::Distance(At, O + D * T) / (Radius + T * 0.012);
		if (Miss >= Score) return;
		Score = Miss;
		Best = P;
	});
	// Whatever stands on a rink goes before the rink itself.
	if (Best.Kind == EPick::None && bGround) if (const int32 I = Mode->Rink->At(FVector2D(Hit)); I != INDEX_NONE) Best = { EPick::Rink, I };
	return Best;
}

FString AGroomer::PickName(const FPick& P) const
{
	switch (P.Kind)
	{
	case EPick::Cannon: return TEXT("Snow cannon");
	case EPick::Lamp: return TEXT("Lamp");
	case EPick::Stake: return TEXT("Grade stake");
	case EPick::Design: return Mode->Park->Designs.IsValidIndex(P.Index) ? Mode->Park->Designs[P.Index].Name() : FString();
	case EPick::Sled: return TEXT("Snowmobile");
	case EPick::Groomer: return TEXT("Groomer");
	case EPick::Rink: return Mode->Rink->Rinks.IsValidIndex(P.Index) ? Mode->Rink->Rinks[P.Index].Name() : FString();
	case EPick::Lift: return Mode->Lifts->Lifts.IsValidIndex(P.Index) ? Mode->Lifts->Lifts[P.Index].Spec().Name : FString();
	default: return FString();
	}
}

void AGroomer::SetTool(ETool To)
{
	if (Tool == ETool::Stake) Mode->Park->EndLine();
	if (bDrawingTrail) FinishTrail();
	Tool = Tool == To ? ETool::None : To;
	ToolTurn = 0;
	bToolAimed = false;
	Selected = FPick();
	Mode->Park->bPlanning = Mode->Rink->bPlanning = Mode->Lifts->bPlanning = Mode->Lifts->bStarted = false;
	Mode->Gear->ShowGhost(0, FVector2D::ZeroVector, 0);
	EditRelease();
	EditIndex = HotPoint = INDEX_NONE;
	EditPast.Reset();
	// Runs, lights, rinks and lifts are laid out over the whole hill, which is best seen from above it.
	if (Tool == ETool::Trail || Tool == ETool::Lamp || Tool == ETool::Rink || Tool == ETool::Lift || Tool == ETool::Reshape) SetFly(true, true);
	else if (Tool == ETool::None && bFlyForTool) SetFly(false);
}

int32 AGroomer::TrailHere() const
{
	if (Editing()) return EditIndex;
	return Mode->Trails->Active() ? Mode->Trails->Trails.Num() - 1 : Mode->Trails->Nearest(Eye(), 60);
}

void AGroomer::WidenTrail(float Metres)
{
	ATrailNetwork& Net = *Mode->Trails;
	// With the tool in hand this sets the width to draw with; otherwise it changes the trail in view.
	if (Tool == ETool::Trail && !Net.Active()) Net.NextWidth = FMath::Clamp(Net.NextWidth + Metres, Net.MinWidth, Net.MaxWidth);
	else if (const int32 I = TrailHere(); I != INDEX_NONE)
	{
		Net.SetWidth(I, Net.Trails[I].Plan + Metres);
		if (Editing())
		{
			// The turns are open for change now, so let them suit the new width.
			Net.Reshape(I, TArray<FVector2D>(Net.Trails[I].Clicks));
			Net.Settle(I);
		}
	}
}

bool AGroomer::Editing() const { return Tool == ETool::Reshape && Mode->Trails->Trails.IsValidIndex(EditIndex); }

void AGroomer::EditTrail(int32 I)
{
	if (Tool == ETool::Reshape)
	{
		SetTool(ETool::None);
		return;
	}
	if (!Mode->Trails->Trails.IsValidIndex(I) || Mode->Trails->Active()) return;
	SetTool(ETool::Reshape);
	EditIndex = I;
	Mode->Trails->FindClicks(I);
	Say(FString::Printf(TEXT("Editing \"%s\" - drag its points"), *Mode->Trails->Trails[I].Name));
}

int32 AGroomer::PointAt(const FVector& O, const FVector& D) const
{
	int32 Best = INDEX_NONE;
	double Score = 1;
	const TArray<FVector2D>& C = Mode->Trails->Trails[EditIndex].Clicks;
	for (int32 I = 0; I < C.Num(); ++I)
	{
		const FVector P(C[I], Mode->Terrain->Field.SurfaceAt(C[I].X, C[I].Y) + 0.5);
		const double T = (P - O) | D;
		if (T < 1) continue;
		const double Miss = FVector::Distance(P, O + D * T) / (1.2 + T * 0.022);
		if (Miss < Score) { Score = Miss; Best = I; }
	}
	return Best;
}

void AGroomer::EditPress(const FVector& O, const FVector& D)
{
	if (!Editing()) return;
	TArray<FVector2D> C = Mode->Trails->Trails[EditIndex].Clicks;
	EditBefore = C;
	Grabbed = PointAt(O, D);
	FVector Hit;
	if (Grabbed != INDEX_NONE || !RayGround(O, D, Hit)) return;
	// Not on a point: make one. On the run it goes in between two others, off either end it carries the run on.
	const FVector2D P(Hit);
	double Best = 1e18;
	int32 At = 1;
	for (int32 I = 0; I + 1 < C.Num(); ++I)
	{
		const FVector2D S = C[I + 1] - C[I];
		const double T = FMath::Clamp(((P - C[I]) | S) / FMath::Max(1e-6, S.SizeSquared()), 0.0, 1.0), Off = FVector2D::Distance(P, C[I] + S * T);
		if (Off >= Best) continue;
		Best = Off;
		At = I == 0 && T <= 0 ? 0 : I + 2 == C.Num() && T >= 1 ? C.Num() : I + 1;
	}
	C.Insert(P, At);
	Grabbed = At;
	Mode->Trails->Reshape(EditIndex, C);
}

void AGroomer::EditDrag(const FVector& O, const FVector& D)
{
	FVector Hit;
	if (!Editing() || Grabbed == INDEX_NONE || !RayGround(O, D, Hit)) return;
	TArray<FVector2D> C = Mode->Trails->Trails[EditIndex].Clicks;
	if (!C.IsValidIndex(Grabbed) || FVector2D::Distance(C[Grabbed], FVector2D(Hit)) < 0.05) return;
	C[Grabbed] = FVector2D(Hit);
	Mode->Trails->Reshape(EditIndex, C);
}

void AGroomer::EditRelease()
{
	if (Grabbed == INDEX_NONE) return;
	Grabbed = INDEX_NONE;
	if (!Mode->Trails->Trails.IsValidIndex(EditIndex) || Mode->Trails->Trails[EditIndex].Clicks == EditBefore) return;
	EditPast.Add(EditBefore);
	Mode->Trails->Settle(EditIndex);
}

bool AGroomer::EditRemove()
{
	if (!Editing() || HotPoint == INDEX_NONE) return false;
	TArray<FVector2D> C = Mode->Trails->Trails[EditIndex].Clicks;
	if (!C.IsValidIndex(HotPoint)) return false;
	EditBefore = C;
	C.RemoveAt(HotPoint);
	HotPoint = INDEX_NONE;
	Mode->Trails->Reshape(EditIndex, C);
	if (Mode->Trails->Trails[EditIndex].Clicks == EditBefore) Say(TEXT("The run needs that point"));
	else
	{
		EditPast.Add(EditBefore);
		Mode->Trails->Settle(EditIndex);
	}
	return true;
}

void AGroomer::UndoEdit()
{
	if (!Editing() || !EditPast.Num()) return;
	Mode->Trails->Reshape(EditIndex, EditPast.Pop());
	Mode->Trails->Settle(EditIndex);
}

void AGroomer::ClearTrail(int32 I)
{
	if (!Mode->Trails->Trails.IsValidIndex(I)) return;
	const FTrail& T = Mode->Trails->Trails[I];
	Clearing = T.Path;
	const FSnowField& F = Mode->Terrain->Field;
	if (F.SurfaceAt(Clearing[0].X, Clearing[0].Y) > F.SurfaceAt(Clearing.Last().X, Clearing.Last().Y)) Algo::Reverse(Clearing);   // taken from the end
	ClearHalf = T.Plan / 2 + 1;
	Felled = 0;
	Say(FString::Printf(TEXT("Clearing trees off \"%s\""), *T.Name));
}

void AGroomer::FinishTrail()
{
	bDrawingTrail = false;
	if (!Mode->Trails->Active()) return;
	const int32 Before = Mode->Trails->Trails.Num();
	Mode->Trails->Toggle(Here());
	if (Mode->Trails->Trails.Num() < Before) Say(TEXT("Too short for a trail"));
	else Say(FString::Printf(TEXT("\"%s\" is open - %s run"), *Mode->Trails->Trails.Last().Name, ATrailNetwork::GradeName(Mode->Trails->Trails.Last().Grade)));
}

float AGroomer::ToolYaw(const FVector2D& P) const
{
	// Sensible without touching the wheel: lamps face you, cannons and jumps point away from you.
	const FVector2D Away = bFly ? Heading(CamFollow + CamYaw) : (P - Here()).GetSafeNormal();
	return YawOf(Tool == ETool::Lamp ? -Away : Away) + ToolTurn;
}

void AGroomer::ToolMove(const FVector& P)
{
	bToolAimed = true;
	ToolAt = P;
	const FVector2D P2(P);
	Mode->Gear->ShowGhost(Tool == ETool::Lamp ? 1 : Tool == ETool::Cannon ? 2 : 0, P2, ToolYaw(P2));
	Mode->Park->bPlanning = Tool == ETool::Jump;
	Mode->Rink->bPlanning = Tool == ETool::Rink;
	if (Tool == ETool::Lift) Mode->Lifts->Aim(P2);
	if (Tool == ETool::Rink)
	{
		Mode->Rink->Preview.Pos = P2;
		Mode->Rink->Preview.Yaw = ToolYaw(P2);
	}
	if (Tool == ETool::Jump)
	{
		FSnowDesign& D = Mode->Park->Preview;
		D.Yaw = ToolYaw(P2);
		D.Origin = P2 - Heading(D.Yaw) * D.Length() / 2;
	}
}

bool AGroomer::ClickWorld(const FVector& O, const FVector& D)
{
	if (Tool == ETool::Reshape)
	{
		EditPress(O, D);
		EditRelease();
		return true;
	}
	if (Tool == ETool::None || Tool == ETool::Remove)
	{
		const FPick P = PickAt(O, D);
		Selected = P;
		if (P.Kind == EPick::None) return Tool != ETool::None;
		if (Tool == ETool::Remove) DoPick(EAct::Remove);
		return true;
	}
	FVector P;
	if (!RayGround(O, D, P)) return true;
	ToolMove(P);
	const FVector2D P2(P);
	const FSnowField& F = Mode->Terrain->Field;
	switch (Tool)
	{
	case ETool::Lamp:
		Say(Mode->Gear->AddLamp(P2, ToolYaw(P2)) ? FString::Printf(TEXT("Lamp %d up"), Mode->Gear->Lamps.Num()) : FString(TEXT("No more lamps in the garage")));
		break;
	case ETool::Cannon:
		// Cannons fire backwards over the sled by default.
		Say(Mode->Gear->AddCannon(P2, ToolYaw(P2) - 180) != INDEX_NONE ? TEXT("Snow cannon placed - click it to turn it on") : TEXT("All cannons are out"));
		break;
	case ETool::Jump:
		Mode->Park->Place();
		Say(FString::Printf(TEXT("%s planned - lower the blade and push snow in"), *Mode->Park->Designs.Last().Name()));
		break;
	case ETool::Rink:
	{
		const FString Why = Mode->Rink->Place();
		if (!Why.IsEmpty())
		{
			Say(Why);
			break;
		}
		SetTool(ETool::None);
		Say(TEXT("Rink planned - level it with the blade down, then click it to flood"));
		break;
	}
	case ETool::Lift:
	{
		ASnowLift& Lf = *Mode->Lifts;
		const bool bFirst = !Lf.bStarted;
		const FString Why = bFirst ? Lf.Start(P2) : Lf.Place();
		if (!Why.IsEmpty()) Say(Why);
		else if (bFirst) Say(TEXT("One station down - now click where the other goes"));
		else Say(FString::Printf(TEXT("%s up and running - %.0f m, %d towers"), Lf.Lifts.Last().Spec().Name, Lf.Lifts.Last().Length, Lf.Lifts.Last().Posts.Num() - 2));
		break;
	}
	case ETool::Stake:
		// The grade starts as the snow lies; stakes are raised and lowered from there.
		if (!Mode->Park->PlantStake(FVector(P2, F.SurfaceAt(P2.X, P2.Y)))) Say(TEXT("Too close to the last stake"));
		break;
	case ETool::Trail:
		if (!bDrawingTrail)
		{
			if (Mode->Trails->Active()) FinishTrail();
			Mode->Trails->Toggle(P2);
			bDrawingTrail = true;
		}
		else Mode->Trails->Bend(P2);
		break;
	case ETool::Pile:
		if (DropLeft > 0) Say(TEXT("The last pile is still coming down"));
		else
		{
			DropAt = P2;
			DropLeft = 40;
			Say(TEXT("40 m³ of snow on its way"));
		}
		break;
	default: break;
	}
	return true;
}

void AGroomer::CancelClick()
{
	if (EditRemove()) return;
	if (Tool == ETool::Stake && Mode->Park->bLineOpen) Mode->Park->EndLine();   // first finishes the line, then the tool
	else if (bDrawingTrail) FinishTrail();
	else if (Mode->Lifts->bStarted) Mode->Lifts->bStarted = false;   // the station first, then the tool
	else if (Tool != ETool::None) SetTool(ETool::None);
	Selected = FPick();
}

void AGroomer::DoPick(EAct Act)
{
	ASnowGear& Gear = *Mode->Gear;
	ASnowPark& Park = *Mode->Park;
	const FPick P = Selected;
	FVector At;
	if (!PickAnchor(P, At))
	{
		Selected = FPick();
		return;
	}
	if (P.Kind == EPick::Cannon)
	{
		FSnowCannon& C = Gear.Cannons[P.Index];
		if (Act == EAct::Toggle) C.bOn = !C.bOn;
		if (Act == EAct::TurnLeft || Act == EAct::TurnRight) C.Aim = FRotator::NormalizeAxis(C.Aim + (Act == EAct::TurnRight ? 20 : -20));
		if (Act == EAct::Hitch)
		{
			if (Gear.Towed == P.Index) Gear.Towed = INDEX_NONE;
			else if (FVector2D::Distance(C.Pos, Pos) < 13) Gear.Towed = P.Index;
			else Say(TEXT("Drive the groomer closer to hitch it"));
		}
	}
	if (P.Kind == EPick::Lamp && (Act == EAct::TurnLeft || Act == EAct::TurnRight)) Gear.TurnLamp(P.Index, Act == EAct::TurnRight ? 20 : -20);
	if ((P.Kind == EPick::Cannon || P.Kind == EPick::Lamp) && Act == EAct::Remove)
	{
		Gear.RemoveNearest(P.Kind == EPick::Cannon ? Gear.Cannons[P.Index].Pos : FVector2D(Gear.Lamps[P.Index].Pos), 0.01f);
		Selected = FPick();
	}
	if (P.Kind == EPick::Stake)
	{
		if (Act == EAct::Raise || Act == EAct::Lower) Park.MoveStake(P.Line, P.Index, Act == EAct::Raise ? 0.1f : -0.1f);
		if (Act == EAct::Follow)
		{
			bAutoSteer = !bRiding && Park.NearestLine(Pos, 20) != INDEX_NONE;
			Say(bAutoSteer ? TEXT("Steering along the stakes - hold W") : TEXT("Drive the groomer up to the line first"));
		}
		if (Act == EAct::Remove)
		{
			Park.RemoveStake(P.Line, P.Index);
			Selected = FPick();
		}
	}
	if (P.Kind == EPick::Rink)
	{
		const FRink R = Mode->Rink->Rinks[P.Index];
		if (Act == EAct::Toggle)
		{
			if (Mode->Rink->Flood(P.Index)) Say(TEXT("Water on - it freezes as it runs"));
			else Say(FString::Printf(TEXT("Only %.0f%% level - it takes %.0f%% to hold the water"), Mode->Rink->Rinks[P.Index].Level * 100, FRink::Enough * 100));
		}
		if (Act == EAct::Snow && DropLeft <= 0)
		{
			DropAt = R.LowAt;
			DropLeft = 40;
			Say(TEXT("40 m³ of snow on its way to the lowest part"));
		}
		if (Act == EAct::Remove)
		{
			Mode->Rink->Remove(P.Index);
			Selected = FPick();
		}
	}
	if (P.Kind == EPick::Lift)
	{
		FLift& L = Mode->Lifts->Lifts[P.Index];
		if (Act == EAct::Toggle)
		{
			L.bOn = !L.bOn;
			Say(FString::Printf(TEXT("%s %s"), L.Spec().Name, L.bOn ? TEXT("starting") : TEXT("stopping")));
		}
		if (Act == EAct::Remove)
		{
			Mode->Lifts->Remove(P.Index);
			Selected = FPick();
		}
	}
	if (P.Kind == EPick::Design)
	{
		const FSnowDesign D = Park.Designs[P.Index];
		if (Act == EAct::Snow && DropLeft <= 0)
		{
			DropAt = D.ToWorld(-7, 0);
			DropLeft = 40;
			Say(TEXT("40 m³ of snow on its way"));
		}
		if (Act == EAct::Remove)
		{
			Park.RemoveNearest(D.ToWorld(D.Length() / 2, 0));
			Selected = FPick();
		}
	}
	if (Act == EAct::Use)
	{
		Selected = FPick();
		if (P.Kind == EPick::Groomer) SwitchTo(EVehicle::Groomer);
		if (P.Kind == EPick::Sled) SwitchTo(EVehicle::Snowmobile, true);
		if (P.Kind == EPick::Lift) RideLift(P.Index);
		if (P.Kind == EPick::Rink) GoSkating(P.Index);
	}
}

void AGroomer::RideLift(int32 I)
{
	if (I == INDEX_NONE) I = Mode->Lifts->Nearest(Here());
	if (!Mode->Lifts->Lifts.IsValidIndex(I))
	{
		Say(TEXT("No lift to ride - build one with the Lifts tool"));
		return;
	}
	const FLift& L = Mode->Lifts->Lifts[I];
	if (!L.bOn)
	{
		Say(TEXT("That lift is standing still - start it first"));
		return;
	}
	if (!bSkiing) SwitchTo(EVehicle::Skis);
	else EndTow();
	// Unloads beside the top station, facing down the hill.
	const FVector2D Dn = -L.Dir();
	FVector2D P = L.Top + Dn * (L.Spec().StationR + 3.5) + FVector2D(-Dn.Y, Dn.X) * 7;
	Mode->Scenery->Collide(P, 1.2f, true);
	MySkis->PlaceAt(P, YawOf(Dn));
	CamFollow = HereYaw();
	CamSmooth = Here3() * 100;
	Say(TEXT("Top of the lift - enjoy the run"));
}

void AGroomer::MouseInput(float Dt)
{
	APlayerController* PC = CastChecked<APlayerController>(GetController());
	const FVector2D C = FSlateApplication::Get().GetCursorPos();
	if (PC->WasInputKeyJustPressed(EKeys::RightMouseButton)) RightFrom = C;
	Look(PC->IsInputKeyDown(EKeys::RightMouseButton), C);
	// A right click that did not turn the camera means "done" or "never mind".
	if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && FVector2D::Distance(C, RightFrom) < 6) CancelClick();

	FVector O, D, P;
	Hover = FPick();
	bool bRay = PC->DeprojectMousePositionToWorld(O, D);
	O /= 100;
	if (Tool == ETool::Reshape)
	{
		if (!Editing())
		{
			SetTool(ETool::None);   // the trail is gone
			return;
		}
		if (bRay && !bMap)
		{
			HotPoint = Grabbed != INDEX_NONE ? Grabbed : PointAt(O, D);
			if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)) EditPress(O, D);
			else if (PC->IsInputKeyDown(EKeys::LeftMouseButton)) EditDrag(O, D);
		}
		if (!PC->IsInputKeyDown(EKeys::LeftMouseButton)) EditRelease();
	}
	else if (bRay && !bMap)
	{
		if (Tool == ETool::None || Tool == ETool::Remove) Hover = PickAt(O, D);
		else if (RayGround(O, D, P)) ToolMove(P);
		if (PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)) ClickWorld(O, D);
	}
	const int32 Wheel = PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) - PC->WasInputKeyJustPressed(EKeys::MouseScrollDown);
	if (!Wheel) return;
	if (Tool == ETool::Lamp || Tool == ETool::Cannon || Tool == ETool::Jump || Tool == ETool::Rink) ToolTurn += Wheel * 15;
	else if (Tool == ETool::Trail || Tool == ETool::Reshape) WidenTrail(Wheel * 2);
	else if (bFly) FlyHeight = FMath::Clamp(FlyHeight * (Wheel > 0 ? 0.85f : 1.18f), 2.5f, 420.f);
	else CamDist = FMath::Clamp(CamDist * (Wheel > 0 ? 0.88f : 1.13f), 6.f, 45.f);
}

void AGroomer::ToggleCannons()
{
	bool bAnyOff = false;
	for (const FSnowCannon& C : Mode->Gear->Cannons) bAnyOff |= !C.bOn;
	for (FSnowCannon& C : Mode->Gear->Cannons) C.bOn = bAnyOff;
	Say(!Mode->Gear->Cannons.Num() ? TEXT("No snow cannons out yet") : bAnyOff ? TEXT("All snow cannons on") : TEXT("All snow cannons off"));
}

void AGroomer::ToggleLamps()
{
	if (!Mode->Gear->Lamps.Num()) Say(TEXT("No lamps yet - place some with the Lamp tool"));
	else Mode->Gear->SwitchLamps(Eye());
}

void AGroomer::NextTime()
{
	Mode->Sky->NextTime();
	bLights = Mode->Sky->Time >= 2;
	Say(Mode->Sky->TimeName());
}

void AGroomer::ToggleSnowfall()
{
	Mode->Sky->bSnowing = !Mode->Sky->bSnowing;
	Say(Mode->Sky->bSnowing ? TEXT("Snowfall - grooming will fade") : TEXT("Skies clearing"));
}

void AGroomer::TowHome()
{
	if (Asked.IsValid()) return;
	if (bRiding) SwitchTo(EVehicle::Groomer);
	Reset();
}
