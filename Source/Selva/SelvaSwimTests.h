// Selva - tests de la nage (sans écran).
//
//  Selva nagetest          : suite complète sur l'hôte, dans un bassin d'essai posé pour l'occasion :
//                            entrée dans l'eau, flottaison tête hors de l'eau, charges lâchées, arme
//                            rangée, plongée et remontée (Ctrl / Espace, regard), poussée vers la
//                            surface, apnée et noyade progressive, reprise de souffle, sortie par la
//                            berge (hisse), refus du mur trop haut, sortie par la plage, flamme éteinte,
//                            frontale gardée, vitesse et sprint, points d'accroche des sons.
//  Selva nage bassin       : pose un bassin d'essai devant soi (essais en jeu, captures).
//  Selva nage tp [lieu]    : place le joueur dans le bassin le plus proche (centre, berge, plage,
//                            fond, mur).
//  Selva nage etat         : état de la nage de chaque joueur (journal).
//
// Côté joueur local (USelvaSwimComponent::LocalDebugCommand) : nage avance / monte / plonge / vue / local.

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaSwimTests
{
	/** Commandes serveur (Server_DebugCommand). */
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);
}
