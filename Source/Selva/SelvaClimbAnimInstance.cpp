// Selva - singe accroché au tronc, les deux mains sur l'écorce. Voir SelvaClimbAnimInstance.h.

#include "SelvaClimbAnimInstance.h"

#include "Selva.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "TwoBoneIK.h"

namespace
{
	/** Os d'un bras (le nom contient l'une de ces parties). */
	bool IsArmBone(const FString& Name)
	{
		static const TCHAR* Parts[] = { TEXT("scapula"), TEXT("humerus"), TEXT("forearm"), TEXT("hand"), TEXT("finger"),
			TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
		for (const TCHAR* P : Parts)
		{
			if (Name.Contains(P))
			{
				return true;
			}
		}
		return false;
	}

	/** Symétrie par rapport au plan perpendiculaire à l'axe Axis (0 = X, 1 = Y, 2 = Z). */
	FQuat MirrorQuat(const FQuat& Q, int32 Axis)
	{
		switch (Axis)
		{
		case 0: return FQuat(Q.X, -Q.Y, -Q.Z, Q.W);
		case 1: return FQuat(-Q.X, Q.Y, -Q.Z, Q.W);
		default: return FQuat(-Q.X, -Q.Y, Q.Z, Q.W);
		}
	}

	FVector MirrorVec(FVector V, int32 Axis)
	{
		V[Axis] = -V[Axis];
		return V;
	}

	struct FSelvaClimbProxy : public FAnimInstanceProxy
	{
		explicit FSelvaClimbProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

		TWeakObjectPtr<UAnimSequence> Pose;
		float PoseTime = 0.f;
		int32 MirrorMode = 1;
		FVector LimbTarget[4];
		bool bLimbIK[4] = { false, false, false, false };

		// Paires (source, cible) en indices compacts, triées par cible ; recalculées si le mode change.
		int32 PairsMode = -1;
		int32 Axis = 1;
		TArray<TPair<FCompactPoseBoneIndex, FCompactPoseBoneIndex>> Pairs;
		TArray<FQuat> Fix; // rotation qui ramène la source en miroir sur la cible, mesurée sur la pose de référence

		virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
			const USelvaClimbAnimInstance* Inst = CastChecked<USelvaClimbAnimInstance>(InAnimInstance);
			Pose = Inst->Pose;
			PoseTime = Inst->PoseTime;
			MirrorMode = Inst->MirrorMode;
			for (int32 L = 0; L < 4; ++L)
			{
				LimbTarget[L] = Inst->LimbTarget[L];
				bLimbIK[L] = Inst->bLimbIK[L];
			}
		}

		void BuildPairs(const FCompactPose& Out)
		{
			PairsMode = MirrorMode;
			Pairs.Reset();
			Fix.Reset();
			if (MirrorMode == 0)
			{
				return;
			}
			const FBoneContainer& Bones = Out.GetBoneContainer();
			const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();
			TMap<FString, FCompactPoseBoneIndex> ByName;
			for (FCompactPoseBoneIndex I : Out.ForEachBoneIndex())
			{
				ByName.Add(Ref.GetBoneName(Bones.MakeMeshPoseIndex(I).GetInt()).ToString(), I);
			}
			const TCHAR* From = MirrorMode == 1 ? TEXT("_r_") : TEXT("_l_");
			const TCHAR* To = MirrorMode == 1 ? TEXT("_l_") : TEXT("_r_");

			FPoseContext RefPose(this);
			RefPose.ResetToRefPose();
			FCSPose<FCompactPose> RefCS;
			RefCS.InitPose(RefPose.Pose);

			// Axe de symétrie : celui où les deux épaules (ou les deux bras) s'écartent le plus.
			for (const TCHAR* Probe : { TEXT("humerus_bone"), TEXT("scapula_bone"), TEXT("hand_bone") })
			{
				const FCompactPoseBoneIndex* L = nullptr;
				const FCompactPoseBoneIndex* R = nullptr;
				for (const TPair<FString, FCompactPoseBoneIndex>& It : ByName)
				{
					if (It.Key.EndsWith(FString(TEXT("_l_")) + Probe)) { L = &It.Value; }
					if (It.Key.EndsWith(FString(TEXT("_r_")) + Probe)) { R = &It.Value; }
				}
				if (L && R)
				{
					const FVector D = RefCS.GetComponentSpaceTransform(*L).GetLocation() - RefCS.GetComponentSpaceTransform(*R).GetLocation();
					Axis = FMath::Abs(D.X) >= FMath::Abs(D.Y) ? (FMath::Abs(D.X) >= FMath::Abs(D.Z) ? 0 : 2) : (FMath::Abs(D.Y) >= FMath::Abs(D.Z) ? 1 : 2);
					break;
				}
			}

			for (const TPair<FString, FCompactPoseBoneIndex>& It : ByName)
			{
				if (!It.Key.Contains(From) || !IsArmBone(It.Key))
				{
					continue;
				}
				const FCompactPoseBoneIndex* Target = ByName.Find(It.Key.Replace(From, To));
				if (!Target)
				{
					continue;
				}
				Pairs.Add(TPair<FCompactPoseBoneIndex, FCompactPoseBoneIndex>(It.Value, *Target));
			}
			Pairs.Sort([](const TPair<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& A, const TPair<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& B)
			{
				return A.Value.GetInt() < B.Value.GetInt();
			});
			for (const TPair<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& P : Pairs)
			{
				const FQuat MirSrc = MirrorQuat(RefCS.GetComponentSpaceTransform(P.Key).GetRotation(), Axis);
				const FQuat Dst = RefCS.GetComponentSpaceTransform(P.Value).GetRotation();
				Fix.Add((MirSrc.Inverse() * Dst).GetNormalized());
			}
			UE_LOG(LogSelva, Log, TEXT("[Faune] prise à deux mains : %d os recopiés en miroir (axe %d)"), Pairs.Num(), Axis);
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			const UAnimSequence* Anim = Pose.Get();
			if (!Anim)
			{
				Output.ResetToRefPose();
				return true;
			}
			{
				FAnimationPoseData Data(Output);
				Anim->GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(PoseTime)));
			}
			if (PairsMode != MirrorMode)
			{
				BuildPairs(Output.Pose);
			}
			FCSPose<FCompactPose> CS;
			CS.InitPose(Output.Pose);
			if (Pairs.Num() > 0)
			{
			TArray<FBoneTransform> Set;
			Set.Reserve(Pairs.Num());
			for (int32 K = 0; K < Pairs.Num(); ++K)
			{
				const FTransform Src = CS.GetComponentSpaceTransform(Pairs[K].Key);
				FTransform Dst = CS.GetComponentSpaceTransform(Pairs[K].Value);
				Dst.SetLocation(MirrorVec(Src.GetLocation(), Axis));
				Dst.SetRotation((MirrorQuat(Src.GetRotation(), Axis) * Fix[K]).GetNormalized());
				Set.Add(FBoneTransform(Pairs[K].Value, Dst));
			}
			CS.SafeSetCSBoneTransforms(Set);
			}
			// Mains et pieds sur l'écorce : épaule-coude-poignet et cuisse-genou-cheville, le coude et le genou gardent
			// leur côté (cible du pli = leur place actuelle, poussée vers l'extérieur du membre).
			static const TCHAR* Chains[4][3] = {
				{ TEXT("macaque_l_humerus_bone"), TEXT("macaque_l_forearm_bone"), TEXT("macaque_l_hand_bone") },
				{ TEXT("macaque_r_humerus_bone"), TEXT("macaque_r_forearm_bone"), TEXT("macaque_r_hand_bone") },
				{ TEXT("macaque_l_thigh_bone"), TEXT("macaque_l_knee_bone"), TEXT("macaque_l_ankle_bone") },
				{ TEXT("macaque_r_thigh_bone"), TEXT("macaque_r_knee_bone"), TEXT("macaque_r_ankle_bone") } };
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			for (int32 L = 0; L < 4; ++L)
			{
				if (!bLimbIK[L])
				{
					continue;
				}
				FCompactPoseBoneIndex Idx[3] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
				bool bOk = true;
				for (int32 B = 0; B < 3; ++B)
				{
					const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(Chains[L][B]);
					Idx[B] = Mesh != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh)) : FCompactPoseBoneIndex(INDEX_NONE);
					bOk = bOk && Idx[B].IsValid();
				}
				if (!bOk)
				{
					continue;
				}
				FTransform Root = CS.GetComponentSpaceTransform(Idx[0]);
				FTransform Joint = CS.GetComponentSpaceTransform(Idx[1]);
				FTransform End = CS.GetComponentSpaceTransform(Idx[2]);
				const FVector Mid = 0.5f * (Root.GetLocation() + End.GetLocation());
				const FVector Pole = Joint.GetLocation() + (Joint.GetLocation() - Mid).GetSafeNormal() * 60.f;
				AnimationCore::SolveTwoBoneIK(Root, Joint, End, Pole, LimbTarget[L], false, 1.0, 1.0);
				TArray<FBoneTransform> Limb;
				Limb.Add(FBoneTransform(Idx[0], Root));
				Limb.Add(FBoneTransform(Idx[1], Joint));
				Limb.Add(FBoneTransform(Idx[2], End));
				Limb.Sort([](const FBoneTransform& A, const FBoneTransform& B) { return A.BoneIndex.GetInt() < B.BoneIndex.GetInt(); });
				CS.SafeSetCSBoneTransforms(Limb);
			}
			FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(CS, Output.Pose);
			return true;
		}
	};
}

FAnimInstanceProxy* USelvaClimbAnimInstance::CreateAnimInstanceProxy()
{
	return new FSelvaClimbProxy(this);
}
