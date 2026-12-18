// Selva - tests des pierres (sans écran).
//
//  Selva pierrestest       : suite complète, synchrone, sur l'hôte : caillou et pierre dans le sac,
//                            roches à deux mains (2 au plus, une sorte de charge à la fois),
//                            ralentissement, G (poser, lancer), allure gardée, muret et foyer de roches,
//                            démontage, roches lâchées à la mort.
//  Selva rock spawn [N]    : pose N roches provisoires devant soi (essais en jeu).
//  Selva rock give         : met une roche dans les mains.
//  Selva rock report       : roches au sol et portées (journal).

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaRockTests
{
	/** Commandes serveur (Server_DebugCommand). */
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);
}
