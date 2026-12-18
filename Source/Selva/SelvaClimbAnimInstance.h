// Selva - singe accroché au tronc, les deux mains sur l'écorce (14 déc., demande de Hugo : « une vraie prise à 2 mains »).
//
// Le pack n'a pas de pose à deux mains : l'escalade (ClimbIdle) garde une main près de la tête. Ici, sans AnimBP ni asset :
// une image de l'escalade, figée, puis le bras qui tient le tronc est recopié en miroir sur l'autre bras (épaule, bras,
// avant-bras, main, doigts), d'un côté à l'autre du plan de symétrie du corps. Les deux mains serrent alors le tronc,
// chacune de son côté.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SelvaClimbAnimInstance.generated.h"

class UAnimSequence;

UCLASS(Transient, NotBlueprintable)
class SELVA_API USelvaClimbAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** L'animation dont une image est figée. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Pose;
	/** Instant figé (s). */
	float PoseTime = 0.f;
	/** 0 = pas de miroir, 1 = le bras droit recopié sur le gauche, 2 = le gauche sur le droit. */
	int32 MirrorMode = 1;
	/** Mains et pieds posés sur l'écorce : cible du poignet ou de la cheville, dans le repère du modèle.
	 *  Ordre : bras gauche, bras droit, jambe gauche, jambe droite. */
	FVector LimbTarget[4] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	bool bLimbIK[4] = { false, false, false, false };

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
