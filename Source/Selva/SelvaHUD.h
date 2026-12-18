// Selva - HUD dessiné en C++ (Canvas), sans asset : tout est tracé en code (formes, police du moteur).
//
// En jeu (SelvaHUD.cpp) :
//   - jauges de survie (vie, faim, soif, endurance) en bas à gauche : discrètes, elles n'apparaissent
//     que quand elles bougent, quand elles sont basses ou à l'apparition ;
//   - charge portée (kg) et bûches à bras, même règle ; réticule contextuel et invites (« E Ramasser ») ;
//   - notifications (ramassage, lieu découvert), vignette rouge quand on est blessé, boussole du GPS,
//     horloge, objet en main, mode construction, aide des touches (H) ;
//   - écran de mort (compte à rebours, lieu de réapparition).
// Panneaux (SelvaHUDPanels.cpp) : sac ouvert (I / Tab) avec l'onglet Fabrication (V), livre de
// construction (B), menu pause (Échap).
// Carte GPS (SelvaHUDMap.cpp, M) : carte vectorielle de l'île (données JSON), zoom, déplacement,
// joueurs, lieux découverts, marqueurs partagés.
//
// Les entrées sont lues par ASelvaPlayerController (sac, carte, pause) ou par ASelvaCharacter (livre,
// fabrication) ; ils interrogent le HUD pour savoir ce qui est sous la souris (géométrie de la
// dernière image dessinée).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SelvaMapTypes.h"
#include "SelvaHUD.generated.h"

class USelvaSurvivalComponent;
class USelvaInventoryComponent;
class ASelvaCharacter;
class ASelvaPlayerController;
class ASelvaPlayerState;
class UTexture2D;
struct FSelvaItemStack;
class USelvaItemDefinition;
enum class ESelvaItemCategory : uint8;

/** Élément d'interface sous la souris. */
enum class ESelvaUIHit : uint8
{
	None,
	TabBag,
	TabCraft,
	Filter,
	Item,
	ButtonUse,
	ButtonDrop,
	ButtonInspect,
	MarkerIcon,
	MapRecenter,
	MapZoomIn,
	MapZoomOut,
	MapView,
};

struct FSelvaUIHit
{
	ESelvaUIHit Type = ESelvaUIHit::None;
	int32 Index = INDEX_NONE;
};

UCLASS()
class SELVA_API ASelvaHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

	/**
	 * Livre de construction : élément sous le point (pixels de l'écran), d'après la dernière image
	 * dessinée. OutTab = onglet visé, OutRow = ligne visée (INDEX_NONE sinon).
	 */
	void HitTestBook(const FVector2D& Point, int32& OutTab, int32& OutRow) const;

	/** Menu de fabrication : ligne de recette sous le point (INDEX_NONE sinon), ou bouton « Fabriquer ». */
	void HitTestCraft(const FVector2D& Point, int32& OutRow, bool& bOutButton) const;

	/** Panneau des compétences : ligne sous le point (INDEX_NONE sinon). */
	int32 HitTestSkills(const FVector2D& Point) const;

	/** Menu pause : ligne sous le point (INDEX_NONE sinon). */
	int32 HitTestSaveMenu(const FVector2D& Point) const;

	/** Sac et carte : élément sous le point. */
	FSelvaUIHit HitTestUI(const FVector2D& Point) const;

	// --- Sac -------------------------------------------------------------------------------
	int32 GetBagFilter() const { return BagFilter; }
	void SetBagFilter(int32 Filter) { BagFilter = Filter; }
	/** Piles visibles avec le filtre courant (indices dans l'inventaire), dans l'ordre affiché. */
	void GetVisibleBagSlots(const USelvaInventoryComponent* Inventory, TArray<int32>& Out) const;
	static int32 GetBagFilterCount();

	// --- Carte -----------------------------------------------------------------------------
	/** Vue de la carte : centre (m) et zoom (pixels par mètre à 1080p). Ouverte : centrée sur soi. */
	void ResetMapView();
	void MapZoomAt(const FVector2D& ScreenPoint, float Factor);
	void MapPanPixels(const FVector2D& DeltaPixels);
	void MapRecenter();
	bool MapScreenToMeters(const FVector2D& Screen, FVector2D& OutMeters) const;
	FVector2D MapMetersToScreen(const FVector2D& Meters) const;
	/** Marqueur (identifiant) sous le point, 0 sinon. */
	int32 FindMarkerNear(const FVector2D& Screen, float RadiusPx = 16.f) const;
	ESelvaMarkerIcon GetMarkerIcon() const { return MarkerIcon; }
	void SetMarkerIcon(ESelvaMarkerIcon Icon) { MarkerIcon = Icon; }
	FVector2D GetMapCenter() const { return MapCenter; }
	float GetMapZoom() const { return MapZoom; }
	void SetMapView(const FVector2D& Center, float Zoom);

	/**
	 * Catégorie montrée dans l'interface : les objets rangés « ressource » dans les données mais qui
	 * sont en fait des outils (kit de départ, objets qu'on active) ou des armes y sont reclassés.
	 */
	static ESelvaItemCategory GetUICategory(const USelvaItemDefinition* Def);

	/**
	 * Écran du GPS tenu en main : dessine la carte autour du joueur (nord en haut) dans Target, une
	 * cible de rendu de Width × Height pixels (USelvaGpsComponent). Zoom en pixels par mètre (× échelle).
	 */
	void DrawGpsScreen(UCanvas* Target, float Width, float Height, float Zoom);

	/** Aide des touches (F1). */
	void ToggleHelp() { bShowHelp = !bShowHelp; }

	/** Notification locale (coin droit), ex. « Lieu découvert ». */
	void PushNotice(const FString& Text, const FLinearColor& Color, float Duration = 4.f);

	/** Mort du pion local : position du sac (marqueur local sur la carte). */
	void SetDeathBag(const FVector& WorldLocation) { DeathBag = WorldLocation; bHasDeathBag = true; }
	void ClearDeathBag() { bHasDeathBag = false; }

private:
	// --- Commun ----------------------------------------------------------------------------
	/** Échelle de l'interface : 1 à 1080 p. */
	float S = 1.f;
	float Now = 0.f;
	float DeltaTime = 0.f;
	float LastDrawTime = -1.f;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> VignetteTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> GlowTexture;

	TArray<TPair<FBox2D, FSelvaUIHit>> UIHitAreas;
	void AddHit(const FVector2D& Pos, const FVector2D& Size, ESelvaUIHit Type, int32 Index = INDEX_NONE);

	/** Panneau sombre (fond + liseré). */
	void DrawPanel(const FVector2D& Pos, const FVector2D& Size, float Alpha = 1.f);
	/** Touche dessinée (« E », « Clic ») ; renvoie sa largeur. */
	float DrawKeyCap(const FString& Key, const FVector2D& Pos, float Alpha = 1.f);
	/** Ligne d'invite « E : ramasser   C maintenu : annuler » avec les touches en encadré. */
	float DrawPromptLine(const FString& Line, const FVector2D& Center, float Alpha = 1.f, bool bMeasureOnly = false);
	/** Petites icônes de l'interface. */
	void DrawStatIcon(int32 Stat, const FVector2D& Center, float Size, const FLinearColor& Color);
	void DrawItemIcon(const struct FSelvaItemStack& Stack, const FVector2D& Center, float Size, float Alpha = 1.f);
	void DrawMarkerGlyph(ESelvaMarkerIcon Icon, const FVector2D& Center, float Size, const FLinearColor& Color);

	// --- En jeu (SelvaHUD.cpp) -----------------------------------------------------------------
	void DrawPlayingHUD(ASelvaCharacter* Character, ASelvaPlayerState* PS);
	void DrawSurvival(const USelvaSurvivalComponent* Survival, const USelvaInventoryComponent* Inventory, const ASelvaPlayerState* PS);
	void DrawReticleAndPrompt(ASelvaCharacter* Character, const ASelvaPlayerState* PS);
	void DrawCompass(const ASelvaCharacter* Character);
	void DrawNotices();
	void DrawVignette(const USelvaSurvivalComponent* Survival);
	void DrawDeathScreen(const ASelvaPlayerState* PS);
	/** À terre, ligoté ou pendu (USelvaDownedComponent) : bandeau, consigne, temps restant. */
	void DrawPlight(const ASelvaCharacter* Character);
	void DrawHelp();
	void TrackChanges(const ASelvaCharacter* Character, const ASelvaPlayerState* PS);

	struct FStatTrack
	{
		float Value = -1.f;
		float LastChange = -100.f;
	};
	FStatTrack StatTracks[6]; // vie, faim, soif, endurance, charge, sommeil
	float ShownAlpha[6] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f }; // opacité affichée des jauges, lissée
	float SpawnTime = -100.f;
	TWeakObjectPtr<const ASelvaCharacter> TrackedPawn;
	float DamageFlash = 0.f;

	/** Dernier inventaire vu (notifications de ramassage). */
	TMap<FName, int32> LastCounts;
	int32 LastLogs = -1;
	int32 LastRocks = -1;
	bool bCountsValid = false;
	int32 LastDiscoveredCount = -1;

	struct FNotice
	{
		FString Text;
		FLinearColor Color;
		float Start = 0.f;
		float Duration = 4.f;
		FName MergeKey;
		int32 Amount = 0;
	};
	TArray<FNotice> Notices;
	void PushPickup(FName ItemId, const FString& Name, int32 Delta);

	bool bShowHelp = false;

	// --- Panneaux (SelvaHUDPanels.cpp) ---------------------------------------------------------
	void DrawBag(ASelvaCharacter* Character, bool bCraftTab);
	void DrawBagContent(ASelvaCharacter* Character, const FVector2D& Pos, const FVector2D& Size);
	void DrawCraftContent(ASelvaCharacter* Character, const FVector2D& Pos, const FVector2D& Size);
	int32 BagFilter = 0;

	void DrawBook(const ASelvaCharacter* Character);
	/** Compétences (K) : niveau, expérience, six compétences et leurs rangs. */
	void DrawSkills(const ASelvaPlayerState* PS);
	TArray<FBox2D> SkillRowRects;
	TArray<FBox2D> BookTabRects;
	TArray<FBox2D> BookRowRects;

	TArray<FBox2D> CraftRowRects;
	FBox2D CraftButtonRect = FBox2D(ForceInit);

	void DrawSaveMenu(const ASelvaPlayerController* PC);
	TArray<FBox2D> SaveMenuRowRects;

	// --- Carte (SelvaHUDMap.cpp) ---------------------------------------------------------------
	void DrawMap(const ASelvaCharacter* Character, const ASelvaPlayerState* PS);
	/**
	 * Couches de la carte (terre, zones, lignes, lieux, marqueurs, sac, joueurs) dans la vue donnée,
	 * avec la vue courante (MapCenter, MapZoom). bInteractive : survol à la souris et marqueurs
	 * cliquables (carte plein écran) ; sinon écran du GPS (marqueurs hors de vue au bord).
	 */
	void DrawMapLayers(const ASelvaCharacter* Character, const ASelvaPlayerState* PS, const FVector2D& ViewPos, const FVector2D& ViewSize, bool bInteractive);
	/** GPS levé : l'image de son écran posée sur l'appareil tenu en main gauche (projeté à l'écran). */
	void DrawHeldGps(const ASelvaCharacter* Character);
	FVector2D MapCenter = FVector2D::ZeroVector;
	float MapZoom = 0.f;
	FBox2D MapViewRect = FBox2D(ForceInit);
	FVector2D MapViewCenterPx = FVector2D::ZeroVector;
	bool bMapViewSet = false;
	ESelvaMarkerIcon MarkerIcon = ESelvaMarkerIcon::Pin;
	FVector DeathBag = FVector::ZeroVector;
	bool bHasDeathBag = false;
	/** Marqueurs dessinés à la dernière image (identifiant, position écran). */
	TArray<TPair<int32, FVector2D>> DrawnMarkers;
};
