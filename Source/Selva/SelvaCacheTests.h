// Selva - tests sans écran de la cache de la cascade (specs/cache-cascade-piolet.md).
//
//  Selva climbtest   : escalade au piolet (refus sans piolet, montée, endurance, rétablissement,
//                      descente par le bord, pied à terre, glissade puis chute, saut, échelle de
//                      corde sans piolet ni endurance, sauvegarde de l'ancrage).
//  Selva aieuletest  : l'Aïeule (apparition à l'entrée, vie selon les joueurs, amarres coupées de près
//                      seulement, chute, sonnée, remontée, renforts, spores, combat au sol sans
//                      sortir du puits, victoire gardée par la sauvegarde).
//  Selva cachetest   : mur de cocons, Réserve (garnie une fois), silencieux, hamac, objets.
//
// Chaque suite se déroule en étapes chronométrées sur une plate-forme posée haut dans le ciel
// (loin des arbres de la carte), puis écrit « [Test] <suite> terminé : N OK, M échec(s) ».

#pragma once

#include "CoreMinimal.h"

class ASelvaCharacter;

namespace SelvaCacheTests
{
	/** Commandes serveur (Server_DebugCommand). */
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts);
}
