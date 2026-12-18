// Selva - tests sans écran de la suite IA des mutants (lots 4 à 8) : Selva mutanttest <lot>.
//
// Chaque test tourne sur l'hôte (partie à un joueur, L_Sandbox), étape par étape sur des minuteurs,
// et écrit au journal « [Test] mutanttest <lot> OK|ECHEC : ... » puis
// « [Test] mutanttest <lot> terminé : N OK, M échec(s) ».

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaMutantTests
{
	/** Serveur : « mutanttest 4|5|6|7|8 ». Vrai si la commande est reconnue. */
	bool HandleDebugCommand(ASelvaCharacter* Caller, const TArray<FString>& Parts);
}
