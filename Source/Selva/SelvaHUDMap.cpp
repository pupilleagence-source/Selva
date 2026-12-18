// Selva - carte GPS (M) : carte vectorielle de l'île, joueurs, lieux découverts, marqueurs partagés.
//
// Repère : données en mètres (origine = barque, +X est, +Y sud) ; à l'écran le nord est en haut, donc
// un mètre de +Y descend d'un pixel × zoom. MapZoom = pixels par mètre à 1080 p (× S ensuite).

#include "SelvaHUD.h"

#include "Engine/Canvas.h"
#include "GameFramework/PlayerState.h"
#include "SelvaCharacter.h"
#include "SelvaGameState.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaMapData.h"
#include "SelvaMapSettings.h"
#include "SelvaPlayerState.h"
#include "SelvaUIDraw.h"

using namespace SelvaUI;

namespace
{
	const FLinearColor MInk = Hex(TEXT("#ede6d6"));
	const FLinearColor MMuted = Hex(TEXT("#a59d8a"));
	const FLinearColor MDim = Hex(TEXT("#6f6a5e"));
	const FLinearColor MAccent = Hex(TEXT("#d9a441"));
	const FLinearColor MSea = Hex(TEXT("#16303a"));
	const FLinearColor MSeaShallow = Hex(TEXT("#1f4450"));
	const FLinearColor MLand = Hex(TEXT("#3d5a33"));
	const FLinearColor MShore = Hex(TEXT("#c9b98a"));
	const FLinearColor MBody = Hex(TEXT("#191c15"));

	constexpr float MinZoom = 0.04f;
	constexpr float MaxZoom = 3.f;
	constexpr float DefaultZoom = 0.35f;

	FString MarkerName(ESelvaMarkerIcon Icon)
	{
		switch (Icon)
		{
		case ESelvaMarkerIcon::Camp: return TEXT("Camp");
		case ESelvaMarkerIcon::Danger: return TEXT("Danger");
		case ESelvaMarkerIcon::Loot: return TEXT("Butin");
		case ESelvaMarkerIcon::Water: return TEXT("Eau");
		default: return TEXT("Repère");
		}
	}

	/** Longueur « ronde » pour l'échelle (1, 2, 5 × 10^n mètres). */
	float NiceLength(float Meters)
	{
		const float P = FMath::Pow(10.f, FMath::FloorToFloat(FMath::LogX(10.f, FMath::Max(Meters, 1.f))));
		const float N = Meters / P;
		return (N >= 5.f ? 5.f : N >= 2.f ? 2.f : 1.f) * P;
	}
}

// ---------------------------------------------------------------------------------------
// Vue
// ---------------------------------------------------------------------------------------

void ASelvaHUD::ResetMapView()
{
	bMapViewSet = false;
}

void ASelvaHUD::SetMapView(const FVector2D& Center, float Zoom)
{
	MapCenter = Center;
	MapZoom = FMath::Clamp(Zoom, MinZoom, MaxZoom);
	bMapViewSet = true;
}

void ASelvaHUD::MapRecenter()
{
	const APlayerController* PC = GetOwningPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (Pawn)
	{
		MapCenter = USelvaMapSettings::GetCalibration(this).WorldToMap(Pawn->GetActorLocation());
	}
	else if (FSelvaMapData::Get().Bounds.bIsValid)
	{
		MapCenter = FSelvaMapData::Get().Bounds.GetCenter();
	}
	if (MapZoom <= 0.f)
	{
		MapZoom = DefaultZoom;
	}
	bMapViewSet = true;
}

void ASelvaHUD::MapZoomAt(const FVector2D& ScreenPoint, float Factor)
{
	FVector2D Anchor;
	const bool bInside = MapScreenToMeters(ScreenPoint, Anchor);
	const float NewZoom = FMath::Clamp(MapZoom * Factor, MinZoom, MaxZoom);
	if (!bInside || NewZoom <= 0.f)
	{
		MapZoom = NewZoom;
		return;
	}
	// Le point sous la souris reste sous la souris.
	MapZoom = NewZoom;
	MapCenter = Anchor - (ScreenPoint - MapViewCenterPx) / (MapZoom * S);
}

void ASelvaHUD::MapPanPixels(const FVector2D& DeltaPixels)
{
	if (MapZoom > 0.f)
	{
		MapCenter -= DeltaPixels / (MapZoom * S);
	}
}

bool ASelvaHUD::MapScreenToMeters(const FVector2D& Screen, FVector2D& OutMeters) const
{
	if (MapZoom <= 0.f)
	{
		return false;
	}
	OutMeters = MapCenter + (Screen - MapViewCenterPx) / (MapZoom * S);
	return !MapViewRect.bIsValid || MapViewRect.IsInside(Screen);
}

FVector2D ASelvaHUD::MapMetersToScreen(const FVector2D& Meters) const
{
	return MapViewCenterPx + (Meters - MapCenter) * (MapZoom * S);
}

int32 ASelvaHUD::FindMarkerNear(const FVector2D& Screen, float RadiusPx) const
{
	int32 Best = 0;
	float BestDist = FMath::Square(RadiusPx * S);
	for (const TPair<int32, FVector2D>& Drawn : DrawnMarkers)
	{
		const float D = FVector2D::DistSquared(Drawn.Value, Screen);
		if (D <= BestDist)
		{
			BestDist = D;
			Best = Drawn.Key;
		}
	}
	return Best;
}

// ---------------------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawMapLayers(const ASelvaCharacter* Character, const ASelvaPlayerState* PS, const FVector2D& ViewPos, const FVector2D& ViewSize, bool bInteractive)
{
	const FSelvaMapData& Data = FSelvaMapData::Get();
	const FSelvaMapCalibration Calib = USelvaMapSettings::GetCalibration(this);
	const ASelvaGameState* GS = ASelvaGameState::Get(this);
	const APlayerController* PC = GetOwningPlayerController();
	float MouseX = 0.f, MouseY = 0.f;
	const bool bMouse = bInteractive && PC && PC->GetMousePosition(MouseX, MouseY);
	const FVector2D Mouse(MouseX, MouseY);
	MapViewRect = FBox2D(ViewPos, ViewPos + ViewSize);
	MapViewCenterPx = ViewPos + ViewSize * 0.5f;
	const FVector2D MyPos = Character ? Calib.WorldToMap(Character->GetActorLocation()) : FVector2D::ZeroVector;
	const float Px = MapZoom * S; // pixels par mètre
	auto ToScreen = [&](const FVector2D& M) { return MapViewCenterPx + (M - MapCenter) * Px; };
	auto ToScreenArray = [&](const TArray<FVector2D>& In)
	{
		TArray<FVector2D> Out;
		Out.Reserve(In.Num());
		for (const FVector2D& P : In)
		{
			Out.Add(ToScreen(P));
		}
		return Out;
	};
	auto Visible = [&](const FBox2D& B)
	{
		if (!B.bIsValid) { return true; }
		const FBox2D SB(ToScreen(B.Min), ToScreen(B.Max));
		return SB.Intersect(MapViewRect);
	};

	// --- Fond de carte -------------------------------------------------------------------
	FillRect(Canvas, ViewPos, ViewSize, MSea);
	if (!Data.IsLoaded())
	{
		Text(Canvas, TEXT("Carte illisible"), MapViewCenterPx, Font(20.f * S, true), MInk, FVector2D(0.5f, 0.5f));
		Text(Canvas, Data.GetError(), MapViewCenterPx + FVector2D(0.f, 30.f * S), Font(11.f * S), MMuted, FVector2D(0.5f, 0.5f));
	}
	else
	{
		// Haut-fond : la côte épaissie, puis la terre.
		const TArray<FVector2D> CoastPx = ToScreenArray(Data.Coast.Points);
		Polyline(Canvas, CoastPx, FMath::Clamp(70.f * Px, 3.f * S, 40.f * S), MSeaShallow, true, false);
		Triangles(Canvas, CoastPx, Data.Coast.Triangles, MLand);
		for (const FSelvaMapPoly& Zone : Data.Zones)
		{
			if (Visible(Zone.Bounds))
			{
				Triangles(Canvas, ToScreenArray(Zone.Points), Zone.Triangles, WithAlpha(Zone.Color, 0.55f));
			}
		}
		// Tepui : plateau plus clair et courbes de niveau.
		if (Data.Tepui.Points.Num() > 2)
		{
			const TArray<FVector2D> TepuiPx = ToScreenArray(Data.Tepui.Points);
			Triangles(Canvas, TepuiPx, Data.Tepui.Triangles, WithAlpha(Data.Tepui.Color, 0.85f));
			for (const TArray<FVector2D>& Contour : Data.TepuiContours)
			{
				Polyline(Canvas, ToScreenArray(Contour), 1.f * S, Hex(TEXT("#2a2418"), 0.45f), true, false);
			}
			Polyline(Canvas, TepuiPx, 1.5f * S, Hex(TEXT("#2a2418"), 0.7f), true, false);
		}
		Polyline(Canvas, CoastPx, FMath::Max(1.5f * S, 6.f * Px), MShore, true, false);

		// Quadrillage tous les 500 m (ou 100 m de près), en coordonnées du GPS.
		const float Step = Px > 0.8f * S ? 100.f : 500.f;
		FVector2D TL, BR;
		MapScreenToMeters(ViewPos, TL);
		MapScreenToMeters(ViewPos + ViewSize, BR);
		const FLinearColor GridColor(1.f, 1.f, 1.f, 0.06f);
		for (float GX = FMath::CeilToFloat(TL.X / Step) * Step; GX <= BR.X; GX += Step)
		{
			FillRect(Canvas, FVector2D(ToScreen(FVector2D(GX, 0.f)).X, ViewPos.Y), FVector2D(1.f, ViewSize.Y), GridColor);
		}
		for (float GY = FMath::CeilToFloat(TL.Y / Step) * Step; GY <= BR.Y; GY += Step)
		{
			FillRect(Canvas, FVector2D(ViewPos.X, ToScreen(FVector2D(0.f, GY)).Y), FVector2D(ViewSize.X, 1.f), GridColor);
		}

		// Lignes : rivières, ruisseaux, pistes, voie ferrée.
		for (const FSelvaMapLine& Line : Data.Lines)
		{
			const TArray<FVector2D> Pts = ToScreenArray(Line.Points);
			switch (Line.Kind)
			{
			case ESelvaMapLineKind::River:
				Polyline(Canvas, Pts, FMath::Max(2.f * S, Line.Width * Px), Hex(TEXT("#4f97cf")));
				break;
			case ESelvaMapLineKind::Stream:
				Polyline(Canvas, Pts, FMath::Max(1.2f * S, Line.Width * Px), Hex(TEXT("#4f97cf"), 0.8f));
				break;
			case ESelvaMapLineKind::Track:
				Dashed(Canvas, Pts, FMath::Max(1.5f * S, Line.Width * Px * 0.6f), Hex(TEXT("#e8d9a8"), 0.85f), 7.f * S, 5.f * S);
				break;
			case ESelvaMapLineKind::Rail:
				Polyline(Canvas, Pts, FMath::Max(3.f * S, Line.Width * Px), Hex(TEXT("#221e1a")));
				break;
			case ESelvaMapLineKind::RailTies:
				Dashed(Canvas, Pts, FMath::Max(1.5f * S, Line.Width * Px * 0.5f), Hex(TEXT("#d8d0bf"), 0.9f), 4.f * S, 6.f * S);
				break;
			default:
				Polyline(Canvas, Pts, FMath::Max(1.f * S, Line.Width * Px), WithAlpha(Line.Color, 0.8f));
				break;
			}
		}

		// Noms des zones (de loin seulement : de près, les lieux prennent le relais).
		if (Px < 0.9f * S)
		{
			for (const FSelvaMapPoly& Zone : Data.Zones)
			{
				const FVector2D LP = ToScreen(Zone.LabelPos);
				if (MapViewRect.IsInside(LP) && !Zone.Name.IsEmpty())
				{
					Text(Canvas, Upper(Zone.Name), LP, Font(10.f * S, true), Hex(TEXT("#f2ead6"), 0.55f), FVector2D(0.5f, 0.5f), true);
				}
			}
			if (Data.Tepui.Points.Num() > 2)
			{
				Text(Canvas, TEXT("TEPUI"), ToScreen(Data.Tepui.LabelPos), Font(11.f * S, true), Hex(TEXT("#f2ead6"), 0.6f), FVector2D(0.5f, 0.5f), true);
			}
		}

		// Lieux découverts.
		FString HoverPoi;
		for (const FSelvaMapPoi& Poi : Data.Pois)
		{
			if (!GS || !GS->IsPlaceDiscovered(Poi.Code))
			{
				continue;
			}
			const FVector2D P = ToScreen(Poi.Pos);
			if (!MapViewRect.IsInside(P))
			{
				continue;
			}
			const float U = 7.f * S;
			const FLinearColor Edge = Hex(TEXT("#15170f"), 0.85f);
			switch (Poi.Kind)
			{
			case ESelvaPoiKind::Cave: // entrée en arche
				Circle(Canvas, P, U + 2.f * S, Edge, 16);
				Ring(Canvas, P + FVector2D(0.f, U * 0.3f), U * 0.75f, U * 0.5f, Hex(TEXT("#cbbf9f")), -90.f, 180.f, 16);
				FillRect(Canvas, P + FVector2D(-U * 0.9f, U * 0.3f), FVector2D(U * 1.8f, U * 0.25f), Hex(TEXT("#cbbf9f")));
				break;
			case ESelvaPoiKind::Bunker: // carré blindé
				FillRect(Canvas, P - FVector2D(U + 2.f * S), FVector2D((U + 2.f * S) * 2.f), Edge);
				FillRect(Canvas, P - FVector2D(U * 0.8f), FVector2D(U * 1.6f), Hex(TEXT("#9fb0a6")));
				FillRect(Canvas, P - FVector2D(U * 0.35f), FVector2D(U * 0.7f), Edge);
				break;
			case ESelvaPoiKind::Cache: // petite caisse
				FillRect(Canvas, P - FVector2D(U * 0.75f + 2.f * S), FVector2D((U * 0.75f + 2.f * S) * 2.f), Edge);
				FillRect(Canvas, P - FVector2D(U * 0.75f), FVector2D(U * 1.5f), Hex(TEXT("#d2a356")));
				break;
			default: // losange
				ConvexPoly(Canvas, { P + FVector2D(0.f, -U - 3.f * S), P + FVector2D(U + 3.f * S, 0.f), P + FVector2D(0.f, U + 3.f * S), P + FVector2D(-U - 3.f * S, 0.f) }, Edge);
				ConvexPoly(Canvas, { P + FVector2D(0.f, -U), P + FVector2D(U, 0.f), P + FVector2D(0.f, U), P + FVector2D(-U, 0.f) }, MAccent);
				break;
			}
			const bool bHover = bMouse && FVector2D::Distance(P, Mouse) < 14.f * S;
			if (bHover)
			{
				HoverPoi = Poi.Label;
			}
			if (Px >= 0.25f * S || Poi.Kind == ESelvaPoiKind::Place || bHover)
			{
				Text(Canvas, Poi.Label, P + FVector2D(12.f * S, 0.f), Font(10.f * S, Poi.Kind == ESelvaPoiKind::Place), MInk, FVector2D(0.f, 0.5f), true);
			}
		}

		// Marqueurs partagés.
		if (GS)
		{
			for (const FSelvaMapMarker& Marker : GS->MapMarkers)
			{
				FVector2D P = ToScreen(Marker.Pos);
				const FLinearColor Color = ASelvaPlayerState::GetCharacterColorAt(Marker.OwnerIndex);
				if (!MapViewRect.IsInside(P))
				{
					if (bInteractive)
					{
						continue;
					}
					// Écran du GPS : le marqueur hors de vue reste au bord, avec sa distance.
					const FBox2D Inner(ViewPos + FVector2D(16.f * S), ViewPos + ViewSize - FVector2D(16.f * S));
					const FVector2D Edge(FMath::Clamp(P.X, Inner.Min.X, Inner.Max.X), FMath::Clamp(P.Y, Inner.Min.Y, Inner.Max.Y));
					Circle(Canvas, Edge, 9.f * S, Hex(TEXT("#0d0f0a"), 0.7f), 16);
					DrawMarkerGlyph(Marker.Icon, Edge, 11.f * S, WithAlpha(Color, 0.85f));
					const FVector2D Inward = (MapViewCenterPx - Edge).GetSafeNormal();
					Text(Canvas, FString::Printf(TEXT("%d m"), FMath::RoundToInt(FVector2D::Distance(MyPos, Marker.Pos))),
						Edge + Inward * 20.f * S, Font(8.f * S, true), Color, FVector2D(0.5f, 0.5f), true);
					continue;
				}
				Circle(Canvas, P, 12.f * S, Hex(TEXT("#0d0f0a"), 0.75f), 18);
				DrawMarkerGlyph(Marker.Icon, P, 16.f * S, Color);
				if (bInteractive)
				{
					DrawnMarkers.Add(TPair<int32, FVector2D>(Marker.Id, P));
				}
				if (bInteractive && bMouse && FVector2D::Distance(P, Mouse) < 14.f * S)
				{
					Text(Canvas, FString::Printf(TEXT("%s · %s"), *MarkerName(Marker.Icon), *ASelvaPlayerState::GetCharacterNameAt(Marker.OwnerIndex)),
						P + FVector2D(16.f * S, 0.f), Font(10.f * S, true), Color, FVector2D(0.f, 0.5f), true);
				}
			}
		}

		// Sac laissé à la mort.
		if (bHasDeathBag)
		{
			const FVector2D P = ToScreen(Calib.WorldToMap(DeathBag));
			if (MapViewRect.IsInside(P))
			{
				Circle(Canvas, P, 10.f * S, Hex(TEXT("#0d0f0a"), 0.8f), 16);
				RoundRect(Canvas, P - FVector2D(6.f, 5.f) * S, FVector2D(12.f, 11.f) * S, 2.f * S, Hex(TEXT("#e0614f")));
				FillRect(Canvas, P + FVector2D(-3.f, -8.f) * S, FVector2D(6.f, 3.f) * S, Hex(TEXT("#e0614f")));
				Text(Canvas, TEXT("Tes affaires"), P + FVector2D(14.f * S, 0.f), Font(10.f * S, true), Hex(TEXT("#e0614f")), FVector2D(0.f, 0.5f), true);
			}
		}

		// Joueurs : couleur du personnage, flèche dans le sens du regard.
		if (GS)
		{
			for (APlayerState* Other : GS->PlayerArray)
			{
				const ASelvaPlayerState* SPS = Cast<ASelvaPlayerState>(Other);
				const APawn* Pawn = Other ? Other->GetPawn() : nullptr;
				if (!SPS || !Pawn)
				{
					continue;
				}
				const bool bMe = SPS == PS;
				const FVector2D P = ToScreen(Calib.WorldToMap(Pawn->GetActorLocation()));
				const float Yaw = bMe && PC ? PC->GetControlRotation().Yaw : Pawn->GetActorRotation().Yaw;
				const float Angle = Calib.WorldYawToMapAngle(Yaw);
				const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
				const FVector2D Side(-Dir.Y, Dir.X);
				const FLinearColor Color = SPS->GetCharacterColor();
				FVector2D Draw = P;
				bool bEdge = false;
				if (!MapViewRect.IsInside(P))
				{
					// Hors de la vue : flèche au bord, vers lui.
					const FBox2D Inner(ViewPos + FVector2D(18.f * S), ViewPos + ViewSize - FVector2D(18.f * S));
					Draw = FVector2D(FMath::Clamp(P.X, Inner.Min.X, Inner.Max.X), FMath::Clamp(P.Y, Inner.Min.Y, Inner.Max.Y));
					bEdge = true;
				}
				const float R = (bMe ? 11.f : 9.f) * S;
				if (bMe)
				{
					Ring(Canvas, Draw, R * 1.9f + FMath::Sin(Now * 3.f) * 2.f * S, 1.5f * S, WithAlpha(Color, 0.5f), 0.f, 360.f, 32);
				}
				ConvexPoly(Canvas, { Draw + Dir * (R * 1.35f), Draw - Dir * R * 0.75f + Side * R * 0.95f, Draw - Dir * R * 0.35f, Draw - Dir * R * 0.75f - Side * R * 0.95f },
					Hex(TEXT("#0d0f0a"), 0.85f));
				ConvexPoly(Canvas, { Draw + Dir * R, Draw - Dir * R * 0.55f + Side * R * 0.7f, Draw - Dir * R * 0.25f, Draw - Dir * R * 0.55f - Side * R * 0.7f }, Color);
				const FString Label = bEdge
					? FString::Printf(TEXT("%s  %d m"), *SPS->GetCharacterName(), FMath::RoundToInt(FVector2D::Distance(MyPos, Calib.WorldToMap(Pawn->GetActorLocation()))))
					: SPS->GetCharacterName();
				Text(Canvas, Label, Draw + FVector2D(0.f, R + 12.f * S), Font(10.f * S, true), Color, FVector2D(0.5f, 0.5f), true);
			}
		}

		// Infobulle du lieu survolé : déjà son nom à côté ; rien de plus.
		(void)HoverPoi;
	}

}

void ASelvaHUD::DrawMap(const ASelvaCharacter* Character, const ASelvaPlayerState* PS)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const FSelvaMapData& Data = FSelvaMapData::Get();
	const USelvaMapSettings* Settings = USelvaMapSettings::Get();
	const FSelvaMapCalibration Calib = USelvaMapSettings::GetCalibration(this);
	const ASelvaGameState* GS = ASelvaGameState::Get(this);
	const APlayerController* PC = GetOwningPlayerController();
	float MouseX = 0.f, MouseY = 0.f;
	const bool bMouse = PC && PC->GetMousePosition(MouseX, MouseY);
	const FVector2D Mouse(MouseX, MouseY);

	// Boîtier du GPS : écran large au centre, colonne d'outils à droite.
	const float SideW = 300.f * S;
	const FVector2D DevPos(60.f * S, 50.f * S);
	const FVector2D DevSize(W - 120.f * S, H - 100.f * S);
	const FVector2D ViewPos(DevPos.X + 22.f * S, DevPos.Y + 60.f * S);
	const FVector2D ViewSize(DevSize.X - 44.f * S - SideW - 18.f * S, DevSize.Y - 60.f * S - 52.f * S);
	MapViewRect = FBox2D(ViewPos, ViewPos + ViewSize);
	MapViewCenterPx = ViewPos + ViewSize * 0.5f;

	const FVector2D MyPos = Character ? Calib.WorldToMap(Character->GetActorLocation()) : FVector2D::ZeroVector;
	if (!bMapViewSet)
	{
		MapZoom = DefaultZoom;
		MapCenter = Character ? MyPos : (Data.Bounds.bIsValid ? Data.Bounds.GetCenter() : FVector2D::ZeroVector);
		bMapViewSet = true;
	}
	const float Px = MapZoom * S; // pixels par mètre

	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.55f));

	DrawMapLayers(Character, PS, ViewPos, ViewSize, true);

	// --- Boîtier : on masque ce qui dépasse de l'écran du GPS ----------------------------
	FillRect(Canvas, FVector2D(0.f, 0.f), FVector2D(W, ViewPos.Y), MBody);
	FillRect(Canvas, FVector2D(0.f, ViewPos.Y + ViewSize.Y), FVector2D(W, H - ViewPos.Y - ViewSize.Y), MBody);
	FillRect(Canvas, FVector2D(0.f, ViewPos.Y), FVector2D(ViewPos.X, ViewSize.Y), MBody);
	FillRect(Canvas, FVector2D(ViewPos.X + ViewSize.X, ViewPos.Y), FVector2D(W - ViewPos.X - ViewSize.X, ViewSize.Y), MBody);
	Frame(Canvas, ViewPos - FVector2D(2.f * S), ViewSize + FVector2D(4.f * S), 2.f * S, Hex(TEXT("#46503b")));

	// Barre du haut : titre, heure, position.
	Text(Canvas, TEXT("GPS"), FVector2D(ViewPos.X, DevPos.Y + 26.f * S), Font(18.f * S, true), MAccent, FVector2D(0.f, 0.5f));
	if (GS)
	{
		Text(Canvas, GS->GetClockText(), FVector2D(ViewPos.X + 64.f * S, DevPos.Y + 26.f * S), Font(12.f * S), MMuted, FVector2D(0.f, 0.5f));
	}
	if (Character)
	{
		const FString Zone = Data.GetZoneAt(MyPos);
		Text(Canvas, FString::Printf(TEXT("%s%sE %d   S %d"), *Zone, Zone.IsEmpty() ? TEXT("") : TEXT("   ·   "), FMath::RoundToInt(MyPos.X), FMath::RoundToInt(MyPos.Y)),
			FVector2D(ViewPos.X + ViewSize.X, DevPos.Y + 26.f * S), Font(12.f * S, true), MInk, FVector2D(1.f, 0.5f));
	}

	// Rose des vents (le nord est toujours en haut).
	{
		const FVector2D C = ViewPos + FVector2D(ViewSize.X - 46.f * S, 46.f * S);
		const float R = 26.f * S;
		Circle(Canvas, C, R + 6.f * S, Hex(TEXT("#0d0f0a"), 0.6f), 28);
		Ring(Canvas, C, R, 1.f * S, Hex(TEXT("#ede6d6"), 0.4f), 0.f, 360.f, 28);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -R), C + FVector2D(6.f * S, 0.f), C + FVector2D(-6.f * S, 0.f) }, Hex(TEXT("#e0614f")));
		ConvexPoly(Canvas, { C + FVector2D(0.f, R), C + FVector2D(6.f * S, 0.f), C + FVector2D(-6.f * S, 0.f) }, Hex(TEXT("#ede6d6"), 0.7f));
		Text(Canvas, TEXT("N"), C + FVector2D(0.f, -R - 14.f * S), Font(11.f * S, true), MInk, FVector2D(0.5f, 0.5f), true);
	}

	// Échelle, en bas à gauche de l'écran.
	{
		const float Meters = NiceLength(140.f * S / Px);
		const float Len = Meters * Px;
		const FVector2D P = ViewPos + FVector2D(18.f * S, ViewSize.Y - 22.f * S);
		FillRect(Canvas, P - FVector2D(6.f * S, 22.f * S), FVector2D(Len + 12.f * S, 32.f * S), Hex(TEXT("#0d0f0a"), 0.55f));
		FillRect(Canvas, P, FVector2D(Len, 3.f * S), MInk);
		FillRect(Canvas, P + FVector2D(0.f, -5.f * S), FVector2D(2.f * S, 8.f * S), MInk);
		FillRect(Canvas, P + FVector2D(Len - 2.f * S, -5.f * S), FVector2D(2.f * S, 8.f * S), MInk);
		Text(Canvas, Meters >= 1000.f ? FString::Printf(TEXT("%g km"), Meters / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Meters)),
			P + FVector2D(Len * 0.5f, -12.f * S), Font(9.f * S, true), MInk, FVector2D(0.5f, 0.5f));
	}

	// Position sous la souris.
	FVector2D Hover;
	if (bMouse && MapScreenToMeters(Mouse, Hover))
	{
		const FString Zone = Data.GetZoneAt(Hover);
		const FString Line = FString::Printf(TEXT("E %d   S %d%s%s   ·   %d m de toi"), FMath::RoundToInt(Hover.X), FMath::RoundToInt(Hover.Y),
			Zone.IsEmpty() ? TEXT("") : TEXT("   ·   "), *Zone, FMath::RoundToInt(FVector2D::Distance(Hover, MyPos)));
		Text(Canvas, Line, FVector2D(ViewPos.X + ViewSize.X - 14.f * S, ViewPos.Y + ViewSize.Y - 18.f * S), Font(10.f * S), MInk, FVector2D(1.f, 0.5f), true);
		// Croix fine sous la souris.
		FillRect(Canvas, FVector2D(Mouse.X - 9.f * S, Mouse.Y), FVector2D(18.f * S, 1.f * S), Hex(TEXT("#ffffff"), 0.5f));
		FillRect(Canvas, FVector2D(Mouse.X, Mouse.Y - 9.f * S), FVector2D(1.f * S, 18.f * S), Hex(TEXT("#ffffff"), 0.5f));
	}
	AddHit(ViewPos, ViewSize, ESelvaUIHit::MapView);

	// --- Colonne d'outils à droite -------------------------------------------------------
	const float SX = ViewPos.X + ViewSize.X + 20.f * S;
	float SY = ViewPos.Y;
	Text(Canvas, TEXT("MARQUEUR"), FVector2D(SX, SY), Font(9.f * S, true), MDim);
	SY += 22.f * S;
	for (int32 i = 0; i < static_cast<int32>(ESelvaMarkerIcon::Count); ++i)
	{
		const ESelvaMarkerIcon Icon = static_cast<ESelvaMarkerIcon>(i);
		const FVector2D RP(SX, SY);
		const FVector2D RS(SideW - 12.f * S, 40.f * S);
		const bool bActive = Icon == MarkerIcon;
		const bool bHover = bMouse && FBox2D(RP, RP + RS).IsInside(Mouse);
		RoundRect(Canvas, RP, RS, 6.f * S, bActive ? Hex(TEXT("#d9a441"), 0.2f) : bHover ? Hex(TEXT("#ffffff"), 0.06f) : Hex(TEXT("#ffffff"), 0.025f));
		if (bActive)
		{
			FillRect(Canvas, RP + FVector2D(0.f, 8.f * S), FVector2D(3.f * S, RS.Y - 16.f * S), MAccent);
		}
		DrawMarkerGlyph(Icon, RP + FVector2D(26.f * S, RS.Y * 0.5f), 18.f * S, PS ? PS->GetCharacterColor() : MAccent);
		Text(Canvas, MarkerName(Icon), RP + FVector2D(50.f * S, RS.Y * 0.5f), Font(12.f * S, bActive), bActive ? MInk : MMuted, FVector2D(0.f, 0.5f));
		DrawKeyCap(FString::FromInt(i + 1), RP + FVector2D(RS.X - 30.f * S, 10.f * S), bActive ? 1.f : 0.5f);
		AddHit(RP, RS, ESelvaUIHit::MarkerIcon, i);
		SY += RS.Y + 6.f * S;
	}
	SY += 10.f * S;
	int32 Mine = 0;
	if (GS && PS)
	{
		for (const FSelvaMapMarker& Marker : GS->MapMarkers)
		{
			Mine += Marker.OwnerIndex == PS->CharacterIndex ? 1 : 0;
		}
	}
	Text(Canvas, FString::Printf(TEXT("Tes marqueurs : %d / %d"), Mine, Settings->MaxMarkersPerPlayer), FVector2D(SX, SY), Font(10.f * S), MMuted);
	SY += 18.f * S;
	Text(Canvas, TEXT("Partagés avec l'équipe"), FVector2D(SX, SY), Font(10.f * S), MDim);
	SY += 34.f * S;

	// Boutons de vue.
	auto Button = [&](const FString& Label, ESelvaUIHit Hit, float X, float BW)
	{
		const FVector2D BP(X, SY);
		const FVector2D BS(BW, 38.f * S);
		const bool bHover = bMouse && FBox2D(BP, BP + BS).IsInside(Mouse);
		RoundRect(Canvas, BP, BS, 6.f * S, bHover ? Hex(TEXT("#d9a441"), 0.9f) : Hex(TEXT("#ffffff"), 0.06f));
		Text(Canvas, Label, BP + BS * 0.5f, Font(12.f * S, true), bHover ? Hex(TEXT("#15170f")) : MInk, FVector2D(0.5f, 0.5f));
		AddHit(BP, BS, Hit);
	};
	const float BW = (SideW - 12.f * S - 12.f * S) / 3.f;
	Button(TEXT("−"), ESelvaUIHit::MapZoomOut, SX, BW);
	Button(TEXT("Moi"), ESelvaUIHit::MapRecenter, SX + BW + 6.f * S, BW);
	Button(TEXT("+"), ESelvaUIHit::MapZoomIn, SX + (BW + 6.f * S) * 2.f, BW);
	SY += 60.f * S;

	// Équipe.
	Text(Canvas, TEXT("ÉQUIPE"), FVector2D(SX, SY), Font(9.f * S, true), MDim);
	SY += 22.f * S;
	if (GS)
	{
		for (APlayerState* Other : GS->PlayerArray)
		{
			const ASelvaPlayerState* SPS = Cast<ASelvaPlayerState>(Other);
			if (!SPS)
			{
				continue;
			}
			Circle(Canvas, FVector2D(SX + 8.f * S, SY + 9.f * S), 5.f * S, SPS->GetCharacterColor(), 12);
			FString Status;
			if (SPS->RespawnServerTime > 0.f)
			{
				Status = TEXT("à terre");
			}
			else if (const APawn* Pawn = SPS->GetPawn())
			{
				Status = SPS == PS ? TEXT("toi") : FString::Printf(TEXT("%d m"), FMath::RoundToInt(FVector2D::Distance(MyPos, Calib.WorldToMap(Pawn->GetActorLocation()))));
			}
			Text(Canvas, SPS->GetCharacterName(), FVector2D(SX + 22.f * S, SY + 9.f * S), Font(12.f * S, SPS == PS), MInk, FVector2D(0.f, 0.5f));
			Text(Canvas, Status, FVector2D(SX + SideW - 18.f * S, SY + 9.f * S), Font(10.f * S), MMuted, FVector2D(1.f, 0.5f));
			SY += 26.f * S;
		}
	}
	SY += 16.f * S;
	if (GS)
	{
		int32 Found = 0, Total = 0;
		for (const FSelvaMapPoi& Poi : Data.Pois)
		{
			++Total;
			Found += GS->IsPlaceDiscovered(Poi.Code) ? 1 : 0;
		}
		Text(Canvas, FString::Printf(TEXT("Lieux découverts : %d / %d"), Found, Total), FVector2D(SX, SY), Font(10.f * S), MMuted);
	}
	if (Character && Character->GetInventory() && Character->GetInventory()->CountOf(SelvaItems::Ids::Gps) <= 0)
	{
		Text(Canvas, TEXT("Pas de GPS sur toi : carte de mémoire"), FVector2D(SX, SY + 22.f * S), Font(10.f * S), Hex(TEXT("#e8a33d")));
	}

	DrawPromptLine(TEXT("Molette : zoom   Clic maintenu : déplacer   Clic droit : poser / retirer un marqueur   1-5 : icône   Espace : moi   M : fermer"),
		FVector2D(ViewPos.X + ViewSize.X * 0.5f, DevPos.Y + DevSize.Y - 22.f * S), 0.85f);
}

// ---------------------------------------------------------------------------------------
// Écran du GPS tenu en main (cible de rendu, voir USelvaGpsComponent)
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawGpsScreen(UCanvas* Target, float Width, float Height, float Zoom)
{
	if (!Target || Width <= 0.f || Height <= 0.f)
	{
		return;
	}
	const APlayerController* PC = GetOwningPlayerController();
	const ASelvaCharacter* Character = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;
	const ASelvaPlayerState* PS = PC ? PC->GetPlayerState<ASelvaPlayerState>() : nullptr;
	const ASelvaGameState* GS = ASelvaGameState::Get(this);
	const FSelvaMapData& Data = FSelvaMapData::Get();
	const FSelvaMapCalibration Calib = USelvaMapSettings::GetCalibration(this);

	// La carte plein écran garde sa vue : on la met de côté le temps de dessiner l'écran.
	UCanvas* const SavedCanvas = Canvas;
	const float SavedS = S;
	const FVector2D SavedCenter = MapCenter;
	const float SavedZoom = MapZoom;
	const FBox2D SavedRect = MapViewRect;
	const FVector2D SavedCenterPx = MapViewCenterPx;
	const bool bSavedSet = bMapViewSet;

	Canvas = Target;
	S = Width / 240.f; // l'écran est vu petit et de biais : tout y est dessiné en gros
	const FVector2D MyPos = Character ? Calib.WorldToMap(Character->GetActorLocation()) : FVector2D::ZeroVector;
	MapCenter = MyPos;
	MapZoom = FMath::Clamp(Zoom, MinZoom, MaxZoom);

	const FLinearColor Bezel = Hex(TEXT("#0e100b"));
	const float TopH = 26.f * S;
	const float BottomH = 24.f * S;
	const FVector2D ViewPos(0.f, TopH);
	const FVector2D ViewSize(Width, Height - TopH - BottomH);

	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(Width, Height), MSea);
	DrawMapLayers(Character, PS, ViewPos, ViewSize, false);

	// Bandeaux du haut et du bas (ce qui dépasse de la carte est recouvert).
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(Width, TopH), Bezel);
	FillRect(Canvas, FVector2D(0.f, Height - BottomH), FVector2D(Width, BottomH), Bezel);
	FillRect(Canvas, FVector2D(0.f, TopH - 1.f * S), FVector2D(Width, 1.f * S), Hex(TEXT("#46503b")));
	FillRect(Canvas, FVector2D(0.f, Height - BottomH), FVector2D(Width, 1.f * S), Hex(TEXT("#46503b")));

	// Haut : heure à gauche, cap à droite.
	if (GS)
	{
		Text(Canvas, GS->GetClockText(), FVector2D(8.f * S, TopH * 0.5f), Font(11.f * S, true), MInk, FVector2D(0.f, 0.5f));
	}
	if (PC)
	{
		// Nord = -Y du monde ; face au nord, lacet -90 -> cap 0 (même règle que la boussole du HUD).
		const int32 Heading = FMath::RoundToInt(FMath::Fmod(PC->GetControlRotation().Yaw + 90.f + 720.f, 360.f)) % 360;
		static const TCHAR* Dirs[] = { TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SO"), TEXT("O"), TEXT("NO") };
		const TCHAR* Dir = Dirs[((Heading + 22) / 45) % 8];
		Text(Canvas, FString::Printf(TEXT("%s %03d°"), Dir, Heading), FVector2D(Width - 8.f * S, TopH * 0.5f), Font(11.f * S, true), MAccent, FVector2D(1.f, 0.5f));
	}

	// Petit nord en bas à gauche de la carte (le nord est toujours en haut).
	{
		const FVector2D C(16.f * S, Height - BottomH - 24.f * S);
		const float R = 9.f * S;
		Circle(Canvas, C, R + 3.f * S, Hex(TEXT("#0d0f0a"), 0.6f), 20);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -R), C + FVector2D(4.f * S, 2.f * S), C + FVector2D(-4.f * S, 2.f * S) }, Hex(TEXT("#e0614f")));
		Text(Canvas, TEXT("N"), C + FVector2D(0.f, R + 7.f * S), Font(7.f * S, true), MInk, FVector2D(0.5f, 0.5f), true);
	}

	// Échelle en bas à droite de la carte.
	{
		const float Px = MapZoom * S;
		const float Meters = NiceLength(60.f * S / Px);
		const float Len = Meters * Px;
		const FVector2D P(Width - 10.f * S - Len, Height - BottomH - 10.f * S);
		FillRect(Canvas, P - FVector2D(5.f * S, 15.f * S), FVector2D(Len + 10.f * S, 22.f * S), Hex(TEXT("#0d0f0a"), 0.55f));
		FillRect(Canvas, P, FVector2D(Len, 2.f * S), MInk);
		Text(Canvas, Meters >= 1000.f ? FString::Printf(TEXT("%g km"), Meters / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Meters)),
			P + FVector2D(Len * 0.5f, -7.f * S), Font(7.f * S, true), MInk, FVector2D(0.5f, 0.5f));
	}

	// Bas : zone et coordonnées.
	if (Character)
	{
		const FString Zone = Data.GetZoneAt(MyPos);
		Text(Canvas, Zone.IsEmpty() ? FString(TEXT("—")) : Zone, FVector2D(8.f * S, Height - BottomH * 0.5f), Font(9.f * S, true), MMuted, FVector2D(0.f, 0.5f));
		Text(Canvas, FString::Printf(TEXT("E %d  S %d"), FMath::RoundToInt(MyPos.X), FMath::RoundToInt(MyPos.Y)),
			FVector2D(Width - 8.f * S, Height - BottomH * 0.5f), Font(9.f * S, true), MInk, FVector2D(1.f, 0.5f));
	}
	if (!Data.IsLoaded())
	{
		Text(Canvas, TEXT("Carte illisible"), FVector2D(Width * 0.5f, Height * 0.5f), Font(14.f * S, true), MInk, FVector2D(0.5f, 0.5f));
	}

	Canvas = SavedCanvas;
	S = SavedS;
	MapCenter = SavedCenter;
	MapZoom = SavedZoom;
	MapViewRect = SavedRect;
	MapViewCenterPx = SavedCenterPx;
	bMapViewSet = bSavedSet;
}
