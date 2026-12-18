// Selva - lecteur d'animations du corps qui nage (vu des autres), sans Animation Blueprint.
//
// USelvaSwimComponent donne à chaque image une liste de couches (animation, instant, poids) et,
// au besoin, une pose fixe à mêler par-dessus (la pose de marche au moment d'entrer dans l'eau,
// ou celle du corps normal au moment d'en sortir) : le proxy évalue et mélange tout cela sur le
// fil d'animation. Les animations peuvent venir d'un autre squelette aux os de mêmes noms
// (mannequin UE5) : le moteur fait la correspondance par nom.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "SelvaSwimAnimInstance.generated.h"

class UAnimSequenceBase;

USTRUCT()
struct FSelvaSwimAnimLayer
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UAnimSequenceBase> Anim;
	float Time = 0.f;
	float Weight = 0.f;
	/** La translation de l'os racine est retirée (mouvement porté par la capsule). */
	bool bStripRoot = false;
};

struct FSelvaSwimAnimProxy : public FAnimInstanceProxy
{
	FSelvaSwimAnimProxy() = default;
	explicit FSelvaSwimAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	TArray<FSelvaSwimAnimLayer> Layers;
	/** Pose fixe (espace local, indices du maillage) et son poids par-dessus les couches. */
	TArray<FTransform> OverPose;
	float OverWeight = 0.f;
};

UCLASS(Transient, NotBlueprintable)
class SELVA_API USelvaSwimAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	void SetLayers(const TArray<FSelvaSwimAnimLayer>& InLayers) { Layers = InLayers; }
	void SetOverPose(const TArray<FTransform>& Pose, float Weight);
	void SetOverWeight(float Weight) { OverWeight = Weight; }

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSelvaSwimAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }

private:
	friend struct FSelvaSwimAnimProxy;
	UPROPERTY(Transient) TArray<FSelvaSwimAnimLayer> Layers;
	TArray<FTransform> OverPose;
	float OverWeight = 0.f;
	bool bOverPoseDirty = false;
};
