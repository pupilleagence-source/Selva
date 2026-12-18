// Selva - animation du corps vu de l'extérieur (compagnons IA et autres joueurs), PROVISOIRE.
//
// Pas d'Animation Blueprint : tout est calculé en C++ dans le « proxy » d'animation, à partir des
// animations gratuites d'Epic (mannequin du plugin MoverExamples livré avec le moteur, et celles du
// pack gratuit Survival Character quand il est installé) :
//   - marche / course : échantillons du blend space de locomotion, mêlés selon la vitesse, pas calés ;
//   - accroupi : immobile ou marche accroupie selon la vitesse ;
//   - saut et chute ;
//   - mort : animation de chute en avant, figée sur sa dernière image ;
//   - à terre : même pose couchée, qui respire ; ligoté : accroupi, bras dans le dos ;
//     pendu : bras levés, jambes ballantes.
// Gestes de travail : Epic ne fournit aucune animation de coup, de récolte ou de construction pour
// le mannequin. Ils sont donc tracés en code par-dessus la locomotion (rotation du buste et des bras
// en repère du corps) : coup d'arme, coup de hache sur un arbre, ramasser / récolter, construire,
// et relever un allié (accroupi, bras tendus vers lui, pressions répétées).
// Le tout est provisoire, en attendant de vraies animations (capture ou pack dédié).
//
// Données d'entrée : ASelvaCharacter::UpdateBodyAnimation (vitesse, accroupi, chute, mort, à terre,
// aide en cours) ; les gestes ponctuels arrivent de ASelvaCharacter::Multicast_BodyGesture (serveur ->
// tout le monde), donc tout ce qui est vu est le même chez chaque joueur.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "SelvaBodyAnimInstance.generated.h"

class UAnimSequence;
class UAnimSequenceBase;
class UBlendSpace;

/** Geste ponctuel du corps (répliqué par multicast). */
UENUM()
enum class ESelvaBodyGesture : uint8
{
	None,
	Swing,  // coup d'arme
	Chop,   // coup de hache sur un arbre
	Gather, // ramasser, récolter, dépecer
	Build,  // poser un plan, apporter un matériau au chantier
};

/** Posture continue du corps. */
enum class ESelvaBodyPosture : uint8
{
	Normal,
	Dead,
	Downed,
	Bound,
	Hanging,
	Helping,
};

/** Animations utilisées (chargées par ASelvaCharacter). */
struct FSelvaBodyAnimSet
{
	TObjectPtr<UBlendSpace> Locomotion = nullptr;
	/** Attente debout, mêlée sous IdleBlendSpeed (sinon le blend space joue une marche sur place à l'arrêt). */
	TObjectPtr<UAnimSequenceBase> Idle = nullptr;
	TObjectPtr<UAnimSequenceBase> Jump = nullptr;
	TObjectPtr<UAnimSequenceBase> Fall = nullptr;
	TObjectPtr<UAnimSequenceBase> CrouchIdle = nullptr;
	TObjectPtr<UAnimSequenceBase> CrouchWalk = nullptr;
	TObjectPtr<UAnimSequenceBase> Death = nullptr;
	/** Vitesse (cm/s) de la marche accroupie telle qu'animée. */
	float CrouchWalkSpeed = 150.f;
	/** En dessous de cette vitesse (cm/s), la pose d'attente remplace peu à peu la marche ; à 0, attente pure. */
	float IdleBlendSpeed = 90.f;
};

/** Ce que le jeu donne à l'animation à chaque image (copié vers le proxy). */
struct FSelvaBodyAnimInput
{
	float Speed = 0.f;
	float VerticalSpeed = 0.f;
	bool bFalling = false;
	bool bCrouched = false;
	ESelvaBodyPosture Posture = ESelvaBodyPosture::Normal;
	/** Test : geste figé à cet instant (0 à 1), pour les captures. */
	ESelvaBodyGesture FrozenGesture = ESelvaBodyGesture::None;
	float FrozenGestureT = 0.f;
};

struct FSelvaBodyAnimProxy : public FAnimInstanceProxy
{
	FSelvaBodyAnimProxy() = default;
	explicit FSelvaBodyAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual void Update(float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	// Copies du jeu (thread de jeu -> thread d'animation, dans PreUpdate).
	FSelvaBodyAnimSet Anims;
	FSelvaBodyAnimInput Input;
	ESelvaBodyGesture PendingGesture = ESelvaBodyGesture::None;
	int32 PendingGestureSerial = 0;

private:
	enum class EBase : uint8 { Locomotion, Crouch, Jump, Fall, Dead, Downed, Bound, Hanging, Helping };
	EBase ChooseBase() const;
	/** Pose de base d'un état (sans geste). */
	void EvaluateBase(EBase Base, FPoseContext& Output);
	void EvaluateSequence(const UAnimSequenceBase* Anim, double Time, FPoseContext& Output) const;
	void EvaluateLocomotion(FPoseContext& Output);
	void EvaluateMoving(FPoseContext& Output);
	/** Gestes et postures tracés en code, par-dessus la pose. */
	void ApplyOverlay(EBase Base, FPoseContext& Output) const;

	// Locomotion : échantillons du blend space triés par vitesse, phase commune (pas calés).
	struct FLocoSample { const UAnimSequence* Anim = nullptr; float Speed = 0.f; float Length = 1.f; };
	TArray<FLocoSample> LocoSamples;
	const UBlendSpace* LocoSource = nullptr;
	float LocoPhase = 0.f;
	float CrouchTime = 0.f;
	float OneShotTime = 0.f; // saut, mort
	float Clock = 0.f;

	EBase Current = EBase::Locomotion;
	EBase Previous = EBase::Locomotion;
	float BlendAlpha = 1.f; // 1 = état courant seul
	float BlendDuration = 0.2f;

	ESelvaBodyGesture Gesture = ESelvaBodyGesture::None;
	int32 GestureSerial = 0;
	float GestureTime = 0.f;
	float GestureDuration = 0.f;
};

UCLASS(Transient, NotBlueprintable)
class SELVA_API USelvaBodyAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	void SetAnims(const FSelvaBodyAnimSet& InAnims) { Anims = InAnims; }
	void SetInput(const FSelvaBodyAnimInput& InInput) { Input = InInput; }
	void PlayGesture(ESelvaBodyGesture InGesture) { Gesture = InGesture; ++GestureSerial; }

	/** Durée d'un geste (s). */
	static float GetGestureDuration(ESelvaBodyGesture InGesture);
	/** Part de la pose d'attente dans la locomotion à cette vitesse (1 = attente pure, 0 = marche/course). */
	static float GetIdleWeight(const FSelvaBodyAnimSet& InAnims, float Speed)
	{
		return InAnims.Idle ? 1.f - FMath::Clamp(Speed / FMath::Max(InAnims.IdleBlendSpeed, 1.f), 0.f, 1.f) : 0.f;
	}

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
	friend struct FSelvaBodyAnimProxy;
	FSelvaBodyAnimSet Anims;
	FSelvaBodyAnimInput Input;
	ESelvaBodyGesture Gesture = ESelvaBodyGesture::None;
	int32 GestureSerial = 0;
};
