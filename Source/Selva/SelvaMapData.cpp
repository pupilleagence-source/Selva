// Selva - données de la carte GPS.

#include "SelvaMapData.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Selva.h"
#include "SelvaMapSettings.h"
#include "SelvaUIDraw.h"

namespace
{
	TArray<FVector2D> ReadPoints(const TArray<TSharedPtr<FJsonValue>>& Values)
	{
		TArray<FVector2D> Out;
		Out.Reserve(Values.Num());
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			if (Value.IsValid() && Value->TryGetArray(Pair) && Pair->Num() >= 2)
			{
				Out.Add(FVector2D((*Pair)[0]->AsNumber(), (*Pair)[1]->AsNumber()));
			}
		}
		return Out;
	}

	bool PointInPolygon(const TArray<FVector2D>& Poly, const FVector2D& P)
	{
		bool bInside = false;
		for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
		{
			if (((Poly[i].Y > P.Y) != (Poly[j].Y > P.Y)) &&
				(P.X < (Poly[j].X - Poly[i].X) * (P.Y - Poly[i].Y) / (Poly[j].Y - Poly[i].Y) + Poly[i].X))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	/** Centre de gravité du polygone (aire), pour poser son nom. */
	FVector2D Centroid(const TArray<FVector2D>& P)
	{
		double A = 0.0, CX = 0.0, CY = 0.0;
		for (int32 i = 0, j = P.Num() - 1; i < P.Num(); j = i++)
		{
			const double Cross = P[j].X * P[i].Y - P[i].X * P[j].Y;
			A += Cross;
			CX += (P[j].X + P[i].X) * Cross;
			CY += (P[j].Y + P[i].Y) * Cross;
		}
		if (FMath::Abs(A) < 1e-6)
		{
			return P.Num() > 0 ? P[0] : FVector2D::ZeroVector;
		}
		return FVector2D(CX / (3.0 * A), CY / (3.0 * A));
	}

	void FinishPoly(FSelvaMapPoly& Poly, const TArray<FVector2D>& Raw)
	{
		Poly.Points = SelvaUI::CatmullRom(Raw, /*bClosed*/ true, 8);
		SelvaUI::Triangulate(Poly.Points, Poly.Triangles);
		Poly.Bounds = FBox2D(Poly.Points);
		Poly.LabelPos = Centroid(Poly.Points);
		if (!PointInPolygon(Poly.Points, Poly.LabelPos))
		{
			Poly.LabelPos = Poly.Bounds.GetCenter();
		}
	}

	FLinearColor ZoneColor(const FString& Name)
	{
		using namespace SelvaUI;
		if (Name.Contains(TEXT("Berge"))) { return Hex(TEXT("#b9ae7e")); }
		if (Name.Contains(TEXT("inond"))) { return Hex(TEXT("#46806c")); }
		if (Name.Contains(TEXT("Marais"))) { return Hex(TEXT("#36452f")); }
		if (Name.Contains(TEXT("Mine"))) { return Hex(TEXT("#a58547")); }
		if (Name.Contains(TEXT("Plantation"))) { return Hex(TEXT("#86a65c")); }
		if (Name.Contains(TEXT("militaire"))) { return Hex(TEXT("#6c5c4d")); }
		if (Name.Contains(TEXT("Lagune"))) { return Hex(TEXT("#3f9a98")); }
		if (Name.Contains(TEXT("Plage"))) { return Hex(TEXT("#d9c793")); }
		if (Name.Contains(TEXT("Oasis"))) { return Hex(TEXT("#5bab86")); }
		return Hex(TEXT("#6e8f58"));
	}

	/** Nom court et neutre d'un lieu : jamais les détails (codes, objets, durées) du fichier. */
	FString PlaceLabel(const FString& Code, const FString& FullName)
	{
		static const TMap<FString, FString> Short = {
			{ TEXT("1"), TEXT("Campement abandonné") },
			{ TEXT("2"), TEXT("Mission en ruine") },
			{ TEXT("3"), TEXT("Piste clandestine") },
			{ TEXT("4"), TEXT("Village sur pilotis") },
			{ TEXT("5"), TEXT("Cimetière de bateaux") },
			{ TEXT("6"), TEXT("Grande antenne") },
			{ TEXT("7"), TEXT("Barrage") },
			{ TEXT("8"), TEXT("Station Canopée") },
			{ TEXT("9"), TEXT("Maison de maître") },
			{ TEXT("10"), TEXT("Village des orpailleurs") },
			{ TEXT("11"), TEXT("Scierie") },
			{ TEXT("12"), TEXT("Le lavoir") },
			{ TEXT("13"), TEXT("Cascade") },
			{ TEXT("14"), TEXT("Barque échouée") },
			{ TEXT("15"), TEXT("Clairière du départ") },
		};
		if (const FString* Found = Short.Find(Code))
		{
			return *Found;
		}
		// Lieu ajouté plus tard au fichier : nom coupé avant le premier détail.
		FString Name = FullName;
		for (const TCHAR* Cut : { TEXT(":"), TEXT("("), TEXT(","), TEXT(" et ") })
		{
			const int32 Index = Name.Find(Cut);
			if (Index > 0)
			{
				Name.LeftInline(Index);
			}
		}
		return Name.TrimStartAndEnd();
	}
}

const FSelvaMapData& FSelvaMapData::Get()
{
	static FSelvaMapData Data;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Data.Load();
	}
	return Data;
}

FString FSelvaMapData::GetKindName(ESelvaPoiKind Kind)
{
	switch (Kind)
	{
	case ESelvaPoiKind::Cave: return TEXT("Grotte");
	case ESelvaPoiKind::Bunker: return TEXT("Bunker");
	case ESelvaPoiKind::Cache: return TEXT("Cache");
	default: return TEXT("Lieu");
	}
}

const FSelvaMapPoi* FSelvaMapData::FindPoi(FName Code) const
{
	return Pois.FindByPredicate([Code](const FSelvaMapPoi& Poi) { return Poi.Code == Code; });
}

bool FSelvaMapData::IsOnLand(const FVector2D& MapPos) const
{
	return Coast.Points.Num() > 2 && Coast.Bounds.IsInside(MapPos) && PointInPolygon(Coast.Points, MapPos);
}

FString FSelvaMapData::GetZoneAt(const FVector2D& MapPos) const
{
	if (Tepui.Points.Num() > 2 && Tepui.Bounds.IsInside(MapPos) && PointInPolygon(Tepui.Points, MapPos))
	{
		return TEXT("Tepui");
	}
	for (const FSelvaMapPoly& Zone : Zones)
	{
		if (Zone.Bounds.IsInside(MapPos) && PointInPolygon(Zone.Points, MapPos))
		{
			return Zone.Name;
		}
	}
	return FString();
}

void FSelvaMapData::Load()
{
	const FString Path = FPaths::ProjectContentDir() / USelvaMapSettings::Get()->DataFile;
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		Error = FString::Printf(TEXT("fichier introuvable : %s"), *Path);
		UE_LOG(LogSelva, Warning, TEXT("[Carte] %s"), *Error);
		return;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		Error = FString::Printf(TEXT("JSON illisible : %s"), *Path);
		UE_LOG(LogSelva, Warning, TEXT("[Carte] %s"), *Error);
		return;
	}

	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	if (Root->TryGetArrayField(TEXT("coast"), Array))
	{
		Coast.Name = TEXT("Côte");
		FinishPoly(Coast, ReadPoints(*Array));
		Bounds = Coast.Bounds;
	}
	if (Root->TryGetArrayField(TEXT("tepui"), Array))
	{
		Tepui.Name = TEXT("Tepui");
		Tepui.Color = SelvaUI::Hex(TEXT("#8c7556"));
		FinishPoly(Tepui, ReadPoints(*Array));
		const FVector2D Center = Tepui.LabelPos;
		for (const float Factor : { 0.93f, 0.86f, 0.78f, 0.62f })
		{
			TArray<FVector2D>& Ring = TepuiContours.AddDefaulted_GetRef();
			for (const FVector2D& P : Tepui.Points)
			{
				Ring.Add(Center + (P - Center) * Factor);
			}
		}
	}
	const TSharedPtr<FJsonObject>* ZonesObject = nullptr;
	if (Root->TryGetObjectField(TEXT("zones"), ZonesObject))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*ZonesObject)->Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if (Pair.Value.IsValid() && Pair.Value->TryGetArray(Points))
			{
				FSelvaMapPoly& Zone = Zones.AddDefaulted_GetRef();
				Zone.Name = Pair.Key;
				Zone.Color = ZoneColor(Pair.Key);
				FinishPoly(Zone, ReadPoints(*Points));
			}
		}
	}
	if (Root->TryGetArrayField(TEXT("lines"), Array))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Array)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !(*Object)->TryGetArrayField(TEXT("pts"), Points))
			{
				continue;
			}
			FSelvaMapLine& Line = Lines.AddDefaulted_GetRef();
			const FString Color = (*Object)->GetStringField(TEXT("color")).ToLower();
			Line.Color = SelvaUI::Hex(*Color);
			Line.Width = static_cast<float>((*Object)->GetNumberField(TEXT("w")));
			// Type d'après la couleur du fichier : bleu = rivière, crème = piste, voie ferrée = trait
			// sombre surmonté d'un trait clair (dessiné en traverses).
			if (Color == TEXT("#3f8fd0")) { Line.Kind = ESelvaMapLineKind::River; }
			else if (Color == TEXT("#f3e6b8")) { Line.Kind = ESelvaMapLineKind::Track; }
			else if (Color == TEXT("#2b2420") || Color == TEXT("#3b362f")) { Line.Kind = ESelvaMapLineKind::Rail; }
			else if (Color == TEXT("#e8e0d0") || Color == TEXT("#d8d2c2")) { Line.Kind = ESelvaMapLineKind::RailTies; }
			else if (Color == TEXT("#5c6f4a")) { Line.Kind = ESelvaMapLineKind::Stream; }
			const TArray<FVector2D> Raw = ReadPoints(*Points);
			const bool bSmooth = Line.Kind == ESelvaMapLineKind::River || Line.Kind == ESelvaMapLineKind::Stream || Line.Kind == ESelvaMapLineKind::Track;
			Line.Points = bSmooth && Raw.Num() >= 3 ? SelvaUI::CatmullRom(Raw, false, 8) : Raw;
		}
	}
	if (Root->TryGetArrayField(TEXT("pois"), Array))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Array)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !(*Object)->TryGetArrayField(TEXT("pos"), Pos) || Pos->Num() < 2)
			{
				continue;
			}
			FSelvaMapPoi& Poi = Pois.AddDefaulted_GetRef();
			const FString Code = (*Object)->GetStringField(TEXT("code"));
			const FString Kind = (*Object)->GetStringField(TEXT("kind"));
			Poi.Code = FName(*Code);
			Poi.Pos = FVector2D((*Pos)[0]->AsNumber(), (*Pos)[1]->AsNumber());
			Poi.Kind = Kind == TEXT("cave") ? ESelvaPoiKind::Cave : Kind == TEXT("bunker") ? ESelvaPoiKind::Bunker
				: Kind == TEXT("outil") ? ESelvaPoiKind::Cache : ESelvaPoiKind::Place;
			Poi.Label = Poi.Kind == ESelvaPoiKind::Place ? PlaceLabel(Code, (*Object)->GetStringField(TEXT("name"))) : GetKindName(Poi.Kind);
		}
	}
	bLoaded = Coast.Points.Num() > 2;
	UE_LOG(LogSelva, Log, TEXT("[Carte] %s : côte %d points (%d triangles), %d zones, %d lignes, %d lieux"), *Path,
		Coast.Points.Num(), Coast.Triangles.Num() / 3, Zones.Num(), Lines.Num(), Pois.Num());
}
