// Selva - compagnons IA : types communs (ordres, activités, fiches des quatre survivants).
//
// Quatre personnages fixes : Elio (commando), Allan (journaliste caméraman), Leny (légionnaire),
// Ronnie (scientifique). Chaque joueur humain en incarne un ; les places libres (jusqu'à quatre)
// sont tenues par des compagnons IA (ASelvaCompanionAIController), qui pilotent le même pion
// ASelvaCharacter que les joueurs. Tout tourne sur l'hôte ; les clients ne reçoivent que l'état
// répliqué du PlayerState du personnage (nom, ordre, activité). Voir specs/compagnons-ia.md.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SelvaCompanionTypes.generated.h"

/** Ordre donné à un compagnon (menu d'ordres, touche O). */
UENUM(BlueprintType)
enum class ESelvaCompanionOrder : uint8
{
	Follow  UMETA(DisplayName = "Suivre"),
	Wait    UMETA(DisplayName = "Attendre ici"),
	MoveTo  UMETA(DisplayName = "Aller là"),
	Gather  UMETA(DisplayName = "Ramasser"),
	Build   UMETA(DisplayName = "Aider à construire"),
	Defend  UMETA(DisplayName = "Défendre / attaquer"),
	Free    UMETA(DisplayName = "Libre"),
	Count   UMETA(Hidden)
};

/** Ce que fait le compagnon en ce moment (répliqué : HUD, animation plus tard). */
UENUM(BlueprintType)
enum class ESelvaCompanionActivity : uint8
{
	Idle,
	Following,
	Waiting,
	Moving,
	Gathering,   // va chercher une bûche, un bâton, une pierre
	Delivering,  // rapporte au plan ou au tas
	Chopping,    // coupe un arbre pour le plan
	Fighting,
	Fleeing,
	Reviving,
	Healing,
	Downed,
	Dead
};

/**
 * Fiche d'un survivant (style de jeu du compagnon). Valeurs en code (GetBuiltIn), remplaçables par
 * un Data Asset du même SurvivorId plus tard. Petites différences seulement : le corps, l'arme et
 * les règles de combat sont celles des joueurs.
 */
UCLASS(BlueprintType)
class SELVA_API USelvaSurvivorProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identifiant stable (Elio, Allan, Leny, Ronnie). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Survivant")
	FName SurvivorId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Survivant")
	FText DisplayName;

	/** Métier affiché (commando, journaliste...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Survivant")
	FText Role;

	/** Distance à laquelle il engage une menace autour de lui ou du meneur (cm), en suivant. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	float EngageRange = 1400.f;

	/** Fuit sous cette part de sa vie (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon", meta = (ClampMin = "0", ClampMax = "1"))
	float FleeHealthPct = 0.25f;

	/** Reprend le combat au-dessus de cette part de sa vie. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon", meta = (ClampMin = "0", ClampMax = "1"))
	float ResumeHealthPct = 0.5f;

	/** Soin de fortune donné à un allié blessé (PV), et délai entre deux soins (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	float HealAmount = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	float HealCooldown = 40.f;

	/** Soigne un allié sous cette part de sa vie. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon", meta = (ClampMin = "0", ClampMax = "1"))
	float HealBelowPct = 0.45f;

	/** Temps pour ramasser un objet (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	float PickupTime = 0.6f;

	/** Arme préférée prise en main si elle est dans son sac (None : hache de pompier). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	FName PreferredWeapon;

	/** Teinte du nom au-dessus de la tête (HUD). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Compagnon")
	FLinearColor Tint = FLinearColor::White;

	/** Fiche intégrée (en code) d'un des quatre survivants ; nullptr si inconnu. */
	static USelvaSurvivorProfile* GetBuiltIn(FName SurvivorId);
	/** Les quatre survivants, dans l'ordre d'attribution des places. */
	static const TArray<FName>& GetRoster();
};

namespace SelvaCompanions
{
	SELVA_API FString OrderName(ESelvaCompanionOrder Order);
	SELVA_API FString ActivityName(ESelvaCompanionActivity Activity);
	/** follow, wait, moveto, gather, build, defend, free (ou les noms français). */
	SELVA_API bool ParseOrder(const FString& Text, ESelvaCompanionOrder& Out);
	/** Nom d'un survivant reconnu sans tenir compte de la casse (None sinon). */
	SELVA_API FName ParseSurvivor(const FString& Text);
}
