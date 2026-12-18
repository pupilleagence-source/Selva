// Selva - lecteur d'animations du corps qui nage. Voir SelvaSwimAnimInstance.h.

#include "SelvaSwimAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"

void USelvaSwimAnimInstance::SetOverPose(const TArray<FTransform>& Pose, float Weight)
{
	OverPose = Pose;
	OverWeight = Weight;
	bOverPoseDirty = true;
}

void FSelvaSwimAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	// Fil de jeu : copie de ce que le composant de nage a demandé pour cette image.
	if (USelvaSwimAnimInstance* Instance = Cast<USelvaSwimAnimInstance>(InAnimInstance))
	{
		Layers = Instance->Layers;
		if (Instance->bOverPoseDirty)
		{
			OverPose = Instance->OverPose;
			Instance->bOverPoseDirty = false;
		}
		OverWeight = Instance->OverWeight;
	}
}

bool FSelvaSwimAnimProxy::Evaluate(FPoseContext& Output)
{
	float Total = 0.f;
	for (const FSelvaSwimAnimLayer& Layer : Layers)
	{
		Total += Layer.Anim && Layer.Weight > KINDA_SMALL_NUMBER ? Layer.Weight : 0.f;
	}
	if (Total <= KINDA_SMALL_NUMBER)
	{
		Output.ResetToRefPose();
	}
	else
	{
		bool bFirst = true;
		FPoseContext Temp(Output);
		for (const FSelvaSwimAnimLayer& Layer : Layers)
		{
			if (!Layer.Anim || Layer.Weight <= KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const float W = Layer.Weight / Total;
			Temp.ResetToRefPose();
			FAnimationPoseData PoseData(Temp);
			Layer.Anim->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(Layer.Time), false));
			if (Layer.bStripRoot)
			{
				const FCompactPoseBoneIndex Root(0);
				Temp.Pose[Root].SetTranslation(FVector::ZeroVector);
			}
			const ScalarRegister VW(W);
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				if (bFirst)
				{
					Output.Pose[Bone] = Temp.Pose[Bone] * VW;
				}
				else
				{
					Output.Pose[Bone].AccumulateWithShortestRotation(Temp.Pose[Bone], VW);
				}
			}
			bFirst = false;
		}
		Output.Pose.NormalizeRotations();
	}

	// Pose fixe par-dessus (fondu d'entrée ou de sortie de l'eau).
	if (OverWeight > KINDA_SMALL_NUMBER && OverPose.Num() > 0)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const float A = FMath::Clamp(OverWeight, 0.f, 1.f);
		for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
		{
			const int32 MeshIndex = Bones.MakeMeshPoseIndex(Bone).GetInt();
			if (OverPose.IsValidIndex(MeshIndex))
			{
				FTransform Blended;
				Blended.Blend(Output.Pose[Bone], OverPose[MeshIndex], A);
				Output.Pose[Bone] = Blended;
			}
		}
	}
	return true;
}
