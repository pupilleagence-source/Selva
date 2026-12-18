// Selva - données de la carte GPS, lues au lancement depuis Content/Data/Map/ile-x2-carte.json.
//
// Le fichier (mètres, origine = point de départ, +X est, +Y sud) donne la côte, le tepui, les zones,
// les lignes (rivières, voie ferrée, pistes) et les lieux. Ici on le lit une fois, on lisse les
// polygones (Catmull-Rom) et on les découpe en triangles pour le remplissage : la carte se dessine
// ensuite en vectoriel à chaque image, nette à tous les zooms, sans texture.
// Les lieux gardent leur code (« G1 », « B3 », « 7 ») : c'est lui qui circule sur le réseau (lieux
// découverts, ASelvaGameState). Le nom affiché est court et neutre (« Grotte », « Bunker », nom du
// lieu) : les descriptions du fichier ne sont jamais montrées.

#pragma once

#include "CoreMinimal.h"

/** Un polygone lissé et triangulé (côte, tepui, zone). */
struct FSelvaMapPoly
{
	FString Name;
	TArray<FVector2D> Points;
	TArray<int32> Triangles;
	FBox2D Bounds = FBox2D(ForceInit);
	FVector2D LabelPos = FVector2D::ZeroVector;
	FLinearColor Color = FLinearColor::White;
};

enum class ESelvaMapLineKind : uint8 { River, Stream, Rail, RailTies, Track, Other };

struct FSelvaMapLine
{
	TArray<FVector2D> Points;
	FLinearColor Color = FLinearColor::White;
	/** Largeur en mètres. */
	float Width = 3.f;
	ESelvaMapLineKind Kind = ESelvaMapLineKind::Other;
};

enum class ESelvaPoiKind : uint8 { Cave, Bunker, Place, Cache };

struct FSelvaMapPoi
{
	FName Code;
	ESelvaPoiKind Kind = ESelvaPoiKind::Place;
	/** Nom court affiché. */
	FString Label;
	FVector2D Pos = FVector2D::ZeroVector;
};

class SELVA_API FSelvaMapData
{
public:
	/** Données chargées (au premier appel). Toujours valide ; IsLoaded() faux si le fichier manque. */
	static const FSelvaMapData& Get();

	bool IsLoaded() const { return bLoaded; }
	const FString& GetError() const { return Error; }

	FSelvaMapPoly Coast;
	FSelvaMapPoly Tepui;
	/** Courbes de niveau du tepui (contours resserrés vers son centre). */
	TArray<TArray<FVector2D>> TepuiContours;
	TArray<FSelvaMapPoly> Zones;
	TArray<FSelvaMapLine> Lines;
	TArray<FSelvaMapPoi> Pois;
	/** Emprise de l'île (m). */
	FBox2D Bounds = FBox2D(ForceInit);

	const FSelvaMapPoi* FindPoi(FName Code) const;

	/** Nom de la zone sous ce point (vide hors zone). */
	FString GetZoneAt(const FVector2D& MapPos) const;
	bool IsOnLand(const FVector2D& MapPos) const;

	/** Nom générique d'un type de lieu (« Grotte », « Bunker »...). */
	static FString GetKindName(ESelvaPoiKind Kind);

private:
	void Load();
	bool bLoaded = false;
	FString Error;
};
