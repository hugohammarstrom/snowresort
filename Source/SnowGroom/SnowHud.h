#pragma once
#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class ASnowGameState;
TSharedRef<SWidget> MakeSnowHud(ASnowGameState* Mode);
/** Test helper: presses a HUD button through Slate's real hit testing. False if it is hidden, covered or missing. */
bool ClickHudButton(const FString& Name);
