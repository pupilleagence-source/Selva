// Selva - escalade au piolet et échelles de corde (specs/cache-cascade-piolet.md).
//
// Mécanique commune à toutes les parois marquées (cache de la cascade, G6, G8...) :
//  - Surfaces : « roche à piolet » (étiquette SelvaPiolet, matériau physique RochePiolet, ASelvaClimbWall)
//    et échelles de corde déroulées (ASelvaRopeAnchor, étiquette SelvaEchelle).
//  - Piolet en main, face à la roche à moins de Reach : E (ou un saut contre la paroi) = escalade.
//    Avancer / reculer : monter, descendre ; côtés : se décaler. Une échelle se prend sans piolet et sans endurance.
//  - Endurance : -6/s en mouvement, -2/s immobile. À 0 : 3 s d'alerte (on glisse) puis chute.
//    Les paliers (sol praticable) rendent l'endurance : en descendant dessus, on y prend pied.
//  - Espace : se laisser tomber (ou sauter de côté avec Q/D). En haut : rétablissement automatique.
//    Au bord d'une paroi marquée, E face au vide : on s'y accroche pour descendre.
//  - Les deux mains sont prises : pas d'arme pendant l'escalade.
//
// Réseau : le joueur qui grimpe pose sa position lui-même (mode de déplacement « Custom », comme la
// tyrolienne) ; le serveur valide le départ (piolet en main, paroi présente), revérifie la paroi
// pendant la montée, compte l'endurance d'après le chemin parcouru et décide de la chute. L'état
// (grimpe, normale de la paroi, nature de la surface, glissade) est répliqué à tous.
//
// E aussi sur le point d'ancrage (dérouler l'échelle) et sur le hamac de la Réserve (se reposer).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaCacheActors.h"
#include "SelvaClimbComponent.generated.h"

class ACharacter;

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaClimbComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaClimbComponent();

	static USelvaClimbComponent* Get(const AActor* Actor);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// --- Entrées du joueur local ---------------------------------------------------------------
	/** E : ancrage, hamac, prise sur une paroi ou descente au bord. Vrai si la touche a servi. */
	bool HandleInteract();
	/** Espace : lâcher la paroi, ou se lancer contre une paroi marquée. Vrai si la touche a servi. */
	bool HandleJump();
	/** Déplacement (ZQSD) : vrai pendant l'escalade (l'entrée ne fait pas marcher). */
	bool HandleMoveInput(const FVector2D& Axis);

	// --- État ------------------------------------------------------------------------------------
	bool IsClimbing() const { return bClimbing; }
	ESelvaClimbSurface GetSurface() const { return Surface; }
	bool IsSlipping() const { return bSlipping; }
	FVector GetWallNormal() const { return WallNormal; }
	/** Invite du réticule (joueur local) : grimper, descendre, dérouler l'échelle, se reposer. */
	FString GetAimText() const;
	/** Ligne d'état pendant l'escalade (joueur local). */
	FString GetStatusText() const;

	// --- Réglages [H] ---------------------------------------------------------------------------
	/** Distance maximale à la paroi pour s'y accrocher, depuis le bord de la capsule (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float Reach = 120.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float UpSpeed = 120.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float DownSpeed = 160.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float SideSpeed = 100.f;
	/** Endurance par seconde, en mouvement et immobile (roche seulement). */
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float StaminaMoving = 6.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float StaminaIdle = 2.f;
	/** Alerte avant la chute, endurance à zéro (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float SlipWarning = 3.f;
	/** Écart entre la capsule et la paroi (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float WallGap = 6.f;
	/** Élan d'un saut de côté ou en arrière (cm/s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Escalade") float JumpOffSpeed = 350.f;

	// --- Tests -----------------------------------------------------------------------------------
	/** Entrée simulée (tests sans écran) : remplace ZQSD tant que bUseDebugInput est vrai. */
	FVector2D DebugInput = FVector2D::ZeroVector;
	bool bUseDebugInput = false;
	/** Joueur local : tente de s'accrocher à la paroi devant soi. Texte de refus (vide = parti). */
	FString TryStartClimb();
	/** Joueur local : tente de descendre par le bord devant soi. Texte de refus (vide = parti). */
	FString TryDescend();
	/** Joueur local : lâche la paroi (bJumpOff : petit saut, de côté si SideInput). */
	void StopClimb(bool bJumpOff, float SideInput = 0.f);
	/** Dernière raison de fin d'escalade (lisible par les tests). */
	FString LastStopReason;

protected:
	/** Prise trouvée devant le joueur (sans rien changer). */
	struct FClimbProbe
	{
		ESelvaClimbSurface Kind = ESelvaClimbSurface::None;
		FVector Location = FVector::ZeroVector;
		FVector Normal = FVector::ZeroVector;
		bool bFits = false;
	};
	bool ProbeFront(FClimbProbe& Out) const;
	bool ProbeEdge(FClimbProbe& Out) const;
	/** Paroi marquée derrière Point, dans la direction -Normal. */
	bool FindWall(const FVector& Point, const FVector& Normal, float Distance, FHitResult& OutHit) const;
	/** Sol praticable sous les pieds à Point. */
	bool FindFloorBelow(const FVector& Point, float Distance) const;
	/** Rebord au-dessus : où poser les pieds. */
	bool FindMantle(const FVector& From, const FVector& Normal, FVector& OutDest) const;
	bool CapsuleFits(const FVector& Location) const;
	FString RefusalFor(ESelvaClimbSurface Kind) const;
	bool HasIceAxeInHand() const;

	void BeginLocal(const FClimbProbe& Probe);
	bool IsInRegripDelay() const;
	void TickOwner(float DeltaTime);
	void TickServer(float DeltaTime);
	void ServerStop(const TCHAR* Reason, bool bJumpOff = false, const FVector& Push = FVector::ZeroVector);
	void ApplyClimbMovement(bool bOn);
	void Notify(const FString& Text) const;

	UFUNCTION(Server, Reliable)
	void Server_StartClimb(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, ESelvaClimbSurface Kind);

	UFUNCTION(Server, Reliable)
	void Server_StopClimb(bool bJumpOff, FVector_NetQuantizeNormal Push);

	UFUNCTION(Server, Reliable)
	void Server_Mantle(FVector_NetQuantize Destination);

	/** E sur un acteur de la cache (ancrage, hamac). */
	UFUNCTION(Server, Reliable)
	void Server_Use(AActor* Target);

	/** Message au joueur ; bStopClimb : le serveur a refusé le départ, il lâche la paroi. */
	UFUNCTION(Client, Reliable)
	void Client_Message(const FString& Text, bool bStopClimb);

	UFUNCTION()
	void OnRep_Climb();

	UPROPERTY(ReplicatedUsing = OnRep_Climb)
	bool bClimbing = false;

	UPROPERTY(ReplicatedUsing = OnRep_Climb)
	ESelvaClimbSurface Surface = ESelvaClimbSurface::None;

	UPROPERTY(Replicated)
	FVector_NetQuantizeNormal WallNormal = FVector::ForwardVector;

	UPROPERTY(Replicated)
	bool bSlipping = false;

	bool bApplied = false;
	FVector2D PendingInput = FVector2D::ZeroVector;
	float SlipTimeLeft = 0.f;
	float WallCheckTime = 0.f;
	FVector LastServerLocation = FVector::ZeroVector;
	/** Après une fin d'escalade, un court délai avant de pouvoir se raccrocher (évite le saut qui recroche). */
	double LastStopTime = -100.0;
};
