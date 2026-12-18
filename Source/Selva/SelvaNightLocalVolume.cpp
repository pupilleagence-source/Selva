// Selva - volume de post-traitement qui ne vaut que la nuit.

#include "SelvaNightLocalVolume.h"

#include "SelvaDayNightCycle.h"
#include "Components/PostProcessComponent.h"
#include "EngineUtils.h"

ASelvaNightLocalVolume::ASelvaNightLocalVolume()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	BlendWeight = 0.f;
}

void ASelvaNightLocalVolume::BeginPlay()
{
	Super::BeginPlay();
	BlendWeight = 0.f;
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
	}
}

void ASelvaNightLocalVolume::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Cycle.IsValid())
	{
		for (TActorIterator<ASelvaDayNightCycle> It(GetWorld()); It; ++It)
		{
			Cycle = *It;
			break;
		}
	}
	float Night = 0.f;
	if (Cycle.IsValid())
	{
		// Le cycle règle le poids de son post-traitement de nuit sur la part de nuit (0 le jour, 1 la nuit).
		if (const UPostProcessComponent* PP = Cycle->FindComponentByClass<UPostProcessComponent>())
		{
			Night = FMath::Clamp(PP->BlendWeight, 0.f, 1.f);
		}
	}
	BlendWeight = Night * NightWeight;
}
