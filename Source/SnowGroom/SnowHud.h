#pragma once
#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class ASnowGameMode;
TSharedRef<SWidget> MakeSnowHud(ASnowGameMode* Mode);
/** Test helper: presses a HUD button through Slate's real hit testing. False if it is hidden, covered or missing. */
bool ClickHudButton(const FString& Name);
