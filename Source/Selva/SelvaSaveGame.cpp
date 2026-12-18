// Selva - données d'une partie sauvegardée.

#include "SelvaSaveGame.h"

FString FSelvaSaveSlotInfo::Describe() const
{
	const int32 Hours = FMath::FloorToInt(TimeOfDay) % 24;
	const int32 Minutes = FMath::FloorToInt(FMath::Frac(TimeOfDay) * 60.f);
	const int32 PlayMinutes = FMath::FloorToInt(PlayTimeSeconds / 60.0);
	return FString::Printf(TEXT("%s%s · Jour %d · %02d:%02d · %d joueur%s · %s · joué %dh%02d · %s"),
		*SlotName, bAutosave ? TEXT(" (auto)") : TEXT(""), Day, Hours, Minutes, PlayerCount, PlayerCount > 1 ? TEXT("s") : TEXT(""),
		*SavedAt.ToString(TEXT("%d/%m %H:%M")), PlayMinutes / 60, PlayMinutes % 60, *FPaths::GetBaseFilename(MapPath));
}

FSelvaSaveSlotInfo USelvaSaveGame::MakeInfo() const
{
	FSelvaSaveSlotInfo Info;
	Info.SlotName = SlotName;
	Info.bAutosave = SlotName.EndsWith(TEXT("_auto"));
	Info.SavedAt = SavedAt;
	Info.MapPath = MapPath;
	Info.Day = Day;
	Info.TimeOfDay = TimeOfDay;
	Info.PlayerCount = Players.Num();
	Info.PlayTimeSeconds = PlayTimeSeconds;
	return Info;
}
