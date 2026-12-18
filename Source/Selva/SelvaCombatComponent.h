// Selva - objets en main et combat, côté joueur.
//
// Composant du personnage (ASelvaCharacter), répliqué :
//   - Équiper : Q sur une arme ou un outil de l'inventaire (lance, massue, hache en pierre,
//     couteau, arc) le prend en main ; Q de nouveau le range. Sans rien d'équipé, on tient la
//     hache de pompier. L'objet tenu (EquippedItemId) est répliqué : chacun le voit dans la main
//     du corps, et son porteur dans la main de la vue subjective. Lâcher ou perdre l'objet le range.
//   - Corps à corps : clic gauche, même coup animé que la hache. À l'impact, le joueur local
//     cherche une créature devant lui (allonge de l'arme) ; s'il en touche une, le serveur
//     revérifie (portée, cadence, endurance, cible valide) et applique des dégâts ponctuels
//     (UGameplayStatics::ApplyPointDamage, avec l'os touché). Sinon le coup va à l'arbre visé,
//     avec l'efficacité de l'arme sur le bois (ChopFactor).
//   - Arc : clic gauche maintenu pour bander (le serveur chronomètre lui-même la tension),
//     relâcher pour tirer. Une flèche (ou une flèche en os) est retirée de l'inventaire, une
//     ASelvaArrow répliquée part en cloche ; vitesse et dégâts selon la tension.
//   - Torche allumée (USelvaCraftingComponent) : tenue dans la main gauche, avec l'arme à droite.
//   - Briquet (équipement de départ) : Q le tient allumé dans la main gauche, petite flamme qui
//     éclaire faiblement autour de soi (vue par tous) ; Q de nouveau l'éteint. Une torche allumée
//     le remplace.
//   - Pas de tir ami par défaut (bFriendlyFire). Cibles : pions non joueurs, acteurs tagués
//     « SelvaCible » (mannequin d'entraînement).
//
// Combat approfondi (specs/combat-approfondi.md) :
//   - Coup léger au clic (relâché tôt), coup chargé en maintenant le clic (HeavyChargeTime) : plus de
//     dégâts, d'endurance et de durée, recul et perte d'équilibre accrus. Coups légers enchaînés :
//     combo de 3 (x1, x1,15, x1,4). Le serveur refait la vérification du coup (portée, angle, vue
//     dégagée), chronomètre la charge et la cadence.
//   - Parade : clic droit maintenu avec une arme de corps à corps. Un coup de face perd BlockReduction
//     de ses dégâts, payés en endurance ; sans endurance, garde brisée (vacille, plus de parade 1,5 s).
//   - Esquive : Alt gauche, bond court dans la direction de marche (en arrière sinon), invulnérable
//     DodgeIFrames secondes, coûte de l'endurance.
//   - Endurance : celle de USelvaSurvivalComponent (répliquée), dépensée par les coups, la parade,
//     l'esquive et le sprint ; elle ne remonte pas pendant la parade.
//   - Usure : chaque coup ou tir use l'arme (MaxDurability de la fiche) ; cassée, elle ne sert plus,
//     Q dessus la répare avec RepairItem (recette provisoire).
//   - Tir ami : actif, dégâts entre joueurs x FriendlyFireScale.
//   - Arrêt sur image : l'arme marque un temps à l'impact (HitStopDuration, provisoire).
//
// Commandes de test (console « Selva <commande> » ou DebugCommand en PIE) : combattest, equip <Id>,
// unequip, dummy [distance], arrows [N] ; côté joueur local : melee (impact du coup tout de suite),
// shoot [secondes de tension], combatstate. Voir specs/combat.md.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaCombatComponent.generated.h"

class UPrimitiveComponent;
class USceneComponent;
class UStaticMeshComponent;
class USelvaInventoryComponent;
class USelvaItemDefinition;
class USoundBase;
class ASelvaAnimal;
class ASelvaArrow;
class USelvaSurvivalComponent;
struct FDamageEvent;

/** Usure d'une arme (celle en main parmi celles de ce type dans le sac). */
USTRUCT()
struct FSelvaWeaponWear
{
	GENERATED_BODY()

	UPROPERTY()
	FName ItemId;

	/** Coups ou tirs déjà portés. */
	UPROPERTY()
	int32 Used = 0;
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaCombatComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- Arme en main ----------------------------------------------------------------------------
	/** Objet équipé (None : hache de pompier). */
	FName GetEquippedId() const { return EquippedItemId; }
	/** Usure des armes du sac (sauvegarde). */
	const TArray<FSelvaWeaponWear>& GetWeaponWear() const { return WeaponWear; }
	/** Serveur : remet l'usure sauvegardée (après le sac : une arme absente est oubliée). */
	void RestoreWeaponWear(const TArray<FSelvaWeaponWear>& Saved);
	/** Définition de ce qu'on tient : l'objet équipé, sinon la hache de pompier. */
	const USelvaItemDefinition* GetWeapon() const;
	bool IsBowEquipped() const;
	/** Durée d'un coup de l'arme en main (s), donc cadence. */
	float GetAttackInterval() const;
	/** Efficacité sur les arbres de l'arme en main (1 = hache). */
	float GetChopFactor() const;

	// --- Joueur local (appelé par ASelvaCharacter) ----------------------------------------------
	/** Clic gauche pressé : vrai si le composant le prend (arc : bander). */
	bool HandlePrimaryPressed();
	/** Clic gauche relâché (arc : tirer). */
	void HandlePrimaryReleased();
	/** E sur une carcasse : demande au serveur de la dépecer (couteau requis). */
	void RequestSkin(ASelvaAnimal* Animal);
	/** Impact du coup : vrai si une créature est touchée (le coup ne va alors pas à l'arbre). */
	bool LocalMeleeImpact();
	/** Gestes du coup selon l'arme (lance : estoc). Remplace les poses passées si l'arme en a. */
	void ModifySwing(FVector& WindUpLocation, FRotator& WindUpRotation, FVector& StrikeLocation, FRotator& StrikeRotation) const;
	/** Main gauche occupée (torche allumée) : position voulue, en espace caméra. */
	bool GetLeftHandOverride(FVector& OutLocation) const;
	/** Arc bandé : position de la main droite (espace caméra) et poids du geste (0 à 1). */
	float GetBowPose(FVector& OutLocation) const;

	/** Briquet allumé en main (et pas de torche). */
	bool IsLighterOn() const;
	/** Serveur : éteint ou allume le briquet sans message (le GPS levé prend la main gauche). */
	void SetLighterOn(bool bOn);

	// --- Combat approfondi (joueur local) ---------------------------------------------------------
	/** Clic droit pressé : vrai si le composant le prend (arme de corps à corps : parer). */
	bool HandleSecondaryPressed();
	/** Clic droit relâché : fin de la parade. */
	void HandleSecondaryReleased();
	/** Alt : esquive dans la direction donnée (monde ; nulle : en arrière). */
	void RequestDodge(const FVector& WorldDirection);
	/** Coup en cours de charge (clic maintenu) et sa progression (1 : coup chargé). */
	bool IsCharging() const { return bCharging; }
	float GetChargePct() const;
	/** Le coup qui part (ou en cours) est un coup chargé. */
	bool IsHeavySwing() const { return bPendingHeavy; }
	/** Arrêt sur image après un coup qui touche : l'animation du coup marque un temps. */
	bool IsInHitStop() const;
	/** E maintenu sur une carcasse : dépeçage en cours (0 à 1), annulé au relâchement. */
	void BeginSkinHold(ASelvaAnimal* Animal);
	void CancelSkinHold();
	float GetSkinProgress() const;
	bool IsSkinning() const { return SkinTarget.IsValid(); }
	/** E sur une flèche plantée dans le décor : la reprendre. */
	void RequestRecoverArrow(ASelvaArrow* Arrow);

	// --- Combat approfondi (tous) ------------------------------------------------------------------
	bool IsBlocking() const { return bBlocking; }
	/** Usure restante de l'arme (-1 : inusable) et maximum (0 : inusable). */
	int32 GetDurability(FName ItemId) const;
	int32 GetMaxDurability(FName ItemId) const;
	bool IsBroken(FName ItemId) const;

	// --- Combat approfondi (serveur) ---------------------------------------------------------------
	/**
	 * Dégâts reçus par le porteur, avant la vie : esquive (0), tir ami (x FriendlyFireScale), parade
	 * (réduite, endurance, garde brisée). bOutBlocked : le coup a été paré (pas de perte d'équilibre).
	 */
	float ModifyIncomingDamage(float Damage, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser, bool& bOutBlocked);
	/** Invulnérable (esquive en cours). */
	bool IsInvulnerable() const;
	/** Use l'arme ItemId de Amount coups. Cassée : la suivante du sac, sinon elle reste cassée et se range. */
	void ServerWear(FName ItemId, int32 Amount = 1);
	/** Répare l'arme (consomme RepairItem). Renvoie le message pour le joueur ; bOutOk si réparée. */
	FString ServerRepair(FName ItemId, bool& bOutOk);
	/** Esquive (renvoie vrai si partie). */
	bool ServerDodge(const FVector& Direction);
	/** Parade (renvoie l'état obtenu). */
	bool ServerSetBlocking(bool bWants);

	bool IsDrawing() const { return bDrawing; }
	/** Tension de l'arc, de 0 à 1. */
	float GetDrawPct() const;
	/** Instant (temps du monde) du dernier coup ou tir qui a touché, et si la cible est tombée. */
	float GetLastHitTime() const { return LastHitTime; }
	bool WasLastHitKill() const { return bLastHitKill; }
	/** Flèches disponibles (toutes sortes) et la sorte tirée en premier. */
	int32 GetArrowCount() const;
	FName GetNextArrowId() const;
	/** Dernier message (équipé, plus de flèches...), vide si expiré. */
	FString GetMessage() const;

	// --- Serveur ---------------------------------------------------------------------------------
	/** Prend l'objet en main (None : range). L'objet doit être dans l'inventaire. */
	void ServerEquip(FName ItemId);
	/** Serveur : éteint le briquet (eau). Renvoie vrai s'il était allumé. */
	bool ServerDouseLighter();
	/** Une flèche ou un coup a touché Target (confirmation au tireur). */
	void NotifyHit(AActor* Target, bool bHeavy = false);
	/** Tir ami : dégâts d'un joueur sur un autre (0 si désactivé). */
	static float FriendlyFireDamage(float Damage, const USelvaCombatComponent* AttackerCombat);

	/**
	 * Serveur : coup au corps à corps d'un compagnon IA sur Target (visée = rotation de contrôle de
	 * son contrôleur). Mêmes vérifications que pour un joueur (portée, axe, mur, cadence, endurance).
	 * Renvoie les dégâts appliqués (0 si refusé).
	 */
	float ServerAIMelee(AActor* Target);

	/** Serveur : commandes de test (renvoie true si la commande est connue). */
	bool ServerDebugCommand(const TArray<FString>& Parts);
	/** Joueur local : commandes de test de son côté. */
	bool LocalDebugCommand(const TArray<FString>& Parts);

	/** Les joueurs peuvent se blesser entre eux (dégâts réduits, FriendlyFireScale). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat")
	bool bFriendlyFire = true;

	/** Tir ami : part des dégâts qui passe entre joueurs. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat", meta = (ClampMin = "0", ClampMax = "1"))
	float FriendlyFireScale = 0.35f;

	/** Temps de clic maintenu pour un coup chargé (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Corps à corps")
	float HeavyChargeTime = 0.55f;

	/** Fenêtre d'enchaînement : un coup léger porté avant AttackInterval x ComboWindow continue le combo. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Corps à corps")
	float ComboWindow = 1.8f;

	/** Dégâts des coups 1, 2 et 3 du combo. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Corps à corps")
	TArray<float> ComboDamage = { 1.f, 1.15f, 1.4f };

	/** Angle maximal entre la visée et le point touché, vérifié par le serveur (degrés). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Corps à corps")
	float MaxHitAngle = 65.f;

	/** Arrêt sur image à l'impact (s, provisoire) ; doublé pour un coup chargé. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Corps à corps")
	float HitStopDuration = 0.06f;

	/** Parade : endurance payée par point de dégât arrêté. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Parade")
	float BlockStaminaPerDamage = 1.f;

	/** Parade : cosinus de l'angle couvert devant soi (0,25 : environ 150° de face). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Parade")
	float BlockMinDot = 0.25f;

	/** Garde brisée : vacillement, puis pas de parade pendant GuardBreakLockout. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Parade")
	float GuardBreakStagger = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Parade")
	float GuardBreakLockout = 1.5f;

	/** Esquive : endurance, vitesse du bond (cm/s), invulnérabilité et délai entre deux esquives (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Esquive")
	float DodgeStaminaCost = 20.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Esquive")
	float DodgeSpeed = 950.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Esquive")
	float DodgeIFrames = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Esquive")
	float DodgeCooldown = 0.7f;

	/** Dépeçage : temps de E maintenu (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Chasse")
	float SkinHoldTime = 1.5f;

	/** Rayon de la zone balayée par un coup (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat")
	float MeleeRadius = 22.f;

	/** Temps pour bander l'arc à fond (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Arc")
	float FullDrawTime = 0.9f;

	/** Vitesse d'une flèche arc bandé à fond, et à peine bandé (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Arc")
	float ArrowSpeed = 6500.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Arc")
	float MinArrowSpeed = 1500.f;

	/** Chance de retrouver une flèche plantée dans le décor. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Arc", meta = (ClampMin = "0", ClampMax = "1"))
	float ArrowRecoverChance = 0.75f;

	/** Lance : gestes d'estoc (espace caméra, même sens que les poses de la hache du personnage). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Gestes")
	FVector ThrustWindUpLocation = FVector(20.f, 24.f, -26.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Gestes")
	FVector ThrustStrikeLocation = FVector(66.f, 12.f, -20.f);

	/** Arc bandé : main droite ramenée devant l'œil (espace caméra). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Gestes")
	FVector BowDrawLocation = FVector(34.f, 6.f, -14.f);

	/** Torche : main gauche (espace caméra), sous la flamme de USelvaCraftingComponent. */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Gestes")
	FVector TorchHandLocation = FVector(52.f, -30.f, -50.f);

	/** Briquet : main gauche (espace caméra), et sa lumière (faible : on devine le sol à 4 ou 5 m). */
	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Gestes")
	FVector LighterHandLocation = FVector(40.f, -22.f, -36.f);

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Briquet")
	float LighterIntensity = 6.f;

	UPROPERTY(EditAnywhere, Category = "Selva|Combat|Briquet")
	float LighterRadius = 700.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> ShootSound;

protected:
	UFUNCTION(Server, Reliable)
	void Server_MeleeHit(AActor* Target, FVector_NetQuantize ImpactPoint, FName BoneName, UPrimitiveComponent* HitComponent, bool bHeavy);

	UFUNCTION(Server, Reliable)
	void Server_BeginCharge();

	UFUNCTION(Server, Reliable)
	void Server_SetBlocking(bool bWants);

	UFUNCTION(Server, Reliable)
	void Server_Dodge(FVector_NetQuantizeNormal Direction);

	UFUNCTION(Server, Reliable)
	void Server_RecoverArrow(ASelvaArrow* Arrow);

	UFUNCTION(Server, Reliable)
	void Server_BeginSkin(ASelvaAnimal* Animal);

	UFUNCTION(Server, Reliable)
	void Server_BeginDraw();

	UFUNCTION(Server, Reliable)
	void Server_Skin(ASelvaAnimal* Animal);

	UFUNCTION(Server, Reliable)
	void Server_FireArrow(FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction);

	UFUNCTION(Client, Unreliable)
	void Client_HitConfirm(bool bKilled, bool bHeavy);

	UFUNCTION(Client, Reliable)
	void Client_Message(const FString& Text);

	/** Ancien point d'accroche (sons pour tous) : passe désormais par les clés du registre (SelvaSound::PlayAtAll). */
	void PlaySoundForAll(FName Key, const FVector& Location, bool bPredictedByOwner = false);

	UPROPERTY(ReplicatedUsing = OnRep_Equipped)
	FName EquippedItemId;

	/** Briquet tenu allumé (répliqué : les autres voient la petite lumière). */
	UPROPERTY(Replicated)
	bool bLighterOn = false;

	/** Parade tenue (répliquée : les autres voient la garde). */
	UPROPERTY(Replicated)
	bool bBlocking = false;

	/** Usure des armes (répliquée au porteur : HUD). */
	UPROPERTY(Replicated)
	TArray<FSelvaWeaponWear> WeaponWear;

	UFUNCTION()
	void OnRep_Equipped();

private:
	UFUNCTION()
	void HandleItemUsed(const USelvaItemDefinition* Item, AActor* User);
	UFUNCTION()
	void HandleInventoryChanged();

	/** Serveur : les vérifications et les dégâts d'un coup (renvoie les dégâts appliqués). */
	float ServerMelee(AActor* Target, const FVector& ImpactPoint, FName BoneName, UPrimitiveComponent* HitComponent, bool bHeavy = false);
	/** Serveur : le coup touche-t-il vraiment (vue dégagée, angle) ? */
	bool ServerValidateSweep(const AActor* Target, const FVector& Eye, const FVector& Aim, const FVector& ImpactPoint) const;
	FSelvaWeaponWear* FindWear(FName ItemId);
	const FSelvaWeaponWear* FindWear(FName ItemId) const;
	class USelvaPoiseComponent* GetPoise() const;
	USelvaSurvivalComponent* GetSurvival() const;
	/** Serveur : tire une flèche (renvoie un message d'erreur, vide si parti). */
	FString ServerFire(const FVector& Origin, const FVector& Direction);

	USelvaInventoryComponent* GetInventory() const;
	bool IsOwnerAlive() const;
	void ShowMessage(const FString& Text);
	void GetEye(FVector& OutLocation, FVector& OutDirection) const;

	/** Formes de l'objet tenu (vue subjective et corps), refaites quand l'objet change. */
	void RefreshHeldVisual();
	void BuildHeldShapes(USceneComponent* Root, FName ItemId, bool bFirstPerson);
	void UpdateTorchVisual();
	void UpdateLighterVisual();

	// Joueur local : arc.
	bool bDrawing = false;
	float DrawStartLocal = 0.f;
	FTimerHandle DebugReleaseTimer;

	// Joueur local : coup chargé, arrêt sur image, dépeçage.
	bool bCharging = false;
	bool bPendingHeavy = false;
	float ChargeStartLocal = 0.f;
	float HitStopUntil = -100.f;
	TWeakObjectPtr<ASelvaAnimal> SkinTarget;
	float SkinStartLocal = 0.f;
	FTimerHandle DebugHeavyTimer;

	// Serveur : combat approfondi.
	float ServerChargeStart = -1.f;
	int32 ComboIndex = 0;
	bool bLastMeleeHeavy = false;
	float InvulnerableUntil = -100.f;
	float LastDodgeServerTime = -100.f;
	float GuardBrokenUntil = -100.f;
	float ServerSkinStart = -1.f;
	TWeakObjectPtr<ASelvaAnimal> ServerSkinTarget;

	// Serveur.
	float ServerDrawStart = -1.f;
	float LastMeleeServerTime = -100.f;
	float LastShotServerTime = -100.f;

	// Joueur local : retour visuel.
	float LastHitTime = -100.f;
	bool bLastHitKill = false;
	FString Message;
	float MessageTime = -100.f;

	FName BuiltHeldId = TEXT("<rien>");

	/** Commande « axeghost » : hache visible avec l'objet tenu, pour régler les prises. */
	bool bDebugAxeGhost = false;

	/** Commande « atelier » : vue subjective visible depuis la caméra détachée (F8), pour placer l'objet à la souris. */
	bool bDebugAtelier = false;
	void ApplyAtelier();

	/** Le joueur porte l'épée de templier (inventaire, connu seulement du serveur et du propriétaire). */
	UPROPERTY(Replicated)
	bool bCarriesSword = false;

	/** Épée au fourreau, à la ceinture, quand elle est dans l'inventaire sans être tenue. */
	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> SheathedSword;

	void UpdateSheathedSword();

public:
	/** Pose de l'épée au fourreau sur le bassin (réglage, commande de test « sheath »). */
	static FTransform SheathPose;
private:

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FirstHeldRoot;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> BodyHeldRoot;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FirstTorchStick;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> BodyTorchStick;

	/** Briquet allumé : boîtier, flamme et lumière (sous une racine, vue subjective ou corps). */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> LighterRoot;

	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> LighterLight;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LighterFlame;
};
