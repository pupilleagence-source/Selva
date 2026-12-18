#include "SelvaElioAnimInstance.h"

#include "Components/SkeletalMeshComponent.h"
#include "Retargeter/IKRetargeter.h"

void FSelvaElioAnimProxy::Initialize(UAnimInstance* Instance)
{
	FAnimInstanceProxy::Initialize(Instance);
	FAnimationInitializeContext Context(this);
	Retarget.Initialize_AnyThread(Context);
}

void FSelvaElioAnimProxy::PreUpdate(UAnimInstance* Instance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
	Retarget.PreUpdate(Instance); // recopie la pose du corps source sur le fil de jeu
}

void FSelvaElioAnimProxy::CacheBones()
{
	if (bBoneCachesInvalidated)
	{
		FAnimationCacheBonesContext Context(this);
		Retarget.CacheBones_AnyThread(Context);
		bBoneCachesInvalidated = false;
	}
}

void FSelvaElioAnimProxy::UpdateAnimationNode(const FAnimationUpdateContext& Context)
{
	Retarget.Update_AnyThread(Context);
}

bool FSelvaElioAnimProxy::Evaluate(FPoseContext& Output)
{
	Retarget.Evaluate_AnyThread(Output);
	return true;
}

void USelvaElioAnimInstance::Configure(USkeletalMeshComponent* Source, UIKRetargeter* Retargeter)
{
	RetargeterAsset = Retargeter;
	FSelvaElioAnimProxy& Proxy = GetProxyOnGameThread<FSelvaElioAnimProxy>();
	Proxy.Retarget.RetargetFrom = ERetargetSourceMode::CustomSkeletalMeshComponent;
	Proxy.Retarget.SourceMeshComponent = Source;
	Proxy.Retarget.IKRetargeterAsset = Retargeter;
	Proxy.Retarget.bSuppressWarnings = true;
}
