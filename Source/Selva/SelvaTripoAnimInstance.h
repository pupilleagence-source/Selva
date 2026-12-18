// Selva - animation des modèles d'animaux qui n'ont qu'une marche (Tripo : capybara, tapir, jaguar).
//
// Sans animation d'attente, l'animal arrêté était figé au premier pas de la marche. Ici, sans AnimBP ni asset :
//  - en marche : la marche, à la vitesse de l'animal ;
//  - à l'arrêt : fondu doux (0,6 s) vers une pose debout prise DANS la marche, à l'instant où les quatre pattes
//    sont posées (cherché une fois par modèle : les 4 os les plus bas, un par coin) ;
//  - debout : petits mouvements de tête (os « head » / « neck » du squelette) et respiration (flanc, déjà fait
//    par ASelvaAnimal).
// Les paramètres sont posés par ASelvaAnimal::UpdateModelAnimation à chaque image.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SelvaTripoAnimInstance.generated.h"

class UAnimSequence;

UCLASS(Transient, NotBlueprintable)
class SELVA_API USelvaTripoAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** La marche du modèle. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Walk;
	/** Temps courant dans la marche (s). */
	float WalkTime = 0.f;
	/** 0 = marche, 1 = pose debout. */
	float StandAlpha = 0.f;
	/** Rotation de la tête en plus (degrés). */
	FRotator HeadOffset = FRotator::ZeroRotator;

	/** Instant de la marche où les 4 pattes sont posées (-1 = pas encore cherché). */
	float GetStandTime() const { return StandTime; }
	FName GetHeadBone() const { return HeadBone; }

	/** Cherche la pose debout et l'os de la tête (une fois, sur le thread du jeu). */
	void Prepare(USkeletalMeshComponent* Skin);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
	float StandTime = -1.f;
	FName HeadBone;
};
