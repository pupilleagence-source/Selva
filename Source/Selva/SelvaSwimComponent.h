// Selva - nage du joueur : ce qui accompagne le mouvement (USelvaCharacterMovement).
//
// Composant de ASelvaCharacter, présent chez tout le monde. Chaque machine fait ses propres calculs à
// partir de ce que le moteur réplique déjà (mode de mouvement, position, vitesse) : rien de plus ne
// passe par le réseau, sauf ce que le serveur décide (charges lâchées, arme rangée, flammes éteintes)
// et qui est répliqué par les composants concernés.
//
//   Serveur   : entrée dans l'eau -> bûches et roches portées lâchées, arme rangée (sauf le fusil-harpon) ;
//               tête sous l'eau -> briquet et torche éteints (la lampe et la frontale continuent).
//               L'air et la noyade sont dans USelvaBreathComponent (SelvaWater.h).
//   Joueur local : entrée verticale (Espace : remonter, Ctrl ou C : plonger), direction de nage selon la
//               visée (en surface on reste à plat, sauf si l'on regarde franchement vers le bas),
//               balancement de la vue en surface, bras qui brassent (UpdateFirstPersonArms), image et son
//               sous l'eau (post-traitement, son étouffé, ambiance), écran mouillé à la sortie.
//   Les autres : corps qui nage (animations du pack, voir plus bas ; sinon pose procédurale en C++).
//   Tous      : sons (éclaboussures à l'entrée et à la sortie, brassées, bulles, respiration haletante).
//
// Sons : /Game/Audio/Nage/S_Nage_<Nom> ou S_Nage_<Nom>_00.._09 (voir ASSETS.md). Un son absent
// laisse le point d'accroche muet.
//
// Animations du corps vu des autres : pack Fab « Free Animation Library » (voxel vision, /Game/FreeAnimationLibrary,
// hors git, voir ASSETS.md) : nage sur place, brasse en surface (avant, virages gauche et droite), sortie
// par un bord (LedgeClimb_ClimbUp), jouées par USelvaSwimAnimInstance avec fondus. Pack absent : pose procédurale.
// Bras en vue subjective : procéduraux (les mains de l'animation passent hors du champ), au rythme de l'animation.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaSwimComponent.generated.h"

class ASelvaCharacter;
class UAudioComponent;
class UPointLightComponent;
class UPostProcessComponent;
class UAnimSequenceBase;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class USelvaCharacterMovement;
class USoundAttenuation;
class USoundBase;
class USoundMix;
class USoundClass;

/** Étape de la démo filmée (« Selva nage demo fps|ext ») : le joueur local se pilote tout seul. */
struct FSelvaSwimDemoStep
{
	FString Label;
	FString Command;          // commande « Selva ... » lancée au début de l'étape
	float Duration = 1.f;     // durée maximale (s)
	bool bSteer = false;      // tourner la vue vers Target
	FVector2D Target = FVector2D::ZeroVector;
	bool bSnapYaw = false;    // vue placée d'un coup (début)
	float SnapYaw = 0.f;
	float Pitch = 0.f;        // tangage visé
	bool bMove = false;       // avancer
	bool bSprint = false;
	float Up = 0.f;           // +1 Espace, -1 Ctrl
	int32 Until = 0;          // 0 : durée, 1 : arrivé à Target, 2 : nage, 3 : sorti de l'eau
};

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaSwimComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaSwimComponent();

	static USelvaSwimComponent* Get(const AActor* Owner);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- État (toutes les machines) ---------------------------------------------------------------
	bool IsSwimming() const;
	/** Yeux sous la surface (calculé ici à chaque image, des deux côtés). */
	bool IsHeadUnderwater() const { return bHeadUnder; }
	/** Profondeur des yeux sous la surface (cm, négatif au-dessus). */
	float GetHeadDepth() const { return HeadDepth; }
	/** Joueur local : la caméra est sous l'eau. */
	bool IsCameraUnderwater() const { return bCameraUnder; }
	/** Joueur local : écran mouillé (0..1), quelques secondes après la sortie de l'eau. */
	float GetWetAlpha() const;
	/** Corps posé en nage (vu des autres) actif. */
	bool IsSwimPoseActive() const { return bBodyPoseActive; }
	/** Phase de la brassée (0..1) et part de nage dans la pose (0..1), pour les tests. */
	float GetStrokePhase() const { return StrokePhase; }
	/** Arme rangée pour nager (tout sauf le fusil-harpon) : le HUD n'affiche pas son nom. */
	bool IsWeaponStowed() const;
	/** Pose du corps vu des autres (tests) : bascule (°), roulis (°), hauteur de la tête au-dessus de l'eau (cm). */
	float GetBodyPitch() const { return BodyPitch; }
	float GetBodyRoll() const { return BodyRoll; }
	float GetBodyHeadAboveWater() const { return BodyHeadAbove; }
	/** Le corps vu des autres joue les animations du pack (sinon pose procédurale). */
	bool IsSwimAnimActive() const { return bBodyPoseActive && bAnimBody; }
	/** Animations de nage trouvées dans le projet. */
	bool HasSwimAnims() const;
	/** Sortie par un bord jouée (animation de hisse) : nombre depuis le début (tests). */
	int32 GetClimbAnimCount() const { return ClimbAnimCount; }

	// --- Entrées du joueur local (appelées par ASelvaCharacter) -----------------------------------
	/** Espace : vrai si la nage le prend (remonter), sinon le personnage saute. */
	bool HandleJumpPressed();
	void HandleJumpReleased();
	/** Ctrl ou C : vrai si la nage le prend (plonger). */
	bool HandleDivePressed();
	void HandleDiveReleased();
	/** Direction « avant » de la nage selon la visée. */
	FVector GetSwimForward(const FRotator& ControlRotation) const;
	/** Ajoute l'entrée verticale (et l'entrée de test) ; joueur local, à chaque image. */
	void ApplyLocalInput();

	// --- Vue subjective -----------------------------------------------------------------------------
	/**
	 * Mains en nage, en repère caméra (X avant, Y droite, Z haut), et leurs rotations ajoutées.
	 * Renvoie le poids de la nage dans la pose des bras (0 hors de l'eau, transition douce).
	 */
	float GetArmStroke(FVector& OutRight, FVector& OutLeft, FRotator& OutRightRotation, FRotator& OutLeftRotation) const;
	/** Indications des coudes pendant la brasse (repère caméra). */
	void GetArmElbows(FVector& OutRight, FVector& OutLeft) const;
	/** Vrai quand les bras de la vue subjective sont ceux qui jouent les animations de brasse. */
	bool AreAnimatedArmsShown() const { return bHidFirstPersonArms; }
	/** Poids des boucles de brasse (SelvaSwimArms::EStroke) pour l'état courant. */
	void GetStrokeWeights(float* OutWeights) const;
	/** Balancement de la caméra (repère du personnage, cm). */
	FVector GetCameraBob() const { return CameraBob; }

	// --- Tests ----------------------------------------------------------------------------------------
	/** Entrée de mouvement de test (monde), ajoutée chaque image jusqu'à TestInputUntil. */
	FVector TestInput = FVector::ZeroVector;
	double TestInputUntil = 0.0;
	void SetTestInput(const FVector& Input, float Seconds);
	/** Joueur local : commandes « nage ... » (voir SelvaSwimTests.h). */
	bool LocalDebugCommand(const TArray<FString>& Parts);
	/** Démo filmée et vue qui suit l'autre joueur (captures vidéo). */
	TArray<FSelvaSwimDemoStep> DemoSteps;
	int32 DemoIndex = INDEX_NONE;
	float DemoStepTime = -1.f;
	bool bFollowOther = false;
	/** « nage camext x y z » : caméra fixe qui filme son propre corps comme le voient les autres. */
	TWeakObjectPtr<AActor> ExternalCamera;
	void StartDemo(const FString& Variant);
	void TickDemo(float DeltaTime);
	void TickFollow(float DeltaTime);
	/** Nombre de sons joués par sorte (tests : les points d'accroche sont bien appelés). */
	TMap<FName, int32> SoundEvents;
	/** Entrées dans l'eau vues par le serveur (tests). */
	int32 ServerWaterEntries = 0;

	// --- Réglages -------------------------------------------------------------------------------------
	/** Profondeur à partir de laquelle on plonge en regardant vers le bas (degrés sous l'horizon). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceDivePitch = 32.f;

	/** Écran mouillé à la sortie (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float WetDuration = 3.5f;

	/** Temps sous l'eau au-delà duquel on reprend son souffle bruyamment (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float GaspAfter = 8.f;

	/** Corps vu des autres, en surface : hauteur de l'os de la tête au-dessus de l'eau (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceHeadAbove = 12.f;

	/** Corps vu des autres, en surface : bascule en brasse (°, 0 = debout) et sur place. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceSwimPitch = 36.f;
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceTreadPitch = 12.f;

	/** Vue subjective en surface : hauteur des yeux au-dessus de l'eau visée (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceEyeAbove = 13.f;

	/** Bras de nage en surface : hauteur des yeux au-dessus de l'eau pour laquelle les clés de la brasse sont
	 *  calées (cm). Les bras suivent la surface : yeux plus hauts que cela, ils descendent d'autant. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float ArmsEyeAbove = 9.f;

	/** Brasse en surface = brasse sous l'eau, descendue d'un bloc de tant de cm (repère caméra, horizon
	 *  gardé) pour rester juste sous la surface. Le geste lui-même n'est pas changé. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceStrokeDrop = 0.f;

	/** Brasse en surface : tout le geste penché vers l'avant (degrés, rotation rigide autour des épaules)
	 *  pour que le bout des doigts reste sous l'eau à l'allonge. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceStrokeTilt = 6.f;

	/** Bras de nage en surface placés exactement comme sous l'eau (même place par rapport à la caméra, donc
	 *  même place à l'écran), sans suivre la surface ni être penchés. Lisibles grâce au rendu « première
	 *  personne » ci-dessous. Faux : ancien placement (suivi de l'eau, SurfaceStrokeDrop, SurfaceStrokeTilt). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	bool bSurfaceArmsLikeUnder = true;

	/** Bras de nage, caméra hors de l'eau : rendu « première personne » d'UE (FirstPersonPrimitiveType). Les bras
	 *  sont rapprochés de l'œil de ce facteur (même taille et même place à l'écran) et passent ainsi devant le
	 *  plan d'eau, qui ne les floute ni ne les teinte plus. 0 : rendu normal. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceArmsFirstPersonScale = 0.25f;

	/** Plan de coupe proche (cm) pendant ce rendu, pour que les bras rapprochés ne soient pas coupés. 0 : inchangé. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceArmsNearClip = 2.f;

	/** Teinte humide de la partie des bras sous la ligne d'eau (surcouche des bras ; 0 : aucune). */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceArmsWetTint = 1.f;

	/** Bras de nage en surface placés comme sous l'eau : tout le geste remonté de tant de degrés (rotation
	 *  rigide autour des épaules, comme la remontée selon le tangage) pour les mains au milieu bas de l'image,
	 *  là où elles sont sous l'eau quand on regarde un peu vers le bas. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float SurfaceArmsRaise = 4.f;

	/** Lumière d'appoint des bras sous l'eau, en part de l'éclairement du soleil ou de la lune du moment
	 *  (0 : aucune). Suit le jour et la nuit : la nuit, les bras restent dans le noir. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	float UnderwaterArmLight = 0.5f;

	/** Dossier des sons de nage. */
	UPROPERTY(EditAnywhere, Category = "Selva|Nage")
	FString SoundFolder = TEXT("/Game/Audio/Nage");

private:
	ASelvaCharacter* GetCharacter() const;
	USelvaCharacterMovement* GetSwimMovement() const;
	bool IsLocalViewer() const;

	void TickState(float DeltaTime);
	void TickServer();
	void TickLocalView(float DeltaTime);
	void TickBodyPose(float DeltaTime);
	void TickSounds(float DeltaTime);

	void OnEnterWater();
	void OnLeaveWater();
	void SetHeldItemsHidden(bool bHidden);
	void EnsureLocalEffects();
	void EnsureSwimBody();
	void SetBodyPoseActive(bool bActive);
	void LoadSwimAnims();
	void EnsureSwimAnimBody();
	void TickAnimBodyPose(float DeltaTime);
	void StartClimbAnim();
	bool IsHarpoonHeld() const;

	// Sons
	void LoadSounds();
	void PlaySound(FName Kind, const FVector& Location, float Volume = 1.f, float Pitch = 1.f);
	TMap<FName, TArray<TObjectPtr<USoundBase>>> Sounds;
	bool bSoundsLoaded = false;

	// État partagé
	bool bWasSwimming = false;
	bool bHeadUnder = false;
	bool bWasHeadUnder = false;
	float HeadDepth = -1000.f;
	double HeadUnderSince = 0.0;
	float StrokePhase = 0.f;
	float LastStrokePhase = 0.f;
	float SpeedRatio = 0.f;
	/** Vitesse / vitesse de nage de base (dépasse 1 au sprint). */
	float SpeedAbs = 0.f;
	/** 0 en surface, 1 tête sous l'eau, fondu (transitions). */
	float UnderBlend = 0.f;
	float NextBubbleTime = 0.f;

	// Serveur
	bool bServerSwimming = false;
	bool bServerHeadUnder = false;

	// Joueur local
	bool bSwimUpHeld = false;
	bool bDiveHeld = false;
	bool bCameraUnder = false;
	bool bHeldHidden = false;
	float ArmBlend = 0.f;
	/** Rendu « première personne » des bras de nage actif (et plan proche d'avant, à remettre). */
	bool bArmsFirstPerson = false;
	float SavedNearClip = 0.f;
	void SetArmsFirstPerson(bool bOn);
	/** Surcouche humide des bras (M_BrasHumide) ; ligne d'eau calculée en repère rapproché (rendu première personne) ou non. */
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> WetArmsMID;
	bool bWetLineScaled = true;
	double WetUntil = 0.0;
	FVector CameraBob = FVector::ZeroVector;
	bool bMixPushed = false;

	UPROPERTY(Transient) TObjectPtr<UPostProcessComponent> UnderwaterPP;
	UPROPERTY(Transient) TObjectPtr<UPostProcessComponent> SwimPP;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> ArmLight;
	float ArmLightAlpha = 0.f;
	float SkyLux = 0.f;
	double NextSkyLuxTime = 0.0;
	UPROPERTY(Transient) TObjectPtr<USoundMix> UnderwaterMix;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> UnderwaterLoop;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> Attenuation;

	// Corps vu des autres
	UPROPERTY(Transient) TObjectPtr<UPoseableMeshComponent> SwimBody;
	bool bBodyPoseActive = false;
	float BodyBlend = 0.f;
	float BodyPitch = 0.f;
	float BodyRoll = 0.f;
	float BodyLift = 0.f;
	float BodyHeadAbove = 0.f;
	float BodyYawRate = 0.f;
	float LastBodyYaw = 0.f;
	float BodyEnter = 0.f; // 0 -> 1 juste après l'entrée dans l'eau
	bool bBodyBonesCached = false;
	TArray<int32> BodyBones; // upperarm/lowerarm/hand l,r ; thigh/calf/foot l,r ; head ; neck
	TArray<int32> SpineBones;

	// Corps animé (pack d'animations)
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> SwimAnimBody;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AnimSwimIdle;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AnimSwimFwd;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AnimSwimLeft;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AnimSwimRight;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AnimClimbUp;
	bool bAnimsLoaded = false;
	/** Le corps actif est le corps animé (sinon le corps posé en C++). */
	bool bAnimBody = false;
	/** « nage anim 0 » : forcer la pose procédurale (comparaison). */
	bool bAnimsDisabled = false;

	// Bras de nage de la vue subjective : un maillage qui joue les boucles AS_BrasNage_* (même place que
	// les bras de la vue subjective, cachés pendant ce temps). « nage bras proc » revient à la pose calculée.
	void TickSwimArms();
	void EnsureSwimArms();
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> SwimArms;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> ArmAnims;
	bool bArmAnimsLoaded = false;
	bool bArmsProcedural = false;
	bool bHidFirstPersonArms = false;
	float IdleAnimTime = 0.f;
	float TurnBlend = 0.f;
	/** Sortie de l'eau : 0 -> 1, fondu vers le corps normal (-1 : pas de sortie en cours). */
	float LeaveBlend = -1.f;
	/** Hisse sur un bord : temps dans l'animation (-1 : aucune). */
	float ClimbTime = -1.f;
	FVector ClimbAnchor = FVector::ZeroVector;
	FRotator ClimbRotation = FRotator::ZeroRotator;
	int32 ClimbAnimCount = 0;
	bool bWasSwimmingForClimb = false;
	uint8 SavedMeshTickOption = 0;
};
