// Selva - animation des modèles d'animaux qui n'ont qu'une marche. Voir SelvaTripoAnimInstance.h.

#include "SelvaTripoAnimInstance.h"

#include "Selva.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	struct FSelvaTripoProxy : public FAnimInstanceProxy
	{
		explicit FSelvaTripoProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

		TWeakObjectPtr<UAnimSequence> Walk;
		float WalkTime = 0.f;
		float StandAlpha = 0.f;
		FRotator HeadOffset = FRotator::ZeroRotator;
		FName HeadBone;
		float StandTime = -1.f; // cherché au premier calcul, gardé ensuite

		virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
			const USelvaTripoAnimInstance* Inst = CastChecked<USelvaTripoAnimInstance>(InAnimInstance);
			Walk = Inst->Walk;
			WalkTime = Inst->WalkTime;
			StandAlpha = Inst->StandAlpha;
			HeadOffset = Inst->HeadOffset;
			HeadBone = Inst->GetHeadBone();
		}

		void FindStandTime(const UAnimSequence* Anim)
		{
			const float Length = Anim->GetPlayLength();
			constexpr int32 Samples = 40;
			TArray<TArray<float>> Z; // [échantillon][os]
			TArray<FVector> RefLoc;
			for (int32 S = 0; S < Samples; ++S)
			{
				FPoseContext Tmp(this);
				FAnimationPoseData Data(Tmp);
				Anim->GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(Length * S / Samples)));
				FCSPose<FCompactPose> CS;
				CS.InitPose(Tmp.Pose);
				TArray<float>& Row = Z.AddDefaulted_GetRef();
				for (FCompactPoseBoneIndex I : Tmp.Pose.ForEachBoneIndex())
				{
					const FVector L = CS.GetComponentSpaceTransform(I).GetLocation();
					Row.Add(L.Z);
					if (S == 0)
					{
						RefLoc.Add(L);
					}
				}
			}
			if (RefLoc.Num() < 4)
			{
				StandTime = 0.f;
				return;
			}
			FVector Center = FVector::ZeroVector;
			for (const FVector& L : RefLoc) { Center += L; }
			Center /= RefLoc.Num();
			// Un pied par coin (avant/arrière, gauche/droite, quel que soit l'axe du modèle) : l'os le plus bas.
			int32 Feet[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 B = 0; B < RefLoc.Num(); ++B)
			{
				const int32 Q = (RefLoc[B].X > Center.X ? 1 : 0) + (RefLoc[B].Y > Center.Y ? 2 : 0);
				if (Feet[Q] == INDEX_NONE || RefLoc[B].Z < RefLoc[Feet[Q]].Z)
				{
					Feet[Q] = B;
				}
			}
			float BestScore = TNumericLimits<float>::Max();
			int32 Best = 0;
			for (int32 S = 0; S < Samples; ++S)
			{
				float Score = 0.f;
				for (const int32 F : Feet)
				{
					if (F == INDEX_NONE) { continue; }
					float Lowest = TNumericLimits<float>::Max();
					for (int32 K = 0; K < Samples; ++K) { Lowest = FMath::Min(Lowest, Z[K][F]); }
					Score += Z[S][F] - Lowest;
				}
				if (Score < BestScore)
				{
					BestScore = Score;
					Best = S;
				}
			}
			StandTime = Length * Best / Samples;
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			const UAnimSequence* Anim = Walk.Get();
			if (!Anim)
			{
				Output.ResetToRefPose();
				return true;
			}
			if (StandTime < 0.f)
			{
				FindStandTime(Anim);
			}
			{
				FAnimationPoseData Data(Output);
				Anim->GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(WalkTime)));
			}
			if (StandAlpha > 0.001f)
			{
				FPoseContext Stand(this);
				FAnimationPoseData Data(Stand);
				Anim->GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(StandTime)));
				for (FCompactPoseBoneIndex I : Output.Pose.ForEachBoneIndex())
				{
					Output.Pose[I].BlendWith(Stand.Pose[I], StandAlpha);
				}
			}
			if (!HeadBone.IsNone() && !HeadOffset.IsNearlyZero())
			{
				const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
				const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(HeadBone);
				if (MeshIndex != INDEX_NONE)
				{
					const FCompactPoseBoneIndex C = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
					if (C.IsValid())
					{
						FTransform& T = Output.Pose[C];
						T.SetRotation((FQuat(HeadOffset) * T.GetRotation()).GetNormalized());
					}
				}
			}
			return true;
		}
	};
}

FAnimInstanceProxy* USelvaTripoAnimInstance::CreateAnimInstanceProxy()
{
	return new FSelvaTripoProxy(this);
}

void USelvaTripoAnimInstance::Prepare(USkeletalMeshComponent* Skin)
{
	const USkeletalMesh* Mesh = Skin ? Skin->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	FName Neck;
	for (int32 I = 0; I < Ref.GetNum(); ++I)
	{
		const FString Name = Ref.GetBoneName(I).ToString();
		if (HeadBone.IsNone() && Name.Contains(TEXT("head")) && !Name.Contains(TEXT("end")) && !Name.Contains(TEXT("top")))
		{
			HeadBone = Ref.GetBoneName(I);
		}
		if (Neck.IsNone() && Name.Contains(TEXT("neck")))
		{
			Neck = Ref.GetBoneName(I);
		}
	}
	if (HeadBone.IsNone())
	{
		HeadBone = Neck;
	}
	UE_LOG(LogSelva, Verbose, TEXT("[Faune] %s : os de la tête %s"), *Mesh->GetName(), *HeadBone.ToString());
}
