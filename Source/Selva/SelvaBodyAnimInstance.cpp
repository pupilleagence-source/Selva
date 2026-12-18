// Selva - animation du corps vu de l'extérieur, provisoire (voir SelvaBodyAnimInstance.h).

#include "SelvaBodyAnimInstance.h"

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/BlendSpace.h"
#include "AnimationRuntime.h"
#include "BonePose.h"

namespace SelvaBodyAnim
{
	// Repère du corps (maillage du mannequin) : +Y devant, +Z en haut, +X à gauche du personnage.
	const FVector Up(0.f, 0.f, 1.f);
	const FVector Lateral(1.f, 0.f, 0.f);

	/** Applique une rotation exprimée dans le repère du corps à un os (autour de sa propre articulation). */
	void RotateBone(FCompactPose& Pose, const FName& Bone, const FQuat& DeltaCS)
	{
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(Bone);
		if (MeshIndex == INDEX_NONE)
		{
			return;
		}
		const FCompactPoseBoneIndex Index = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
		if (!Index.IsValid())
		{
			return;
		}
		FQuat ParentCS = FQuat::Identity;
		for (FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index); Parent.IsValid(); Parent = Bones.GetParentBoneIndex(Parent))
		{
			ParentCS = Pose[Parent].GetRotation() * ParentCS;
		}
		FTransform& Local = Pose[Index];
		Local.SetRotation((ParentCS.Inverse() * DeltaCS * ParentCS * Local.GetRotation()).GetNormalized());
	}

	FQuat Around(const FVector& Axis, float Degrees)
	{
		return FQuat(Axis, FMath::DegreesToRadians(Degrees));
	}

	/** Réglage tracé en code : angles en degrés. */
	struct FOverlay
	{
		float Twist = 0.f;     // buste tourné vers la droite (+) ou la gauche (-)
		float Lean = 0.f;      // buste penché en avant (+) ou en arrière (-)
		float RightArm = 0.f;  // bras droit levé vers l'avant (0 = le long du corps, 90 = à l'horizontale devant, 180 = au-dessus)
		float RightFore = 0.f; // coude droit plié
		float LeftArm = 0.f;
		float LeftFore = 0.f;

		FOverlay operator*(float W) const { return { Twist * W, Lean * W, RightArm * W, RightFore * W, LeftArm * W, LeftFore * W }; }
		FOverlay operator+(const FOverlay& O) const { return { Twist + O.Twist, Lean + O.Lean, RightArm + O.RightArm, RightFore + O.RightFore, LeftArm + O.LeftArm, LeftFore + O.LeftFore }; }
	};

	struct FKey
	{
		float T;
		FOverlay Value;
	};

	FOverlay Sample(const TArrayView<const FKey> Keys, float T)
	{
		if (Keys.IsEmpty())
		{
			return FOverlay();
		}
		if (T <= Keys[0].T)
		{
			return Keys[0].Value;
		}
		for (int32 Index = 1; Index < Keys.Num(); ++Index)
		{
			if (T <= Keys[Index].T)
			{
				const float Span = FMath::Max(Keys[Index].T - Keys[Index - 1].T, KINDA_SMALL_NUMBER);
				const float A = FMath::SmoothStep(0.f, 1.f, (T - Keys[Index - 1].T) / Span);
				return Keys[Index - 1].Value * (1.f - A) + Keys[Index].Value * A;
			}
		}
		return Keys.Last().Value;
	}

	//                                   T     Torsion Penché BrasD CoudeD BrasG CoudeG
	const FKey SwingKeys[] = { { 0.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } },
	                           { 0.35f, {  35.f,  -5.f, 150.f, 60.f,  90.f, 40.f } },
	                           { 0.55f, { -25.f,  20.f,  35.f,  5.f,  40.f, 10.f } },
	                           { 1.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } } };
	const FKey ChopKeys[] = {  { 0.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } },
	                           { 0.40f, {  50.f,   0.f, 100.f, 50.f,  80.f, 40.f } },
	                           { 0.58f, { -35.f,  12.f,  80.f, 10.f,  75.f, 10.f } },
	                           { 1.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } } };
	const FKey GatherKeys[] = { { 0.00f, {  0.f,   0.f,   0.f,  0.f,   0.f,  0.f } },
	                           { 0.35f, {   0.f,  60.f,  70.f, 10.f,  60.f, 10.f } },
	                           { 0.70f, {   0.f,  60.f,  60.f, 30.f,  50.f, 30.f } },
	                           { 1.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } } };
	const FKey BuildKeys[] = { { 0.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } },
	                           { 0.20f, {  10.f,  25.f, 115.f, 70.f,  50.f, 20.f } },
	                           { 0.35f, {   0.f,  30.f,  45.f, 15.f,  50.f, 20.f } },
	                           { 0.55f, {  10.f,  25.f, 115.f, 70.f,  50.f, 20.f } },
	                           { 0.70f, {   0.f,  30.f,  45.f, 15.f,  50.f, 20.f } },
	                           { 1.00f, {   0.f,   0.f,   0.f,  0.f,   0.f,  0.f } } };

	TArrayView<const FKey> KeysFor(ESelvaBodyGesture Gesture)
	{
		switch (Gesture)
		{
		case ESelvaBodyGesture::Swing: return SwingKeys;
		case ESelvaBodyGesture::Chop: return ChopKeys;
		case ESelvaBodyGesture::Gather: return GatherKeys;
		case ESelvaBodyGesture::Build: return BuildKeys;
		default: return TArrayView<const FKey>();
		}
	}

	void ApplyOverlay(FCompactPose& Pose, const FOverlay& O)
	{
		// Buste : torsion répartie sur deux vertèbres, penché depuis le bas du dos.
		if (!FMath::IsNearlyZero(O.Twist) || !FMath::IsNearlyZero(O.Lean))
		{
			RotateBone(Pose, TEXT("spine_01"), Around(Up, O.Twist * 0.5f) * Around(Lateral, -O.Lean * 0.6f));
			RotateBone(Pose, TEXT("spine_03"), Around(Up, O.Twist * 0.5f) * Around(Lateral, -O.Lean * 0.4f));
		}
		// Bras : levés vers l'avant autour de l'axe des épaules, puis coude plié dans le même sens.
		if (!FMath::IsNearlyZero(O.RightArm)) { RotateBone(Pose, TEXT("upperarm_r"), Around(Lateral, O.RightArm)); }
		if (!FMath::IsNearlyZero(O.RightFore)) { RotateBone(Pose, TEXT("lowerarm_r"), Around(Lateral, O.RightFore)); }
		if (!FMath::IsNearlyZero(O.LeftArm)) { RotateBone(Pose, TEXT("upperarm_l"), Around(Lateral, O.LeftArm)); }
		if (!FMath::IsNearlyZero(O.LeftFore)) { RotateBone(Pose, TEXT("lowerarm_l"), Around(Lateral, O.LeftFore)); }
	}
}

// ---------------------------------------------------------------------------------------
// Instance (thread de jeu)
// ---------------------------------------------------------------------------------------

FAnimInstanceProxy* USelvaBodyAnimInstance::CreateAnimInstanceProxy()
{
	return new FSelvaBodyAnimProxy(this);
}

float USelvaBodyAnimInstance::GetGestureDuration(ESelvaBodyGesture InGesture)
{
	switch (InGesture)
	{
	case ESelvaBodyGesture::Swing: return 0.7f;
	case ESelvaBodyGesture::Chop: return 0.8f;
	case ESelvaBodyGesture::Gather: return 1.0f;
	case ESelvaBodyGesture::Build: return 1.2f;
	default: return 0.f;
	}
}

// ---------------------------------------------------------------------------------------
// Proxy : temps (PreUpdate, thread de jeu) et pose (Evaluate, thread d'animation)
// ---------------------------------------------------------------------------------------

void FSelvaBodyAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	const USelvaBodyAnimInstance* Instance = CastChecked<USelvaBodyAnimInstance>(InAnimInstance);
	Anims = Instance->Anims;
	Input = Instance->Input;
	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	Clock += Dt;

	// Échantillons de locomotion (une fois par blend space) : vitesse de chaque animation.
	if (LocoSource != Anims.Locomotion)
	{
		LocoSource = Anims.Locomotion;
		LocoSamples.Reset();
		if (LocoSource)
		{
			for (const FBlendSample& Sample : LocoSource->GetBlendSamples())
			{
				if (Sample.Animation)
				{
					LocoSamples.Add({ Sample.Animation, static_cast<float>(Sample.SampleValue.X), FMath::Max(Sample.Animation->GetPlayLength(), 0.05f) });
				}
			}
			LocoSamples.Sort([](const FLocoSample& A, const FLocoSample& B) { return A.Speed < B.Speed; });
		}
	}

	// Nouvel état de base : fondu de 0,2 s depuis le précédent.
	const EBase Wanted = ChooseBase();
	if (Wanted != Current)
	{
		const bool bKeepFall = (Current == EBase::Dead && Wanted == EBase::Downed) || (Current == EBase::Downed && Wanted == EBase::Dead);
		Previous = Current;
		Current = Wanted;
		BlendAlpha = 0.f;
		BlendDuration = (Wanted == EBase::Jump || Wanted == EBase::Fall) ? 0.12f : 0.25f;
		if (!bKeepFall)
		{
			OneShotTime = 0.f;
		}
	}
	BlendAlpha = FMath::Min(1.f, BlendAlpha + Dt / FMath::Max(BlendDuration, 0.01f));
	OneShotTime += Dt;

	// Locomotion : phase commune, avancée selon la durée mêlée des deux animations encadrant la vitesse.
	if (LocoSamples.Num() > 0)
	{
		float Length = LocoSamples[0].Length;
		float Rate = 1.f;
		const float Speed = Input.Speed;
		if (LocoSamples.Num() == 1 || Speed <= LocoSamples[0].Speed)
		{
			Rate = LocoSamples[0].Speed > 1.f ? FMath::Clamp(Speed / LocoSamples[0].Speed, 0.2f, 2.f) : 1.f;
		}
		else if (Speed >= LocoSamples.Last().Speed)
		{
			Length = LocoSamples.Last().Length;
			Rate = LocoSamples.Last().Speed > 1.f ? FMath::Clamp(Speed / LocoSamples.Last().Speed, 0.5f, 2.f) : 1.f;
		}
		else
		{
			for (int32 Index = 1; Index < LocoSamples.Num(); ++Index)
			{
				if (Speed <= LocoSamples[Index].Speed)
				{
					const float W = (Speed - LocoSamples[Index - 1].Speed) / FMath::Max(LocoSamples[Index].Speed - LocoSamples[Index - 1].Speed, 1.f);
					Length = FMath::Lerp(LocoSamples[Index - 1].Length, LocoSamples[Index].Length, W);
					break;
				}
			}
		}
		LocoPhase = FMath::Fmod(LocoPhase + Dt * Rate / Length, 1.f);
	}

	// Marche accroupie : au rythme de la vitesse réelle.
	CrouchTime += Dt * FMath::Clamp(Input.Speed / FMath::Max(Anims.CrouchWalkSpeed, 10.f), 0.f, 2.f);

	// Geste ponctuel : un nouveau numéro le relance depuis le début.
	if (Instance->GestureSerial != GestureSerial)
	{
		GestureSerial = Instance->GestureSerial;
		Gesture = Instance->Gesture;
		GestureTime = 0.f;
		GestureDuration = USelvaBodyAnimInstance::GetGestureDuration(Gesture);
	}
	else if (Gesture != ESelvaBodyGesture::None)
	{
		GestureTime += Dt;
		if (GestureTime >= GestureDuration)
		{
			Gesture = ESelvaBodyGesture::None;
		}
	}
}

void FSelvaBodyAnimProxy::Update(float DeltaSeconds)
{
	// Tout le temps est avancé dans PreUpdate (thread de jeu) : rien à faire ici.
}

FSelvaBodyAnimProxy::EBase FSelvaBodyAnimProxy::ChooseBase() const
{
	switch (Input.Posture)
	{
	case ESelvaBodyPosture::Dead: return EBase::Dead;
	case ESelvaBodyPosture::Downed: return EBase::Downed;
	case ESelvaBodyPosture::Bound: return EBase::Bound;
	case ESelvaBodyPosture::Hanging: return EBase::Hanging;
	case ESelvaBodyPosture::Helping: return EBase::Helping;
	default: break;
	}
	if (Input.bFalling)
	{
		return (Input.VerticalSpeed > 50.f && Anims.Jump) ? EBase::Jump : EBase::Fall;
	}
	return Input.bCrouched ? EBase::Crouch : EBase::Locomotion;
}

void FSelvaBodyAnimProxy::EvaluateSequence(const UAnimSequenceBase* Anim, double Time, FPoseContext& Output) const
{
	if (!Anim)
	{
		Output.ResetToRefPose();
		return;
	}
	FAnimationPoseData PoseData(Output);
	Anim->GetAnimationPose(PoseData, FAnimExtractContext(Time, false, {}, false));
}

void FSelvaBodyAnimProxy::EvaluateLocomotion(FPoseContext& Output)
{
	// À l'arrêt (ou presque) : pose d'attente, pas la marche sur place du blend space. Un pivot sur place
	// (vitesse nulle) reste donc en attente, sans pas.
	const float IdleW = USelvaBodyAnimInstance::GetIdleWeight(Anims, Input.Speed);
	if (IdleW >= 0.999f || (LocoSamples.IsEmpty() && Anims.Idle))
	{
		EvaluateSequence(Anims.Idle, FMath::Fmod(Clock, FMath::Max(Anims.Idle->GetPlayLength(), 0.05f)), Output);
		return;
	}
	EvaluateMoving(Output);
	if (IdleW > 0.001f)
	{
		FPoseContext IdlePose(Output);
		EvaluateSequence(Anims.Idle, FMath::Fmod(Clock, FMath::Max(Anims.Idle->GetPlayLength(), 0.05f)), IdlePose);
		FAnimationPoseData OutData(Output);
		const FAnimationPoseData IdleData(IdlePose);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutData, IdleData, 1.f - IdleW);
	}
}

void FSelvaBodyAnimProxy::EvaluateMoving(FPoseContext& Output)
{
	if (LocoSamples.IsEmpty())
	{
		Output.ResetToRefPose();
		return;
	}
	const float Speed = Input.Speed;
	int32 A = 0;
	int32 B = 0;
	float W = 0.f;
	if (Speed >= LocoSamples.Last().Speed)
	{
		A = B = LocoSamples.Num() - 1;
	}
	else
	{
		for (int32 Index = 1; Index < LocoSamples.Num(); ++Index)
		{
			if (Speed <= LocoSamples[Index].Speed)
			{
				A = Index - 1;
				B = Index;
				W = FMath::Clamp((Speed - LocoSamples[A].Speed) / FMath::Max(LocoSamples[B].Speed - LocoSamples[A].Speed, 1.f), 0.f, 1.f);
				break;
			}
		}
	}
	EvaluateSequence(LocoSamples[A].Anim, LocoPhase * LocoSamples[A].Length, Output);
	if (A != B && W > 0.01f)
	{
		FPoseContext Other(Output);
		EvaluateSequence(LocoSamples[B].Anim, LocoPhase * LocoSamples[B].Length, Other);
		FAnimationPoseData OutData(Output);
		const FAnimationPoseData OtherData(Other);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutData, OtherData, 1.f - W);
	}
}

void FSelvaBodyAnimProxy::EvaluateBase(EBase Base, FPoseContext& Output)
{
	const auto Hold = [](const UAnimSequenceBase* Anim, float Time)
	{
		return Anim ? FMath::Min<double>(Time, Anim->GetPlayLength()) : 0.0;
	};
	const auto Loop = [](const UAnimSequenceBase* Anim, float Time)
	{
		const float Length = Anim ? FMath::Max(Anim->GetPlayLength(), 0.05f) : 1.f;
		return static_cast<double>(FMath::Fmod(Time, Length));
	};
	switch (Base)
	{
	case EBase::Crouch:
	case EBase::Bound:
	case EBase::Helping:
	{
		const UAnimSequenceBase* Idle = Anims.CrouchIdle;
		if (!Idle)
		{
			EvaluateLocomotion(Output);
			return;
		}
		EvaluateSequence(Idle, Loop(Idle, Clock), Output);
		const float Walk = Base == EBase::Crouch && Anims.CrouchWalk ? FMath::Clamp(Input.Speed / FMath::Max(Anims.CrouchWalkSpeed, 10.f) * 1.5f, 0.f, 1.f) : 0.f;
		if (Walk > 0.01f)
		{
			FPoseContext Other(Output);
			EvaluateSequence(Anims.CrouchWalk, Loop(Anims.CrouchWalk, CrouchTime), Other);
			FAnimationPoseData OutData(Output);
			const FAnimationPoseData OtherData(Other);
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutData, OtherData, 1.f - Walk);
		}
		return;
	}
	case EBase::Jump:
		EvaluateSequence(Anims.Jump, Hold(Anims.Jump, OneShotTime), Output);
		return;
	case EBase::Fall:
	case EBase::Hanging:
		if (Anims.Fall)
		{
			EvaluateSequence(Anims.Fall, Loop(Anims.Fall, Clock), Output);
		}
		else
		{
			EvaluateLocomotion(Output);
		}
		return;
	case EBase::Dead:
	case EBase::Downed:
		if (Anims.Death)
		{
			// Chute en avant puis figé couché (la dernière image juste avant la fin).
			EvaluateSequence(Anims.Death, Hold(Anims.Death, OneShotTime) * 0.999, Output);
		}
		else
		{
			Output.ResetToRefPose();
		}
		return;
	default:
		EvaluateLocomotion(Output);
		return;
	}
}

void FSelvaBodyAnimProxy::ApplyOverlay(EBase Base, FPoseContext& Output) const
{
	using namespace SelvaBodyAnim;
	FOverlay Total;
	// Postures tenues.
	const auto PostureOverlay = [this](EBase State) -> FOverlay
	{
		const float Pulse = FMath::Sin(Clock * 2.f * PI * 1.4f);
		switch (State)
		{
		case EBase::Helping:
			// Accroupi près de l'allié, bras tendus vers lui, pressions répétées.
			return { 0.f, 30.f + 4.f * Pulse, 65.f + 10.f * Pulse, 15.f, 60.f + 10.f * Pulse, 15.f };
		case EBase::Bound:
			// Bras ramenés dans le dos, le buste se tortille.
			return { 12.f * FMath::Sin(Clock * 2.f * PI * 0.4f), 10.f, -35.f, 70.f, -35.f, 70.f };
		case EBase::Hanging:
			// Pendu par les mains : bras au-dessus de la tête.
			return { 5.f * FMath::Sin(Clock * 2.f * PI * 0.25f), 0.f, 170.f, 5.f, 170.f, 5.f };
		case EBase::Downed:
			// Couché, il respire fort.
			return { 0.f, 3.f * FMath::Sin(Clock * 2.f * PI * 0.6f), 0.f, 0.f, 0.f, 0.f };
		default:
			return FOverlay();
		}
	};
	Total = PostureOverlay(Current) * BlendAlpha;
	if (BlendAlpha < 1.f)
	{
		Total = Total + PostureOverlay(Previous) * (1.f - BlendAlpha);
	}
	// Geste ponctuel (pas couché ni mort).
	if (Input.FrozenGesture != ESelvaBodyGesture::None)
	{
		Total = Total + Sample(KeysFor(Input.FrozenGesture), Input.FrozenGestureT);
	}
	else if (Gesture != ESelvaBodyGesture::None && GestureDuration > 0.f && Base != EBase::Dead && Base != EBase::Downed)
	{
		Total = Total + Sample(KeysFor(Gesture), GestureTime / GestureDuration);
	}
	SelvaBodyAnim::ApplyOverlay(Output.Pose, Total);
}

bool FSelvaBodyAnimProxy::Evaluate(FPoseContext& Output)
{
	EvaluateBase(Current, Output);
	if (BlendAlpha < 1.f && Previous != Current)
	{
		FPoseContext Before(Output);
		EvaluateBase(Previous, Before);
		FAnimationPoseData OutData(Output);
		const FAnimationPoseData BeforeData(Before);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutData, BeforeData, BlendAlpha);
	}
	ApplyOverlay(Current, Output);
	return true;
}
