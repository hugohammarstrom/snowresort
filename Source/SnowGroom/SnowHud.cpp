#include "SnowHud.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Groomer.h"
#include "Rendering/DrawElements.h"
#include "Skater.h"
#include "Skier.h"
#include "Walker.h"
#include "SnowGameState.h"
#include "SnowGear.h"
#include "SnowLift.h"
#include "SnowPark.h"
#include "SnowRink.h"
#include "SnowScenery.h"
#include "SnowSky.h"
#include "SnowTerrain.h"
#include "Snowmobile.h"
#include "Styling/CoreStyle.h"
#include "TrailNetwork.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Input/HittestGrid.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "EngineUtils.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// Paper, ink and a red pen. Values are linear.
	const FLinearColor Bezel(0.012f, 0.013f, 0.016f), Screen(0.87f, 0.82f, 0.68f), Ink(0.020f, 0.016f, 0.012f), Faint(0.20f, 0.17f, 0.12f), KeyBg(0.60f, 0.54f, 0.41f), Accent(0.47f, 0.055f, 0.04f);
	const FLinearColor Manila(0.86f, 0.74f, 0.40f), Pink(0.82f, 0.60f, 0.57f), Clear(0, 0, 0, 0);
	const FSlateRoundedBoxBrush BezelBrush(FLinearColor(0.012f, 0.013f, 0.016f, 0.82f), 7.f), BarBack(KeyBg, 2.f), BarFill(Accent, 2.f), White(FLinearColor::White, 1.f), Shade(FLinearColor(0, 0, 0, 0.28f), 3.f);
	const FSlateRoundedBoxBrush BoxOff(Clear, 1.f, Ink, 2.f), BoxHover(FLinearColor(0.02f, 0.016f, 0.012f, 0.16f), 1.f, Ink, 2.f), BoxOn(Ink, 1.f, Ink, 2.f);
	const FSlateRoundedBoxBrush SlotOff(Clear, 5.f), SlotHover(FLinearColor(1, 1, 1, 0.13f), 5.f), SlotOn(FLinearColor(0.93f, 0.92f, 0.88f), 6.f);
	FSlateFontInfo Font(int32 Size, bool bBold = true, int32 Track = 0)
	{
		FSlateFontInfo F = FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
		F.LetterSpacing = Track;
		return F;
	}
	/** The HUD can outlive the world, or the groomer's link to it, by a frame. */
	bool Alive(const TWeakObjectPtr<ASnowGameState>& W) { return W.IsValid() && W->Groomer && W->Groomer->Ready(); }
	using FText_ = TAttribute<FText>;
	FText T(const FString& S) { return FText::FromString(S); }
	TSharedRef<STextBlock> Txt(FText_ A, int32 Size, FLinearColor C = Ink, bool bBold = true) { return SNew(STextBlock).Text(A).Font(Font(Size, bBold)).ColorAndOpacity(C); }
	/** Typewriter text. */
	TSharedRef<STextBlock> Typed(FText_ A, int32 Size = 10, FLinearColor C = Ink) { return SNew(STextBlock).Text(A).Font(FCoreStyle::GetDefaultFontStyle("Mono", Size)).ColorAndOpacity(C); }
	TSharedRef<SWidget> Rule(float Thick = 2, FLinearColor C = Ink) { return SNew(SBox).HeightOverride(Thick)[SNew(SBorder).BorderImage(&White).BorderBackgroundColor(C)]; }
	/** A sheet of paper, lying slightly askew. */
	TSharedRef<SWidget> Paper(TSharedRef<SWidget> Body, float Width, float Tilt, FLinearColor Tint = Screen)
	{
		return SNew(SBox).WidthOverride(Width).RenderTransformPivot(FVector2D(0.5, 0.5)).RenderTransform(FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(Tilt))))[SNew(SOverlay)
			+ SOverlay::Slot().Padding(5, 6, -4, -5)[SNew(SBorder).BorderImage(&Shade)]
			+ SOverlay::Slot()[SNew(SBorder).BorderImage(&White).BorderBackgroundColor(Tint).Padding(FMargin(14, 9, 14, 12))[Body]]];
	}
	TSharedRef<SWidget> Bezelled(FText_ Title, TSharedRef<SWidget> Body, float Width, float Tilt = 0, FLinearColor Tint = Screen)
	{
		return Paper(SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(Title).Font(Font(13, true, 60)).ColorAndOpacity(Ink)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 8)[Rule()]
			+ SVerticalBox::Slot().AutoHeight()[Body], Width, Tilt, Tint);
	}
}

/** Line icons on a 24 x 24 grid: "x,y x,y;x,y ..." */
class SIcon : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIcon) {}
		SLATE_ARGUMENT(FString, Lines)
		SLATE_ATTRIBUTE(FLinearColor, Color)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Color = Args._Color;
		SetCanTick(false);
		TArray<FString> Parts, Points;
		Args._Lines.ParseIntoArray(Parts, TEXT(";"));
		for (const FString& P : Parts)
		{
			TArray<FVector2D>& L = Lines.AddDefaulted_GetRef();
			P.ParseIntoArray(Points, TEXT(" "));
			for (const FString& Q : Points)
			{
				FString X, Y;
				if (Q.Split(TEXT(","), &X, &Y)) L.Add(FVector2D(FCString::Atof(*X), FCString::Atof(*Y)));
			}
		}
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(26, 26); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 L, const FWidgetStyle& Style, bool) const override
	{
		const double K = G.GetLocalSize().Y / 24;
		for (const TArray<FVector2D>& Ln : Lines)
		{
			TArray<FVector2D> P;
			for (const FVector2D& Q : Ln) P.Add(Q * K);
			FSlateDrawElement::MakeLines(Out, L, G.ToPaintGeometry(), P, ESlateDrawEffect::None, Color.Get(FLinearColor::White) * Style.GetColorAndOpacityTint(), true, 2.f);
		}
		return L + 1;
	}
private:
	TArray<TArray<FVector2D>> Lines;
	TAttribute<FLinearColor> Color;
};

namespace
{
	TMap<FString, TWeakPtr<SWidget>> Buttons;   // by label, for the tests

	const FButtonStyle& Bare()
	{
		static FButtonStyle S;
		static bool bMade = false;
		if (!bMade)
		{
			bMade = true;
			const FSlateRoundedBoxBrush None(Clear, 1.f);
			S.SetNormal(None).SetHovered(None).SetPressed(None).SetNormalPadding(0).SetPressedPadding(FMargin(0, 1, 0, -1));
		}
		return S;
	}
	/** Picks a brush by whether the button is on, hovered or idle. */
	TAttribute<const FSlateBrush*> Look(TSharedRef<SButton> B, TFunction<bool()> On, const FSlateBrush* Yes, const FSlateBrush* Over, const FSlateBrush* No)
	{
		return TAttribute<const FSlateBrush*>::CreateLambda([K = TWeakPtr<SButton>(B), On, Yes, Over, No] { const TSharedPtr<SButton> P = K.Pin(); return On() ? Yes : P && P->IsHovered() ? Over : No; });
	}
}

bool ClickHudButton(const FString& Name)
{
	const TWeakPtr<SWidget>* Found = Buttons.Find(Name);
	const TSharedPtr<SWidget> B = Found ? Found->Pin() : nullptr;
	if (!B) return false;
	const TSharedPtr<SWindow> Win = FSlateApplication::Get().FindWidgetWindow(B.ToSharedRef());
	if (!Win) return false;
	// Newly shown widgets need a layout pass before they can be hit.
	Win->SlatePrepass(FSlateApplication::Get().GetApplicationScale());
	const FGeometry G = B->GetTickSpaceGeometry();
	const FVector2D At = G.GetAbsolutePositionAtCoordinates(FVector2D(0.5, 0.5));
	TArray<FWidgetAndPointer> Hits = Win->GetHittestGrid().GetBubblePath(At, 0, false);
	if (!Hits.ContainsByPredicate([&](const FWidgetAndPointer& H) { return H.Widget == B; })) return false;
	const FWidgetPath Path(Hits);
	const FPointerEvent Ev(0, At, At, { EKeys::LeftMouseButton }, EKeys::LeftMouseButton, 0, FModifierKeysState());
	FSlateApplication::Get().RoutePointerDownEvent(Path, Ev);
	FSlateApplication::Get().RoutePointerUpEvent(Path, Ev);
	return true;
}

/** Full-screen paint layer: trail names in the world, plus the trail map. */
class SSnowOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SSnowOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, ASnowGameState* InMode)
	{
		Mode = InMode;
		SetVisibility(EVisibility::HitTestInvisible);
		SetCanTick(false);
		const FSnowField& F = Mode->Terrain->Field;
		// Shaded relief of the playable area, tinted by altitude.
		TArray<FColor> Px;
		Px.SetNumUninitialized(N * N);
		for (int32 J = 0; J < N; ++J)
			for (int32 I = 0; I < N; ++I)
			{
				const FVector2D P = ToWorld(FVector2D(I + 0.5, J + 0.5) / N);
				const float H = F.CoarseHeight(P.X, P.Y), DX = F.CoarseHeight(P.X + 10, P.Y) - H, DY = F.CoarseHeight(P.X, P.Y + 10) - H;
				const float Lit = FVector(-DX, -DY, 10).GetSafeNormal() | FVector(-0.5, 0.45, 0.74);
				const float Slope = F.SlopeAt(P.X, P.Y);
				FLinearColor C = FMath::Lerp(FLinearColor(0.30f, 0.42f, 0.60f), FLinearColor(0.93f, 0.96f, 1.f), FMath::Clamp(Lit * 1.25f - 0.15f, 0.f, 1.f));
				if (Slope > 0.95f) C = FMath::Lerp(C, FLinearColor(0.22f, 0.23f, 0.29f), 0.6f);
				if (FMath::Fmod(H + 1000.f, 100.f) < 3.f + Slope * 8) C *= 0.82f;
				Px[J * N + I] = C.ToFColor(true);
			}
		UTexture2D* Tex = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
		void* D = Tex->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(D, Px.GetData(), Px.Num() * sizeof(FColor));
		Tex->GetPlatformData()->Mips[0].BulkData.Unlock();
		Tex->SRGB = true;
		Tex->UpdateResource();
		Map.Reset(Tex);
		MapBrush.SetResourceObject(Tex);
		MapBrush.ImageSize = FVector2D(N, N);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 L, const FWidgetStyle&, bool) const override
	{
		if (!Alive(Mode) || Mode->Groomer->bMenu) return L;
		const FVector2D Size = G.GetLocalSize();
		const AGroomer& Cat = *Mode->Groomer;
		APlayerController* PC = Mode->GetWorld()->GetFirstPlayerController();
		auto Label = [&](const FVector2D& At, const FString& S, int32 Pt, FLinearColor C, int32 Layer)
		{
			const FVector2D Off(S.Len() * Pt * 0.36, 0);
			for (const FVector2D& Sh : { FVector2D(1.5, 1.5), FVector2D(-1, 1), FVector2D(1, -1), FVector2D(-1, -1) })
				FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2D(600, 40), FSlateLayoutTransform(At - Off + Sh)), S, Font(Pt), ESlateDrawEffect::None, FLinearColor(0, 0, 0, 0.75f));
			FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(600, 40), FSlateLayoutTransform(At - Off)), S, Font(Pt), ESlateDrawEffect::None, C);
		};

		if (!Cat.bMap && PC)
		{
			const float Px = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(PC));
			auto Project = [&](const FVector& P, FVector2D& S) { if (!PC->ProjectWorldLocationToScreen(P * 100, S, true)) return false; S /= Px; return true; };
			FVector At;
			FVector2D S;
			if (Cat.Hover.Kind != AGroomer::EPick::None && !(Cat.Hover == Cat.Selected) && Cat.PickAnchor(Cat.Hover, At) && Project(At, S))
				Label(S - FVector2D(0, 44), Cat.PickName(Cat.Hover) + (Cat.Tool == AGroomer::ETool::Remove ? TEXT("  -  click to remove") : TEXT("")), 13, FLinearColor(1, 0.85f, 0.35f), L + 1);
			// The trail or stake line being laid out, up to the cursor.
			auto Trace = [&](const TArray<FVector>& W, FLinearColor C)
			{
				TArray<FVector2D> Q;
				auto Flush = [&] { if (Q.Num() > 1) FSlateDrawElement::MakeLines(Out, L + 1, G.ToPaintGeometry(), Q, ESlateDrawEffect::None, C, true, 3.5f); Q.Reset(); };
				for (const FVector& P : W) if (Project(P, S)) Q.Add(S); else Flush();
				Flush();
			};
			TArray<FVector> Path;
			auto Up = [&](const FVector2D& P) { return FVector(P, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + 0.25); };
			auto Edges = [&](const TArray<FVector2D>& P2, float Wide, FLinearColor C)
			{
				TArray<FVector2D> Side[2];
				ATrailNetwork::Sides(P2, Wide / 2, Side[0], Side[1]);
				for (const TArray<FVector2D>& E : Side)
				{
					TArray<FVector> W;
					for (const FVector2D& Q : E) W.Add(Up(Q));
					Trace(W, C);
				}
			};
			// A rink is planned below the powder that will be packed down, so its outline is drawn on top.
			auto Outline = [&](const FRink& R, FLinearColor C)
			{
				const TArray<FVector2D> E = R.Edge();
				TArray<FVector> W;
				for (int32 I = 0; I + 1 < E.Num(); ++I)
				{
					const int32 N = FMath::Max(1, FMath::RoundToInt32(FVector2D::Distance(E[I], E[I + 1]) / 2));
					for (int32 K = 0; K < N; ++K) { const FVector2D P = FMath::Lerp(E[I], E[I + 1], K / double(N)); W.Add(Up(R.ToWorld(P.X, P.Y))); }
				}
				const FVector First = W[0];
				W.Add(First);
				Trace(W, C);
			};
			if (Mode->Rink->bPlanning) Outline(Mode->Rink->Preview, Mode->Rink->bBlocked ? FLinearColor(1, 0.12f, 0.08f) : FLinearColor(0.1f, 0.65f, 1));
			for (const FRink& R : Mode->Rink->Rinks) if (R.Flood <= 0 && FVector2D::Distance(R.Pos, Cat.Eye()) < 250) Outline(R, FLinearColor(1, 0.45f, 0.05f));
			if (const FLift& Lf = Mode->Lifts->Preview; Mode->Lifts->bPlanning && Mode->Lifts->bStarted)
			{
				const FLinearColor C = Mode->Lifts->Why.IsEmpty() ? FLinearColor(0.1f, 0.65f, 1) : FLinearColor(1, 0.12f, 0.08f);
				if (Lf.Posts.Num() < 2) Trace({ Up(Lf.Bottom), Up(Lf.Top) }, C);
				else for (const float Side : { -1.f, 1.f })
				{
					TArray<FVector> W;
					for (int32 I = 0; I + 1 < Lf.Posts.Num(); ++I) for (int32 K = 0; K < 6; ++K) W.Add(Lf.RopeAt(FMath::Lerp(Lf.Posts[I].At, Lf.Posts[I + 1].At, K / 6.f), Side));
					W.Add(Lf.RopeAt(Lf.Length, Side));
					Trace(W, C);
				}
				for (const FLift::FPost& P : Lf.Posts)
				{
					const FVector Mast = P.Foot + FVector(0, 0, P.Height);
					Trace({ P.Foot, Mast }, C);
					Trace({ Lf.RopeAt(P.At, -1), Lf.RopeAt(P.At, 1) }, C);
				}
			}
			// From the air every finished run is drawn on the hill, in the colour of its grade.
			if (Cat.bFly || Cat.Editing())
				for (const FTrail& Tr : Mode->Trails->Trails)
				{
					const bool bMine = Cat.Editing() && &Tr == &Mode->Trails->Trails[Cat.EditIndex];
					if (!Tr.bOpen || !(Cat.bFly || bMine)) continue;
					TArray<FVector> Run;
					for (int32 I = 0; I < Tr.Path.Num(); I += 2) Run.Add(Up(Tr.Path[I]));
					Run.Add(Up(Tr.Path.Last()));
					const FLinearColor C = bMine ? FLinearColor(1, 0.45f, 0.05f) : Tr.Grade == EGrade::Black ? FLinearColor(0.03f, 0.03f, 0.05f) : ATrailNetwork::Color(Tr.Grade);
					Edges(Tr.Path, Tr.Plan, C);
					Trace(Run, C.CopyWithNewOpacity(0.35f));
				}
			if (const FTrail* Tr = Mode->Trails->Active())
			{
				TArray<FVector2D> Run = Tr->Path;
				if (Cat.bDrawingTrail && Cat.bToolAimed && FVector2D::Distance(Tr->Clicks.Last(), FVector2D(Cat.ToolAt)) > 2)
				{
					// Already bent the way it will be if clicked here.
					TArray<FVector2D> Clicks = Tr->Clicks;
					Clicks.Add(FVector2D(Cat.ToolAt));
					Run = ATrailNetwork::Round(Clicks, Tr->Plan);
				}
				for (int32 I = FMath::Max(0, Run.Num() - 220); I < Run.Num(); ++I) Path.Add(Up(Run[I]));
			}
			else if (Cat.Tool == AGroomer::ETool::Stake && Mode->Park->bLineOpen && Mode->Park->Lines.Num()) Path.Add(Mode->Park->Lines.Last().Stakes.Last() + FVector(0, 0, 0.1));
			if (Path.Num() && Cat.bToolAimed && Cat.Tool == AGroomer::ETool::Stake) Path.Add(Up(FVector2D(Cat.ToolAt)));
			Trace(Path, FLinearColor(1, 0.45f, 0.05f));
			if (Mode->Trails->Active() && Path.Num() > 1)
			{
				TArray<FVector2D> Flat;
				for (const FVector& Q : Path) Flat.Add(FVector2D(Q));
				Edges(Flat, Mode->Trails->Active()->Plan, FLinearColor(1, 0.45f, 0.05f));
			}
			if (Cat.Editing())
			{
				const TArray<FVector2D>& C = Mode->Trails->Trails[Cat.EditIndex].Clicks;
				for (int32 I = 0; I < C.Num(); ++I)
				{
					if (!Project(Up(C[I]), S)) continue;
					const bool bHot = I == Cat.HotPoint;
					for (const double Sz : { bHot ? 24.0 : 18.0, bHot ? 18.0 : 12.0 })
						FSlateDrawElement::MakeBox(Out, L + 2 + (Sz < (bHot ? 20 : 15)), G.ToPaintGeometry(FVector2D(Sz, Sz), FSlateLayoutTransform(S - FVector2D(Sz, Sz) / 2)), &White, ESlateDrawEffect::None,
							Sz > (bHot ? 20 : 15) ? FLinearColor(0.02f, 0.02f, 0.03f) : bHot ? FLinearColor(1, 0.85f, 0.2f) : FLinearColor::White);
				}
			}
			if (Cat.bToolAimed && Cat.Tool != AGroomer::ETool::None && Cat.Tool != AGroomer::ETool::Remove && Cat.Tool != AGroomer::ETool::Reshape)
			{
				TArray<FVector> Ring;
				for (int32 I = 0; I <= 20; ++I) Ring.Add(Up(FVector2D(Cat.ToolAt) + FVector2D(FMath::Cos(I * PI / 10), FMath::Sin(I * PI / 10)) * (Cat.Tool == AGroomer::ETool::Pile ? 4.0 : Cat.Tool == AGroomer::ETool::Trail ? (Mode->Trails->Active() ? Mode->Trails->Active()->Plan : Mode->Trails->NextWidth) / 2.0 : Cat.bFly ? FMath::Max(1.2, Cat.FlyHeight * 0.03) : 1.2)));
				Trace(Ring, FLinearColor(0.15f, 0.75f, 1));
			}
		}
		if (!Cat.bMap && PC)
		{
			const float Scale = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(PC));
			for (const FTrail& Tr : Mode->Trails->Trails)
			{
				if (!Tr.bOpen) continue;
				for (const FVector2D& P : { Tr.Path[0], Tr.Path.Last() })
				{
					const float D = FVector2D::Distance(P, Cat.Eye());
					FVector2D S;
					if (D < 25 || D > 700 || !PC->ProjectWorldLocationToScreen(FVector(P, Mode->Terrain->Field.SurfaceAt(P.X, P.Y) + 4.5) * 100, S, true)) continue;
					S /= Scale;
					FLinearColor C = ATrailNetwork::Color(Tr.Grade);
					if (Tr.Grade == EGrade::Black) C = FLinearColor(0.75f, 0.77f, 0.82f);
					Label(S, Tr.Name, 14, C, L + 1);
					Label(S + FVector2D(0, 19), FString::Printf(TEXT("%.0f m"), D), 12, FLinearColor::White, L + 1);
				}
			}
		}
		if (!Cat.bMap && PC)
		{
			const float Scale = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(PC));
			for (const FGradeLine& Ln : Mode->Park->Lines)
				for (const FVector& St : Ln.Stakes)
				{
					FVector2D S;
					if (FVector2D::Distance(FVector2D(St), Cat.Eye()) > 70 || !PC->ProjectWorldLocationToScreen((St + FVector(0, 0, 2.1)) * 100, S, true)) continue;
					// What a surveyor would write on it.
					const int32 Cm = FMath::RoundToInt((St.Z - Mode->Terrain->Field.SurfaceAt(St.X, St.Y)) * 100);
					Label(S / Scale, FMath::Abs(Cm) < 8 ? FString(TEXT("ON GRADE")) : FString::Printf(TEXT("%s %d cm"), Cm > 0 ? TEXT("FILL") : TEXT("CUT"), FMath::Abs(Cm)), 11,
						FMath::Abs(Cm) < 8 ? FLinearColor(0.25f, 0.9f, 0.35f) : Cm > 0 ? FLinearColor(0.35f, 0.68f, 1) : FLinearColor(1, 0.35f, 0.25f), L + 1);
				}
		}
		if (!Cat.bMap && PC && Mode->Networked())
		{
			const float Scale = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(PC));
			for (TActorIterator<AGroomer> It(Mode->GetWorld()); It; ++It)
			{
				FVector2D S;
				if (*It == &Cat || !It->Ready() || !PC->ProjectWorldLocationToScreen((It->Here3() + FVector(0, 0, It->bRiding ? 2.5 : 4.2)) * 100, S, true)) continue;
				const double D = FVector2D::Distance(It->Here(), Cat.Eye());
				Label(S / Scale, D < 60 ? It->PlayerName() : FString::Printf(TEXT("%s  %.0f m"), *It->PlayerName(), D), 12, FLinearColor(0.35f, 0.85f, 1), L + 1);
			}
		}
		if (!Cat.bMap) return L + 3;

		const double M = FMath::Min(Size.X, Size.Y) * 0.86;
		const FVector2D Org = (Size - FVector2D(M, M)) * 0.5;
		auto On = [&](const FVector2D& W) { const FVector2D U = ToMap(W); return Org + FVector2D(U.X, U.Y) * M; };
		FSlateDrawElement::MakeBox(Out, L + 4, G.ToPaintGeometry(FVector2D(M + 24, M + 24), FSlateLayoutTransform(Org - FVector2D(12, 12))), &BezelBrush, ESlateDrawEffect::None, Bezel);
		FSlateDrawElement::MakeBox(Out, L + 5, G.ToPaintGeometry(FVector2D(M, M), FSlateLayoutTransform(Org)), &MapBrush);
		auto Line = [&](const TArray<FVector2D>& P, FLinearColor C, float W, int32 Layer) { if (P.Num() > 1) FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), P, ESlateDrawEffect::None, C, true, W); };
		for (const FLift& Lf : Mode->Lifts->Lifts)
		{
			const FVector2D A = On(Lf.Bottom), B = On(Lf.Top);
			Line({ A, B }, Ink, 2.5f, L + 6);
			for (const FVector2D& P : { A, B }) Line({ P - FVector2D(3, 0), P + FVector2D(3, 0) }, Ink, 6, L + 6);
			Label((A + B) / 2, FString(Lf.Spec().Name).ToUpper(), 8, Lf.bOn ? FLinearColor::White : FLinearColor(1, 0.55f, 0.1f), L + 9);
		}
		for (const FTrail& Tr : Mode->Trails->Trails)
		{
			TArray<FVector2D> P;
			for (int32 I = 0; I < Tr.Path.Num(); I += 3) P.Add(On(Tr.Path[I]));
			P.Add(On(Tr.Path.Last()));
			Line(P, FLinearColor::White, 7, L + 7);
			Line(P, Tr.bOpen ? ATrailNetwork::Color(Tr.Grade) : FLinearColor(1, 0.35f, 0), 4, L + 8);
			Label(P[P.Num() / 2] + FVector2D(0, 6), Tr.Name, 10, FLinearColor::White, L + 9);
		}
		for (const FSlopeLamp& Lp : Mode->Gear->Lamps)
		{
			const FVector2D P = On(FVector2D(Lp.Pos));
			Line({ P - FVector2D(2.5, 0), P + FVector2D(2.5, 0) }, Lp.bLit ? FLinearColor(1, 0.8f, 0.2f) : Ink, 5, L + 9);
		}
		if (Cat.bRiding) Label(On(Cat.Pos), TEXT("GROOMER"), 8, FLinearColor(1, 0.85f, 0.3f), L + 9);
		if (Cat.MySled->bOut && Cat.Vehicle() != AGroomer::EVehicle::Snowmobile) Label(On(Cat.MySled->Pos), TEXT("SLED"), 8, FLinearColor(1, 0.85f, 0.3f), L + 9);
		for (const FSnowCannon& Cn : Mode->Gear->Cannons) Label(On(Cn.Pos), TEXT("CANNON"), 8, Cn.bOn ? FLinearColor(0.3f, 0.8f, 1) : FLinearColor::White, L + 9);
		for (const FGradeLine& Ln : Mode->Park->Lines)
		{
			TArray<FVector2D> P;
			for (const FVector& C : Ln.Curve) P.Add(On(FVector2D(C)));
			Line(P, FLinearColor(1, 0.2f, 0.6f), 2.5f, L + 8);
		}
		for (const FSnowDesign& D : Mode->Park->Designs) Label(On(D.Origin), D.Name(), 9, FLinearColor(1, 0.55f, 0.1f), L + 9);
		for (TActorIterator<AGroomer> It(Mode->GetWorld()); It; ++It)
		{
			if (*It == &Cat || !It->Ready()) continue;
			const FVector2D P = On(It->Here());
			Line({ P - FVector2D(5, 0), P + FVector2D(5, 0) }, Ink, 13, L + 10);
			Line({ P - FVector2D(3.5, 0), P + FVector2D(3.5, 0) }, FLinearColor(0.1f, 0.65f, 1), 8, L + 11);
			Label(P + FVector2D(0, 7), It->PlayerName(), 9, FLinearColor(0.35f, 0.85f, 1), L + 11);
		}
		for (const FRink& R : Mode->Rink->Rinks) Label(On(R.Pos), TEXT("RINK"), 8, R.Frozen() ? FLinearColor(0.3f, 0.8f, 1) : FLinearColor(1, 0.55f, 0.1f), L + 9);
		const FVector2D C = On(Cat.Here());
		const double A = FMath::DegreesToRadians(-Cat.HereYaw());
		const FVector2D F(FMath::Cos(A), FMath::Sin(A)), R(-F.Y, F.X);
		const TArray<FVector2D> Arrow = { C + F * 13, C - F * 8 + R * 8, C - F * 4, C - F * 8 - R * 8, C + F * 13 };
		Line(Arrow, Ink, 6, L + 11);
		Line(Arrow, FLinearColor(1, 0.45f, 0.02f), 3, L + 12);
		Label(On(Snow::BaseStation) + FVector2D(0, 14), TEXT("BASE"), 10, FLinearColor::White, L + 9);
		return L + 13;
	}

private:
	static constexpr int32 N = 768;
	TWeakObjectPtr<ASnowGameState> Mode;
	TStrongObjectPtr<UTexture2D> Map;
	FSlateBrush MapBrush;
	// The map is drawn with +Y (the summit) up.
	static FVector2D ToMap(const FVector2D& W) { return FVector2D(W.X / Snow::PlayHalf * 0.5 + 0.5, 0.5 - W.Y / Snow::PlayHalf * 0.5); }
	static FVector2D ToWorld(const FVector2D& U) { return FVector2D(U.X - 0.5, 0.5 - U.Y) * 2 * Snow::PlayHalf; }
};

/** The torn banner behind the game's name. */
class SBanner : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SBanner) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) { SetCanTick(false); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(620, 170); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 L, const FWidgetStyle&, bool) const override
	{
		// Strips with uneven ends read as torn paper.
		FRandomStream R(8);
		const FVector2D S = G.GetLocalSize();
		constexpr int32 N = 24;
		for (int32 I = 0; I < N; ++I)
		{
			const double Y = 12 + (S.Y - 24) * I / N, A = 10 + R.FRandRange(0, 12) + 10 * FMath::Abs(I - 9) / 9.0, B = S.X - 14 - R.FRandRange(0, 14) - (N - I) * 0.7;
			FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2D(B - A, (S.Y - 24) / N + 2.5), FSlateLayoutTransform(FVector2D(A, Y))), &White, ESlateDrawEffect::None, FLinearColor(0.90f, 0.93f, 0.97f));
		}
		const FString Name = TEXT("SNOW GROOM");
		const FSlateFontInfo F = Font(58, true, -20);
		for (int32 K = 7; K > 0; --K)
			FSlateDrawElement::MakeText(Out, L + 1, G.ToPaintGeometry(FVector2D(600, 120), FSlateLayoutTransform(FVector2D(48 + K * 0.6, 36 + K))), Name, F, ESlateDrawEffect::None, Ink);
		FSlateDrawElement::MakeText(Out, L + 2, G.ToPaintGeometry(FVector2D(600, 120), FSlateLayoutTransform(FVector2D(48, 36))), Name, F, ESlateDrawEffect::None, FLinearColor(0.80f, 0.15f, 0.03f));
		return L + 3;
	}
};

using FMakeButton = TFunction<TSharedRef<SWidget>(FText_, const TCHAR*, TFunction<void(AGroomer&, ASnowGameState&)>, TFunction<bool(const AGroomer&, ASnowGameState&)>)>;

static TSharedRef<SWidget> MakeTitle(ASnowGameState* Mode, FMakeButton Button)
{
	TWeakObjectPtr<ASnowGameState> W = Mode;
	auto Never = [](const AGroomer&, ASnowGameState&) { return false; };
	TArray<ASnowGameState::FSite> Sites = Mode->Sites();
	if (!Sites.ContainsByPredicate([&](const ASnowGameState::FSite& S) { return S.Name == Mode->Site; })) Sites.Insert({ Mode->Site, TEXT("new"), FDateTime::UtcNow() }, 0);
	TSharedRef<FString> Chosen = MakeShared<FString>(Mode->Site);

	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (int32 I = 0; I < 14; ++I)
	{
		const bool bHas = I < Sites.Num();
		TSharedRef<SWidget> Entry = SNullWidget::NullWidget;
		if (bHas)
		{
			const ASnowGameState::FSite S = Sites[I];
			auto Pen = TAttribute<FSlateColor>::CreateLambda([Chosen, S] { return FSlateColor(*Chosen == S.Name ? Accent : Ink); });
			Entry = SNew(SButton).ButtonStyle(&Bare()).ClickMethod(EButtonClickMethod::MouseDown).IsFocusable(false).ContentPadding(0).OnClicked_Lambda([Chosen, S] { *Chosen = S.Name; return FReply::Handled(); })
				[SNew(SBorder).BorderImage(TAttribute<const FSlateBrush*>::CreateLambda([Chosen, S]() -> const FSlateBrush* { static const FSlateRoundedBoxBrush Ring(Clear, 13.f, Accent, 2.f), None(Clear, 13.f); return *Chosen == S.Name ? &Ring : &None; })).Padding(FMargin(12, 3))
					[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(T(S.Name)).TransformPolicy(ETextTransformPolicy::ToUpper).Font(Font(13, true, 40)).ColorAndOpacity(Pen)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Typed(T(S.Saved), 10, Faint)]]];
			Buttons.Add(FString::Printf(TEXT("Site%d"), I), Entry);
		}
		List->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(30)[SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1).VAlign(VAlign_Center)[Entry]
			+ SVerticalBox::Slot().AutoHeight()[Rule(1, FLinearColor(0.2f, 0.17f, 0.12f, 0.35f))]]];
	}

	TSharedRef<SWidget> Ticket = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText_::CreateLambda([Chosen] { return T(TEXT("JOB TICKET - ") + Chosen->ToUpper()); })).Font(Font(14, true, 40)).ColorAndOpacity(Ink)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 10)[Rule()]
		+ SVerticalBox::Slot().AutoHeight()[Typed(T(TEXT("Snow to push, runs to groom, jumps to build.")), 10)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 2)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.4f).Padding(0, 0, 8, 0)[Button(T(TEXT("Start grooming")), TEXT("Play"), [Chosen](AGroomer& G, ASnowGameState& M)
				{
					if (*Chosen == M.Site) G.bMenu = false;
					else M.OpenSite(*Chosen);
				}, [](const AGroomer&, ASnowGameState&) { return true; })]
			+ SHorizontalBox::Slot().FillWidth(1)[Button(T(TEXT("New mountain")), TEXT("NewSite"), [](AGroomer&, ASnowGameState& M) { M.NewSite(); }, Never)]];

	TSharedRef<SEditableTextBox> Where = SNew(SEditableTextBox).Text(T(ASnowGameState::LastHost())).HintText(T(TEXT("192.168.1.20"))).Font(FCoreStyle::GetDefaultFontStyle("Mono", 11))
		.OnTextCommitted_Lambda([W](const FText& Text, ETextCommit::Type How) { if (How == ETextCommit::OnEnter && Alive(W)) W->Join(Text.ToString()); });
	TSharedRef<SWidget> Friends = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(T(TEXT("RIDE ALONG"))).Font(Font(12, true, 40)).ColorAndOpacity(Ink)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)[Rule()]
		+ SVerticalBox::Slot().AutoHeight()[Typed(T(TEXT("The address on your friend's pause menu:")), 9)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.7f).Padding(0, 0, 8, 0)[Where]
			+ SHorizontalBox::Slot().FillWidth(1)[Button(T(TEXT("Join")), TEXT("Join"), [Where](AGroomer&, ASnowGameState& M) { M.Join(Where->GetText().ToString()); }, Never)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[SNew(SBox).Visibility(TAttribute<EVisibility>::CreateLambda([] { return ASnowGameState::Notice.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; }))
			[SNew(STextBlock).Text(FText_::CreateLambda([] { return T(ASnowGameState::Notice); })).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Mono", 9)).ColorAndOpacity(Accent)]];

	return SNew(SOverlay).Visibility(TAttribute<EVisibility>::CreateLambda([W] { return Alive(W) && W->Groomer->bMenu ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; }))
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(36, 26)[SNew(SBox).RenderTransformPivot(FVector2D(0.5, 0.5)).RenderTransform(FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(-3.f))))[SNew(SBanner)]]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0, 46, 70, 0)[SNew(SOverlay)
			+ SOverlay::Slot()[Bezelled(T(TEXT("MOUNTAINS")), List, 440, 0.8f)]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, -18, 0, 0)[SNew(SBox).WidthOverride(120).HeightOverride(34)[SNew(SBorder).BorderImage(&White).BorderBackgroundColor(FLinearColor(0.16f, 0.16f, 0.17f)).Padding(FMargin(12, 12, 12, 16))[Rule(4, FLinearColor(0.05f, 0.05f, 0.055f))]]]]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 250, 60)[Paper(Ticket, 500, -1.1f, Manila)]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(210, 0, 0, 30)[Paper(Friends, 380, 0.8f)]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(36, 0, 0, 30)[Paper(Button(T(TEXT("Quit")), TEXT("TitleQuit"), [](AGroomer&, ASnowGameState& M) { UKismetSystemLibrary::QuitGame(&M, M.GetWorld()->GetFirstPlayerController(), EQuitPreference::Quit, false); }, Never), 130, 1.2f)];
}

TSharedRef<SWidget> MakeSnowHud(ASnowGameState* Mode)
{
	using ETool = AGroomer::ETool;
	using EPick = AGroomer::EPick;
	using EAct = AGroomer::EAct;
	using FTest = TFunction<bool(const AGroomer&, ASnowGameState&)>;
	using FDo = TFunction<void(AGroomer&, ASnowGameState&)>;
	TWeakObjectPtr<ASnowGameState> W = Mode;
	Buttons.Reset();

	// Every readout is a live binding, guarded because Slate can outlive the world by a frame.
	auto Bind = [W](TFunction<FString(const AGroomer&, ASnowGameState&)> Fn)
	{
		return FText_::CreateLambda([W, Fn] { return Alive(W) ? T(Fn(*W->Groomer, *W)) : FText::GetEmpty(); });
	};
	auto When = [W](FTest Fn, EVisibility Shown)
	{
		return TAttribute<EVisibility>::CreateLambda([W, Fn, Shown] { return Alive(W) && !W->Groomer->bMenu && Fn(*W->Groomer, *W) ? Shown : EVisibility::Collapsed; });
	};
	auto Show = [When](FTest Fn) { return When(Fn, EVisibility::HitTestInvisible); };        // information only
	auto ShowUi = [When](FTest Fn) { return When(Fn, EVisibility::SelfHitTestInvisible); };  // has things to click
	auto Click = [W](FDo Fn)
	{
		return FOnClicked::CreateLambda([W, Fn]
		{
			if (Alive(W)) Fn(*W->Groomer, *W);
			FSlateApplication::Get().SetAllUserFocusToGameViewport();   // keep the driving keys live
			return FReply::Handled();
		});
	};
	auto Never = [](const AGroomer&, ASnowGameState&) { return false; };

	// A slot in a tool strip: icon over a name; the one in hand pops up as a white card. Number 0 means no shortcut digit.
	auto Slot = [=](int32 Number, const TCHAR* Name, const TCHAR* Lines, const TCHAR* Tip, FDo Do, FTest On) -> TSharedRef<SWidget>
	{
		auto IsOn = [W, On] { return Alive(W) && On(*W->Groomer, *W); };
		auto Pick = [IsOn](FLinearColor Yes, FLinearColor No) { return TAttribute<FSlateColor>::CreateLambda([=] { return FSlateColor(IsOn() ? Yes : No); }); };
		TSharedRef<SButton> B = SNew(SButton).ButtonStyle(&Bare()).ClickMethod(EButtonClickMethod::MouseDown).IsFocusable(false).ContentPadding(0).HAlign(HAlign_Fill).VAlign(VAlign_Fill).ToolTipText(T(Tip)).OnClicked(Click(Do));
		B->SetContent(SNew(SBorder).BorderImage(Look(B, IsOn, &SlotOn, &SlotHover, &SlotOff)).Padding(0)[SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0, 0, 0, 7)[SNew(SBox).WidthOverride(27).HeightOverride(27)[SNew(SIcon).Lines(Lines).Color(TAttribute<FLinearColor>::CreateLambda([IsOn] { return IsOn() ? Ink : FLinearColor(0.88f, 0.89f, 0.92f); }))]]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 3)[SNew(STextBlock).Text(T(Name)).Font(Font(7)).ColorAndOpacity(Pick(Ink, FLinearColor(0.55f, 0.56f, 0.60f)))]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(4, 2)[SNew(STextBlock).Text(T(Number ? FString::FromInt(Number % 10) : FString())).Font(Font(7)).ColorAndOpacity(Pick(Faint, FLinearColor(0.42f, 0.43f, 0.47f)))]]);
		Buttons.Add(Name, B);
		return SNew(SBox).WidthOverride(60).HeightOverride(56).Padding(FMargin(1, 0))[B];
	};
	// A stamped box button for paper: outlined, solid ink when on.
	auto Small = [=](FText_ Label, const TCHAR* Name, FDo Do, FTest On) -> TSharedRef<SWidget>
	{
		auto IsOn = [W, On] { return Alive(W) && On(*W->Groomer, *W); };
		TSharedRef<SButton> B = SNew(SButton).ButtonStyle(&Bare()).ClickMethod(EButtonClickMethod::MouseDown).IsFocusable(false).ContentPadding(0).HAlign(HAlign_Fill).VAlign(VAlign_Fill).OnClicked(Click(Do));
		B->SetContent(SNew(SBorder).BorderImage(Look(B, IsOn, &BoxOn, &BoxHover, &BoxOff)).Padding(FMargin(8, 4)).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[SNew(STextBlock).Text(Label).Font(Font(9, true, 40)).TransformPolicy(ETextTransformPolicy::ToUpper).ColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([IsOn] { return FSlateColor(IsOn() ? Screen : Ink); }))]);
		Buttons.Add(Name, B);
		return B;
	};
	auto Line = [](TArray<TSharedRef<SWidget>> Items)
	{
		TSharedRef<SHorizontalBox> H = SNew(SHorizontalBox);
		for (const TSharedRef<SWidget>& I : Items) H->AddSlot().FillWidth(1).Padding(2, 0)[I];
		return H;
	};
	auto Bar = [](TArray<TSharedRef<SWidget>> Items)
	{
		TSharedRef<SHorizontalBox> H = SNew(SHorizontalBox);
		for (const TSharedRef<SWidget>& I : Items) H->AddSlot().AutoWidth()[I];
		return SNew(SBorder).BorderImage(&BezelBrush).Padding(FMargin(5))[H];
	};
	// Machine readouts: driven from the keyboard or controller, so the panel only shows, with the right key beside each line.
	auto Cap = [=](const TCHAR* Keys, const TCHAR* Pad)
	{
		return SNew(SBorder).BorderImage(&BoxOff).Padding(FMargin(5, 1))[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(Faint)
			.Text(Bind([K = FString(Keys), P = FString(Pad)](const AGroomer& G, ASnowGameState&) { return G.bPad ? P : K; }))];
	};
	auto Gauge = [W](TFunction<float(const AGroomer&)> At)
	{
		auto Part = [W, At](bool bLeft) { return TAttribute<float>::CreateLambda([W, At, bLeft] { const float P = Alive(W) ? FMath::Clamp(At(*W->Groomer), 0.f, 1.f) : 0.5f; return FMath::Max(0.0001f, bLeft ? P : 1 - P); }); };
		return SNew(SBox).HeightOverride(12)[SNew(SOverlay)
			+ SOverlay::Slot().VAlign(VAlign_Center)[Rule(2, Faint)]
			+ SOverlay::Slot()[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(Part(true))
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(5)[SNew(SBorder).BorderImage(&BarFill)]]
				+ SHorizontalBox::Slot().FillWidth(Part(false))]];
	};
	auto Read = [=](const TCHAR* Tag, TSharedRef<SWidget> Middle, FText_ Value, TSharedRef<SWidget> Hint)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(50)[Txt(T(Tag), 10)]]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4, 0)[Middle]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(74).HAlign(HAlign_Right)[Txt(Value, 11)]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(72).HAlign(HAlign_Right)[Hint]];
	};
	auto Step = [=](int32 N) { return SNew(SBorder).BorderImage(TAttribute<const FSlateBrush*>::CreateLambda([W, N]() -> const FSlateBrush* { return Alive(W) && W->Groomer->Range >= N ? &BoxOn : &BoxOff; }))[SNew(SBox).HeightOverride(8)]; };
	auto Side = [](int32 D) { return D ? FString::Printf(TEXT("%d° %s"), FMath::Abs(D), D > 0 ? TEXT("right") : TEXT("left")) : FString(TEXT("level")); };

	TSharedRef<SWidget> Cat = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Read(TEXT("SPEED"), Line({ Step(1), Step(2), Step(3) }), Bind([](const AGroomer& G, ASnowGameState&) { return G.bSlipping ? FString(TEXT("SLIPPING")) : FString::Printf(TEXT("%.1f m/s"), FMath::Abs(G.Speed)); }), Cap(TEXT("Z"), TEXT("PAD UP/DN")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("BLADE"), Gauge([](const AGroomer& G) { return (G.BladeLift + 0.35f) / 1.45f; }), Bind([](const AGroomer& G, ASnowGameState&) { return G.bGuided ? FString(TEXT("GUIDED")) : FString::Printf(TEXT("%+.0f cm"), G.BladeLift * 100); }), Cap(TEXT("R  V"), TEXT("RB  LB")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("ANGLE"), Gauge([](const AGroomer& G) { return G.BladeAngle / AGroomer::MaxAngle * 0.5f + 0.5f; }), Bind([Side](const AGroomer& G, ASnowGameState&) { const int32 D = FMath::RoundToInt(G.BladeAngle); return D ? Side(D) : FString(TEXT("straight")); }), Cap(TEXT("Q  E"), TEXT("PAD L/R")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("TILT"), Gauge([](const AGroomer& G) { return -G.BladeTilt / AGroomer::MaxTilt * 0.5f + 0.5f; }), Bind([Side](const AGroomer& G, ASnowGameState&) { return Side(FMath::RoundToInt(FMath::RadiansToDegrees(FMath::Atan(-G.BladeTilt)))); }), Cap(TEXT("SHIFT Q E"), TEXT("B + L/R")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("LEVEL"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("X"), TEXT("X")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("TILLER"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return FString(G.bTiller ? TEXT("DOWN") : TEXT("up")); }), Cap(TEXT("T"), TEXT("A")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[Read(TEXT("LOAD"),
			SNew(SBox).HeightOverride(9)[SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SBorder).BorderImage(&BarBack)]
				+ SOverlay::Slot()[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([W] { return Alive(W) ? FMath::Clamp(W->Groomer->Load / AGroomer::BladeCapacity, 0.f, 1.f) : 0.f; }))[SNew(SBorder).BorderImage(&BarFill)]
					+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([W] { return Alive(W) ? 1 - FMath::Clamp(W->Groomer->Load / AGroomer::BladeCapacity, 0.f, 1.f) : 1.f; }))]],
			Bind([](const AGroomer& G, ASnowGameState&) { return FString::Printf(TEXT("%.1f m³"), G.Load); }), SNullWidget::NullWidget)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)[Txt(Bind([](const AGroomer& G, ASnowGameState& M) {
			return FString::Printf(TEXT("%.0f m   %+.0f°   %s%s"), G.Height(), G.PitchDeg, G.Powder > 0.6f ? TEXT("powder") : G.Powder > 0.2f ? TEXT("soft snow") : TEXT("packed snow"), G.bWinch ? *FString::Printf(TEXT("   winch %.0f m"), G.WinchLength) : TEXT("")); }), 9, Faint)];

	TSharedRef<SWidget> RidePanel = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Txt(Bind([](const AGroomer& G, ASnowGameState&) { return FString::Printf(TEXT("%.0f"), G.Ride().Speed() * 3.6f); }), 28)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(6, 0, 0, 5)[Txt(T(TEXT("km/h")), 12)]
			+ SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right).VAlign(VAlign_Center)[Txt(Bind([](const AGroomer& G, ASnowGameState& M) { return FString((G.bSkiing && G.MySkis->Fallen()) || (G.bSkating && G.MySkates->Fallen()) ? TEXT("WIPEOUT") : G.Ride().bAir ? TEXT("AIRBORNE") : TEXT("")); }), 12, Accent)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return !G.bWalking && !G.bSkating; }))[Txt(Bind([](const AGroomer& G, ASnowGameState&) { return FString::Printf(TEXT("last jump %.0f m   best %.0f m"), G.Ride().JumpTime > 0.45f ? G.Ride().JumpLength : 0.f, G.Ride().BestJump); }), 11)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bSkiing || G.bWalking || G.bSkating; }))[Read(TEXT("JUMP"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("SPACE"), TEXT("A")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return !G.bWalking && !G.bSkating; }))[Read(TEXT("ROPE"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return G.RopeHint(); }), Cap(TEXT("G"), TEXT("X")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bSkiing && G.bRope; }))[Read(TEXT("HORSE"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return FString::Printf(TEXT("%.0f km/h"), G.TowPace * 3.6f); }), Cap(TEXT("W  S"), TEXT("RT  LT")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bWalking; }))[Read(TEXT("RUN"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("SHIFT"), TEXT("X")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bWalking && G.Within() != AGroomer::EVehicle::Foot; }))[Read(TEXT("GET IN"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return G.WithinName(); }), Cap(TEXT("F"), TEXT("Y")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bSkating || (G.CanLaceUp() && G.Within() == AGroomer::EVehicle::Foot); }))[Read(TEXT("SKATES"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return FString(G.bSkating ? TEXT("take off") : TEXT("put on")); }), Cap(TEXT("F"), TEXT("Y")))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.bSkiing; }))[Small(T(TEXT("Lift to top")), TEXT("Lift"), [](AGroomer& G, ASnowGameState&) { G.RideLift(); }, Never)]];

	TSharedRef<SWidget> FlyPanel = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Read(TEXT("HEIGHT"), SNullWidget::NullWidget, Bind([](const AGroomer& G, ASnowGameState&) { return FString::Printf(TEXT("%.0f m"), G.FlyHeight); }), Cap(TEXT("E  Q"), TEXT("RT  LT")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("FLY"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("W A S D"), TEXT("STICK")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("FASTER"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("SHIFT"), TEXT("LB")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)[Read(TEXT("LAND"), SNullWidget::NullWidget, T(TEXT("")), Cap(TEXT("B"), TEXT("B KEY")))];

	// ---- Trail information
	auto Focus = [Mode](const AGroomer& G) -> const FTrail*
	{
		if (G.Editing()) return &Mode->Trails->Trails[G.EditIndex];
		if (const FTrail* A = Mode->Trails->Active()) return A;
		const int32 I = Mode->Trails->Nearest(G.Eye(), 60);
		return I == INDEX_NONE ? nullptr : &Mode->Trails->Trails[I];
	};
	TSharedRef<SWidget> Trail = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Txt(Bind([Focus](const AGroomer& G, ASnowGameState&) { const FTrail* F = Focus(G); return F ? F->Name : FString(); }), 16)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)[SNew(STextBlock).Font(Font(11))
			.ColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([W, Focus] { const FTrail* F = Alive(W) ? Focus(*W->Groomer) : nullptr; return FSlateColor(F ? ATrailNetwork::Color(F->Grade) : Ink); }))
			.Text(Bind([Focus](const AGroomer& G, ASnowGameState&) { const FTrail* F = Focus(G); return F ? FString::Printf(TEXT("%s   max %.0f°"), ATrailNetwork::GradeName(F->Grade), F->Steepest) : FString(); }))]
		+ SVerticalBox::Slot().AutoHeight()[Txt(Bind([Focus](const AGroomer& G, ASnowGameState&) { const FTrail* F = Focus(G); return F ? FString::Printf(TEXT("%.0f m long   %.0f m drop\n%.0f m wide   %.0f%% groomed"), F->Length, F->Drop, F->Plan, F->Coverage * 100) : FString(); }), 11)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[Line({
			Small(T(TEXT("Narrower")), TEXT("Narrower"), [](AGroomer& G, ASnowGameState&) { G.WidenTrail(-4); }, Never),
			Small(T(TEXT("Wider")), TEXT("Wider"), [](AGroomer& G, ASnowGameState&) { G.WidenTrail(4); }, Never) })]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[SNew(SBox).Visibility(ShowUi([](const AGroomer&, ASnowGameState& M) { return !M.Trails->Active(); }))[Line({
			Small(Bind([](const AGroomer& G, ASnowGameState&) { return FString(G.Editing() ? TEXT("Done") : TEXT("Edit")); }), TEXT("EditTrail"), [](AGroomer& G, ASnowGameState&) { G.EditTrail(G.TrailHere()); }, [](const AGroomer& G, ASnowGameState&) { return G.Editing(); }),
			Small(T(TEXT("Undo")), TEXT("UndoEdit"), [](AGroomer& G, ASnowGameState&) { G.UndoEdit(); }, Never) })]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[SNew(SBox).Visibility(ShowUi([](const AGroomer&, ASnowGameState& M) { return !M.Trails->Active(); }))[Small(T(TEXT("Clear the trees")), TEXT("ClearTrees"), [](AGroomer& G, ASnowGameState&) { G.ClearTrail(G.TrailHere()); }, Never)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[Small(T(TEXT("Close trail")), TEXT("CloseTrail"), [](AGroomer& G, ASnowGameState& M) { G.bDrawingTrail = false; const int32 I = G.TrailHere(); if (I == INDEX_NONE) return; if (G.Editing()) G.SetTool(AGroomer::ETool::None); M.Trails->DeleteNearest(M.Trails->Trails[I].Path[0]); }, Never)];

	// ---- Options for the tool in hand
	auto ToolIs = [](ETool K) { return [K](const AGroomer& G, ASnowGameState&) { return G.Tool == K && !G.bMap; }; };
	auto Shape = [=](const TCHAR* Name, EFeature K) { return Small(T(Name), Name, [K](AGroomer&, ASnowGameState& M) { FSnowDesign& D = M.Park->Preview; if (D.Kind == K) D.bMirror = !D.bMirror; D.Kind = K; }, [K](const AGroomer&, ASnowGameState& M) { return M.Park->Preview.Kind == K; }); };
	auto Size = [=](const TCHAR* Name, int32 S) { return Small(T(Name), Name, [S](AGroomer&, ASnowGameState& M) { M.Park->Preview.Size = S; }, [S](const AGroomer&, ASnowGameState& M) { return M.Park->Preview.Size == S; }); };
	auto Wide = [=](const TCHAR* Name, float M) { return Small(T(Name), Name,
		[M](AGroomer&, ASnowGameState& G) { G.Trails->NextWidth = M; if (G.Trails->Active()) G.Trails->SetWidth(G.Trails->Trails.Num() - 1, M); },
		[M](const AGroomer&, ASnowGameState& G) { return FMath::IsNearlyEqual(G.Trails->NextWidth, M, 0.5f); }); };
	auto Sheet = [=](const TCHAR* Label, const TCHAR* Name, int32 S) { return Small(T(Label), Name, [S](AGroomer&, ASnowGameState& M) { M.Rink->Preview.Size = S; }, [S](const AGroomer&, ASnowGameState& M) { return M.Rink->Preview.Size == S; }); };
	auto Haul = [=](const TCHAR* Name, ELift K) { return Small(T(ASnowLift::Spec(K).Name), Name, [K](AGroomer&, ASnowGameState& M) { M.Lifts->Preview.Kind = K; }, [K](const AGroomer&, ASnowGameState& M) { return M.Lifts->Preview.Kind == K; }); };
	TSharedRef<SWidget> Options = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(ShowUi(ToolIs(ETool::Lift)))[SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Line({ Haul(TEXT("LiftDrag"), ELift::Drag), Haul(TEXT("LiftChair"), ELift::Chair), Haul(TEXT("LiftGondola"), ELift::Gondola) })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[Txt(Bind([](const AGroomer&, ASnowGameState& M)
			{
				const FLift& L = M.Lifts->Preview;
				if (!M.Lifts->bStarted) return FString::Printf(TEXT("up to %.0f m long   %.1f m/s"), L.Spec().Longest, L.Spec().Pace);
				if (!M.Lifts->Why.IsEmpty()) return M.Lifts->Why;
				return FString::Printf(TEXT("%.0f m long   %.0f m up   %d towers   %.0f min ride"), L.Length, L.Drop, FMath::Max(0, L.Posts.Num() - 2), FMath::Max(1.f, L.Minutes()));
			}), 11)]]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(ShowUi(ToolIs(ETool::Jump)))[SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Line({ Shape(TEXT("Kicker"), EFeature::Kicker), Shape(TEXT("Tabletop"), EFeature::Tabletop), Shape(TEXT("Roller"), EFeature::Roller), Shape(TEXT("Berm"), EFeature::Berm) })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)[Line({ Size(TEXT("S"), 0), Size(TEXT("M"), 1), Size(TEXT("L"), 2) })]
			+ SVerticalBox::Slot().AutoHeight()[Txt(Bind([](const AGroomer&, ASnowGameState& M) { const FSnowDesign& D = M.Park->Preview; return FString::Printf(TEXT("%.1f m high   %.0f m long   needs %.0f m³"), D.Height(), D.Length(), D.Missing); }), 11)]]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(ShowUi(ToolIs(ETool::Trail)))[Line({ Wide(TEXT("6 m"), 6), Wide(TEXT("12 m"), 12), Wide(TEXT("20 m"), 20), Wide(TEXT("30 m"), 30), Wide(TEXT("45 m"), 45) })]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(ShowUi(ToolIs(ETool::Rink)))[SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Line({ Sheet(TEXT("10 x 20 m"), TEXT("RinkS"), 0), Sheet(TEXT("15 x 30 m"), TEXT("RinkM"), 1), Sheet(TEXT("26 x 56 m"), TEXT("RinkL"), 2) })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[Txt(Bind([](const AGroomer&, ASnowGameState& M) { return FString::Printf(TEXT("%.0f m³ to push off   %.0f m³ to fill in"), M.Rink->Preview.Excess, M.Rink->Preview.Missing); }), 11)]]]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Txt(Bind([](const AGroomer& G, ASnowGameState& M)
		{
			switch (G.Tool)
			{
			case ETool::Jump: case ETool::Lamp: case ETool::Cannon: case ETool::Rink: return FString(TEXT("Click to place     Scroll to turn     Right-click when done"));
			case ETool::Stake: return FString(M.Park->bLineOpen ? TEXT("Click for the next stake     Right-click ends the line") : TEXT("Click where the graded line should start"));
			case ETool::Trail: return FString(G.bDrawingTrail ? TEXT("Click along the run     Scroll for width     Right-click opens the trail") : TEXT("Click where the trail should start     Scroll for width"));
			case ETool::Lift: return FString(M.Lifts->bStarted ? TEXT("Click for the other station     Right-click to start over") : TEXT("Click where one station goes     Right-click when done"));
			case ETool::Reshape: return FString(TEXT("Drag points     Click to add one     Right-click one to remove it"));
			case ETool::Pile: return FString(TEXT("Click where the snow should land     Right-click when done"));
			case ETool::Remove: return FString(TEXT("Click things to remove them     Right-click when done"));
			default: return FString();
			}
		}), 11)];

	// ---- Menu for the thing that was clicked
	auto Sel = [](EPick K) { return [K](const AGroomer& G, ASnowGameState&) { return G.Selected.Kind == K; }; };
	auto Act = [=](const TCHAR* Label, EAct A) { return Small(T(Label), *FString::Printf(TEXT("Act%d_%s"), (int32)A, Label), [A](AGroomer& G, ASnowGameState&) { G.DoPick(A); }, Never); };
	auto Pane = [=](EPick K, TArray<TSharedRef<SWidget>> Rows)
	{
		TSharedRef<SVerticalBox> V = SNew(SVerticalBox);
		for (const TSharedRef<SWidget>& R : Rows) V->AddSlot().AutoHeight().Padding(0, 2)[R];
		return SNew(SBox).Visibility(ShowUi(Sel(K)))[V];
	};
	TSharedRef<SWidget> Menu = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Cannon, {
			Txt(Bind([](const AGroomer& G, ASnowGameState& M) { return M.Gear->Cannons.IsValidIndex(G.Selected.Index) ? FString::Printf(TEXT("%.0f m³ made"), M.Gear->Cannons[G.Selected.Index].Made) : FString(); }), 10, Faint),
			Small(Bind([](const AGroomer& G, ASnowGameState& M) { return FString(M.Gear->Cannons.IsValidIndex(G.Selected.Index) && M.Gear->Cannons[G.Selected.Index].bOn ? TEXT("Turn off") : TEXT("Turn on")); }), TEXT("CannonToggle"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Toggle); }, Never),
			Line({ Act(TEXT("Turn left"), EAct::TurnLeft), Act(TEXT("Turn right"), EAct::TurnRight) }),
			Line({ Small(Bind([](const AGroomer& G, ASnowGameState& M) { return FString(M.Gear->Towed == G.Selected.Index ? TEXT("Unhitch") : TEXT("Hitch")); }), TEXT("Hitch"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Hitch); }, Never), Act(TEXT("Remove"), EAct::Remove) }) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Lamp, {
			Small(Bind([](const AGroomer&, ASnowGameState& M) { return FString(M.Gear->bLampsOn ? TEXT("All lamps off") : TEXT("All lamps on")); }), TEXT("LampToggle"), [](AGroomer& G, ASnowGameState&) { G.ToggleLamps(); }, Never),
			Line({ Act(TEXT("Turn left"), EAct::TurnLeft), Act(TEXT("Turn right"), EAct::TurnRight) }), Act(TEXT("Remove"), EAct::Remove) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Stake, {
			Line({ Act(TEXT("Raise 10 cm"), EAct::Raise), Act(TEXT("Lower 10 cm"), EAct::Lower) }), Act(TEXT("Steer along the line"), EAct::Follow), Act(TEXT("Remove"), EAct::Remove) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Design, {
			Txt(Bind([](const AGroomer& G, ASnowGameState& M) { if (!M.Park->Designs.IsValidIndex(G.Selected.Index)) return FString(); const FSnowDesign& D = M.Park->Designs[G.Selected.Index]; return FString::Printf(TEXT("%.0f%% built   %.0f m³ to go"), D.Built * 100, D.Missing); }), 11),
			Act(TEXT("Order 40 m³ of snow"), EAct::Snow), Act(TEXT("Remove outline"), EAct::Remove) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Rink, {
			Txt(Bind([](const AGroomer& G, ASnowGameState& M)
			{
				if (!M.Rink->Rinks.IsValidIndex(G.Selected.Index)) return FString();
				const FRink& R = M.Rink->Rinks[G.Selected.Index];
				return R.Frozen() ? FString::Printf(TEXT("%.0f%% clear ice"), R.Clear * 100) : R.Flood > 0 ? FString(TEXT("Freezing...")) : FString::Printf(TEXT("%.0f%% level   %.0f m³ to fill"), R.Level * 100, R.Missing);
			}), 11),
			SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState& M) { return M.Rink->Rinks.IsValidIndex(G.Selected.Index) && M.Rink->Rinks[G.Selected.Index].Frozen(); }))[Small(T(TEXT("Go skating")), TEXT("Skate"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Use); }, Never)],
			Small(Bind([](const AGroomer& G, ASnowGameState& M) { return FString(M.Rink->Rinks.IsValidIndex(G.Selected.Index) && M.Rink->Rinks[G.Selected.Index].Flood > 0 ? TEXT("Resurface the ice") : TEXT("Flood it")); }), TEXT("Flood"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Toggle); }, Never),
			SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState& M) { return M.Rink->Rinks.IsValidIndex(G.Selected.Index) && M.Rink->Rinks[G.Selected.Index].Flood <= 0; }))[Small(T(TEXT("Order 40 m³ of snow")), TEXT("RinkSnow"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Snow); }, Never)],
			Small(T(TEXT("Remove")), TEXT("RinkRemove"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Remove); }, Never) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Sled, { Act(TEXT("Ride"), EAct::Use) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Groomer, { Act(TEXT("Drive"), EAct::Use) })]
		+ SVerticalBox::Slot().AutoHeight()[Pane(EPick::Lift, {
			Txt(Bind([](const AGroomer& G, ASnowGameState& M)
			{
				if (!M.Lifts->Lifts.IsValidIndex(G.Selected.Index)) return FString();
				const FLift& L = M.Lifts->Lifts[G.Selected.Index];
				return FString::Printf(TEXT("%.0f m long   %.0f m up\n%d towers   %.0f min ride"), L.Length, L.Drop, L.Posts.Num() - 2, FMath::Max(1.f, L.Minutes()));
			}), 11),
			Act(TEXT("Ski from the top"), EAct::Use),
			Small(Bind([](const AGroomer& G, ASnowGameState& M) { return FString(M.Lifts->Lifts.IsValidIndex(G.Selected.Index) && M.Lifts->Lifts[G.Selected.Index].bOn ? TEXT("Stop") : TEXT("Start")); }), TEXT("LiftToggle"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Toggle); }, Never),
			Small(T(TEXT("Remove")), TEXT("LiftRemove"), [](AGroomer& G, ASnowGameState&) { G.DoPick(EAct::Remove); }, Never) })];
	auto MenuAt = TAttribute<FVector2D>::CreateLambda([W]
	{
		FVector At;
		FVector2D S(-2000, -2000);
		if (!Alive(W) || !W->Groomer->PickAnchor(W->Groomer->Selected, At)) return S;
		APlayerController* PC = W->GetWorld()->GetFirstPlayerController();
		if (!PC || !PC->ProjectWorldLocationToScreen(At * 100, S, true)) return FVector2D(-2000, -2000);
		int32 VX, VY;
		PC->GetViewportSize(VX, VY);
		const double K = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(PC));
		S /= K;
		return FVector2D(FMath::Clamp(S.X + 70, 10.0, FMath::Max(10.0, VX / K - 250)), FMath::Clamp(S.Y - 60, 80.0, FMath::Max(80.0, VY / K - 330)));
	});

	// ---- Tool bar
	auto Use = [](ETool K) { return [K](AGroomer& G, ASnowGameState&) { G.SetTool(K); }; };
	auto InHand = [](ETool K) { return [K](const AGroomer& G, ASnowGameState&) { return G.Tool == K; }; };
	TSharedRef<SWidget> Tools = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[Bar({
			Slot(0, TEXT("Groomer"), TEXT("5,16 19,16 21,18 19,20 5,20 3,18 5,16;7,16 7,12 11,12 11,7 17,7 18,12 18,16;2,11 1,15 3,18;11,12 18,12"), TEXT("Drive the groomer  (Enter)"), [](AGroomer& G, ASnowGameState&) { G.SwitchTo(AGroomer::EVehicle::Groomer); }, [](const AGroomer& G, ASnowGameState&) { return !G.bRiding; }),
			Slot(0, TEXT("Sled"), TEXT("2,20 7,20;9,19 20,19 22,16 20,14 9,15 9,19;2,15 6,12 11,12 14,13 21,13;6,12 9,8 10,9;5,20 6,15"), TEXT("Ride the snowmobile  (Enter)"), [](AGroomer& G, ASnowGameState&) { G.SwitchTo(AGroomer::EVehicle::Snowmobile); }, [](const AGroomer& G, ASnowGameState&) { return G.Vehicle() == AGroomer::EVehicle::Snowmobile; }),
			Slot(0, TEXT("Skis"), TEXT("3,21 18,15 21,15;12,3 14,3 15,5 14,7 12,7 11,5 12,3;13,7 10,12 14,14 12,17;12,9 17,11;17,11 13,19"), TEXT("Put your skis on  (Shift+Enter)"), [](AGroomer& G, ASnowGameState&) { G.SwitchTo(AGroomer::EVehicle::Skis); }, [](const AGroomer& G, ASnowGameState&) { return G.bRiding && G.bSkiing; }),
			Slot(0, TEXT("Skates"), TEXT("6,3 12,3 12,9 18,11 20,13 20,16 6,16 6,3;8,16 8,19;17,16 17,19;4,19 20,19 22,17;12,6 9,6;13,9 10,10"), TEXT("Go skating on the nearest rink"), [](AGroomer& G, ASnowGameState&) { if (!G.bSkating) G.GoSkating(); }, [](const AGroomer& G, ASnowGameState&) { return G.bSkating; }),
			Slot(0, TEXT("On foot"), TEXT("12,2 14,3 14,5 12,6 10,5 10,3 12,2;12,7 12,14;12,9 8,12;12,9 16,12;12,14 9,18 8,22;12,14 15,18 17,21"), TEXT("Get out and walk  (F)"), [](AGroomer& G, ASnowGameState&) { if (!G.bWalking) G.GetInOrOut(); }, [](const AGroomer& G, ASnowGameState&) { return G.bWalking; }),
			Slot(0, TEXT("Build"), TEXT("3,5 8,5;5,5 7,9;16,5 21,5;19,5 17,9;7,9 17,9 18,13 14,15 10,15 6,13 7,9;10,15 9,20;14,15 15,20;11,11 13,11"), TEXT("Fly around and build  (B)"), [](AGroomer& G, ASnowGameState&) { G.SetFly(!G.bFly); }, [](const AGroomer& G, ASnowGameState&) { return G.bFly; }) })]
		+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0)[Bar({
			Slot(1, TEXT("Hand"), TEXT("7,13 5,11 4,12 8,19 10,21 16,21 19,17 19,9 17,8 16,12;16,12 16,5 14,4 13,5 13,11;13,11 13,3 11,2 10,3 10,11;10,11 10,5 8,4 7,5 7,14"), TEXT("Click placed things to open their menu"), Use(ETool::None), InHand(ETool::None)),
			Slot(2, TEXT("Jump"), TEXT("2,20 9,19 14,16 17,10 17,20 2,20;18,8 20,6 22,7"), TEXT("Plan a jump, roller or berm"), Use(ETool::Jump), InHand(ETool::Jump)),
			Slot(3, TEXT("Stakes"), TEXT("5,21 5,9;12,19 12,7;19,17 19,5;3,9 7,9;10,7 14,7;17,5 21,5;5,13 12,11 19,9"), TEXT("Stake out an even grade for the blade to follow"), Use(ETool::Stake), InHand(ETool::Stake)),
			Slot(4, TEXT("Trail"), TEXT("8,21 6,16 15,12 12,7 15,3;14,21 12,17 20,13 17,8 19,3"), TEXT("Draw a new trail"), Use(ETool::Trail), InHand(ETool::Trail)),
			Slot(5, TEXT("Lamp"), TEXT("8,21 8,5 15,5;13,5 19,5 18,8 14,8 13,5;14,10 12,14;16,10 16,15;18,10 20,14;5,21 11,21"), TEXT("Place slope lamps"), Use(ETool::Lamp), InHand(ETool::Lamp)),
			Slot(6, TEXT("Cannon"), TEXT("4,15 7,9 14,11 12,18 4,15;8,17 8,21;4,21 13,21;16,10 18,9;17,13 20,13;19,6 21,5;21,10 22,10;20,17 21,18"), TEXT("Place a snow cannon"), Use(ETool::Cannon), InHand(ETool::Cannon)),
			Slot(7, TEXT("Snow"), TEXT("2,20 8,13 11,15 15,10 22,20 2,20;8,4 8,8;6,6 10,6;17,3 17,7;15,5 19,5"), TEXT("Order a pile of snow"), Use(ETool::Pile), InHand(ETool::Pile)),
			Slot(8, TEXT("Remove"), TEXT("5,7 19,7;9,7 9,4 15,4 15,7;6,7 7,21 17,21 18,7;10,11 10,17;14,11 14,17"), TEXT("Remove placed things"), Use(ETool::Remove), InHand(ETool::Remove)),
			Slot(9, TEXT("Rink"), TEXT("6,6 18,6 21,9 21,15 18,18 6,18 3,15 3,9 6,6;12,6 12,18;14,12 13,14 11,14 10,12 11,10 13,10 14,12"), TEXT("Plan an ice rink"), Use(ETool::Rink), InHand(ETool::Rink)),
			Slot(10, TEXT("Lifts"), TEXT("2,9 22,3;12,6 12,11;7,11 17,11 18,13 18,18 16,20 8,20 6,18 6,13 7,11;6,15 18,15;12,11 12,15"), TEXT("Build a drag lift, a chairlift or a gondola"), Use(ETool::Lift), InHand(ETool::Lift)) })];
	TSharedRef<SWidget> World = Bar({
		Slot(0, TEXT("All lamps"), TEXT("12,3 16,5 17,9 14,13 14,16 10,16 10,13 7,9 8,5 12,3;10,19 14,19;3,8 4,9;21,8 20,9;12,0 12,1"), TEXT("Switch every lamp, one after another"), [](AGroomer& G, ASnowGameState&) { G.ToggleLamps(); }, [](const AGroomer&, ASnowGameState& M) { return M.Gear->bLampsOn; }),
		Slot(0, TEXT("Cannons"), TEXT("12,3 12,21;4,7 20,17;20,7 4,17;12,6 9,4;12,6 15,4;12,18 9,20;12,18 15,20"), TEXT("Switch every snow cannon"), [](AGroomer& G, ASnowGameState&) { G.ToggleCannons(); }, [](const AGroomer&, ASnowGameState& M) { return M.Gear->Cannons.ContainsByPredicate([](const FSnowCannon& C) { return C.bOn; }); }),
		Slot(0, TEXT("Time"), TEXT("12,7 16,9 17,13 14,16 10,16 7,13 8,9 12,7;12,2 12,4;12,19 12,21;2,12 4,12;20,12 22,12;5,5 6,6;18,18 19,19;19,5 18,6;6,18 5,19"), TEXT("Day, golden hour, dusk, night"), [](AGroomer& G, ASnowGameState&) { G.NextTime(); }, Never),
		Slot(0, TEXT("Snowfall"), TEXT("6,13 4,10 6,7 10,7 12,4 16,5 18,8 21,10 19,13 6,13;8,16 8,18;12,18 12,20;16,16 16,18"), TEXT("Let it snow"), [](AGroomer& G, ASnowGameState&) { G.ToggleSnowfall(); }, [](const AGroomer&, ASnowGameState& M) { return M.Sky->bSnowing; }),
		Slot(0, TEXT("Heights"), TEXT("3,19 8,10 12,14 17,5 21,12;3,21 21,21;3,15 6,10 8,7;14,7 17,2 21,8"), TEXT("Height map between grade stakes: red is too high, blue too low, green on grade"), [](AGroomer&, ASnowGameState& M) { M.Park->bGradeMap = !M.Park->bGradeMap; M.Park->DrawGrade(); }, [](const AGroomer&, ASnowGameState& M) { return M.Park->bGradeMap; }),
		Slot(0, TEXT("Camera"), TEXT("3,8 7,8 9,5 15,5 17,8 21,8 21,19 3,19 3,8;12,10 15,12 15,15 12,17 9,15 9,12 12,10"), TEXT("Chase, cab or from above  (C)"), [](AGroomer& G, ASnowGameState&) { G.CamMode = (G.CamMode + 1) % 3; }, [](const AGroomer& G, ASnowGameState&) { return G.CamMode != 0; }),
		Slot(0, TEXT("Map"), TEXT("3,6 9,4 15,6 21,4 21,18 15,20 9,18 3,20 3,6;9,4 9,18;15,6 15,20"), TEXT("Trail map  (M)"), [](AGroomer& G, ASnowGameState&) { G.bMap = !G.bMap; }, [](const AGroomer& G, ASnowGameState&) { return G.bMap; }),
		Slot(0, TEXT("Help"), TEXT("8,8 9,5 12,4 15,5 16,8 15,10 12,12 12,15;12,18 12,19"), TEXT("Show or hide the basics  (Tab)"), [](AGroomer& G, ASnowGameState&) { G.bHelp = !G.bHelp; }, [](const AGroomer& G, ASnowGameState&) { return G.bHelp; }),
		Slot(0, TEXT("Menu"), TEXT("4,7 20,7;4,12 20,12;4,17 20,17"), TEXT("Pause, save and quit  (Esc)"), [](AGroomer& G, ASnowGameState&) { G.bPaused = true; }, Never) });

	// ---- What is under way, ticked off by measuring the snow
	auto Jobs = [](ASnowGameState& M)
	{
		TArray<TPair<bool, FString>> J;
		for (const FSnowDesign& D : M.Park->Designs) J.Add({ D.Built > 0.95f, D.Built > 0.95f ? D.Name() : FString::Printf(TEXT("%s, %.0f m³ to go"), *D.Name(), D.Missing) });
		for (const FRink& R : M.Rink->Rinks)
			J.Add({ R.Frozen() && R.Clear > 0.8f, R.Frozen() ? (R.Clear > 0.8f ? R.Name() : FString::Printf(TEXT("Clear the rink, %.0f%%"), R.Clear * 100)) : R.Flood > 0 ? FString(TEXT("Rink freezing")) : R.Level >= FRink::Enough ? FString(TEXT("Rink level - click to flood")) : FString::Printf(TEXT("Level the rink, %.0f%%"), R.Level * 100) });
		for (const FGradeLine& L : M.Park->Lines) if (L.Stakes.Num() > 1) J.Add({ L.OnGrade > 0.95f, FString::Printf(TEXT("Grade between stakes, %.0f%%"), L.OnGrade * 100) });
		for (const FTrail& Tr : M.Trails->Trails) if (Tr.bOpen) J.Add({ Tr.Coverage > 0.9f, FString::Printf(TEXT("Groom %s, %.0f%%"), *Tr.Name, Tr.Coverage * 100) });
		return J;
	};
	TSharedRef<SVerticalBox> JobList = SNew(SVerticalBox);
	for (int32 I = 0; I < 6; ++I)
		JobList->AddSlot().AutoHeight().Padding(0, 1)[SNew(SBox).Visibility(Show([Jobs, I](const AGroomer&, ASnowGameState& M) { return Jobs(M).Num() > I; }))[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)[SNew(SBox).WidthOverride(11).HeightOverride(11)[SNew(SBorder).BorderImage(TAttribute<const FSlateBrush*>::CreateLambda([W, Jobs, I]() -> const FSlateBrush* { if (!W.IsValid()) return &BoxOff; const auto J = Jobs(*W); return J.IsValidIndex(I) && J[I].Key ? &BoxOn : &BoxOff; }))]]
			+ SHorizontalBox::Slot().FillWidth(1)[Typed(Bind([Jobs, I](const AGroomer&, ASnowGameState& M) { const auto J = Jobs(M); return J.IsValidIndex(I) ? J[I].Value : FString(); }), 9)]]];

	const TCHAR* KeyHelp = TEXT("DRIVE\nW A S D      drive\nEnter        groomer / snowmobile\nShift Enter  skis\nF on ice     skates\nF            get out and walk, get in\nB            fly around and build\nZ  T  X      speed, tiller, level\nR V  Q E     blade up/down, angle\nG  H  L      hitch, winch, lights\nC            camera\n\nBUILD WITH THE MOUSE\n0-9 / click  pick a tool\nClick        place, or open the menu\n             of something placed\nScroll       turn it, or zoom\nRight-click  done\nRight-drag   look around");
	const TCHAR* PadHelp = TEXT("DRIVE\nTriggers     forward, reverse\nLeft stick   steer\nRight stick  look around\nY            change machine\nHold Y       get out and walk\nRB LB        blade up / down\nPad left/right  angle  (B: tilt)\nPad up/down  speed\nX  A         level blade, tiller\nA            jump, on skis\nL3 R3        lights, camera\nBack Start   map, menu\n\nBUILD WITH THE MOUSE\nPick a tool below, click to place");

	return SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()[SNew(SSnowOverlay, Mode)]
		+ SOverlay::Slot()[SNew(SCanvas).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.Selected.Kind != EPick::None && !G.bMap && !G.bPaused; }))
			+ SCanvas::Slot().Position(MenuAt).Size(FVector2D(240, 320)).VAlign(VAlign_Top)[SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
				+ SVerticalBox::Slot().AutoHeight()[Bezelled(Bind([](const AGroomer& G, ASnowGameState&) { return G.PickName(G.Selected).ToUpper(); }), Menu, 250, 0.7f, Manila)]]]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(14)[SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.bFly; }))[Bezelled(T(TEXT("BUILD MODE")), FlyPanel, 290, -0.6f)]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return !G.bRiding && !G.bFly; }))[Bezelled(T(TEXT("GROOMER")), Cat, 370, -0.5f)]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.bRiding && !G.bFly; }))[Bezelled(Bind([](const AGroomer& G, ASnowGameState&) { return FString(G.bWalking ? TEXT("ON FOOT") : G.bSkating ? TEXT("SKATES") : G.bSkiing ? TEXT("SKIS") : TEXT("SNOWMOBILE")); }), RidePanel, 290, -0.6f)]]]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(14)[SNew(SBox).Visibility(ShowUi([Focus](const AGroomer& G, ASnowGameState&) { return Focus(G) != nullptr; }))
			[Bezelled(Bind([](const AGroomer&, ASnowGameState& M) { return FString(M.Trails->Active() ? TEXT("NEW TRAIL") : TEXT("TRAIL")); }), Trail, 270, 0.8f, Pink)]]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(14)[SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 8)[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.Tool != ETool::None && !G.bMap; }))
				[Paper(Options, 500, -0.3f, Manila)]]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(SBox).Visibility(ShowUi([](const AGroomer&, ASnowGameState&) { return true; }))[Tools]]]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(14)[SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[SNew(SBox).Visibility(ShowUi([](const AGroomer&, ASnowGameState&) { return true; }))[World]]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 14, 0, 0)[SNew(SBox).Visibility(Show([Jobs](const AGroomer& G, ASnowGameState& M) { return !G.bMap && Jobs(M).Num() > 0; }))
				[Bezelled(T(TEXT("UNDER WAY")), JobList, 300, 0.7f, Manila)]]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 10, 0, 0)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.bHelp && !G.bMap; }))
				[Bezelled(T(TEXT("CONTROLS")), Typed(Bind([KeyHelp, PadHelp](const AGroomer& G, ASnowGameState&) { return FString(G.bPad ? PadHelp : KeyHelp); })), 360, 0.6f)]]]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 86)[SNew(SBox).Visibility(Show([](const AGroomer& G, ASnowGameState&) { return G.ToastAge < 3.5f; }))
			.RenderTransformPivot(FVector2D(0.5, 0.5)).RenderTransform(FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(-0.7f))))
			[SNew(SBorder).BorderImage(&White).BorderBackgroundColor(Manila).Padding(FMargin(18, 8))[Txt(Bind([](const AGroomer& G, ASnowGameState&) { return G.Toast; }), 13)]]]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(SBox).Visibility(ShowUi([](const AGroomer& G, ASnowGameState&) { return G.bPaused; }))
			[Bezelled(T(TEXT("PAUSED")), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[Small(T(TEXT("Resume")), TEXT("Resume"), [](AGroomer& G, ASnowGameState&) { G.bPaused = false; }, Never)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[Small(T(TEXT("Save")), TEXT("Save"), [](AGroomer& G, ASnowGameState& M) { G.Say(M.IsGuest() ? TEXT("The host's computer keeps this mountain") : M.Save() ? TEXT("Saved") : TEXT("Save failed")); }, Never)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[SNew(SBox).Visibility(ShowUi([](const AGroomer&, ASnowGameState& M) { return !M.Networked(); }))
					[Small(T(TEXT("Invite friends")), TEXT("Host"), [](AGroomer& G, ASnowGameState& M) { G.Say(M.Host() ? TEXT("Friends can join now") : TEXT("Could not open the mountain - is another game already hosting?")); }, Never)]]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)[SNew(SBox).Visibility(Show([](const AGroomer&, ASnowGameState& M) { return M.IsHosting(); }))
					[Typed(TAttribute<FText>::CreateLambda([W, Shown = FString()]() mutable { if (Shown.IsEmpty() && Alive(W) && W->IsHosting()) Shown = W->Address(); return Alive(W) ? T(FString::Printf(TEXT("Friends join at\n%s\nPlayers: %d of 4"), *Shown, W->Players())) : FText::GetEmpty(); }), 10)]]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[Small(T(TEXT("Tow groomer to base")), TEXT("To base"), [](AGroomer& G, ASnowGameState&) { G.bPaused = false; G.TowHome(); }, Never)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[Small(T(TEXT("Main menu")), TEXT("ToMenu"), [](AGroomer& G, ASnowGameState& M) { if (M.IsGuest()) { M.Leave(); return; } M.Save(); G.bPaused = false; G.SetTool(ETool::None); G.bMenu = true; }, Never)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)[Small(Bind([](const AGroomer&, ASnowGameState& M) { return FString(M.IsGuest() ? TEXT("Quit") : TEXT("Save and quit")); }), TEXT("Quit"), [](AGroomer& G, ASnowGameState& M) { UKismetSystemLibrary::QuitGame(&M, M.GetWorld()->GetFirstPlayerController(), EQuitPreference::Quit, false); }, Never)], 260, -1.f)]]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(SBox).Visibility(TAttribute<EVisibility>::CreateLambda([W] { return W.IsValid() && W->Fetching() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; }))
			[Paper(Typed(TAttribute<FText>::CreateLambda([W] { return W.IsValid() ? T(FString::Printf(TEXT("Fetching %s from your friend... %.0f%%"), *W->Site, W->FetchProgress() * 100)) : FText::GetEmpty(); }), 12), 440, -0.6f, Manila)]]
		+ SOverlay::Slot()[MakeTitle(Mode, Small)];
}
