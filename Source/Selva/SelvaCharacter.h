// Selva - personnage joueur à la première personne, répliqué.
//
// Réseau : le mouvement passe par UCharacterMovementComponent, qui gère déjà la prédiction côté
// client et la correction par le serveur (l'hôte a l'autorité).
// Actions du prototype S0 (toutes validées par le serveur) :
//   Clic gauche : frapper l'arbre visé  -> Server_ChopTree
//   E           : ramasser la bûche visée -> Server_PickupLog ; la roche visée (à deux mains, 2 au plus,
//                 jamais avec des bûches) -> Server_PickupRock
//   B           : livre de construction (onglets Abris, Murs et sols, Feu et repos, Stockage ; coût
//                 affiché). Souris / molette : choisir, F : onglet suivant, clic gauche ou E : choisir,
//                 clic droit ou B : fermer. La structure choisie donne un aperçu fantôme (vert = valide,
//                 rouge = refusé) qui suit la visée. Molette / R : tourner. F : structure suivante.
//                 Clic gauche : poser le PLAN (gratuit) -> Server_PlaceStructure. Clic droit ou B : quitter.
//   E sur un chantier : y déposer une ressource -> Server_DepositToSite (pièce par pièce : bûches
//                 portées, bâtons et pierres de l'inventaire)
//   E sur une structure terminée : ranger / reprendre une bûche (râtelier), ouvrir / fermer (porte),
//                 se reposer (couchage) -> Server_UseStructure
//   C maintenu sur un chantier : l'annuler ; sur une structure terminée : la démonter (ressources
//                 rendues au sol) -> Server_CancelSite
//   G           : poser une bûche (ou une roche) portée devant soi -> Server_DropLog ; G maintenu puis
//                 relâché : la lancer (jusqu'à 7 m dans la direction visée, moins pour une roche) -> Server_ThrowLog
//   E sur un objet : le ramasser dans l'inventaire ; Tab objet suivant, Q utiliser (manger,
//                 boire, se soigner), X lâcher, I examiner (souris : tourner). Voir USelvaInventoryComponent.
//   Maj gauche  : sprint (coûte de l'endurance, décidé par le serveur, voir USelvaSurvivalComponent)
//   V           : menu de fabrication (recettes, ingrédients possédés / requis) ; E ou clic sur
//                 « Fabriquer », clic droit ou V : fermer. Voir USelvaCraftingComponent.
//   E sur un feu de camp terminé : reprendre ce qui est cuit, poser la viande crue sélectionnée,
//                 allumer (briquet), ajouter une bûche ou un bâton. Voir USelvaCampfireComponent.
//   Q sur une arme ou un outil (lance, massue, hache en pierre, couteau, arc) : la prendre en main,
//                 Q de nouveau : la ranger (hache de pompier). Clic gauche : frapper une créature
//                 ou un arbre ; arc : maintenir pour bander, relâcher pour tirer. Voir USelvaCombatComponent.
//
// Bûches portées : 2 au maximum ; la vitesse de marche passe à x0,85 puis x0,70, calculée des deux
// côtés (client et serveur) à partir du nombre répliqué dans le PlayerState.
// Chaque RPC de construction est revalidée par le serveur (pion valide, cible valide et non
// supprimée, portée, cadence 10/s, 32 plans max, 0,3 s entre deux poses) ; un refus est renvoyé
// au client (Client_ActionResult) et affiché dans le HUD.
//
// Entrées : Enhanced Input. Les actions et le contexte peuvent être assignés dans un Blueprint
// enfant ; s'ils sont vides, des valeurs par défaut sont créées en code.

#pragma once

#include "CoreMinimal.h"
#include "Scalability.h"
#include "GameFramework/Character.h"
#include "SelvaBodyAnimInstance.h"
#include "SelvaCharacter.generated.h"

class ASelvaLog;
class ASelvaRock;
class ASelvaBuildSite;
class USelvaStructureRecipe;
class ASelvaTree;
class ASelvaEnemyCharacter;
class USelvaSurvivalComponent;
class USelvaInventoryComponent;
class USelvaCarriedLogsComponent;
class USelvaCraftingComponent;
class USelvaCombatComponent;
class USelvaEquipmentComponent;
class USelvaSwimComponent;
class ASelvaItemPickup;
class ASelvaAnimal;
class ASelvaArrow;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USoundBase;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMeshComponent;
class UAnimSequenceBase;
class UBlendSpace;
class UPoseableMeshComponent;
class UChildActorComponent;
struct FInputActionValue;

UCLASS()
class SELVA_API ASelvaCharacter : public ACharacter
{
	GENERATED_BODY()

	/** Le contrôleur ferme le livre quand il ouvre un autre panneau (sac, carte). */
	friend class ASelvaPlayerController;

public:
	/** Attente debout du corps animé (nullptr si absente : le corps marche sur place à l'arrêt). */
	const UAnimSequenceBase* GetIdleAnim() const { return IdleAnim; }

	ASelvaCharacter(const FObjectInitializer& ObjectInitializer);

	/** Change la qualité graphique ; vers Épique depuis Bas ou Moyen, passe par Élevé (plantage GPU sinon). */
	static void ApplyQualityLevelsSafe(UWorld* World, const Scalability::FQualityLevels& Levels);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UCameraComponent* GetFirstPersonCamera() const { return FirstPersonCamera; }
	/** Bras de la vue subjective (pose calculée). */
	UPoseableMeshComponent* GetFirstPersonArms() const { return FirstPersonArms; }
	/** Remontée des mains selon le tangage (rotation autour d'ArmsPitchPivot, repère caméra). */
	FTransform GetArmsRevealTransform() const
	{
		const FQuat Q = FRotator(ArmsReveal, 0.f, 0.f).Quaternion();
		return FTransform(Q, ArmsPitchPivot - Q.RotateVector(ArmsPitchPivot));
	}
	USelvaSurvivalComponent* GetSurvival() const { return Survival; }
	USelvaInventoryComponent* GetInventory() const { return Inventory; }
	USelvaCraftingComponent* GetCrafting() const { return Crafting; }
	USelvaCombatComponent* GetCombat() const { return Combat; }
	USelvaEquipmentComponent* GetEquipment() const { return Equipment; }
	class USelvaGpsComponent* GetGps() const { return Gps; }

	/** Vue subjective : balancement courant des mains (repère caméra, cm). */
	FVector GetArmsSway() const { return ArmsSway; }
	/** Vue subjective : un point du repère caméra déplacé comme les mains quand on regarde en bas. */
	FVector RevealArmsPoint(const FVector& PointInCamera) const
	{
		return ArmsPitchPivot + FRotator(ArmsReveal, 0.f, 0.f).RotateVector(PointInCamera - ArmsPitchPivot);
	}
	FRotator GetArmsRevealRotation() const { return FRotator(ArmsReveal, 0.f, 0.f); }
	/**
	 * Repère de la paume gauche dans le repère de l'os hand_l (pose de référence) : origine aux
	 * jointures (middle_01_l), X = hors de la paume, Z = vers l'index, Y = vers le poignet.
	 * Faux tant que les bras animés n'ont pas été lus (ou sans ces os).
	 */
	bool GetLeftPalmFrame(FTransform& Out) const { Out = LeftPalmFrame; return bHasLeftPalmFrame; }
	/** Même repère, pour n'importe quel squelette (corps vu par les autres joueurs). */
	static bool ComputeLeftPalmFrame(const FReferenceSkeleton& Ref, FTransform& Out);

	/** Le gilet et ses plaques réduisent les dégâts reçus (serveur). */
	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;
	/** Menu de fabrication ouvert (joueur local). */
	bool IsCraftMenuOpen() const;

	// --- État local pour le HUD ---------------------------------------------------------
	ASelvaTree* GetAimedTree() const { return AimedTree.Get(); }
	ASelvaLog* GetAimedLog() const { return AimedLog.Get(); }
	ASelvaRock* GetAimedRock() const { return AimedRock.Get(); }
	ASelvaItemPickup* GetAimedPickup() const { return AimedPickup.Get(); }
	/** Plante de la carte visée (fougère, arbuste, palmier, arbre), instance comprise ; nullptr si aucune. */
	UInstancedStaticMeshComponent* GetAimedFoliage(int32& OutIndex) const { OutIndex = AimedFoliageIndex; return AimedFoliage.Get(); }
	/** Carcasse d'animal visée (E maintenu : dépecer). */
	ASelvaAnimal* GetAimedCarcass() const { return AimedCarcass.Get(); }
	/** Flèche plantée dans le décor visée (E : la reprendre). */
	ASelvaArrow* GetAimedArrow() const { return AimedArrow.Get(); }

	/** Joueur local : lance le coup de l'arme en main (après la charge du clic, voir USelvaCombatComponent). */
	void StartMeleeSwing();
	ASelvaBuildSite* GetAimedSite() const { return AimedSite.Get(); }
	bool IsInBuildMode() const { return bBuildMode; }
	/** Livre de construction ouvert, onglet et ligne en surbrillance. */
	bool IsBookOpen() const { return bBookOpen; }
	int32 GetBookCategory() const { return BookCategory; }
	int32 GetBookIndex() const { return BookIndex; }
	/** Progression (0..1) du lancer de bûche (G maintenu). */
	float GetThrowCharge() const;
	bool IsBuildPlacementValid() const { return bGhostValid; }
	const FString& GetBuildPlacementReason() const { return GhostReason; }
	USelvaStructureRecipe* GetSelectedRecipe() const;
	/** Dernier refus du serveur (ou message local) à afficher, vide si expiré. */
	FString GetActionMessage() const;
	/** Progression (0..1) de l'annulation maintenue sur le chantier visé. */
	float GetCancelProgress() const { return bCancelHeld ? FMath::Clamp(CancelHeldTime / CancelHoldDuration, 0.f, 1.f) : 0.f; }

	/**
	 * Recettes supplémentaires (Data Assets). Le livre de construction contient déjà tout le catalogue
	 * (SelvaBuildCatalog : recettes en code + tous les assets du projet) ; cette liste reste pour compatibilité.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	TArray<TSoftObjectPtr<USelvaStructureRecipe>> BuildRecipes;

	/** Durée de maintien de G au-delà de laquelle la bûche est lancée au lieu d'être posée (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float ThrowHoldDuration = 0.35f;

	/** Portée maximale d'un lancer de bûche (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float ThrowRange = 700.f;

	/** Endurance rendue par un repos sur un couchage, et délai minimum entre deux repos (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float RestStamina = 100.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float RestInterval = 60.f;

	/** Durée de maintien de C pour annuler un chantier (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float CancelHoldDuration = 1.0f;

	/** Portée des actions (frapper, ramasser), en cm depuis la caméra. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	float InteractRange = 300.f;

	/** Dégâts d'un coup sur un arbre. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	float ChopDamage = 25.f;

	/** Dégâts d'un coup de hache sur un ennemi (Greffé : 60 PV, soit 3 coups). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	float EnemyHitDamage = 20.f;

	/** Endurance coûtée par un coup sur un arbre (refusé si elle manque). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	float ChopStaminaCost = 8.f;

	/** Vitesse de marche sans charge (cm/s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	float BaseWalkSpeed = 500.f;

	/** Vitesse de nage de base (cm/s), plus lente qu'à pied. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Nage")
	float BaseSwimSpeed = 260.f;

	/** Multiplicateur de vitesse selon le nombre de bûches portées (index = nombre). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	TArray<float> CarrySpeedFactors = { 1.f, 0.85f, 0.70f };

	/** Multiplicateur de vitesse selon le nombre de roches portées (plus lourdes qu'une bûche). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Actions")
	TArray<float> RockCarrySpeedFactors = { 1.f, 0.78f, 0.60f };

	/** Portée d'un lancer de roche, en part de ThrowRange (une roche pèse plus lourd). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float RockThrowRangeFactor = 0.55f;

	/** Plans (chantiers non terminés) autorisés en même temps dans la partie. */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	int32 MaxPlansInProgress = 32;

	/** Délai minimum entre deux poses de plan par le même joueur (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Construction")
	float MinPlaceInterval = 0.3f;

	// --- Vue subjective : bras et hache (réglables en jeu depuis l'éditeur) -----------------
	// Positions exprimées dans le repère de la caméra : X vers l'avant, Y vers la droite, Z vers le haut.

	/** Position du modèle (origine aux pieds) par rapport à la caméra. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector ArmsOffset = FVector(0.f, 0.f, -160.f);

	/** Au repos la main droite reste sous le bord de l'écran : seul le haut de l'outil dépasse. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector RightHandLocation = FVector(38.f, 21.f, -34.f);

	/** Rotation ajoutée à la main droite (repère de l'os). */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator RightHandRotation = FRotator(0.f, 0.f, -60.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector RightElbowHint = FVector(0.f, 45.f, -60.f);

	/** Au repos la main gauche pend hors de l'image. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector LeftHandLocation = FVector(30.f, -22.f, -46.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator LeftHandRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector LeftElbowHint = FVector(0.f, -45.f, -60.f);

	/**
	 * Part du tangage de la caméra que suivent les bras (1 = collés à la caméra). En dessous de 1,
	 * regarder vers le bas fait remonter les mains dans l'image, comme si elles tenaient au corps.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective", meta = (ClampMin = "0", ClampMax = "1"))
	float ArmsPitchFollow = 0.45f;

	/** Pivot de cette rotation (hauteur des épaules), repère caméra. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector ArmsPitchPivot = FVector(0.f, 0.f, -20.f);

	/** Remontée maximale des mains quand on regarde vers le bas, descente maximale vers le haut (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	float ArmsRevealMaxUp = 45.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	float ArmsRevealMaxDown = 12.f;

	/** Coup à deux mains : place de la main gauche sur le manche, dans le repère de l'os de la main droite. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector LeftGripOffset = FVector(0.f, 0.f, -14.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator LeftGripRotation = FRotator(180.f, 0.f, 0.f);

	/** Rotation appliquée à chaque phalange (doigts refermés sur le manche). */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator RightFingerCurl = FRotator(0.f, -55.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator RightThumbCurl = FRotator(0.f, -20.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator LeftFingerCurl = FRotator(0.f, -30.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator LeftThumbCurl = FRotator(0.f, -10.f, 0.f);

	/** Prise de la hache dans la main droite (repère de l'os hand_r). */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector AxeLocation = FVector(-8.f, 0.f, -48.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator AxeRotation = FRotator(0.f, 180.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	float AxeScale = 100.f;

	/** Coup de hache : main droite en fin d'armé puis à l'impact. */
	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector SwingWindUpLocation = FVector(30.f, 32.f, -12.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator SwingWindUpRotation = FRotator(0.f, 0.f, -35.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FVector SwingStrikeLocation = FVector(48.f, 14.f, -18.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	FRotator SwingStrikeRotation = FRotator(0.f, 0.f, 40.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Vue subjective")
	float SwingDuration = 0.6f;

	/** Réglage : fige le coup de hache à cette progression (0..1). Négatif = normal. */
	UPROPERTY(EditAnywhere, Transient, Category = "Selva|Vue subjective")
	float DebugSwingAlpha = -1.f;

	/** Réglage : force la prise à deux mains (0..1). Négatif = normal (pendant le coup seulement). */
	UPROPERTY(EditAnywhere, Transient, Category = "Selva|Vue subjective")
	float DebugTwoHand = -1.f;

	/** Serveur : lâche au sol toutes les bûches et roches portées (ex. déconnexion, mort). */
	void DropAllCarriedLogs();
	/** Serveur : lâche seulement les bûches et roches portées (pas l'inventaire), ex. en entrant dans l'eau. */
	void DropCarriedLoads();

	/** Serveur : pose Count bûches au sol autour du personnage (sans toucher à celles qu'il porte). */
	void DropLogsOnGround(int32 Count);


protected:
	//~ Begin APawn / ACharacter
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	//~ End APawn / ACharacter

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void PrimaryAction();   // clic gauche
	void PrimaryReleased(); // clic gauche relâché (arc)
	void Interact();        // E
	void ToggleBuildMode(); // B
	void ExitBuildMode();   // clic droit
	void SecondaryReleased(); // clic droit relâché (fin de la parade)
	void InteractReleased();  // E relâché (dépeçage interrompu)
	void Dodge();             // Alt gauche : esquive
	void RotateBuild(const FInputActionValue& Value); // molette / R
	void NextRecipe();      // F
	void CancelHoldStarted();   // C enfoncé
	void CancelHoldReleased();  // C relâché
	void DropLog();             // G enfoncé
	void DropLogReleased();     // G relâché : pose, ou lance si maintenu
	void CrouchStarted();       // Ctrl gauche enfoncée : accroupi (boyaux de grotte)
	void CrouchReleased();
	void SprintStarted();       // Maj gauche enfoncée
	void SprintReleased();      // Maj gauche relâchée
	void UseItem();             // Q
	void DropItem();            // X
	void NextItem();            // Tab
	void InspectItem();         // I
	void ToggleCraftMenu();     // V

	// --- RPC serveur (le client demande, le serveur vérifie et applique) -----------------
	UFUNCTION(Server, Reliable)
	void Server_ChopTree(ASelvaTree* Tree);

	UFUNCTION(Server, Reliable)
	void Server_HitEnemy(ASelvaEnemyCharacter* Enemy);

	/** Coup sur une plante de la carte (USelvaFoliageSubsystem), désignée par sa clé réseau. */
	UFUNCTION(Server, Reliable)
	void Server_CutFoliage(FName FoliageOwner, FName FoliageComponent, int32 Index);

	UFUNCTION(Server, Reliable)
	void Server_PickupLog(ASelvaLog* Log);

	/** E sur une roche : la prendre à deux mains. */
	UFUNCTION(Server, Reliable)
	void Server_PickupRock(ASelvaRock* Rock);

	UFUNCTION(Server, Reliable)
	void Server_DepositToSite(ASelvaBuildSite* Site);

	UFUNCTION(Server, Reliable)
	void Server_CancelSite(ASelvaBuildSite* Site);

	/** E sur une structure terminée (râtelier, porte, couchage). */
	UFUNCTION(Server, Reliable)
	void Server_UseStructure(ASelvaBuildSite* Site);

	/** E sur une structure v2 (coffre, séchoir, eau, piège) : objet choisi dans le sac, variante (accroupi). */
	UFUNCTION(Server, Reliable)
	void Server_UseStructureEx(ASelvaBuildSite* Site, FName ItemId, bool bAlt);

	/** E sur une structure abîmée : une unité de sa ressource principale la répare. */
	UFUNCTION(Server, Reliable)
	void Server_RepairStructure(ASelvaBuildSite* Site);

	/** Recette par identifiant (catalogue), point visé (arrondi au cm par FVector_NetQuantize) et lacet en degrés entiers. */
	UFUNCTION(Server, Reliable)
	void Server_PlaceStructure(FName RecipeId, FVector_NetQuantize DesiredPoint, int16 YawDegrees);

	/** Lance une bûche portée dans la direction visée. */
	UFUNCTION(Server, Reliable)
	void Server_ThrowLog(FVector_NetQuantizeNormal Direction);

	UFUNCTION(Server, Reliable)
	void Server_DropLog();

	/** Le serveur informe le client du résultat (refus) d'une action. */
	UFUNCTION(Client, Reliable)
	void Client_ActionResult(ESelvaActionResult Result);

public:
	/** Le serveur affiche un message neutre au joueur (ex. « Partie sauvegardée »). */
	UFUNCTION(Client, Reliable)
	void Client_ShowNotice(const FString& Text);

protected:

	/** Débogage (vide en build final) : commandes serveur de test et de mesure. */
	UFUNCTION(Server, Reliable)
	void Server_DebugCommand(const FString& Command);

	/** Tests de la construction v2 (SelvaConstructionTests.cpp). */
	friend struct FSelvaConstructionTestAccess;
	friend struct FSelvaRockTestAccess;
	friend struct FSelvaFoliageTestAccess;

	/** Son joué chez tout le monde (cosmétique). */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlaySound(USoundBase* Sound, FVector_NetQuantize Location);

	/** Souffle d'un coup donné chez ce joueur : le serveur le fait entendre aux autres. */
	UFUNCTION(Server, Unreliable)
	void Server_SwingSound(bool bHeavy);
	float LastSwingSoundServerTime = -100.f;

public:
	/** Serveur : geste du corps vu par tout le monde (coup, récolte, construction), provisoire. */
	void PlayBodyGesture(ESelvaBodyGesture Gesture);

protected:
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_BodyGesture(ESelvaBodyGesture Gesture);

	/** Caméra à hauteur des yeux, pilotée par la rotation du contrôleur. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Caméra")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	/** Corps provisoire (forme simple du moteur) visible par les AUTRES joueurs uniquement. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<UStaticMeshComponent> PlaceholderBody;

	/** Bras du personnage vus par leur propriétaire seulement, posés en C++ (pas d'Animation Blueprint). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<UPoseableMeshComponent> FirstPersonArms;

	/** Hache tenue en vue subjective (propriétaire seulement). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<UMeshComponent> FirstPersonAxe;

	/** Hache dans la main du corps, vue par les autres joueurs. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<UMeshComponent> BodyAxe;

	/** Elio (BP_Elio) : le corps vu de l'extérieur, qui suit le corps animé caché par reciblage. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<UChildActorComponent> ElioBody;

	/** Remplace le corps vu de l'extérieur par Elio (Selva.Corps.Elio, 1 par défaut). */
	void SetupElioBody();

	/** Corps d'Elio (composant Body de BP_Elio). */
	TWeakObjectPtr<USkeletalMeshComponent> ElioBodyMesh;

	/** Fait passer les objets tenus des mains du corps caché à celles d'Elio. */
	void MoveHeldItemsToElio();

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> PrimaryActionInput;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> BuildAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> ExitBuildAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> RotateBuildAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> NextRecipeAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> CancelSiteAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> DropLogAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> UseItemAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> DropItemAction;

	/** Esquive (Alt gauche). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> DodgeAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> NextItemAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> InspectAction;

	/** Accroupi (maintenu). Créée par défaut : Ctrl gauche. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Input")
	TObjectPtr<UInputAction> CrouchAction;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Entrées")
	TObjectPtr<UInputAction> CraftAction;

	/** Fabrication, feu de camp, torche, gourde. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Inventaire")
	TObjectPtr<USelvaCraftingComponent> Crafting;

	/** Objet en main et combat (corps à corps, arc). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Combat")
	TObjectPtr<USelvaCombatComponent> Combat;

	/** Équipement : traîneau, gilet, harpon, grappin, lance-flammes, armes à feu. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Équipement")
	TObjectPtr<USelvaEquipmentComponent> Equipment;

	/** GPS tenu dans la main gauche (M). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|GPS")
	TObjectPtr<class USelvaGpsComponent> Gps;

	/** Inventaire (serveur autoritaire, répliqué au propriétaire). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Inventaire")
	TObjectPtr<USelvaInventoryComponent> Inventory;

	/** Bûches portées visibles sur l'épaule (visuel local). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Visuel")
	TObjectPtr<USelvaCarriedLogsComponent> CarriedLogs;

	/** Vie, faim, soif, endurance (serveur autoritaire, répliqué). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva|Survie")
	TObjectPtr<USelvaSurvivalComponent> Survival;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Selva")
	TObjectPtr<USelvaSwimComponent> Swim;

	/** Sensibilité de la souris / du stick droit. */
	UPROPERTY(EditAnywhere, Category = "Selva|Entrées", meta = (ClampMin = "0.01"))
	float LookSensitivity = 1.0f;

	// --- Corps animé vu par les autres joueurs et compagnons (mannequin Epic du moteur) --------
	// Animé sans Animation Blueprint, PROVISOIRE : USelvaBodyAnimInstance (C++) mêle marche/course,
	// accroupi, saut, chute, mort et postures (à terre, ligoté, pendu, relever un allié) d'après
	// l'état répliqué, et trace en code les gestes de travail (Multicast_BodyGesture).

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> JumpAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> FallAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> CrouchIdleAnim;

	/** Attente debout (à l'arrêt, au lieu de la marche sur place du blend space). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> IdleAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> CrouchWalkAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	TObjectPtr<UAnimSequenceBase> DeathAnim;

	/** Vitesse (cm/s) de la marche accroupie telle qu'animée (cadence des pas). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Visuel")
	float CrouchWalkAnimSpeed = 150.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> PickupSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> BuildSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> DeniedSound;

private:
	void UpdateBodyAnimation();
	/** Test : posture imposée aux autres corps sur cette machine (commande « bodyforce »). */
	static int32 DebugBodyPosture;
	static int32 DebugFrozenGesture;
	static float DebugFrozenGestureT;

	/** Crée en mémoire les actions et le contexte d'entrée par défaut s'ils ne sont pas assignés. */
	void EnsureDefaultInput();

	/** Joueur local : met à jour la cible visée (arbre / bûche) et l'aperçu de construction. */
	void UpdateAim();
	/** Ramassage facilité : objet, bûche ou roche proches de la ligne de visée (cône), à vue. */
	void UpdatePickupAssist(const FVector& Start, const FVector& Direction);
	/** Coup sur la plante visée (si rien d'autre ne l'a pris). Vrai si un coup est parti. */
	bool CutAimedFoliage();
	float LastPickupAssistTime = -100.f;
	float LastFoliageCutServerTime = -100.f;
	TWeakObjectPtr<AActor> PickupAssistActor;
	void UpdateBuildGhost();
	void DestroyGhost();

	/** Point de vue utilisé pour la visée (caméra). */
	void GetAimPoint(FVector& OutStart, FVector& OutDirection) const;

	/** Vitesse de marche selon la charge (client et serveur, depuis le nombre répliqué). */
	void UpdateCarrySpeed();

	/** Serveur : validation commune des RPC (pion vivant, cadence). Envoie le refus au client. */
	bool ServerCheckAction();

	/** Affiche localement un message (refus prévisible sans attendre le serveur). */
	void ShowLocalMessage(ESelvaActionResult Result);
	void ShowLocalText(const FString& Text, bool bDenied = true);

	// --- Livre de construction (local) ---------------------------------------------------
	void OpenBook();
	void CloseBook();
	void BookMove(int32 Delta);
	void BookNextCategory();
	/** Choisit la recette en surbrillance et passe en mode pose. */
	void BookChoose();
	/** Clic dans le livre : onglet ou ligne sous la souris (géométrie fournie par le HUD). */
	void BookClick();
	/** Met la ligne / l'onglet sous la souris en surbrillance. */
	void UpdateBookHover();
	void SetSelectedRecipe(const USelvaStructureRecipe* Recipe);

	bool bBookOpen = false;
	int32 BookCategory = 0;
	int32 BookIndex = 0;
	FVector2D LastBookMouse = FVector2D(-1.f, -1.f);

	bool bDropHeld = false;
	float DropHeldTime = 0.f;

	/** Dernier message d'action (refus serveur ou local), lisible dans l'éditeur pour les tests. */
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Selva|Test")
	FString ActionMessage;
	float ActionMessageTime = -100.f;

	/** Seau de jetons pour la cadence des RPC (10/s). */
	float RpcTokens = 10.f;
	float RpcTokensTime = 0.f;
	float LastPlaceServerTime = -100.f;

	TWeakObjectPtr<ASelvaTree> AimedTree;
	TWeakObjectPtr<ASelvaEnemyCharacter> AimedEnemy;
	TWeakObjectPtr<ASelvaLog> AimedLog;
	TWeakObjectPtr<ASelvaRock> AimedRock;
	TWeakObjectPtr<ASelvaItemPickup> AimedPickup;
	TWeakObjectPtr<UInstancedStaticMeshComponent> AimedFoliage;
	int32 AimedFoliageIndex = INDEX_NONE;
	TWeakObjectPtr<ASelvaAnimal> AimedCarcass;
	TWeakObjectPtr<ASelvaArrow> AimedArrow;
	TWeakObjectPtr<ASelvaBuildSite> AimedSite;

	bool bBuildMode = false;
	bool bGhostValid = false;
	/** Raison du refus de l'aperçu (lisible dans l'éditeur pour les tests). */
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Selva|Test")
	FString GhostReason;
	FVector GhostLocation = FVector::ZeroVector;
	/** Point visé arrondi au cm : c'est lui qui est envoyé au serveur. */
	FVector GhostDesired = FVector::ZeroVector;
	int32 GhostYaw = 0;
	/** Rotation ajoutée par le joueur (molette / R), en degrés. */
	float BuildYawOffset = 0.f;
	int32 SelectedRecipe = 0;

	bool bCancelHeld = false;
	float CancelHeldTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<ASelvaBuildSite> Ghost;

	/** Recettes chargées (BuildRecipes résolues). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USelvaStructureRecipe>> LoadedRecipes;
	void LoadRecipes();

	float LastChopClientTime = -100.f;
	float LastEnemyHitServerTime = -100.f;

	// Vue subjective : état du coup de hache et du balancement.
	void UpdateFirstPersonArms(float DeltaSeconds);
	float SwingTime = -1.f;
	bool bChopPending = false;
	float BobPhase = 0.f;
	float BobAmount = 0.f;
	float ArmsReveal = 0.f; // remontée courante des mains (degrés), lissée
	FVector ArmsSway = FVector::ZeroVector; // balancement courant des mains
	FTransform LeftPalmFrame = FTransform::Identity;
	bool bHasLeftPalmFrame = false;
	bool bArmBonesCached = false;
	TArray<int32> RightFingerBones, RightThumbBones, LeftFingerBones, LeftThumbBones;

#if WITH_EDITORONLY_DATA
public:
	/**
	 * Crochet de test automatisé (éditeur uniquement, jamais dans le jeu packagé).
	 * Un outil externe (ex. Claude via MCP) écrit une commande dans cette propriété sur le
	 * personnage LOCAL d'un joueur en PIE ; elle est exécutée au tick suivant par le même code
	 * que les touches, RPC serveur compris. Commandes :
	 *   "lookat X Y Z"  oriente la caméra vers ce point
	 *   "primary"       clic gauche (frapper / poser)
	 *   "interact"      touche E
	 *   "build"         touche B
	 *   "exitbuild"     clic droit (quitter le mode construction)
	 *   "rotate N"      tourner l'aperçu de N crans
	 *   "next"          structure suivante (F)
	 *   "cancel"        annuler le chantier visé (équivaut à maintenir C)
	 *   "drop"          lâcher une bûche (G)
	 * Commandes de test/mesure (aussi en console : Selva <commande>) :
	 *   "giveitem Id N" "spawnitems" "givelogs N" "spawnplans N" "spawnbuilt N" "clearbuilt" "tp X Y Z"
	 *   "perf S" (mesure S secondes) "scal N" (qualité 0..3) "race" (tests de concurrence)
	 *   Fabrication et cuisson (USelvaCraftingComponent) : "crafttest" "craftkit" "craft Id"
	 *   "spawnfire" "fire [Objet]" "cookadvance S" "firestate"
	 *   Combat (USelvaCombatComponent) : "combattest" "equip Id" "unequip" "dummy [cm]" "arrows N",
	 *   côté joueur local "melee" "shoot [s]" "combatstate", et "attack" / "release" (clic gauche)
	 */
	UPROPERTY(EditAnywhere, Transient, Category = "Selva|Test")
	FString DebugCommand;

private:
	void RunDebugCommand();
#endif

public:
	/** Débogage (non compilé en build final) : exécute une commande de test (voir DebugCommand). */
	void RunDebugString(const FString& Command);

private:
	float PerfTimeLeft = 0.f;
	float PerfDuration = 0.f;
	int32 PerfFrames = 0;
	double PerfSumMs = 0.0, PerfMaxMs = 0.0, PerfGameMs = 0.0, PerfRenderMs = 0.0, PerfGpuMs = 0.0;
	void TickPerf(float DeltaSeconds);

	// Marche automatique de mesure (commande « walkpath ») : suit dans l'ordre les acteurs taggés
	// « Parcours » (2e tag = rang, 3e tag facultatif = nom du passage chronométré).
	struct FSelvaPathPoint
	{
		FVector Location = FVector::ZeroVector;
		FString Label;
	};
	TArray<FSelvaPathPoint> PathPoints;
	int32 PathIndex = INDEX_NONE;

	/** Hauteur des yeux debout et accroupi (par rapport au centre de la capsule). */
	float StandingEyeZ = 64.f;
	float CrouchedEyeZ = 26.f;
	/** Lampe de test (console « Selva lamp »), locale, en attendant la torche. */
	UPROPERTY(Transient)
	TObjectPtr<class USpotLightComponent> TestLamp;
	float PathElapsed = 0.f;
	float PathDistance = 0.f;
	float PathStuckTime = 0.f;
	FVector PathLastLocation = FVector::ZeroVector;
	void StartPathWalk(bool bSprint, FName Tag = TEXT("Parcours"), bool bCrouched = false);
	void StopPathWalk(const TCHAR* Reason);
	void TickPathWalk(float DeltaSeconds);
};
