// Selva - bras de nage en vue subjective : la brasse décrite par des points clés (mains, coudes,
// paumes) dans le repère de la caméra, et le calcul de la pose des os qui en découle.
//
// Ces clés servent deux fois :
//  - à l'éditeur, pour fabriquer les animations /Game/Animations/Nage/AS_BrasNage_* (une boucle
//    par sorte de geste, USelvaEditorTools::BakeSwimArmAnims) ; ce sont elles que les bras jouent ;
//  - en jeu, pendant les fondus d'entrée et de sortie de l'eau, où les bras de la vue subjective
//    (pose calculée) visent les mêmes points : le passage d'un maillage à l'autre ne se voit pas.
//
// La pose ne touche qu'aux rotations des os : longueurs d'origine, aucune échelle, aucune
// translation. Le bras est résolu par IK à deux os sans étirement (cible ramenée à 97 % de l'allonge).

#pragma once

#include "CoreMinimal.h"

struct FReferenceSkeleton;

namespace SelvaSwimArms
{
	/** Sortes de geste : chaque sorte est une boucle d'une phase 0 -> 1, toutes calées sur la même phase. */
	enum class EStroke : uint8
	{
		IdleSurface,   // godille sur place en surface
		IdleUnder,     // godille sur place sous l'eau
		Surface,       // brasse en surface
		SurfaceSprint, // brasse en surface au sprint (plus ample)
		Under,         // brasse sous l'eau
		UnderSprint,   // brasse sous l'eau au sprint
		Num
	};

	constexpr int32 NumStrokes = static_cast<int32>(EStroke::Num);

	/** Nom de l'animation de la sorte (sans dossier), ex. AS_BrasNage_Surface. */
	const TCHAR* GetAnimName(EStroke Stroke);

	/** Cibles d'une image, repère caméra (X avant, Y droite, Z haut). */
	struct FTargets
	{
		FVector HandR = FVector::ZeroVector, HandL = FVector::ZeroVector;
		FVector ElbowR = FVector::ZeroVector, ElbowL = FVector::ZeroVector;
		/** Rotation de la main par rapport à l'avant-bras (comme les bras de la vue subjective). */
		FRotator RotR = FRotator::ZeroRotator, RotL = FRotator::ZeroRotator;
		/** Épaule abaissée (cm, repère caméra, côté droit ; la gauche est le miroir) : bras sous l'eau. */
		FVector ShoulderDrop = FVector::ZeroVector;
		/** 1 : le bras gauche (clavicule, bras, main, doigts) est le miroir exact du droit ; 0 : résolu à part. */
		float MirrorLeft = 0.f;
		/** Surface : direction des doigts de la main droite dans le repère caméra (cap, site, degrés), pondérée
		 *  par AimWeight (somme des poids des sortes qui la donnent ; 0 : rotation de la main seule). */
		FVector2D AimR = FVector2D::ZeroVector;
		float AimWeight = 0.f;

		void Accumulate(const FTargets& Other, float Weight);
	};

	/** Cibles de la sorte à la phase donnée (0..1, boucle). */
	FTargets Evaluate(EStroke Stroke, float Phase);

	/** Cibles mêlées : Weights[NumStrokes] (somme quelconque, normalisée ici). */
	FTargets EvaluateBlend(const float* Weights, float Phase);

	/**
	 * Pose locale (indices du maillage) pour ces cibles. CameraToMesh : place du maillage dans le repère
	 * de la caméra (celle des bras de la vue subjective). Faux si le squelette n'a pas les os des bras.
	 */
	bool BuildPose(const FReferenceSkeleton& Ref, const FTransform& CameraToMesh, const FTargets& Targets, TArray<FTransform>& OutLocal);

	/** Place par défaut des bras de la vue subjective sous la caméra (ArmsOffset, lacet -90). */
	FTransform DefaultCameraToMesh();

	/** Longueur d'une boucle d'animation (s) ; la phase en jeu est convertie en temps. */
	constexpr float LoopSeconds = 1.2f;
	constexpr int32 LoopFrames = 36;
}
