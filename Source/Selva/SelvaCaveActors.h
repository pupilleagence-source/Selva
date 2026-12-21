// Selva - grottes : verrou, seuil et emplacement de barricade (premiers jets pour les blocs gris).
//
//  - ASelvaGate : passage fermé tant qu'un joueur n'a pas l'outil demandé (plongée, grande bouteille,
//    piolet, pioche). Un joueur qui porte l'outil et reste contre le verrou l'ouvre pour tout le monde
//    (la pioche demande plusieurs coups). L'état est répliqué.
//  - ASelvaCaveThreshold : seuil d'une entrée, la ligne du jour. Il arrête les mutants et les animaux,
//    jamais les joueurs. Les mutants sortent par paliers (lot 8) : palier 1 à 15 h de jeu (Greffés),
//    2 à 25 h (Couronné, Blindé, Souffleur, Gorgé, Cinquième), 3 à 35 h (Entrelacs, Souche, Pendus,
//    Porteuse), 4 à 45 h (Échassier). Un mutant ne passe que si le palier de son type est atteint.
//  - ASelvaRope : corde de puits. Dans son volume, la chute est freinée à la vitesse de descente
//    (volume de physique : même calcul chez le client et le serveur, donc pas de saccade).
//  - ASelvaBarricadeSocket : emplacement de barricade d'une entrée (4 m au plus). Une fois bâtie,
//    la barricade bouche le passage. La recette de construction « Barricade » s'y pose et la marque bâtie
//    (les bûches font l'obstacle) ; SetBuilt(true) seul pose un bloc plein (tests).
//  - ASelvaCavePortal : passage entre deux cartes (entrée de grotte). Un joueur qui reste dans la zone
//    emmène toute la partie vers la carte cible (voyage du serveur) ; tout le monde arrive au portail
//    de même nom de l'autre carte.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PhysicsVolume.h"
#include "SelvaSaveGame.h"
#include "SelvaCaveActors.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class ESelvaGateType : uint8
{
	Dive     UMETA(DisplayName = "Plongée (bouteille et tuba)"),
	BigTank  UMETA(DisplayName = "Grande bouteille"),
	IceAxe   UMETA(DisplayName = "Piolet"),
	Pickaxe  UMETA(DisplayName = "Pioche"),
};

UCLASS()
class SELVA_API ASelvaGate : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaGate();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Sauvegarde : ouvert, coups de pioche déjà donnés. */
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Serveur : ouvre ou referme le verrou. */
	void SetOpen(bool bNewOpen);
	bool IsOpen() const { return bOpen; }
	/** Objet demandé : RequiredItem s'il est renseigné, sinon celui du type. */
	FName GetRequiredItem() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	ESelvaGateType GateType = ESelvaGateType::Pickaxe;

	/** Laisser vide pour l'objet par défaut du type (Pickaxe, IceAxe, OxygenTank, BigOxygenTank). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FName RequiredItem;

	/** Coups de pioche nécessaires (un coup par seconde au contact). Les autres verrous s'ouvrent au premier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "1"))
	int32 HitsRequired = 8;

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void OnRep_Open();
	void ApplyOpen();
	void RefreshLabel();

	/** Bloc qui bouche le passage (mettre l'acteur à l'échelle). */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UStaticMeshComponent> Blocker;

	/** Zone de contact : un joueur qui a l'outil et s'y tient ouvre le verrou. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Reach;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UTextRenderComponent> Label;

	UPROPERTY(ReplicatedUsing = OnRep_Open)
	bool bOpen = false;

	UPROPERTY(Replicated)
	int32 Hits = 0;

	float HitTimer = 0.f;
};

UCLASS()
class SELVA_API ASelvaCaveThreshold : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaCaveThreshold();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Sauvegarde : levé, heure de jeu de départ du palier. */
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Serveur : lève le seuil pour tous (outil de test) ou le remet (sortie par paliers). */
	void SetLifted(bool bNewLifted);
	bool IsLifted() const { return bLifted; }

	/** Ancien réglage (un seul palier) : remplacé par les paliers communs (TierHours). Gardé pour les cartes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "0"))
	float LiftAfterGameHours = 15.f;

	// --- Paliers de sortie (lot 8) ------------------------------------------------------------
	/** Heures RÉELLES jouées depuis le début de la partie, sauvegardes comprises (ou l'heure imposée par les tests).
	 *  Selva.Surface.Horloge 1 : heures de l'horloge du jeu à la place. */
	static float GetPlayHours(const UObject* WorldContext);
	/** Palier atteint : 0 (personne ne sort) à 4. */
	static int32 GetSurfaceTier(const UObject* WorldContext);
	/** Ce mutant peut-il passer la ligne du jour au palier actuel ? */
	static bool CanReachSurface(const AActor* Enemy);
	/** Carte de surface (pas une grotte) : les apparitions y suivent aussi les paliers. */
	static bool IsSurfaceWorld(const UWorld* World);
	/** Heures réelles jouées des paliers 1 à 4. */
	static constexpr float TierHours[4] = { 15.f, 25.f, 35.f, 45.f };
	/** Tests : heures de jeu imposées (négatif = vraies heures). Console Selva.Surface.Hours. */
	static float TestHoursOverride;

	/** Met à jour le mur (qui passe, qui reste) ; toutes les secondes, et à la demande. */
	void Refresh();

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void OnRep_Lifted();

	/** Mur invisible : arrête les pions, sauf les joueurs. Mettre l'acteur à l'échelle de l'entrée. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Wall;

	UPROPERTY(ReplicatedUsing = OnRep_Lifted)
	bool bLifted = false;

	double StartHours = 0.0;
	FTimerHandle RefreshTimer;
};

UCLASS()
class SELVA_API ASelvaBarricadeSocket : public AActor, public ISelvaSaveable
{
	GENERATED_BODY()

public:
	ASelvaBarricadeSocket();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Sauvegarde : barricade posée, chantier de bûches, usure. */
	virtual void SerializeForSave(FArchive& Ar) override;

	/** Serveur : pose ou retire la barricade. */
	void SetBuilt(bool bNewBuilt, bool bMadeOfLogs = false);
	bool IsBuilt() const { return bBuilt; }

	/** Serveur (lot 8) : un mutant frappe la barricade, qui s'use ; à zéro elle cède. Vrai si elle cède. */
	bool ApplyWear(float Amount, AActor* By);
	float GetWear() const { return Durability; }
	/** Solidité d'une barricade neuve (une charge de Blindé enlève 100, un coup de Greffé 10). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "1"))
	float MaxDurability = 400.f;

	/** Largeur du passage à boucher, en cm (4 m au plus d'après les règles des grottes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "100", ClampMax = "400"))
	float Width = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "100"))
	float Height = 350.f;

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void OnRep_Built();
	void ApplyBuilt();

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Outline;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UStaticMeshComponent> Barricade;

	UPROPERTY(ReplicatedUsing = OnRep_Built)
	bool bBuilt = false;

	/** Vrai quand la barricade est un chantier de bûches : le bloc plein reste caché. */
	UPROPERTY(ReplicatedUsing = OnRep_Built)
	bool bLogs = false;

	/** Solidité restante (sauvegardée avec la barricade, et gardée au passage d'une grotte). */
	float Durability = 400.f;
};

UCLASS()
class SELVA_API ASelvaRope : public APhysicsVolume
{
	GENERATED_BODY()

public:
	ASelvaRope();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Longueur de la corde en cm. L'acteur se pose au milieu de la corde. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "100"))
	float Length = 1800.f;

	/** Demi-largeur de la zone freinée autour de la corde, en cm (tout le puits, pour pardonner un saut de travers). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "40"))
	float HalfWidth = 250.f;

	/** Vitesse de descente le long de la corde, en cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "50"))
	float DescentSpeed = 300.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Zone;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UStaticMeshComponent> RopeMesh;
};

UCLASS()
class SELVA_API ASelvaCavePortal : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCavePortal();
	virtual void BeginPlay() override;

	/** Carte d'arrivée, par exemple /Game/Maps/L_Grotte_G1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FString TargetMap;

	/** Nom du passage : les joueurs arrivent au portail de même nom sur la carte d'arrivée. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte")
	FName PortalName = TEXT("G1");

	/** Temps à rester dans la zone avant le départ, en secondes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Selva|Grotte", meta = (ClampMin = "0.2"))
	float HoldSeconds = 2.f;

	/** Où poser un joueur qui arrive par ce passage (devant la zone, tourné vers l'extérieur). */
	FTransform GetArrivalTransform(int32 PlayerIndex) const;

	/** Portail de ce nom dans le monde, ou nul. */
	static ASelvaCavePortal* Find(const UWorld* World, FName Name);

	/** Serveur : part tout de suite (commande de test « Selva portal »). */
	void Travel();

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UBoxComponent> Zone;

	UPROPERTY(VisibleAnywhere, Category = "Selva|Grotte")
	TObjectPtr<UTextRenderComponent> Label;

	void ServerTick();

	FTimerHandle TickHandle;
	float HeldTime = 0.f;
	bool bTravelling = false;
	/** Joueurs déjà vus hors de la zone : un joueur qui vient d'arriver dedans ne repart pas aussitôt. */
	TSet<TWeakObjectPtr<AActor>> SeenOutside;
};
