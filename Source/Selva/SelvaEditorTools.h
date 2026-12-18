// Outils d'éditeur appelés depuis les scripts Python de construction des cartes (commandlet pythonscript).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SelvaEditorTools.generated.h"

class ALandscape;
class UAnimSequence;
class UMaterialInterface;
class UStaticMesh;
class UProceduralFoliageSpawner;
class AProceduralFoliageVolume;

UCLASS()
class SELVA_API USelvaEditorTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Pose un Landscape à partir d'un relief brut 16 bits (petit-boutiste, SizeX x SizeY sommets, 32768 = altitude 0).
	 * (SizeX - 1) et (SizeY - 1) doivent être des multiples de QuadsPerSection * SectionsPerComponent.
	 * Éditeur seulement : renvoie nullptr dans le jeu.
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static ALandscape* CreateLandscapeFromRaw16(UObject* WorldContextObject, const FString& RawFile, int32 SizeX, int32 SizeY,
		int32 QuadsPerSection, int32 SectionsPerComponent, FVector Location, FVector Scale, UMaterialInterface* Material, const FString& Label);

	/**
	 * Fusionne tout de suite les calques d'édition du Landscape (relief final, rendu et collision), sans attendre l'image suivante de l'éditeur.
	 * Demande le rendu : commandlet lancé avec -AllowCommandletRendering. Renvoie vrai si le Landscape est à jour.
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur")
	static bool UpdateLandscapeNow(ALandscape* Landscape);

	/**
	 * Pose un acteur portant un seul composant d'instances hiérarchiques (HISM) du maillage donné.
	 * Transforms : une transformation par instance (repère du monde). CullStart / CullEnd en cm (0 = jamais).
	 * Éditeur seulement (cartes construites par script) : renvoie nullptr dans le jeu.
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static AActor* SpawnInstancedMeshActor(UObject* WorldContextObject, UStaticMesh* Mesh, const TArray<FTransform>& Transforms,
		const FString& Label, const FName Folder, float CullStart, float CullEnd, bool bCastShadow, bool bCollision);

	/**
	 * Crée (ou remplace) un maillage statique à partir de triangles : sommets en cm, une UV, une couleur et une normale par sommet.
	 * PackagePath du type /Game/Ile/Depart, Name du type SM_Cascade. Le paquet est marqué modifié (save_asset ensuite).
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur")
	static UStaticMesh* CreateStaticMeshAsset(const FString& PackagePath, const FString& Name, const TArray<FVector>& Vertices,
		const TArray<int32>& Triangles, const TArray<FVector2D>& UVs, const TArray<FLinearColor>& Colors, const TArray<FVector>& Normals,
		UMaterialInterface* Material, bool bCollision);
	/**
	 * Pose un volume de pousse procédurale (ProceduralFoliageVolume) en boîte : centre et demi-tailles en cm, avec son générateur.
	 * Éditeur seulement. La simulation se lance ensuite par ProceduralFoliageEditorLibrary.resimulate_procedural_foliage_volumes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static AProceduralFoliageVolume* SpawnProceduralFoliageVolume(UObject* WorldContextObject, FVector Center, FVector Extent,
		UProceduralFoliageSpawner* Spawner, const FString& Label, const FName Folder);

	/** Retire toutes les instances de feuillage (InstancedFoliageActor) du monde. Renvoie le nombre retiré (-1 hors éditeur). */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static int32 ClearAllFoliage(UObject* WorldContextObject);

	/**
	 * Trie le feuillage posé par la pousse procédurale d'après une grille de bits (fichier brut d'octets, NX x NY cellules de CellCm,
	 * origine OriginXCm / OriginYCm, cellule [y * NX + x]). Chaque type de feuillage (nom de l'actif, ex. FT_Fern_01) demande le bit
	 * TypeBits[nom] (DefaultBit sinon) : une instance dont la cellule n'a pas ce bit est retirée. Bit < 0 : tout retirer ; bit >= 8 : tout garder.
	 * Renvoie le nombre d'instances retirées (-1 si la grille ne se lit pas).
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static int32 FilterFoliageByGrid(UObject* WorldContextObject, const FString& GridFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
		float CellCm, const TMap<FString, int32>& TypeBits, int32 DefaultBit);
	/**
	 * Enfonce les arbres du feuillage dans le sol selon la pente (Hugo, 8 déc. : les racines doivent être dans la terre). Pour chaque type
	 * dont le maillage contient une clé de RootRadiusCm (rayon des racines en cm), chaque instance descend de
	 * min(MaxSinkCm, rayon x tan(pente) + MarginCm). Pente en degrés lue dans SlopeFile (un octet par cellule, même emprise que
	 * FilterFoliageByGrid). Renvoie le nombre d'instances déplacées (-1 si la pente ne se lit pas).
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static int32 SinkFoliageBySlope(UObject* WorldContextObject, const FString& SlopeFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
		float CellCm, const TMap<FString, float>& RootRadiusCm, float MarginCm, float MaxSinkCm);
	/**
	 * Retire les instances du feuillage posées en l'air (8 déc. : la simulation procédurale pousse aussi sur les collisions des arbres
	 * à abattre, des géants et des rochers, jusqu'à 6 m au-dessus du sol autour de la clairière). HeightFile : hauteur du sol en cm,
	 * un int16 par cellule, même emprise que FilterFoliageByGrid (depart_height.bin de gen_pfs_grid.py). Toute instance à plus de
	 * MaxGapCm au-dessus du sol est retirée. Renvoie le nombre retiré (-1 si le fichier ne se lit pas).
	 */
	/** Construit les cartes d'herbe du terrain (Build > Build Grass Maps) : sans elles, un jeu empaqueté n'a pas l'herbe de la
	 *  sortie Landscape Grass. Renvoie false sans monde ou sans sous-système Landscape. (Python : unreal.LandscapeSubsystem
	 *  n'est pas exposé, 8 déc.) */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static bool BuildGrassMaps(UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static int32 RemoveFloatingFoliage(UObject* WorldContextObject, const FString& HeightFile, int32 NX, int32 NY, float OriginXCm, float OriginYCm,
		float CellCm, float MaxGapCm);

	/** Positions (cm) de Count arbres à racines du feuillage sur les pentes les plus fortes, à 40 m au moins l'un de l'autre (captures). */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur", meta = (WorldContext = "WorldContextObject"))
	static TArray<FVector> SampleSlopedFoliage(UObject* WorldContextObject, const FString& SlopeFile, int32 NX, int32 NY, float OriginXCm,
		float OriginYCm, float CellCm, const TMap<FString, float>& RootRadiusCm, int32 Count);

	/**
	 * Fabrique les boucles des bras de nage en vue subjective (SelvaSwimArms) dans Folder, sur le squelette
	 * du maillage Mesh (chemin d'objet). Les animations sont créées ou réécrites en mémoire ; le script
	 * Python les enregistre. Éditeur seulement : tableau vide dans le jeu.
	 */
	UFUNCTION(BlueprintCallable, Category = "Selva|Editeur")
	static TArray<UAnimSequence*> BakeSwimArmAnims(const FString& Folder, const FString& Mesh);
};
