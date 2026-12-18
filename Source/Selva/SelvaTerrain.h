// Selva - terrain procédural (maillage généré, collision complexe).
//
// Une clairière plate au centre (zone de jeu du prototype), puis des ondulations douces qui
// montent vers la lisière. La hauteur est une fonction pure (GetHeightAt), réutilisable par la
// végétation dispersée et les outils de placement. L'acteur porte le tag « Sol » : la
// construction n'accepte que le vrai sol.
//
// Avec bRelief, la même fonction ajoute un vrai relief de jungle : collines hautes vers les
// bords, un plateau bordé d'une falaise, une rivière qui part d'un bassin au pied de la
// falaise, et des pitons rocheux au loin. L'eau (rivière, bassin) et la cascade sont des
// sections du même maillage, sans collision : on y marche, on ne nage pas (profondeur limitée).
//
// Le maillage est régénéré quand un paramètre change dans l'éditeur, et sauvegardé avec la carte.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaTerrain.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/** Piton rocheux (relief lointain à flancs raides). */
USTRUCT(BlueprintType)
struct FSelvaPeak
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	FVector2D Center = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain", meta = (ClampMin = "100"))
	float Radius = 2500.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float Height = 6000.f;
};

UCLASS()
class SELVA_API ASelvaTerrain : public AActor
{
	GENERATED_BODY()

public:
	ASelvaTerrain();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Hauteur du terrain (repère local de l'acteur, cm) en un point (X, Y). */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	float GetHeightAt(float X, float Y) const;

	/**
	 * Hauteur du maillage affiché au point (X, Y) : interpolation entre les sommets de la grille.
	 * C'est elle qu'il faut utiliser pour poser un objet exactement sur le sol visible.
	 */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	float GetMeshHeightAt(float X, float Y) const;

	/** Vrai si le point est dans le couloir de la cascade (à garder dégagé), avec une marge en cm. */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	bool IsNearWaterfall(float X, float Y, float Margin) const;

	/** Pente du terrain en degrés (0 = plat). */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	float GetSlopeDegreesAt(float X, float Y) const;

	/** Vrai si la carte a de l'eau (relief activé). */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	bool HasWater() const { return bRelief; }

	/** Niveau de l'eau (repère local, cm). Sans objet si HasWater() est faux. */
	UFUNCTION(BlueprintPure, Category = "Selva|Terrain")
	float GetWaterLevel() const { return WaterLevel; }

	/** Côté du terrain (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain", meta = (ClampMin = "1000"))
	float Size = 24000.f;

	/** Taille d'une maille (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain", meta = (ClampMin = "50"))
	float CellSize = 150.f;

	/** Rayon de la clairière parfaitement plate (cm), puis largeur de la transition. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float FlatRadius = 1300.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float BlendWidth = 1800.f;

	/** Amplitude des collines (cm) et échelle du bruit (1 / cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float HillHeight = 380.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float NoiseScale = 0.00045f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	int32 Seed = 7;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	TObjectPtr<UMaterialInterface> Material;

	/** Répétition des UV (cm par répétition de texture). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	float UVScale = 400.f;

	// ---- Relief de jungle -------------------------------------------------------------------

	/** Active le relief : collines hautes, plateau et falaise, rivière, bassin, pitons. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	bool bRelief = false;

	/** Niveau de l'eau (cm, repère local). La clairière est à 0. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	float WaterLevel = -90.f;

	/** Tracé de la rivière. Le premier point est le centre du bassin au pied de la cascade. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	TArray<FVector2D> RiverPoints;

	/** Demi-largeur du lit, profondeur au milieu, demi-largeur de la vallée (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "50"))
	float RiverHalfWidth = 320.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "0"))
	float RiverDepth = 70.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "100"))
	float ValleyHalfWidth = 1700.f;

	/** Bassin au pied de la cascade (cm). Profondeur limitée : on ne nage pas. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "100"))
	float PoolRadius = 1700.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "0"))
	float PoolDepth = 105.f;

	/** Direction (degrés) dans laquelle monte le plateau, depuis le bassin. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	float CliffYaw = 31.f;

	/** Hauteur du plateau (cm). 0 = pas de plateau. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "0"))
	float CliffHeight = 2400.f;

	/** Largeur au sol de la falaise près de la cascade (raide), puis loin d'elle (pente praticable). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "100"))
	float CliffWidth = 650.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "100"))
	float CliffSoftWidth = 3600.f;

	/** Demi-longueur de la partie raide, de part et d'autre de la cascade (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "0"))
	float CliffSteepLength = 2600.f;

	/** Collines qui montent vers les bords : distance de départ et hauteur au bord (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	float RimStart = 6000.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	float RimHeight = 2600.f;

	/** Pitons rocheux (arrière-plan). */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	TArray<FSelvaPeak> Peaks;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	TObjectPtr<UMaterialInterface> WaterMaterial;

	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief")
	TObjectPtr<UMaterialInterface> WaterfallMaterial;

	/** Largeur de la cascade (cm). 0 = pas de cascade. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain|Relief", meta = (ClampMin = "0"))
	float WaterfallWidth = 520.f;

	// ------------------------------------------------------------------------------------------

	/**
	 * Éditeur : passer à true pour poser sur le terrain les arbres, rochers, buissons et le point
	 * d'apparition de la carte. Les arbres qui se retrouvent dans l'eau ou sur une paroi trop
	 * raide sont retirés. Peut être relancé après chaque changement de relief.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	bool bSnapLevelActors = false;

	/** Incrémenter pour forcer la régénération. */
	UPROPERTY(EditAnywhere, Category = "Selva|Terrain")
	int32 Rebuild = 0;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Terrain")
	TObjectPtr<UProceduralMeshComponent> Mesh;

private:
	void Generate();
	void GenerateWater(const TArray<float>& Heights, int32 N, float Step);
	void GenerateWaterfall();

	void SnapLevelActors();

	/** Hauteur d'origine (clairière et ondulations douces). */
	float BaseHeight(float X, float Y) const;

	/** Relief ajouté par-dessus la hauteur d'origine. */
	float ReliefHeight(float X, float Y, float Base) const;

	/** Centre du bassin, direction du plateau, pied de la falaise sous la cascade. */
	FVector2D GetPoolCenter() const;
	FVector2D GetCliffNormal() const;
	FVector2D GetCliffFoot() const;

	/** Distance au tracé lissé de la rivière (cm) et sens du courant à cet endroit. */
	float DistanceToRiver(const FVector2D& P, FVector2D* OutFlow = nullptr) const;
	void EnsureRiverPath() const;

	uint32 ComputeHash() const;

	/** Tracé lissé (cache, recalculé quand RiverPoints change). */
	mutable TArray<FVector2D> RiverPath;
	mutable uint32 RiverPathHash = 0;

	UPROPERTY()
	uint32 GeneratedHash = 0;
};
