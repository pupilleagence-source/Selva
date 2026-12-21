// Selva - fiche d'un type d'ennemi (Data Asset).
//
// Une fiche décrit un type (Greffé, Couronné...) : vie, vitesses, sens, attaque, apparence
// provisoire, StateTree. Les valeurs se règlent dans un Data Asset sans toucher au code.
// Sans asset, GetDefaultGreffe() fournit la fiche du Greffé définie en code (lot 1).
//
// Lot 2 : réaction à la lampe, à la torche et au feu ; comportements Veilleur (figé par le faisceau)
// et Souriant (fige sous le regard, fonce dès qu'on le quitte des yeux). Fiches en code : Greffé,
// Veilleur, Souriant (GetBuiltIn), désignées sur le réseau par leur nom.
// Prévu pour les lots suivants : palier minimal de sortie en surface, rôles de groupe, courbes coop.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SelvaEnemyArchetype.generated.h"

class UStateTree;
class USoundBase;

/** Réaction à une source de lumière ou de feu (lu à partir du lot 2). */
UENUM(BlueprintType)
enum class ESelvaLightReaction : uint8
{
	Indifferent,
	Attracted,   // vient vers la source
	BacksAway,   // recule d'un pas puis revient
	Avoids,      // ne traverse pas, contourne
	Flees,
	FreezesInBeam
};

/** Cerveau de base d'un type. */
UENUM(BlueprintType)
enum class ESelvaEnemyBehavior : uint8
{
	Hunter,   // rôde, crie, chasse, frappe (Greffé)
	Watcher,  // chasse comme un Greffé, mais se fige dans le faisceau d'une lampe (Veilleur)
	Smiler,   // se fige sous le regard d'un joueur marqué, fonce dès qu'on le quitte des yeux (Souriant)
	Crawler,  // araignée par à-coups, chasse par deux, spores quand on le touche (Entrelacs)
	Stump,    // lent, s'enracine, attrape tout à 4 m, bras à couper un par un (Souche)
	Blind,    // aveugle : s'arrête pour écouter, puis charge le moindre bruit ; sonné s'il charge un mur (Couronné)
	Hanging,  // pendu au plafond parmi des formes inertes, tombe sur un joueur seul et l'étreint (Pendus)
	Drowned   // flotte face dans l'eau, se redresse au passage, nage vite et tire le plongeur au fond (Noyés)
};

/** Forme simple de l'apparence provisoire. */
UENUM(BlueprintType)
enum class ESelvaShapeKind : uint8
{
	Sphere,
	Cylinder,
	Cube,
	Cone
};

/** Une forme provisoire attachée à un os (main du Veilleur, sourire du Souriant...). */
USTRUCT(BlueprintType)
struct FSelvaShapeSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") ESelvaShapeKind Shape = ESelvaShapeKind::Sphere;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FName Bone;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FRotator Rotation = FRotator::ZeroRotator;
	/** Échelle de la forme de 100 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FVector Scale = FVector(0.1f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FLinearColor Color = FLinearColor(0.3f, 0.25f, 0.2f);
	/** Lumineux (yeux) : couleur émise sans éclairage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") bool bUnlit = false;
	/** Rotation ajoutée quand le mutant est figé par la lumière (doigts qui se referment). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FRotator FrozenRotation = FRotator::ZeroRotator;
	/** Ordre de fermeture (doigt par doigt) : délai avant de bouger (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") float FrozenDelay = 0.f;
	/** Pivot : la forme tourne autour de l'os (Location) puis est décalée de Offset le long de son axe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FVector Offset = FVector::ZeroVector;
	/** Partie du corps : « arm » (bras qu'on coupe, dans l'ordre), « fungus » (champignon qui brûle). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FName Part;
};

/** Une racine provisoire attachée à un os du mannequin (forme simple : cylindre). */
USTRUCT(BlueprintType)
struct FSelvaRootSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FName Bone;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FRotator Rotation = FRotator::ZeroRotator;
	/** Échelle du cylindre de 100 cm (X/Y = épaisseur, Z = longueur). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FVector Scale = FVector(0.03f, 0.03f, 0.3f);
};

UCLASS(BlueprintType)
class SELVA_API USelvaEnemyArchetype : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Fiche du Greffé provisoire, définie en code (utilisée quand aucun asset n'est donné). */
	static USelvaEnemyArchetype* GetDefaultGreffe();

	/** Fiches définies en code : « greffe », « veilleur », « souriant », « entrelacs », « souche », « couronne »..., « enracine » (humain, pas un mutant). Null si inconnu. */
	static USelvaEnemyArchetype* GetBuiltIn(FName Id);

	/** Nom de la fiche en code (vide pour un asset). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FName BuiltInId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Comportement") ESelvaEnemyBehavior Behavior = ESelvaEnemyBehavior::Hunter;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi") FText DisplayName;

	// --- Corps ---------------------------------------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Corps", meta = (ClampMin = "1")) float MaxHealth = 60.f;
	/** Taille en cm (le mannequin mesure 180 cm ; mis à l'échelle). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Corps", meta = (ClampMin = "100")) float Height = 180.f;
	/** Mutant « impressionnant » (Blindé, Veilleur...) : un seul à la fois (directeur, lot 3). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Corps") bool bImpressive = false;
	/** Épaisseur relative (le Veilleur est très mince : 0,6). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Corps", meta = (ClampMin = "0.2")) float BodyWidthScale = 1.f;
	/** Multiplicateurs de dégâts par os touché (dos du Blindé, cou du Souffleur...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Corps") TMap<FName, float> DamageZones;

	// --- Déplacement ---------------------------------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Déplacement") float WalkSpeed = 140.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Déplacement") float RunSpeed = 430.f;
	/** Accélération max (cm/s²). Le Souriant atteint son sprint presque d'un coup. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Déplacement") float MaxAcceleration = 2048.f;
	/** Rayon de rôde autour du point d'apparition (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Déplacement") float WanderRadius = 1500.f;
	/** Pause entre deux points de rôde (s, min et max) : le geste d'ancienne vie s'y jouera. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Déplacement") FVector2D WanderPause = FVector2D(2.f, 5.f);

	// --- Sens ----------------------------------------------------------------------------
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float SightRadius = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float LoseSightRadius = 3000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float PeripheralVisionAngle = 70.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float HearingRange = 2000.f;
	/** Durée pendant laquelle une cible non perçue reste en mémoire (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float TargetMemory = 6.f;
	/** Distance à laquelle le cri d'alerte prévient les autres mutants (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float AlertRadius = 3000.f;
	/** Durée du cri d'alerte, immobile face à la cible (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sens") float AlertDuration = 0.7f;

	// --- Attaque -------------------------------------------------------------------------
	/** Portée du coup, du bord de la capsule au centre de la cible (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float AttackRange = 130.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float AttackDamage = 12.f;
	/** Temps entre le début du geste et l'impact : laisse au joueur le temps de reculer (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float AttackWindup = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float AttackRecovery = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float AttackCooldown = 1.6f;
	/** Sonné après un coup reçu (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Attaque") float StaggerDuration = 0.4f;

	// --- Lumière et feu (lot 2) ------------------------------------------------------------
	/** Lampe torche d'un joueur : Attracted = vient voir de loin ce qui brille (sans le voir lui). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") ESelvaLightReaction LampReaction = ESelvaLightReaction::Attracted;
	/** Torche brandie par un joueur : BacksAway = recule d'un pas quand elle est trop près, puis revient. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") ESelvaLightReaction TorchReaction = ESelvaLightReaction::BacksAway;
	/** Feu de camp : Avoids = n'entre jamais dans sa lueur, rôde au bord. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") ESelvaLightReaction FireReaction = ESelvaLightReaction::Avoids;
	/** Distance à laquelle une lampe attire (multiplie la portée de la lampe, la nuit en plus). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") float LampAttractMultiplier = 1.f;
	/** Distance à laquelle la torche brandie fait reculer (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") float TorchBackAwayDistance = 260.f;
	/** Rôde au bord du feu à cette distance au-delà de sa lueur (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Lumière") float FireProwlMargin = 150.f;

	// --- Souriant (lot 2, provisoire) ------------------------------------------------------------
	/** Vitesse du sprint quand plus aucun joueur marqué ne le regarde (cm/s ; 2000 = 20 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Souriant") float SprintSpeed = 2000.f;
	/** Délai entre la fin du regard et le départ (couvre la latence réseau, s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Souriant") float DepartDelay = 0.15f;
	/** Contact : dégâts (la saisie et la mise à terre arrivent avec le lot 4). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Souriant") float ContactDamage = 35.f;
	/** Après un contact, il reste en place avant de recommencer (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Souriant") float ContactCooldown = 3.f;

	// --- Bestiaire provisoire : Entrelacs et Souche ---------------------------------------------
	/** Cache le mannequin : le corps n'est fait que des formes de la fiche. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bHideMannequin = false;
	/** Un coup reçu libère un nuage de spores (vue brouillée, toux qui s'entend), tant que les
	 *  champignons n'ont pas brûlé. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bSporesOnHit = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SporeRadius = 350.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SporeDuration = 8.f;
	/** Temps minimal entre deux nuages (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SporeCooldown = 4.f;
	/** Les spores réveillent les mutants à cette distance et les envoient sur l'agresseur (0 = non). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SporeWakeRadius = 0.f;
	/** Course par à-coups : vitesse des bonds (0 = course normale), durée des bonds et des arrêts (s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float BurstSpeed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") FVector2D BurstTime = FVector2D(0.3f, 0.6f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") FVector2D BurstPause = FVector2D(0.2f, 0.5f);
	/** Bras qu'on coupe un par un (0 = aucun) : un coup de face coupe un bras au lieu de blesser. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") int32 ArmCount = 0;
	/** Un bras repousse toutes les ArmRegrowTime secondes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float ArmRegrowTime = 20.f;
	/** Saisie : le joueur touché est tiré vers le mutant (cm/s ; 0 = simple coup). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float GrabPull = 0.f;
	/** S'enracine (ne bouge plus) quand sa cible est à sa portée plus cette marge (cm ; négatif = jamais). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float RootMargin = -1.f;

	// --- Bestiaire, lot 7 ---------------------------------------------------------------------
	/** Grimpe aux murs et au plafond pour tomber sur sa cible (Entrelacs). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bClimbs = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float ClimbSpeed = 420.f;
	/** Ne se blesse que frappé de face par un joueur qui le regarde (Souriant). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bFaceOnKill = false;
	/** Fait jaillir un mur de racines derrière sa cible pour couper la galerie (s ; 0 = jamais). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float RootWallCooldown = 0.f;
	/** N'entend que les voix (ni pas, ni tirs) (Souffleur). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bHearsOnlyVoice = false;
	/** Un coup à la nuque le fait taire et fuir (Souffleur). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bFleesOnNeckHit = false;
	/** Dégâts reçus de face et de dos (Blindé : carapace devant, réservoir fragile derrière). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float FrontDamageScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float BackDamageScale = 1.f;
	/** Casse les barricades (dégâts par coup sur une barricade ; 0 = la contourne). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float BarricadeDamage = 0.f;
	/** Crache sur les feux proches pour les éteindre (Gorgé). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bSpitsOnLights = false;
	/** À sa mort, sa sève éteint les feux dans ce rayon (cm ; 0 = rien) (Gorgé). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SapBurstRadius = 0.f;
	/** Enterré dans la boue : invisible, surgit sous un joueur qui court et le tire par la cheville (Fouisseur). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bBuried = false;
	/** Suit le groupe, se fige quand on se retourne, attaque le dernier de la file (Cinquième). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") bool bMimic = false;
	/** Pond des cocons qui éclosent en Greffés si on ne les brûle pas (s entre deux ; 0 = jamais) (Porteuse). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float CocoonInterval = 0.f;
	/** Vitesse de nage (cm/s) (Noyés). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Bestiaire") float SwimSpeed = 300.f;

	// --- Progression (lots 3 et 8) ------------------------------------------------------------
	/** Palier de sortie en surface à partir duquel ce type peut sortir (0 = jamais avant le palier 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Progression") int32 MinSurfaceTier = 1;

	// --- Comportement ----------------------------------------------------------------------
	/** StateTree du type (schéma AI). Vide : cerveau natif en C++ (rôder, chasser, frapper). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Comportement") TObjectPtr<UStateTree> StateTree;

	// --- Sons signature (provisoires, vides par défaut) ------------------------------------------
	/** Humain silencieux (Enracinés) : aucune voix de mutant (souffles, rires, chuchotements, cris). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sons") bool bSilent = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sons") TObjectPtr<USoundBase> AlertSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sons") TObjectPtr<USoundBase> AttackSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sons") TObjectPtr<USoundBase> HurtSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Sons") TObjectPtr<USoundBase> DeathSound;

	// --- Apparence provisoire ------------------------------------------------------------------
	/** Couleur unie du mannequin (vêtements boueux). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") FLinearColor BodyColor = FLinearColor(0.11f, 0.10f, 0.07f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") FLinearColor RootColor = FLinearColor(0.16f, 0.09f, 0.04f);
	/** Racines qui sortent des manches, du col et de la bouche. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") TArray<FSelvaRootSpec> Roots;
	/** Os cachés (bras du Veilleur, tête remplacée...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") TArray<FName> HiddenBones;
	/** Formes ajoutées (main à yeux du Veilleur, sourire du Souriant...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") TArray<FSelvaShapeSpec> Shapes;
	/** Lampe frontale toujours allumée (signature du Greffé). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") bool bHeadLamp = true;
	/** Lumens. Les cartes sont éclairées à petite échelle (soleil de midi vers 9 lux) : une valeur
	 *  « réelle » de 2500 brûle toute l'image dès que le Greffé fait face au joueur. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") float HeadLampIntensity = 90.f;
	/** Vitesse de lecture des animations : des gestes humains un peu trop lents ou trop rapides. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") float WalkPlayRate = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Ennemi|Apparence") float AttackPlayRate = 1.6f;
};
