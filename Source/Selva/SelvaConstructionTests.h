// Selva - tests de la construction v2 (sans écran).
//
//  Selva construction2test   : suite complète, synchrone, sur l'hôte (recettes, aimantation, stockages,
//                              coffre, séchoir, eau, pieux, pièges, dégâts, réparation, démontage,
//                              barricade, sauvegarde du composant).
//  Selva c2 netsetup         : hôte, pose un camp de test pour le test réseau à deux processus.
//  Selva c2net check|use|... : invité, lit l'état répliqué et agit par les vraies RPC.

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaConstructionTests
{
	/** Commandes serveur (Server_DebugCommand). */
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);

	/** Commandes locales (joueur, y compris un invité). */
	bool HandleLocalCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);
}
