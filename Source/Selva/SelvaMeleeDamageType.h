// Selva - types de dégâts du corps à corps (voir USelvaCombatComponent et USelvaPoiseComponent).
//
// Le coup léger passe en UDamageType ordinaire. Le coup chargé passe en USelvaHeavyDamageType :
// la cible encaisse plus d'équilibre (poise) et elle est repoussée (recul porté par la direction
// du coup, valeur dans HeavyKnockback de la fiche de l'arme).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/DamageType.h"
#include "SelvaMeleeDamageType.generated.h"

UCLASS()
class SELVA_API USelvaHeavyDamageType : public UDamageType
{
	GENERATED_BODY()

public:
	/** Équilibre retiré par point de dégât (coup léger : 1). */
	static constexpr float PoiseMultiplier = 1.8f;
};
