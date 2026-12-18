// Selva - tests de la végétation qu'on coupe et du ramassage facilité (sans écran).
//
//  Selva coupetest   : suite complète, synchrone, sur l'hôte. Pose devant le joueur des plantes du
//                      Rain Forest Pack en instances (étiquette SelvaFoliage), puis vérifie : sortes,
//                      visée sans collision (cône), fougère en 1 coup, arbuste en 2, palmier en 3, ce
//                      qu'elles laissent (feuilles, bâtons, lianes), arbre remplacé puis abattu (bûches),
//                      fromager hors d'atteinte, coupes gardées et arbre entamé qui repousse au
//                      chargement, ramassage dans un cône de 20°, bûche en rondin.
//  Selva coupe report : composants coupables indexés et coupes (journal).

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaFoliageTests
{
	/** Commandes serveur (Server_DebugCommand). */
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);
}
