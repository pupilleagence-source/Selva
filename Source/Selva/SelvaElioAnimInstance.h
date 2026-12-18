// Corps d'Elio dans le jeu : il recopie, à chaque image, la pose du corps animé du personnage
// (Survival Character, caché) par le reciblage RTG_Survie_vers_Elio. Pas d'Anim Blueprint.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimNodes/AnimNode_RetargetPoseFromMesh.h"
#include "SelvaElioAnimInstance.generated.h"

class UIKRetargeter;

USTRUCT()
struct FSelvaElioAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FSelvaElioAnimProxy() = default;
	explicit FSelvaElioAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void Initialize(UAnimInstance* Instance) override;
	virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override;
	virtual void CacheBones() override;
	virtual void UpdateAnimationNode(const FAnimationUpdateContext& Context) override;
	virtual bool Evaluate(FPoseContext& Output) override;
	virtual FAnimNode_Base* GetCustomRootNode() override { return &Retarget; }
	virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override { OutNodes.Add(&Retarget); }

	FAnimNode_RetargetPoseFromMesh Retarget;
};

UCLASS(Transient, NotBlueprintable)
class SELVA_API USelvaElioAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Source : le corps animé du personnage ; reciblage : RTG de ce corps vers Elio. */
	void Configure(USkeletalMeshComponent* Source, UIKRetargeter* Retargeter);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSelvaElioAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) override { delete static_cast<FSelvaElioAnimProxy*>(Proxy); }

	UPROPERTY(Transient)
	TObjectPtr<UIKRetargeter> RetargeterAsset;
};
