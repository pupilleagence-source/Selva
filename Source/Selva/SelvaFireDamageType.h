// Selva - dégâts de feu (lance-flammes, structure en feu).
//
// Les mutants végétaux (Entrelacs, Souche) et les cocons y sont très sensibles (x3), leurs
// champignons brûlent, et la Souche ne peut pas parer la flamme avec ses bras.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/DamageType.h"
#include "SelvaFireDamageType.generated.h"

UCLASS()
class SELVA_API USelvaFireDamageType : public UDamageType
{
	GENERATED_BODY()

public:
	/** Multiplicateur contre les mutants végétaux et les cocons. */
	static constexpr float PlantMultiplier = 3.f;
};
