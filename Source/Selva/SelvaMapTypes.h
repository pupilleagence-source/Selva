// Selva - types partagés de la carte GPS (réplication et sauvegarde).

#pragma once

#include "CoreMinimal.h"
#include "SelvaMapTypes.generated.h"

/** Icône d'un marqueur posé par un joueur sur la carte. */
UENUM()
enum class ESelvaMarkerIcon : uint8
{
	Pin,
	Camp,
	Danger,
	Loot,
	Water,
	Count UMETA(Hidden)
};

/** Marqueur personnalisé, partagé par tous les joueurs (ASelvaGameState::MapMarkers). */
USTRUCT()
struct FSelvaMapMarker
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Id = 0;

	/** Position sur la carte (mètres, repère des données). */
	UPROPERTY()
	FVector2D Pos = FVector2D::ZeroVector;

	UPROPERTY()
	ESelvaMarkerIcon Icon = ESelvaMarkerIcon::Pin;

	/** Personnage qui l'a posé (ASelvaPlayerState::CharacterIndex, -1 inconnu). */
	UPROPERTY()
	int8 OwnerIndex = -1;
};
