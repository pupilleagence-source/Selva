// Selva - bras de nage en vue subjective. Voir SelvaSwimArms.h.

#include "SelvaSwimArms.h"

#include "ReferenceSkeleton.h"
#include "TwoBoneIK.h"

namespace SelvaSwimArms
{
namespace
{
	struct FKey
	{
		float Phase;
		FVector Hand;   // main droite, repère caméra
		FVector Elbow;  // indication du coude droit (point vers lequel le coude part)
	};

	/** Courbe fermée passant par les clés (phases croissantes dans [0,1)), Catmull-Rom. */
	template <typename TGetter>
	FVector Cyclic(const TArray<FKey>& Keys, float Phase, TGetter Get)
	{
		const int32 N = Keys.Num();
		Phase = FMath::Fmod(FMath::Fmod(Phase, 1.f) + 1.f, 1.f);
		int32 I = N - 1;
		for (int32 K = 0; K < N; ++K)
		{
			const float Next = K + 1 < N ? Keys[K + 1].Phase : 1.f + Keys[0].Phase;
			if (Phase >= Keys[K].Phase && Phase < Next)
			{
				I = K;
				break;
			}
		}
		const float P0 = Keys[I].Phase;
		float P1 = Keys[(I + 1) % N].Phase;
		if (P1 <= P0) P1 += 1.f;
		float Ph = Phase;
		if (Ph < P0) Ph += 1.f;
		const float T = FMath::Clamp((Ph - P0) / FMath::Max(P1 - P0, 1e-4f), 0.f, 1.f);
		const FVector A = Get(Keys[(I + N - 1) % N]);
		const FVector B = Get(Keys[I]);
		const FVector C = Get(Keys[(I + 1) % N]);
		const FVector D = Get(Keys[(I + 2) % N]);
		const float T2 = T * T, T3 = T2 * T;
		return 0.5f * ((2.f * B) + (-A + C) * T + (2.f * A - 5.f * B + 4.f * C - D) * T2 + (-A + 3.f * B - 3.f * C + D) * T3);
	}

	// Brasse de surface. Clés calées pour des yeux à ArmsEyeAbove (9 cm) au-dessus de l'eau : la surface
	// est à Z = -9. Les poignets restent 4,5 à 6,5 cm sous l'eau (Z -13,5 à -15,5) : le dos des mains et le
	// bout des doigts affleurent, les avant-bras restent dessous. Plus bas (essayé à 6-10 cm), le matériau
	// d'eau noie les mains dans un flou teal et le geste ne se lit plus ; plus haut, elles flottent dessus.
	// Image (champ de 90°, 1280 x 720) : x ≈ 640 + 640 x (Y / X), y ≈ 360 + 640 x (-Z / X). Poussée vers
	// le centre à mi-hauteur de l'eau visible, écart en arc jusqu'aux bords de l'image (Y ≈ X au pic),
	// traction sous la poitrine, retour sous le menton, sans pause. La main gauche est le miroir exact de la droite.
	const TArray<FKey>& SurfaceKeys()
	{
		static const TArray<FKey> Keys = {
			{ 0.00f, FVector(37.f, 8.f, -14.5f), FVector(0.f, 45.f, -60.f) },  // mains jointes sous le menton, paumes en bas
			{ 0.17f, FVector(48.f, 5.5f, -13.5f), FVector(0.f, 45.f, -60.f) },  // poussée devant, vers le centre, doigts à fleur d'eau
			{ 0.27f, FVector(50.f, 9.f, -13.5f),  FVector(0.f, 50.f, -60.f) },  // bras longs, paumes qui tournent dehors (sans arrêt)
			{ 0.38f, FVector(46.f, 26.f, -13.5f), FVector(5.f, 65.f, -55.f) },  // début de l'écart en arc
			{ 0.50f, FVector(37.f, 38.f, -14.5f), FVector(10.f, 75.f, -50.f) }, // écart : mains au bord de l'image, à gauche et à droite
			{ 0.64f, FVector(35.f, 27.f, -15.f),  FVector(10.f, 65.f, -50.f) }, // traction, coudes pliés
			{ 0.80f, FVector(35.f, 14.f, -15.5f),FVector(0.f, 45.f, -60.f) },  // mains sous la poitrine, retour vers le menton
		};
		return Keys;
	}

	// Direction des doigts de la main droite en surface, aux mêmes phases (X : cap en degrés, + vers la
	// droite ; Y : site en degrés, + vers le haut). Doigts devant, jamais croisés avec l'autre main ; levés
	// à la poussée (le bout affleure), à plat ou un peu baissés ailleurs (ils restent sous l'eau).
	const TArray<FKey>& SurfaceAimKeys()
	{
		static const TArray<FKey> Keys = {
			{ 0.00f, FVector(2.f, 14.f, 0.f),  FVector::ZeroVector },
			{ 0.17f, FVector(7.f, 18.f, 0.f),  FVector::ZeroVector },
			{ 0.27f, FVector(12.f, 12.f, 0.f), FVector::ZeroVector },
			{ 0.38f, FVector(32.f, 6.f, 0.f),  FVector::ZeroVector },
			{ 0.50f, FVector(56.f, 3.f, 0.f),  FVector::ZeroVector },
			{ 0.64f, FVector(24.f, 10.f, 0.f), FVector::ZeroVector },
			{ 0.80f, FVector(-8.f, 15.f, 0.f), FVector::ZeroVector },
		};
		return Keys;
	}

	// Brasse sous l'eau : le geste ample d'avant (jugé bon), ramené à l'allonge du bras pour qu'il n'y
	// ait plus de longue pause bras tendus (glisse de 0,10 de boucle, puis l'écart repart aussitôt), et
	// remonté dans l'image (pas de surface à éviter) : les mains ne quittent presque plus le cadre.
	const TArray<FKey>& UnderKeys()
	{
		static const FVector Elbow(0.f, 45.f, -60.f);
		static const TArray<FKey> Keys = {
			{ 0.00f, FVector(32.f, 12.f, -18.f), Elbow },  // mains sous le menton, côte à côte
			{ 0.20f, FVector(50.f, 9.f, -12.f),  Elbow },  // tendues devant, au centre de l'image
			{ 0.30f, FVector(51.f, 12.f, -13.f), Elbow },  // courte glisse
			{ 0.46f, FVector(42.f, 40.f, -14.f), Elbow },  // grand écart
			{ 0.66f, FVector(34.f, 34.f, -22.f), Elbow },  // traction, coudes pliés
			{ 0.84f, FVector(28.f, 18.f, -20.f), Elbow },  // retour
		};
		return Keys;
	}

	FVector Scaled(const FVector& P, const FVector& Center, float Amp)
	{
		return Center + (P - Center) * Amp;
	}

	FVector Mirror(const FVector& V)
	{
		return FVector(V.X, -V.Y, V.Z);
	}

	/** Main droite à la phase donnée ; Move = 0 pour la godille, 1 pour la brasse. */
	void RightArm(EStroke Stroke, float Phase, FVector& OutHand, FVector& OutElbow, float& OutMove)
	{
		auto GetHand = [](const FKey& K) { return K.Hand; };
		auto GetElbow = [](const FKey& K) { return K.Elbow; };
		const float A = Phase * 2.f * UE_PI;
		switch (Stroke)
		{
		case EStroke::IdleSurface:
		case EStroke::IdleUnder:
		{
			// Godille sur place (petits cercles), telle qu'avant.
			const float Z = Stroke == EStroke::IdleUnder ? -32.f : -24.f; // 2 cm sous l'ancienne : doigts jamais hors de l'eau
			OutHand = FVector(42.f + FMath::Cos(A) * 6.f, 24.f + FMath::Sin(A) * 9.f, Z + FMath::Sin(A) * 3.f);
			OutElbow = FVector(0.f, 45.f, -60.f);
			OutMove = 0.f;
			return;
		}
		case EStroke::Surface:
		case EStroke::SurfaceSprint:
		{
			const float Amp = Stroke == EStroke::SurfaceSprint ? 1.1f : 1.f; // au sprint, mains juste au-delà du bord
			// Au sprint : geste plus ample en largeur et en longueur, pas en profondeur (Z gardé).
			OutHand = Cyclic(SurfaceKeys(), Phase, GetHand);
			const FVector Wide = Scaled(OutHand, FVector(40.f, 16.f, 0.f), Amp);
			OutHand = FVector(Wide.X, Wide.Y, OutHand.Z);
			OutElbow = Cyclic(SurfaceKeys(), Phase, GetElbow);
			OutMove = 1.f;
			return;
		}
		default:
		{
			const float Amp = Stroke == EStroke::UnderSprint ? 1.2f : 1.04f;
			OutHand = Scaled(Cyclic(UnderKeys(), Phase, GetHand), FVector(40.f, 22.f, -17.f), Amp);
			OutElbow = Cyclic(UnderKeys(), Phase, GetElbow);
			OutMove = 1.f;
			return;
		}
		}
	}

	/** Paumes vers le bas, tournées vers l'extérieur pendant l'écart, poignet cassé pendant la traction. */
	FRotator HandRotation(const FVector& Hand, float Side, float Phase, float Move, float ChinDip = 0.f)
	{
		const float Out = FMath::Clamp((FMath::Abs(Hand.Y) - 12.f) / 30.f, 0.f, 1.f);
		const float P = FMath::Fmod(Phase + 1.f, 1.f);
		const float Pull = FMath::Max(0.f, FMath::Sin(2.f * UE_PI * (P - 0.5f))) * Move;
		// Sous le menton, l'avant-bras remonte vers l'avant : les doigts sont ramenés à plat
		// pour ne pas crever la surface (creux autour de la phase 0).
		const float Dist = FMath::Min(P, 1.f - P);
		const float Chin = ChinDip * FMath::Square(FMath::Cos(FMath::Clamp(Dist / 0.2f, 0.f, 1.f) * UE_HALF_PI));
		return FRotator(-18.f * Pull - Chin, 0.f, Side * (-15.f - 35.f * Out));
	}
}

const TCHAR* GetAnimName(EStroke Stroke)
{
	switch (Stroke)
	{
	case EStroke::IdleSurface: return TEXT("AS_BrasNage_SurplaceSurface");
	case EStroke::IdleUnder: return TEXT("AS_BrasNage_SurplaceSousEau");
	case EStroke::Surface: return TEXT("AS_BrasNage_Surface");
	case EStroke::SurfaceSprint: return TEXT("AS_BrasNage_SurfaceSprint");
	case EStroke::Under: return TEXT("AS_BrasNage_SousEau");
	case EStroke::UnderSprint: return TEXT("AS_BrasNage_SousEauSprint");
	default: return TEXT("");
	}
}

void FTargets::Accumulate(const FTargets& Other, float Weight)
{
	HandR += Other.HandR * Weight;
	HandL += Other.HandL * Weight;
	ElbowR += Other.ElbowR * Weight;
	ElbowL += Other.ElbowL * Weight;
	RotR += Other.RotR * Weight;
	RotL += Other.RotL * Weight;
	ShoulderDrop += Other.ShoulderDrop * Weight;
	MirrorLeft += Other.MirrorLeft * Weight;
	AimR += Other.AimR * Weight;
	AimWeight += Other.AimWeight * Weight;
}

FTargets Evaluate(EStroke Stroke, float Phase)
{
	FTargets T;
	float Move = 0.f;
	RightArm(Stroke, Phase, T.HandR, T.ElbowR, Move);
	const bool bSurface = Stroke == EStroke::Surface || Stroke == EStroke::SurfaceSprint;
	const float ChinDip = bSurface ? -35.f : 0.f;
	T.RotR = HandRotation(T.HandR, 1.f, Phase, Move, ChinDip);
	// Sous l'eau, la main gauche suit d'un rien ; en surface, les deux mains sont symétriques (le bras
	// gauche est ensuite posé en miroir exact du droit, MirrorLeft).
	const float LeftPhase = bSurface ? Phase : Phase - 0.025f;
	T.MirrorLeft = bSurface ? 1.f : 0.f;
	if (bSurface)
	{
		const FVector Aim = Cyclic(SurfaceAimKeys(), Phase, [](const FKey& K) { return K.Hand; });
		T.AimR = FVector2D(Aim.X, Aim.Y);
		T.AimWeight = 1.f;
	}
	FVector LeftHand, LeftElbow;
	RightArm(Stroke, LeftPhase, LeftHand, LeftElbow, Move);
	T.HandL = Mirror(LeftHand);
	T.ElbowL = Mirror(LeftElbow);
	T.RotL = HandRotation(T.HandL, -1.f, LeftPhase, Move, ChinDip);
	if (bSurface)
	{
		T.ShoulderDrop = FVector(-2.f, 0.f, -7.f);
	}
	return T;
}

FTargets EvaluateBlend(const float* Weights, float Phase)
{
	float Total = 0.f;
	for (int32 i = 0; i < NumStrokes; ++i)
	{
		Total += FMath::Max(Weights[i], 0.f);
	}
	FTargets Out;
	if (Total <= KINDA_SMALL_NUMBER)
	{
		return Evaluate(EStroke::IdleSurface, Phase);
	}
	for (int32 i = 0; i < NumStrokes; ++i)
	{
		if (Weights[i] > 0.f)
		{
			Out.Accumulate(Evaluate(static_cast<EStroke>(i), Phase), Weights[i] / Total);
		}
	}
	return Out;
}

FTransform DefaultCameraToMesh()
{
	return FTransform(FRotator(0.f, -90.f, 0.f), FVector(0.f, 0.f, -160.f));
}

bool BuildPose(const FReferenceSkeleton& Ref, const FTransform& CameraToMesh, const FTargets& Targets, TArray<FTransform>& OutLocal)
{
	const TArray<FTransform>& RefPose = Ref.GetRefBonePose();
	OutLocal = RefPose;
	TArray<FTransform>& Local = OutLocal;

	auto ComponentSpace = [&Local, &Ref](int32 Bone)
	{
		FTransform Result = Local[Bone];
		for (int32 Parent = Ref.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Ref.GetParentIndex(Parent))
		{
			Result = Result * Local[Parent];
		}
		return Result;
	};
	auto ToComponent = [&CameraToMesh](const FVector& PointInCamera)
	{
		return CameraToMesh.InverseTransformPosition(PointInCamera);
	};

	// Doigts détendus, légèrement pliés (mains en palette) : le quart du repli de la prise.
	static const TCHAR* Fingers[] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
	auto Curl = [&](const TCHAR* Finger, const TCHAR* Side, const FRotator& Delta)
	{
		for (int32 Joint = 1; Joint <= 3; ++Joint)
		{
			const int32 Bone = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("%s_0%d_%s"), Finger, Joint, Side)));
			if (Bone != INDEX_NONE)
			{
				Local[Bone].SetRotation(RefPose[Bone].GetRotation() * Delta.Quaternion());
			}
		}
	};
	for (const TCHAR* Finger : Fingers)
	{
		Curl(Finger, TEXT("r"), FRotator(0.f, -55.f * 0.25f, 0.f));
		Curl(Finger, TEXT("l"), FRotator(0.f, -30.f * 0.25f, 0.f));
	}
	Curl(TEXT("thumb"), TEXT("r"), FRotator(0.f, -20.f * 0.25f, 0.f));
	Curl(TEXT("thumb"), TEXT("l"), FRotator(0.f, -10.f * 0.25f, 0.f));

	bool bOk = true;
	auto SolveSide = [&](const TCHAR* Side, const FVector& HandTargetCam, const FVector& ElbowCam, const FRotator& HandDelta, const FVector& DropCam, float AimWeight)
	{
		const int32 Clavicle = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("clavicle_%s"), Side)));
		const int32 Upper = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("upperarm_%s"), Side)));
		const int32 Lower = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("lowerarm_%s"), Side)));
		const int32 Hand = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("hand_%s"), Side)));
		if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE)
		{
			bOk = false;
			return;
		}
		// Épaule abaissée : rotation de la clavicule seule (sa longueur ne change pas).
		if (Clavicle != INDEX_NONE && !DropCam.IsNearlyZero())
		{
			FTransform ClavicleCS = ComponentSpace(Clavicle);
			const FVector Dir = ComponentSpace(Upper).GetLocation() - ClavicleCS.GetLocation();
			const FVector Wanted = Dir + CameraToMesh.InverseTransformVector(DropCam);
			const FQuat Turn = FQuat::FindBetweenVectors(Dir, Wanted);
			ClavicleCS.SetRotation(Turn * ClavicleCS.GetRotation());
			Local[Clavicle] = ClavicleCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Clavicle)));
		}
		FTransform UpperCS = ComponentSpace(Upper);
		FTransform LowerCS = ComponentSpace(Lower);
		FTransform HandCS = ComponentSpace(Hand);
		const FTransform HandToLower = HandCS.GetRelativeTransform(LowerCS);
		// Cible ramenée dans l'allonge : le bras n'est jamais verrouillé ni étiré.
		const float Reach = (LowerCS.GetLocation() - UpperCS.GetLocation()).Size() + (HandCS.GetLocation() - LowerCS.GetLocation()).Size();
		FVector Target = ToComponent(HandTargetCam);
		const FVector FromShoulder = Target - UpperCS.GetLocation();
		if (FromShoulder.Size() > Reach * 0.97f)
		{
			Target = UpperCS.GetLocation() + FromShoulder.GetSafeNormal() * Reach * 0.97f;
		}
		AnimationCore::SolveTwoBoneIK(UpperCS, LowerCS, HandCS, ToComponent(ElbowCam), Target, false, 1.0, 1.0);
		HandCS = HandToLower * LowerCS;
		HandCS.SetRotation(HandCS.GetRotation() * HandDelta.Quaternion());
		// Doigts orientés dans le repère de la caméra (surface) : la plus petite rotation du poignet
		// qui amène l'axe poignet -> jointure du majeur sur la direction voulue (le roulis reste).
		if (AimWeight > 0.f)
		{
			const int32 Knuckle = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("middle_01_%s"), Side)));
			// Jointure dans le repère de la main (le mannequin a des métacarpiens entre les deux).
			FTransform KnuckleInHand = FTransform::Identity;
			int32 Bone = Knuckle;
			for (; Bone != INDEX_NONE && Bone != Hand; Bone = Ref.GetParentIndex(Bone))
			{
				KnuckleInHand = KnuckleInHand * Local[Bone];
			}
			if (Knuckle != INDEX_NONE && Bone == Hand)
			{
				const FVector Dir = (HandCS.TransformPosition(KnuckleInHand.GetLocation()) - HandCS.GetLocation()).GetSafeNormal();
				const float AimYaw = FMath::DegreesToRadians(Targets.AimR.X / FMath::Max(Targets.AimWeight, KINDA_SMALL_NUMBER));
				const float AimPitch = FMath::DegreesToRadians(Targets.AimR.Y / FMath::Max(Targets.AimWeight, KINDA_SMALL_NUMBER));
				const FVector WantCam(FMath::Cos(AimPitch) * FMath::Cos(AimYaw), FMath::Cos(AimPitch) * FMath::Sin(AimYaw), FMath::Sin(AimPitch));
				const FVector Want = CameraToMesh.InverseTransformVectorNoScale(WantCam).GetSafeNormal();
				const FQuat Turn = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Dir, Want), FMath::Clamp(AimWeight, 0.f, 1.f));
				HandCS.SetRotation((Turn * HandCS.GetRotation()).GetNormalized());
			}
		}
		Local[Upper] = UpperCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Upper)));
		Local[Lower] = LowerCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Lower)));
		Local[Hand] = HandCS.GetRelativeTransform(ComponentSpace(Ref.GetParentIndex(Hand)));
	};
	SolveSide(TEXT("r"), Targets.HandR, Targets.ElbowR, Targets.RotR, Targets.ShoulderDrop, Targets.AimWeight);
	SolveSide(TEXT("l"), Targets.HandL, Targets.ElbowL, Targets.RotL, Mirror(Targets.ShoulderDrop), 0.f);

	// Bras gauche en miroir exact du droit (brasse de surface) : les repères des os gauches ne sont pas
	// ceux des os droits retournés, une même rotation locale de la main ou des doigts ne donne donc pas
	// le même geste des deux côtés. On prend la rotation de chaque os droit (repère du maillage), on la
	// reflète par le plan médian (X = 0 du maillage, Y = 0 de la caméra) et on la recale sur le repère
	// de l'os gauche correspondant au moyen de la pose de référence (symétrique).
	const float MirrorAlpha = FMath::Clamp(Targets.MirrorLeft, 0.f, 1.f);
	if (bOk && MirrorAlpha > 0.f)
	{
		auto ReflectX = [](const FQuat& Q) { return FQuat(Q.X, -Q.Y, -Q.Z, Q.W); };
		auto RefComponentRotation = [&Ref, &RefPose](int32 Bone)
		{
			FQuat Result = RefPose[Bone].GetRotation();
			for (int32 Parent = Ref.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Ref.GetParentIndex(Parent))
			{
				Result = RefPose[Parent].GetRotation() * Result;
			}
			return Result;
		};
		TArray<TPair<int32, int32>> Pairs; // (gauche, droit), parents avant enfants
		auto AddPair = [&](const FString& Base)
		{
			const int32 L = Ref.FindBoneIndex(FName(*(Base + TEXT("_l"))));
			const int32 R = Ref.FindBoneIndex(FName(*(Base + TEXT("_r"))));
			if (L != INDEX_NONE && R != INDEX_NONE)
			{
				Pairs.Emplace(L, R);
			}
		};
		AddPair(TEXT("clavicle"));
		AddPair(TEXT("upperarm"));
		AddPair(TEXT("lowerarm"));
		AddPair(TEXT("hand"));
		for (const TCHAR* Finger : { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") })
		{
			for (int32 Joint = 1; Joint <= 3; ++Joint)
			{
				AddPair(FString::Printf(TEXT("%s_0%d"), Finger, Joint));
			}
		}
		Pairs.Sort([](const TPair<int32, int32>& A, const TPair<int32, int32>& B) { return A.Key < B.Key; });
		// Rotations voulues calculées d'abord (le côté droit ne bouge plus), puis posées de la racine aux doigts.
		TArray<FQuat> Wanted;
		for (const TPair<int32, int32>& P : Pairs)
		{
			const FQuat Right = ComponentSpace(P.Value).GetRotation();
			const FQuat Fix = ReflectX(RefComponentRotation(P.Value)).Inverse() * RefComponentRotation(P.Key);
			Wanted.Add(ReflectX(Right) * Fix);
		}
		for (int32 i = 0; i < Pairs.Num(); ++i)
		{
			const int32 L = Pairs[i].Key;
			const FQuat Current = ComponentSpace(L).GetRotation();
			FQuat Target = Wanted[i];
			if ((Target | Current) < 0.f)
			{
				Target = -Target;
			}
			const FQuat Blended = FQuat::Slerp(Current, Target, MirrorAlpha).GetNormalized();
			const FQuat ParentRot = ComponentSpace(Ref.GetParentIndex(L)).GetRotation();
			Local[L].SetRotation((ParentRot.Inverse() * Blended).GetNormalized());
		}
	}

	// Aucune translation ni échelle d'os : longueurs d'origine (seules les rotations changent).
	for (int32 i = 0; i < Local.Num(); ++i)
	{
		Local[i].SetTranslation(RefPose[i].GetTranslation());
		Local[i].SetScale3D(RefPose[i].GetScale3D());
		Local[i].NormalizeRotation();
	}
	return bOk;
}
}
